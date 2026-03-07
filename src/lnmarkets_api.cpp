// lnmarkets_api.cpp - LN Markets API v2
#include "lnmarkets_api.h"
#include "lnurl_auth.h"
#include "config.h"
#include <ArduinoJson.h>
#include <WiFiClientSecure.h>

LnMarketsAPI lnMarketsAPI;

// ── HTTP helpers ─────────────────────────────────────────────────────────────

static String lnmHttp(const String& method, const String& endpoint,
                       const String& body, const char* token) {
    WiFiClientSecure ws;
    ws.setInsecure();
    if (!ws.connect("api.lnmarkets.com", 443, 10000)) return "";

    String req = method + " " + endpoint + " HTTP/1.1\r\n";
    req += "Host: api.lnmarkets.com\r\n";
    req += "Content-Type: application/json\r\n";
    if (token && strlen(token) > 0) {
        req += "Authorization: Bearer ";
        req += token;
        req += "\r\n";
    }
    if (body.length() > 0) {
        req += "Content-Length: " + String(body.length()) + "\r\n";
    }
    req += "Connection: close\r\n\r\n";
    if (body.length() > 0) req += body;
    ws.print(req);

    unsigned long t0 = millis();
    String hdr = "";
    while (millis() - t0 < 10000) {
        while (ws.available()) {
            char c = ws.read();
            hdr += c;
            if (hdr.endsWith("\r\n\r\n")) goto hdr_done;
        }
        delay(5);
    }
    ws.stop(); return "";
hdr_done:
    // Extract HTTP status from first line
    int statusCode = 0;
    if (hdr.startsWith("HTTP/")) {
        int sp = hdr.indexOf(' ');
        if (sp > 0) statusCode = hdr.substring(sp + 1, sp + 4).toInt();
    }

    String resp = ""; t0 = millis();
    while ((ws.connected() || ws.available()) && millis() - t0 < 10000) {
        while (ws.available()) { resp += (char)ws.read(); t0 = millis(); }
        delay(5);
    }
    ws.stop();

    // Chunked transfer encoding: strip chunk size lines
    if (hdr.indexOf("Transfer-Encoding: chunked") >= 0 ||
        hdr.indexOf("transfer-encoding: chunked") >= 0) {
        String decoded = "";
        int pos = 0;
        while (pos < (int)resp.length()) {
            int nlPos = resp.indexOf('\r', pos);
            if (nlPos < 0) break;
            String szHex = resp.substring(pos, nlPos);
            szHex.trim();
            if (szHex.isEmpty()) { pos = nlPos + 2; continue; }
            int chunkSz = (int)strtol(szHex.c_str(), nullptr, 16);
            if (chunkSz == 0) break;
            pos = nlPos + 2;  // skip \r\n
            if (pos + chunkSz <= (int)resp.length()) {
                decoded += resp.substring(pos, pos + chunkSz);
            }
            pos += chunkSz + 2;  // skip chunk + \r\n
        }
        if (!decoded.isEmpty()) resp = decoded;
    }

    if (statusCode == 401) {
        Serial.println("LNM: token expire (401)");
        return "__UNAUTHORIZED__";
    }
    return resp;
}

String LnMarketsAPI::apiGet(const String& endpoint) {
    return lnmHttp("GET", endpoint, "", configManager.config.lnm_token);
}
String LnMarketsAPI::apiPost(const String& endpoint, const String& body) {
    return lnmHttp("POST", endpoint, body, configManager.config.lnm_token);
}
String LnMarketsAPI::apiDelete(const String& endpoint, const String& body) {
    return lnmHttp("DELETE", endpoint, body, configManager.config.lnm_token);
}

// ── Auth ─────────────────────────────────────────────────────────────────────

bool LnMarketsAPI::isAuthenticated() const {
    return strlen(configManager.config.lnm_token) > 10;
}

void LnMarketsAPI::clearToken() {
    memset(configManager.config.lnm_token, 0, LNM_MAX_TOKEN_LEN);
    configManager.save();
}

