// nwc_api.cpp - Nostr Wallet Connect (NIP-47) implementation
// Protocole: WebSocket + NIP-04 encryption + NIP-47 commands
#include "nwc_api.h"
#include <mbedtls/aes.h>
#include <mbedtls/sha256.h>
#include <ArduinoJson.h>
#include <esp_random.h>
#include <esp_task_wdt.h>
#include <HTTPClient.h>

// micro-ecc pour ECDH secp256k1
// ESP32-S3 Arduino inclut micro-ecc via ESP-IDF
#include "uECC.h"
#include "schnorr.h"

NWCClient nwcAPI;

// ============================================================
// Base64 table
// ============================================================
static const char B64_TABLE[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

String NWCClient::base64Encode(const uint8_t* data, size_t len) {
    String out = "";
    out.reserve((len + 2) / 3 * 4 + 1);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t b = ((uint32_t)data[i] << 16);
        if (i + 1 < len) b |= ((uint32_t)data[i+1] << 8);
        if (i + 2 < len) b |= data[i+2];
        out += B64_TABLE[(b >> 18) & 0x3F];
        out += B64_TABLE[(b >> 12) & 0x3F];
        out += (i + 1 < len) ? B64_TABLE[(b >> 6) & 0x3F] : '=';
        out += (i + 2 < len) ? B64_TABLE[b & 0x3F] : '=';
    }
    return out;
}

static int b64val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

bool NWCClient::base64Decode(const String& encoded, uint8_t* out, size_t& outLen) {
    outLen = 0;
    int pad = 0;
    for (int i = encoded.length() - 1; i >= 0 && encoded[i] == '='; i--) pad++;
    size_t inLen = encoded.length();
    outLen = (inLen * 3) / 4 - pad;
    size_t j = 0;
    for (size_t i = 0; i < inLen; i += 4) {
        int v0 = b64val(encoded[i]);
        int v1 = b64val(encoded[i+1]);
        int v2 = (i+2 < inLen && encoded[i+2] != '=') ? b64val(encoded[i+2]) : 0;
        int v3 = (i+3 < inLen && encoded[i+3] != '=') ? b64val(encoded[i+3]) : 0;
        if (v0 < 0 || v1 < 0) return false;
        if (j < outLen) out[j++] = (v0 << 2) | (v1 >> 4);
        if (j < outLen) out[j++] = ((v1 & 0xF) << 4) | (v2 >> 2);
        if (j < outLen) out[j++] = ((v2 & 0x3) << 6) | v3;
    }
    return true;
}

// ============================================================
// Hex helpers
// ============================================================
bool NWCClient::hexToBytes(const String& hex, uint8_t* out, size_t len) {
    if (hex.length() < len * 2) return false;
    for (size_t i = 0; i < len; i++) {
        char hi = hex[i*2], lo = hex[i*2+1];
        auto fromHex = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        int h = fromHex(hi), l = fromHex(lo);
        if (h < 0 || l < 0) return false;
        out[i] = (h << 4) | l;
    }
    return true;
}

String NWCClient::bytesToHex(const uint8_t* data, size_t len) {
    String s = "";
    s.reserve(len * 2 + 1);
    for (size_t i = 0; i < len; i++) {
        char buf[3];
        snprintf(buf, sizeof(buf), "%02x", data[i]);
        s += buf;
    }
    return s;
}

// ============================================================
// SHA-256
// ============================================================
void NWCClient::sha256(const uint8_t* data, size_t len, uint8_t* out) {
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, data, len);
    mbedtls_sha256_finish(&ctx, out);
    mbedtls_sha256_free(&ctx);
}

void NWCClient::sha256str(const String& s, uint8_t* out) {
    sha256((const uint8_t*)s.c_str(), s.length(), out);
}

