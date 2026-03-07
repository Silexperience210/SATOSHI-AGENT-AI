// boltz_api.cpp - Boltz Exchange v2 API
#include "boltz_api.h"
#include <ArduinoJson.h>
#include <WiFiClientSecure.h>
#include "uECC.h"
#include <esp_random.h>

BoltzAPI boltzAPI;

static const char HEX_TBL[] = "0123456789abcdef";

static String bytesToHex(const uint8_t* b, int len) {
    String s; s.reserve(len * 2);
    for (int i = 0; i < len; i++) {
        s += HEX_TBL[b[i] >> 4];
        s += HEX_TBL[b[i] & 0x0F];
    }
    return s;
}

void BoltzAPI::generateEphemeralKey(uint8_t privkey[32], String& pubkeyHex) {
    esp_fill_random(privkey, 32);
    uint8_t pub[64];
    uECC_compute_public_key(privkey, pub, uECC_secp256k1());
    // Compressed
    uint8_t comp[33];
    comp[0] = (pub[63] & 1) ? 0x03 : 0x02;
    memcpy(comp + 1, pub, 32);
    pubkeyHex = bytesToHex(comp, 33);
}

// ── HTTP helpers ─────────────────────────────────────────────────────────────

String BoltzAPI::httpGet(const String& path) {
    WiFiClientSecure ws;
    ws.setInsecure();
    if (!ws.connect("api.boltz.exchange", 443, 8000)) {
        lastError = "Boltz: connexion echouee";
        return "";
    }
    String req = "GET " + path + " HTTP/1.1\r\nHost: api.boltz.exchange\r\nConnection: close\r\n\r\n";
    ws.print(req);

    unsigned long t0 = millis();
    String hdr = "";
    while (millis() - t0 < 8000) {
        while (ws.available()) { char c = ws.read(); hdr += c; if (hdr.endsWith("\r\n\r\n")) goto ghdr; }
        delay(5);
    }
    ws.stop(); lastError = "Boltz: timeout header"; return "";
ghdr:
    String body = ""; t0 = millis();
    while ((ws.connected() || ws.available()) && millis() - t0 < 8000) {
        while (ws.available()) { body += (char)ws.read(); t0 = millis(); }
        delay(5);
    }
    ws.stop();
    return body;
}

String BoltzAPI::httpPost(const String& path, const String& body) {
    WiFiClientSecure ws;
    ws.setInsecure();
    if (!ws.connect("api.boltz.exchange", 443, 10000)) {
        lastError = "Boltz: connexion echouee";
        return "";
    }
    String req = "POST " + path + " HTTP/1.1\r\n";
    req += "Host: api.boltz.exchange\r\n";
    req += "Content-Type: application/json\r\n";
    req += "Content-Length: " + String(body.length()) + "\r\n";
    req += "Connection: close\r\n\r\n";
    req += body;
    ws.print(req);

    unsigned long t0 = millis();
    String hdr = "";
    while (millis() - t0 < 10000) {
        while (ws.available()) { char c = ws.read(); hdr += c; if (hdr.endsWith("\r\n\r\n")) goto phdr; }
        delay(5);
    }
    ws.stop(); lastError = "Boltz: timeout header POST"; return "";
phdr:
    String resp = ""; t0 = millis();
    while ((ws.connected() || ws.available()) && millis() - t0 < 10000) {
        while (ws.available()) { resp += (char)ws.read(); t0 = millis(); }
        delay(5);
    }
    ws.stop();
    return resp;
}

// ── API calls ────────────────────────────────────────────────────────────────

bool BoltzAPI::getRates(float& outFeePercent) {
    String resp = httpGet("/v2/swap/reverse");
    if (resp.isEmpty()) return false;
    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "Boltz: JSON rates invalide";
        return false;
    }
    // Boltz returns fees in percentage
    outFeePercent = 0.5f;  // Default if not parsed
    if (doc["fees"]["percentage"].is<float>()) {
        outFeePercent = doc["fees"]["percentage"].as<float>();
    }
    return true;
}