bool LnMarketsAPI::auth() {
    Serial.println("LNM: lancement LNURL-auth...");

    // Step 1: GET /v2/lnurl/auth → { lnurl: "lnurl1..." }
    String resp = lnmHttp("GET", "/v2/lnurl/auth", "", nullptr);
    if (resp.isEmpty()) {
        lastError = "LNM: connexion auth echouee";
        return false;
    }

    // Parse lnurl
    int idx = resp.indexOf("\"lnurl\":\"");
    if (idx < 0) {
        lastError = "LNM: lnurl non trouve dans: " + resp.substring(0, 80);
        return false;
    }
    idx += 9;
    int end = resp.indexOf('"', idx);
    String lnurlStr = resp.substring(idx, end);
    Serial.printf("LNM: lnurl=%s\n", lnurlStr.c_str());

    // Step 2: LNURL-auth flow (decode + sign + GET)
    String authResp = lnurlAuth.authenticate(lnurlStr.c_str());
    if (authResp.isEmpty()) {
        lastError = "LNM: LNURL-auth echoue: " + lnurlAuth.lastError;
        return false;
    }
    Serial.printf("LNM: auth response = %s\n", authResp.c_str());

    // Parse token
    JsonDocument doc;
    if (deserializeJson(doc, authResp) != DeserializationError::Ok) {
        lastError = "LNM: JSON auth invalide";
        return false;
    }
    if (doc["error"].is<String>()) {
        lastError = "LNM auth: " + doc["error"].as<String>();
        return false;
    }

    String token = doc["token"].as<String>();
    if (token.isEmpty()) {
        // Try "access_token"
        token = doc["access_token"].as<String>();
    }
    if (token.isEmpty() || token == "null") {
        lastError = "LNM: token non recu dans reponse";
        return false;
    }

    strncpy(configManager.config.lnm_token, token.c_str(), LNM_MAX_TOKEN_LEN - 1);
    configManager.save();
    Serial.printf("LNM: token stocke (%d chars)\n", token.length());
    return true;
}

bool LnMarketsAPI::ensureAuth() {
    if (isAuthenticated()) return true;
    return auth();
}

String LnMarketsAPI::parseError(const String& resp) {
    int idx = resp.indexOf("\"message\":\"");
    if (idx >= 0) {
        idx += 11;
        int end = resp.indexOf('"', idx);
        return resp.substring(idx, end);
    }
    idx = resp.indexOf("\"error\":\"");
    if (idx >= 0) {
        idx += 9;
        int end = resp.indexOf('"', idx);
        return resp.substring(idx, end);
    }
    return resp.substring(0, 60);
}

// ── User ─────────────────────────────────────────────────────────────────────

bool LnMarketsAPI::getUser(LnmUser& out) {
    if (!ensureAuth()) return false;

    String resp = apiGet("/v2/user");
    if (resp == "__UNAUTHORIZED__") {
        clearToken();
        if (!auth()) return false;
        resp = apiGet("/v2/user");
    }
    if (resp.isEmpty()) { lastError = "LNM getUser: connexion echouee"; return false; }

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "LNM getUser: JSON invalide";
        return false;
    }
    if (doc["message"].is<String>()) {
        lastError = "LNM: " + doc["message"].as<String>();
        return false;
    }

    out.balance = doc["balance"].as<int64_t>();
    String un = doc["username"].as<String>();
    strncpy(out.username, un.c_str(), 63);
    out.valid = true;
    return true;
}

// ── Futures ──────────────────────────────────────────────────────────────────

bool LnMarketsAPI::openFutures(const char* side, float quantity, float leverage,
                                String& outTradeId, float& outEntryPrice) {
    if (!ensureAuth()) return false;
    if (quantity < 1) { lastError = "quantity min = 1 USD"; return false; }
    if (leverage < 1 || leverage > 100) { lastError = "leverage: 1-100"; return false; }

    JsonDocument req;
    req["type"]     = "m";   // market order
    req["side"]     = String(side);
    req["quantity"] = quantity;
    req["leverage"] = leverage;

    String body;
    serializeJson(req, body);

    String resp = apiPost("/v2/futures", body);
    if (resp == "__UNAUTHORIZED__") {
        clearToken(); if (!auth()) return false;
        resp = apiPost("/v2/futures", body);
    }
    if (resp.isEmpty()) { lastError = "LNM futures: connexion echouee"; return false; }

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "LNM futures: JSON invalide";
        return false;
    }
    if (doc["message"].is<String>()) {
        lastError = "LNM futures: " + doc["message"].as<String>();
        return false;
    }

    outTradeId   = doc["id"].as<String>();
    outEntryPrice = doc["price"].as<float>();
    if (outTradeId.isEmpty()) { lastError = "LNM: pas d'id dans reponse"; return false; }

    Serial.printf("LNM: trade ouvert %s side=%s qty=%.0f@%.0f lev=%.0f\n",
                  outTradeId.c_str(), side, quantity, outEntryPrice, leverage);
    return true;
}