// ============================================================
// ECDH secp256k1 via uECC
// Nostr pubkeys sont x-only (32 bytes) → reconstructe Y pair
// ============================================================
bool NWCClient::ecdhSharedSecret(const uint8_t* privkey32, const uint8_t* pubkeyX32,
                                  uint8_t* sharedOut32) {
    const struct uECC_Curve_t* curve = uECC_secp256k1();

    // Reconstruire la pubkey 64 bytes (uncompressed sans 0x04) depuis x-only
    // On essaie d'abord le point avec Y pair (prefix 0x02)
    uint8_t compressed[33];
    compressed[0] = 0x02;
    memcpy(compressed + 1, pubkeyX32, 32);

    uint8_t pubkey64[64];
    // uECC_decompress retourne void dans ESP-IDF micro-ecc
    uECC_decompress(compressed, pubkey64, curve);

    // uECC_shared_secret retourne 32 bytes (x seulement dans certaines versions)
    // NIP-04: shared_secret = SHA256(x-coordinate of ECDH result)
    uint8_t rawShared[32];
    if (!uECC_shared_secret(pubkey64, privkey32, rawShared, curve)) {
        // Si Y pair ne marche pas, essayer Y impair
        compressed[0] = 0x03;
        uECC_decompress(compressed, pubkey64, curve);
        if (!uECC_shared_secret(pubkey64, privkey32, rawShared, curve)) {
            Serial.println("NWC: Echec ECDH");
            return false;
        }
    }

    // NIP-04: shared_secret = SHA256(x-coordinate)
    sha256(rawShared, 32, sharedOut32);
    return true;
}

// ============================================================
// AES-256-CBC via mbedtls
// ============================================================
bool NWCClient::aes256cbcEncrypt(const uint8_t* key, const uint8_t* iv,
                                  const uint8_t* plain, size_t plainLen,
                                  uint8_t* cipher, size_t& cipherLen) {
    // PKCS7 padding
    size_t padLen = 16 - (plainLen % 16);
    size_t totalLen = plainLen + padLen;
    if (totalLen > 4096) return false;

    uint8_t padded[4096];
    memcpy(padded, plain, plainLen);
    memset(padded + plainLen, (uint8_t)padLen, padLen);

    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    mbedtls_aes_setkey_enc(&ctx, key, 256);

    uint8_t ivCopy[16];
    memcpy(ivCopy, iv, 16);

    int ret = mbedtls_aes_crypt_cbc(&ctx, MBEDTLS_AES_ENCRYPT, totalLen, ivCopy, padded, cipher);
    mbedtls_aes_free(&ctx);

    if (ret != 0) return false;
    cipherLen = totalLen;
    return true;
}

bool NWCClient::aes256cbcDecrypt(const uint8_t* key, const uint8_t* iv,
                                  const uint8_t* cipher, size_t cipherLen,
                                  uint8_t* plain, size_t& plainLen) {
    if (cipherLen == 0 || cipherLen % 16 != 0) return false;

    mbedtls_aes_context ctx;
    mbedtls_aes_init(&ctx);
    mbedtls_aes_setkey_dec(&ctx, key, 256);

    uint8_t ivCopy[16];
    memcpy(ivCopy, iv, 16);

    int ret = mbedtls_aes_crypt_cbc(&ctx, MBEDTLS_AES_DECRYPT, cipherLen, ivCopy, cipher, plain);
    mbedtls_aes_free(&ctx);

    if (ret != 0) return false;

    // Retirer le padding PKCS7
    uint8_t pad = plain[cipherLen - 1];
    if (pad == 0 || pad > 16) return false;
    plainLen = cipherLen - pad;
    plain[plainLen] = 0;
    return true;
}

// ============================================================
// NIP-04: encrypt/decrypt
// Format: base64(ciphertext) + "?iv=" + base64(iv)
// ============================================================
String NWCClient::encryptNIP04(const String& plaintext) {
    uint8_t iv[16];
    esp_fill_random(iv, 16);

    const uint8_t* plain = (const uint8_t*)plaintext.c_str();
    size_t plainLen = plaintext.length();

    uint8_t cipher[4096 + 16];
    size_t cipherLen = 0;

    if (!aes256cbcEncrypt(sharedSecret, iv, plain, plainLen, cipher, cipherLen)) {
        Serial.println("NWC: Erreur chiffrement AES");
        return "";
    }

    return base64Encode(cipher, cipherLen) + "?iv=" + base64Encode(iv, 16);
}