bool BoltzAPI::createReverseSwap(uint32_t invoiceAmount, const char* claimAddress,
                                  String& outInvoice, String& outSwapId,
                                  uint32_t& outOnchainAmount, String& outClaimPubkey) {
    if (invoiceAmount < 1000 || invoiceAmount > (uint32_t)BOLTZ_MAX_SATS) {
        lastError = "Montant invalide (1000-10M sats)";
        return false;
    }

    // Generate ephemeral keypair for the HTLC
    uint8_t ephPrivkey[32];
    String ephPubHex;
    generateEphemeralKey(ephPrivkey, ephPubHex);
    outClaimPubkey = ephPubHex;

    // Generate random preimage (32 bytes) and its hash
    uint8_t preimage[32];
    esp_fill_random(preimage, 32);
    String preimageHex = bytesToHex(preimage, 32);

    // SHA256 of preimage = preimage hash
    // Using mbedtls
    uint8_t preimageHash[32];
    {
        mbedtls_sha256_context ctx;
        mbedtls_sha256_init(&ctx);
        mbedtls_sha256_starts(&ctx, 0);
        mbedtls_sha256_update(&ctx, preimage, 32);
        mbedtls_sha256_finish(&ctx, preimageHash);
        mbedtls_sha256_free(&ctx);
    }
    String preimageHashHex = bytesToHex(preimageHash, 32);

    // Build request body
    JsonDocument req;
    req["from"] = "BTC";
    req["to"]   = "BTC";
    req["invoiceAmount"] = invoiceAmount;
    req["claimPublicKey"] = ephPubHex;
    req["preimageHash"]   = preimageHashHex;
    if (claimAddress && strlen(claimAddress) > 0) {
        req["claimAddress"] = claimAddress;
    }

    String reqBody;
    serializeJson(req, reqBody);
    Serial.printf("Boltz reverseSwap: %s\n", reqBody.c_str());

    String resp = httpPost("/v2/swap/reverse", reqBody);
    if (resp.isEmpty()) return false;
    Serial.printf("Boltz response: %s\n", resp.c_str());

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "Boltz: JSON invalide";
        return false;
    }
    if (doc["error"].is<String>()) {
        lastError = "Boltz: " + doc["error"].as<String>();
        return false;
    }

    outSwapId       = doc["id"].as<String>();
    outInvoice      = doc["invoice"].as<String>();
    outOnchainAmount = doc["onchainAmount"].as<uint32_t>();

    if (outSwapId.isEmpty() || outInvoice.isEmpty()) {
        lastError = "Boltz: reponse incomplete";
        return false;
    }
    Serial.printf("Boltz: swap %s cree, invoice=%d chars, onchain=%d sats\n",
                  outSwapId.c_str(), outInvoice.length(), outOnchainAmount);
    return true;
}

bool BoltzAPI::createSubmarineSwap(const char* bolt11, String& outSwapId,
                                    String& outAddress, uint32_t& outExpectedAmount) {
    if (!bolt11 || strlen(bolt11) < 10) {
        lastError = "Invoice invalide";
        return false;
    }

    // Ephemeral refund key
    uint8_t ephPrivkey[32];
    String ephPubHex;
    generateEphemeralKey(ephPrivkey, ephPubHex);

    JsonDocument req;
    req["from"] = "BTC";
    req["to"]   = "BTC";
    req["invoice"] = bolt11;
    req["refundPublicKey"] = ephPubHex;

    String reqBody;
    serializeJson(req, reqBody);

    String resp = httpPost("/v2/swap/submarine", reqBody);
    if (resp.isEmpty()) return false;

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "Boltz submarine: JSON invalide";
        return false;
    }
    if (doc["error"].is<String>()) {
        lastError = "Boltz: " + doc["error"].as<String>();
        return false;
    }

    outSwapId        = doc["id"].as<String>();
    outAddress       = doc["address"].as<String>();
    outExpectedAmount = doc["expectedAmount"].as<uint32_t>();

    if (outSwapId.isEmpty() || outAddress.isEmpty()) {
        lastError = "Boltz submarine: reponse incomplete";
        return false;
    }
    return true;
}

bool BoltzAPI::getSwapStatus(const char* swapId, String& outStatus, String& outDetails) {
    if (!swapId || strlen(swapId) == 0) { lastError = "swapId vide"; return false; }

    String path = "/v2/swap/";
    path += swapId;
    String resp = httpGet(path);
    if (resp.isEmpty()) return false;

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "Boltz status: JSON invalide";
        return false;
    }

    outStatus  = doc["status"].as<String>();
    outDetails = "";

    // Human-readable status
    if (outStatus == "swap.created")           outDetails = "Swap cree, en attente de paiement";
    else if (outStatus == "invoice.set")        outDetails = "Invoice definie";
    else if (outStatus == "transaction.mempool") outDetails = "TX on-chain dans mempool";
    else if (outStatus == "transaction.confirmed") outDetails = "TX on-chain confirmee!";
    else if (outStatus == "invoice.settled")    outDetails = "Invoice payee, swap complet!";
    else if (outStatus == "invoice.pending")    outDetails = "Paiement Lightning en cours";
    else if (outStatus == "swap.expired")       outDetails = "Swap expire";
    else                                         outDetails = outStatus;

    return !outStatus.isEmpty();
}