bool LnMarketsAPI::closeFutures(const char* tradeId) {
    if (!ensureAuth()) return false;

    JsonDocument req;
    req["id"]   = tradeId;
    req["type"] = "m";
    String body;
    serializeJson(req, body);

    String resp = apiDelete("/v2/futures", body);
    if (resp == "__UNAUTHORIZED__") {
        clearToken(); if (!auth()) return false;
        resp = apiDelete("/v2/futures", body);
    }
    if (resp.isEmpty()) { lastError = "LNM close: connexion echouee"; return false; }

    if (resp.indexOf("\"message\"") >= 0) {
        lastError = "LNM close: " + parseError(resp);
        return false;
    }
    return true;
}

bool LnMarketsAPI::closeAllFutures() {
    if (!ensureAuth()) return false;
    String resp = apiDelete("/v2/futures/all/close", "{}");
    if (resp == "__UNAUTHORIZED__") {
        clearToken(); if (!auth()) return false;
        resp = apiDelete("/v2/futures/all/close", "{}");
    }
    if (resp.isEmpty()) { lastError = "LNM closeAll: connexion echouee"; return false; }
    return resp.indexOf("error") < 0;
}

bool LnMarketsAPI::listFutures(String& outSummary) {
    if (!ensureAuth()) return false;

    String resp = apiGet("/v2/futures?type=running");
    if (resp == "__UNAUTHORIZED__") {
        clearToken(); if (!auth()) return false;
        resp = apiGet("/v2/futures?type=running");
    }
    if (resp.isEmpty()) { lastError = "LNM list: connexion echouee"; return false; }

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) {
        lastError = "LNM list: JSON invalide"; return false;
    }

    JsonArray arr = doc.as<JsonArray>();
    if (arr.isNull() || arr.size() == 0) {
        outSummary = "Aucune position ouverte";
        return true;
    }

    outSummary = "";
    for (JsonObject t : arr) {
        char line[120];
        const char* sid = t["side"] == "b" ? "LONG" : "SHORT";
        snprintf(line, sizeof(line), "%s $%.0f @$%.0f P&L:$%.2f | ",
                 sid,
                 t["quantity"].as<float>(),
                 t["price"].as<float>(),
                 t["pl"].as<float>());
        outSummary += line;
        if (outSummary.length() > 200) break;
    }
    return true;
}

bool LnMarketsAPI::getFuturesTicker(float& outLastPrice, float& outFunding) {
    // No auth needed for ticker
    String resp = lnmHttp("GET", "/v2/futures/ticker", "", nullptr);
    if (resp.isEmpty()) { lastError = "LNM ticker: echec"; return false; }

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) return false;

    outLastPrice = doc["lastPrice"].as<float>();
    outFunding   = doc["fundingRate1h"].as<float>();
    return outLastPrice > 0;
}

// ── Deposit / Withdraw ───────────────────────────────────────────────────────

bool LnMarketsAPI::depositSats(uint32_t sats, String& outInvoice) {
    if (!ensureAuth()) return false;
    if (sats < 100) { lastError = "Minimum 100 sats"; return false; }

    JsonDocument req;
    req["amount"] = sats;
    String body;
    serializeJson(req, body);

    String resp = apiPost("/v2/deposit", body);
    if (resp == "__UNAUTHORIZED__") {
        clearToken(); if (!auth()) return false;
        resp = apiPost("/v2/deposit", body);
    }
    if (resp.isEmpty()) { lastError = "LNM deposit: echec"; return false; }

    JsonDocument doc;
    if (deserializeJson(doc, resp) != DeserializationError::Ok) return false;
    if (doc["message"].is<String>()) {
        lastError = "LNM deposit: " + doc["message"].as<String>();
        return false;
    }

    outInvoice = doc["paymentRequest"].as<String>();
    if (outInvoice.isEmpty()) outInvoice = doc["invoice"].as<String>();
    return !outInvoice.isEmpty();
}

bool LnMarketsAPI::withdrawSats(uint32_t sats, String& outLnurlWithdraw) {
    if (!ensureAuth()) return false;

    // Request LNURL-withdraw
    String resp = apiGet("/v2/lnurl/withdraw");
    if (resp == "__UNAUTHORIZED__") {
        clearToken(); if (!auth()) return false;
        resp = apiGet("/v2/lnurl/withdraw");
    }
    if (resp.isEmpty()) { lastError = "LNM withdraw: echec"; return false; }

    int idx = resp.indexOf("\"lnurl\":\"");
    if (idx < 0) idx = resp.indexOf("\"withdraw\":\"");
    if (idx < 0) { lastError = "LNM withdraw: lnurl non trouve"; return false; }
    idx = resp.indexOf('"', idx + 9) + 1;
    int end = resp.indexOf('"', idx);
    outLnurlWithdraw = resp.substring(idx, end);
    return !outLnurlWithdraw.isEmpty();
}