String NWCClient::decryptNIP04(const String& encoded) {
    int ivIdx = encoded.indexOf("?iv=");
    if (ivIdx < 0) {
        lastError = "Format NIP-04 invalide";
        return "";
    }

    String cipherB64 = encoded.substring(0, ivIdx);
    String ivB64 = encoded.substring(ivIdx + 4);

    uint8_t cipher[4096 + 16];
    uint8_t iv[16];
    size_t cipherLen = 0, ivLen = 0;

    if (!base64Decode(cipherB64, cipher, cipherLen)) return "";
    if (!base64Decode(ivB64, iv, ivLen) || ivLen != 16) return "";

    uint8_t plain[4096 + 16];
    size_t plainLen = 0;
    if (!aes256cbcDecrypt(sharedSecret, iv, cipher, cipherLen, plain, plainLen)) {
        lastError = "Echec dechiffrement";
        return "";
    }

    return String((char*)plain);
}

// ============================================================
// Parsing NWC Connection String
// Format: nostr+walletconnect://<walletPubkey>?relay=<wss://...>&secret=<privkey>
// ============================================================
bool NWCClient::parseNWCString(const String& nwcStr) {
    if (!nwcStr.startsWith("nostr+walletconnect://")) {
        lastError = "NWC string invalide (doit commencer par nostr+walletconnect://)";
        return false;
    }

    // Extraire le wallet pubkey (entre :// et ?)
    int qIdx = nwcStr.indexOf('?');
    if (qIdx < 0) {
        lastError = "NWC string: pas de parametres";
        return false;
    }
    walletPubkeyHex = nwcStr.substring(22, qIdx);  // apres "nostr+walletconnect://"
    walletPubkeyHex.toLowerCase();

    // Extraire relay et secret des query params
    String params = nwcStr.substring(qIdx + 1);
    relayUrl = "";
    clientPrivkeyHex = "";

    int start = 0;
    while (start < (int)params.length()) {
        int eqIdx = params.indexOf('=', start);
        if (eqIdx < 0) break;
        int ampIdx = params.indexOf('&', eqIdx);
        if (ampIdx < 0) ampIdx = params.length();

        String key = params.substring(start, eqIdx);
        String val = params.substring(eqIdx + 1, ampIdx);

        // URL decode minimal: %3A→: %2F→/ %3F→?
        val.replace("%3A", ":"); val.replace("%3a", ":");
        val.replace("%2F", "/"); val.replace("%2f", "/");
        val.replace("%3F", "?"); val.replace("%3f", "?");

        if (key == "relay") relayUrl = val;
        else if (key == "secret") clientPrivkeyHex = val;

        start = ampIdx + 1;
    }

    if (relayUrl.length() == 0) {
        lastError = "NWC: relay manquant";
        return false;
    }
    if (clientPrivkeyHex.length() != 64) {
        lastError = "NWC: secret invalide (doit etre 64 hex chars)";
        return false;
    }
    if (walletPubkeyHex.length() != 64) {
        lastError = "NWC: walletPubkey invalide";
        return false;
    }

    // Convertir en bytes
    if (!hexToBytes(walletPubkeyHex, walletPubkeyBytes, 32)) {
        lastError = "NWC: walletPubkey hex invalide";
        return false;
    }
    if (!hexToBytes(clientPrivkeyHex, clientPrivkeyBytes, 32)) {
        lastError = "NWC: secret hex invalide";
        return false;
    }

    Serial.printf("NWC parsed: relay=%s walletPubkey=%s...\n",
                  relayUrl.c_str(), walletPubkeyHex.substring(0, 8).c_str());
    return true;
}

bool NWCClient::computeSharedSecret() {
    if (!ecdhSharedSecret(clientPrivkeyBytes, walletPubkeyBytes, sharedSecret)) {
        lastError = "NWC: ECDH echoue";
        return false;
    }
    Serial.println("NWC: shared secret calcule");
    return true;
}

// ============================================================
// WebSocket (texte) via WiFiClientSecure raw TCP
// Protocole WebSocket simplifie: handshake HTTP puis frames texte
// ============================================================
bool NWCClient::wsConnect() {
    if (relayUrl.length() == 0) return false;

    // Parser wss://host:port/path
    String url = relayUrl;
    bool useTLS = url.startsWith("wss://");
    if (!useTLS && !url.startsWith("ws://")) {
        lastError = "NWC: URL relay doit commencer par wss:// ou ws://";
        return false;
    }
    url = url.substring(useTLS ? 6 : 5);  // enlever wss:// ou ws://

    int slashIdx = url.indexOf('/');
    String hostPort = (slashIdx >= 0) ? url.substring(0, slashIdx) : url;
    String path = (slashIdx >= 0) ? url.substring(slashIdx) : "/";

    int colonIdx = hostPort.lastIndexOf(':');
    String host;
    int port;
    if (colonIdx > 0) {
        host = hostPort.substring(0, colonIdx);
        port = hostPort.substring(colonIdx + 1).toInt();
    } else {
        host = hostPort;
        port = useTLS ? 443 : 80;
    }

    if (!wsClient) {
        wsClient = new WiFiClientSecure();
        wsClient->setInsecure();  // Pas de validation certificat (comme claude_api)
    }

    Serial.printf("NWC: Connexion WebSocket %s:%d%s\n", host.c_str(), port, path.c_str());

    if (!wsClient->connect(host.c_str(), port, 10000)) {
        lastError = "NWC: connexion TCP echouee";
        return false;
    }

    // Generer une cle WebSocket aleatoire (base64 de 16 bytes random)
    uint8_t wsKeyBytes[16];
    esp_fill_random(wsKeyBytes, 16);
    String wsKey = base64Encode(wsKeyBytes, 16);

    // Handshake HTTP WebSocket
    String handshake = "GET " + path + " HTTP/1.1\r\n";
    handshake += "Host: " + host + "\r\n";
    handshake += "Upgrade: websocket\r\n";
    handshake += "Connection: Upgrade\r\n";
    handshake += "Sec-WebSocket-Key: " + wsKey + "\r\n";
    handshake += "Sec-WebSocket-Version: 13\r\n";
    handshake += "\r\n";

    wsClient->print(handshake);

    // Lire la reponse HTTP (attendre "101 Switching Protocols")
    unsigned long start = millis();
    String response = "";
    while (millis() - start < 5000) {
        while (wsClient->available()) {
            char c = wsClient->read();
            response += c;
            if (response.endsWith("\r\n\r\n")) goto handshake_done;
        }
        delay(10);
    }

handshake_done:
    if (!response.startsWith("HTTP/1.1 101")) {
        lastError = "NWC: WebSocket handshake echec: " + response.substring(0, 50);
        wsClient->stop();
        return false;
    }

    wsConnected = true;
    Serial.println("NWC: WebSocket connecte!");
    return true;
}

void NWCClient::wsDisconnect() {
    if (wsClient) {
        wsClient->stop();
    }
    wsConnected = false;
}

bool NWCClient::wsSend(const String& msg) {
    if (!wsClient || !wsConnected) return false;

    // Frame WebSocket texte non-masquee (serveur accepte les deux)
    // Format: [0x81][len][data] pour messages < 126 bytes
    //         [0x81][0x7E][len_hi][len_lo][data] pour > 125 bytes
    size_t msgLen = msg.length();
    const uint8_t* data = (const uint8_t*)msg.c_str();

    // Masque obligatoire client→serveur (RFC 6455)
    uint8_t mask[4];
    esp_fill_random(mask, 4);

    uint8_t header[10];
    size_t headerLen = 0;
    header[0] = 0x81;  // FIN=1, opcode=0x01 (text)

    if (msgLen < 126) {
        header[1] = 0x80 | (uint8_t)msgLen;  // MASK=1
        headerLen = 2;
    } else {
        header[1] = 0x80 | 0x7E;
        header[2] = (msgLen >> 8) & 0xFF;
        header[3] = msgLen & 0xFF;
        headerLen = 4;
    }

    // Ajouter le masque
    memcpy(header + headerLen, mask, 4);
    headerLen += 4;

    wsClient->write(header, headerLen);

    // Envoyer les donnees masquees
    uint8_t buf[64];
    for (size_t i = 0; i < msgLen; ) {
        size_t chunk = min((size_t)64, msgLen - i);
        for (size_t j = 0; j < chunk; j++) {
            buf[j] = data[i + j] ^ mask[(i + j) % 4];
        }
        wsClient->write(buf, chunk);
        i += chunk;
    }

    return true;
}

String NWCClient::wsReceiveUntil(const char* needle, unsigned long timeoutMs) {
    if (!wsClient || !wsConnected) return "";

    String accumulated = "";
    accumulated.reserve(512);
    unsigned long start = millis();

    while (millis() - start < timeoutMs) {
        esp_task_wdt_reset();  // nourrir WDT pendant attente longue

        // Stopper si accumulated trop grand (évite corruption heap)
        if (accumulated.length() > 4096) {
            lastError = "NWC: reponse trop grande";
            return "";
        }

        if (!wsClient->available()) {
            delay(10);
            continue;
        }

        // Lire le header de la frame WebSocket
        uint8_t b0 = wsClient->read();
        if (!wsClient->available()) { delay(5); }
        uint8_t b1 = wsClient->read();

        bool masked = (b1 & 0x80) != 0;
        size_t payloadLen = b1 & 0x7F;

        if (payloadLen == 126) {
            uint8_t lenBytes[2];
            wsClient->readBytes(lenBytes, 2);
            payloadLen = (lenBytes[0] << 8) | lenBytes[1];
        } else if (payloadLen == 127) {
            // Trop grand pour notre usage
            lastError = "NWC: frame trop grande";
            return "";
        }

        uint8_t mask[4] = {0};
        if (masked) {
            wsClient->readBytes(mask, 4);
        }

        // Lire le payload
        String frame = "";
        uint8_t buf[64];
        size_t remaining = payloadLen;
        size_t offset = 0;
        while (remaining > 0) {
            size_t chunk = min((size_t)64, remaining);
            size_t read = wsClient->readBytes(buf, chunk);
            for (size_t i = 0; i < read; i++) {
                char c = masked ? (buf[i] ^ mask[(offset + i) % 4]) : buf[i];
                frame += c;
            }
            offset += read;
            remaining -= read;
            if (read == 0) delay(5);
        }

        uint8_t opcode = b0 & 0x0F;
        if (opcode == 0x01 || opcode == 0x00) {  // text ou continuation
            accumulated += frame;
            if (accumulated.indexOf(needle) >= 0) {
                return accumulated;
            }
        } else if (opcode == 0x09) {
            // Ping → repondre avec Pong
            uint8_t pong[2] = {0x8A, 0x00};
            wsClient->write(pong, 2);
        } else if (opcode == 0x08) {
            // Close
            wsConnected = false;
            return "";
        }
    }

    lastError = "NWC: timeout attente reponse";
    return "";
}

// ============================================================
// Derivation pubkey client (secp256k1)
// ============================================================
static void derivePublicKey(const uint8_t* privkey, uint8_t* pubkeyOut64) {
    const struct uECC_Curve_t* curve = uECC_secp256k1();
    uECC_compute_public_key(privkey, pubkeyOut64, curve);
}

// ============================================================
// NIP-47: envoyer une requete et attendre la reponse
// ============================================================
String NWCClient::sendNIP47Request(const String& method, const String& paramsJson) {
    if (!wsConnected) {
        if (!wsConnect()) return "";
    }

    // Generer un ID de requete aleatoire
    uint8_t reqIdBytes[8];
    esp_fill_random(reqIdBytes, 8);
    String reqId = bytesToHex(reqIdBytes, 8);

    // Construire le contenu NIP-47
    String content = "{\"method\":\"" + method + "\",\"params\":" + paramsJson + "}";
    String encrypted = encryptNIP04(content);
    if (encrypted.length() == 0) return "";

    long long now = (long long)(millis() / 1000 + 1700000000LL);  // timestamp approximatif

    // Construire l'event Nostr kind 23194
    // Tags: p = wallet pubkey
    String tags = "[[\"p\",\"" + walletPubkeyHex + "\"]]";
    String tagsSingleQuote = tags;

    // Event serialise pour ID: [0,pubkey,created_at,kind,tags,content]
    String serialized = "[0,\"" + clientPubkeyHex + "\"," +
                        String(now) + ",23194," +
                        tags + ",\"" + encrypted + "\"]";

    uint8_t eventIdBytes[32];
    sha256str(serialized, eventIdBytes);
    String eventId = bytesToHex(eventIdBytes, 32);

    // Signature Schnorr BIP-340 reelle
    uint8_t sigBytes[64];
    uint8_t auxRand[32];
    esp_fill_random(auxRand, 32);

    if (!schnorr_sign(clientPrivkeyBytes, eventIdBytes, auxRand, sigBytes)) {
        Serial.println("NWC: Schnorr signing echoue");
        // Fallback: continuer avec sig zéro (certains relays de dev l'acceptent)
        memset(sigBytes, 0, 64);
    }
    String sig = bytesToHex(sigBytes, 64);

    // Construire et envoyer l'event Nostr ["EVENT", {...}]
    String eventJson = "{\"id\":\"" + eventId + "\","
                       "\"pubkey\":\"" + clientPubkeyHex + "\","
                       "\"created_at\":" + String(now) + ","
                       "\"kind\":23194,"
                       "\"tags\":[[\"p\",\"" + walletPubkeyHex + "\"]],"
                       "\"content\":\"" + encrypted + "\","
                       "\"sig\":\"" + sig + "\"}";

    String nostrMsg = "[\"EVENT\"," + eventJson + "]";
    Serial.printf("NWC: Envoi %s request\n", method.c_str());

    if (!wsSend(nostrMsg)) {
        lastError = "NWC: Echec envoi WebSocket";
        return "";
    }

    // S'abonner aux reponses (kind 23195 du wallet)
    String subId = "nwc-" + reqId.substring(0, 8);
    String subMsg = "[\"REQ\",\"" + subId + "\",{\"kinds\":[23195],\"#p\":[\"" +
                    clientPubkeyHex + "\"]}]";
    if (!wsSend(subMsg)) return "";

    // Attendre la reponse
    String rawResponse = wsReceiveUntil("23195", 15000);
    if (rawResponse.length() == 0) return "";

    // Parser la reponse Nostr ["EVENT", subId, {...}]
    // Chercher le content dans la reponse
    int contentIdx = rawResponse.indexOf("\"content\":\"");
    if (contentIdx < 0) {
        lastError = "NWC: pas de content dans reponse";
        return "";
    }
    contentIdx += 11;
    int contentEnd = rawResponse.indexOf("\"", contentIdx);
    // Attention aux escapes JSON
    while (contentEnd > 0 && rawResponse[contentEnd-1] == '\\') {
        contentEnd = rawResponse.indexOf("\"", contentEnd + 1);
    }
    if (contentEnd < 0) return "";

    String encryptedContent = rawResponse.substring(contentIdx, contentEnd);
    // Dechapper les escapes JSON (\/ → /, \" → ")
    encryptedContent.replace("\\/", "/");
    encryptedContent.replace("\\\"", "\"");

    // Dechiffrer
    String decrypted = decryptNIP04(encryptedContent);
    Serial.printf("NWC: Reponse dechiffree: %s\n", decrypted.substring(0, 80).c_str());

    // Fermer l'abonnement
    String closeMsg = "[\"CLOSE\",\"" + subId + "\"]";
    wsSend(closeMsg);

    return decrypted;
}

// ============================================================
// API publique
// ============================================================
NWCClient::NWCClient() {
    wsClient = nullptr;
    wsConnected = false;
    lastPaymentId = 0;
    cachedBalance.valid = false;
}

bool NWCClient::begin() {
    if (strlen(configManager.config.nwc_string) == 0) {
        Serial.println("NWC: pas de NWC string configure");
        return false;
    }

    if (!parseNWCString(String(configManager.config.nwc_string))) {
        Serial.println("NWC: " + lastError);
        return false;
    }

    if (!computeSharedSecret()) {
        Serial.println("NWC: " + lastError);
        return false;
    }

    // Calculer la pubkey client
    uint8_t pubkey64[64];
    derivePublicKey(clientPrivkeyBytes, pubkey64);
    clientPubkeyHex = bytesToHex(pubkey64, 32);  // x-only (32 premiers bytes)

    Serial.printf("NWC: clientPubkey=%s...\n", clientPubkeyHex.substring(0, 8).c_str());
    Serial.println("NWC API initialisee");
    return true;
}

bool NWCClient::isConfigured() const {
    return strlen(configManager.config.nwc_string) > 10;
}

bool NWCClient::isConnected() const {
    return wsConnected;
}

bool NWCClient::getBalance(NWCBalance& out) {
    out.valid = false;

    String resp = sendNIP47Request("get_balance", "{}");
    if (resp.length() == 0) return false;

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "NWC: JSON invalide";
        return false;
    }

    if (doc.containsKey("error")) {
        lastError = doc["error"]["message"].as<String>();
        return false;
    }

    if (doc.containsKey("result") && doc["result"].containsKey("balance")) {
        out.balance = doc["result"]["balance"].as<int64_t>();
        out.valid = true;
        cachedBalance = out;
        return true;
    }

    lastError = "NWC: format reponse get_balance invalide";
    return false;
}

String NWCClient::formatBalance() {
    if (!cachedBalance.valid) return "N/A";
    int64_t sats = cachedBalance.balance / 1000;
    char buf[64];
    snprintf(buf, sizeof(buf), "%lld sats", sats);
    return String(buf);
}

bool NWCClient::makeInvoice(int64_t sats, const char* desc, String& bolt11Out) {
    char params[256];
    snprintf(params, sizeof(params),
             "{\"amount\":%lld,\"description\":\"%s\"}",
             sats * 1000,  // NWC utilise millisatoshis
             desc);

    String resp = sendNIP47Request("make_invoice", String(params));
    if (resp.length() == 0) return false;

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "NWC: JSON invalide";
        return false;
    }

    if (doc.containsKey("error")) {
        lastError = doc["error"]["message"].as<String>();
        return false;
    }

    if (doc.containsKey("result") && doc["result"].containsKey("invoice")) {
        bolt11Out = doc["result"]["invoice"].as<String>();
        return bolt11Out.length() > 0;
    }

    lastError = "NWC: pas d'invoice dans reponse";
    return false;
}

bool NWCClient::payInvoice(const char* bolt11, String& preimageOut) {
    String params = "{\"invoice\":\"" + String(bolt11) + "\"}";

    String resp = sendNIP47Request("pay_invoice", params);
    if (resp.length() == 0) return false;

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "NWC: JSON invalide";
        return false;
    }

    if (doc.containsKey("error")) {
        lastError = doc["error"]["message"].as<String>();
        return false;
    }

    if (doc.containsKey("result")) {
        preimageOut = doc["result"]["preimage"].as<String>();
        return true;
    }

    lastError = "NWC: paiement echoue";
    return false;
}

bool NWCClient::payLnAddress(const char* lnAddress, int64_t sats) {
    // Resoudre l'adresse Lightning via LNURL-pay (HTTP GET)
    // Format: user@domain → GET https://domain/.well-known/lnurlp/user
    String addr = String(lnAddress);
    int atIdx = addr.indexOf('@');
    if (atIdx < 0) {
        lastError = "Format Lightning Address invalide";
        return false;
    }

    String user = addr.substring(0, atIdx);
    String domain = addr.substring(atIdx + 1);

    // Etape 1: Fetch LNURL-pay metadata
    WiFiClientSecure lnClient;
    lnClient.setInsecure();
    HTTPClient http;
    String lnurlUrl = "https://" + domain + "/.well-known/lnurlp/" + user;

    Serial.printf("NWC: LNURL fetch %s\n", lnurlUrl.c_str());
    if (!http.begin(lnClient, lnurlUrl)) {
        lastError = "LNURL: connexion echouee";
        return false;
    }

    int code = http.GET();
    if (code != 200) {
        lastError = "LNURL: HTTP " + String(code);
        http.end();
        return false;
    }

    String body = http.getString();
    http.end();

    JsonDocument meta;
    if (deserializeJson(meta, body) != DeserializationError::Ok) {
        lastError = "LNURL: JSON invalide";
        return false;
    }

    String callback = meta["callback"].as<String>();
    int64_t minSendable = meta["minSendable"].as<int64_t>() / 1000;
    int64_t maxSendable = meta["maxSendable"].as<int64_t>() / 1000;

    if (sats < minSendable || sats > maxSendable) {
        char errBuf[64];
        snprintf(errBuf, sizeof(errBuf), "Montant hors limites (%lld-%lld sats)", minSendable, maxSendable);
        lastError = String(errBuf);
        return false;
    }

    // Etape 2: Obtenir l'invoice
    String callbackUrl = callback + (callback.indexOf('?') >= 0 ? "&" : "?") +
                         "amount=" + String(sats * 1000);

    WiFiClientSecure lnClient2;
    lnClient2.setInsecure();
    HTTPClient http2;
    if (!http2.begin(lnClient2, callbackUrl)) {
        lastError = "LNURL: callback connexion echouee";
        return false;
    }

    code = http2.GET();
    if (code != 200) {
        lastError = "LNURL: callback HTTP " + String(code);
        http2.end();
        return false;
    }

    body = http2.getString();
    http2.end();

    JsonDocument inv;
    if (deserializeJson(inv, body) != DeserializationError::Ok) {
        lastError = "LNURL: invoice JSON invalide";
        return false;
    }

    String bolt11 = inv["pr"].as<String>();
    if (bolt11.length() == 0) {
        lastError = "LNURL: pas d'invoice";
        return false;
    }

    // Etape 3: Payer via NWC
    String preimage;
    return payInvoice(bolt11.c_str(), preimage);
}

bool NWCClient::checkIncomingPayment(int64_t& amountSatsOut) {
    // Utiliser list_transactions pour detecter les nouveaux paiements
    String resp = sendNIP47Request("list_transactions",
                                   "{\"types\":[\"incoming\"],\"limit\":1}");
    if (resp.length() == 0) return false;

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) return false;

    if (!doc.containsKey("result") || !doc["result"].containsKey("transactions")) return false;

    JsonArray txs = doc["result"]["transactions"].as<JsonArray>();
    if (txs.size() == 0) return false;

    JsonObject last = txs[0];
    int64_t txId = last["created_at"].as<int64_t>();

    if (txId > lastPaymentId) {
        int64_t amountMsats = last["amount"].as<int64_t>();
        amountSatsOut = amountMsats / 1000;
        lastPaymentId = txId;
        return true;
    }

    return false;
}
