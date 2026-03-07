// lnurl_auth.cpp - LNURL-auth LUD-04
#include "lnurl_auth.h"
#include "config.h"
#include <mbedtls/md.h>
#include "uECC.h"
#include <esp_random.h>

LnurlAuth lnurlAuth;

static const char BECH32_CHARSET[] = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
static const char HEX_TBL[]        = "0123456789abcdef";

// ── Hex utils ───────────────────────────────────────────────────────────────

bool LnurlAuth::hexToBytes(const char* hex, uint8_t* out, int len) {
    if (!hex || (int)strlen(hex) < len * 2) return false;
    for (int i = 0; i < len; i++) {
        auto hv = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        int h = hv(hex[i*2]), l = hv(hex[i*2+1]);
        if (h < 0 || l < 0) return false;
        out[i] = (uint8_t)((h << 4) | l);
    }
    return true;
}

String LnurlAuth::bytesToHex(const uint8_t* b, int len) {
    String s;
    s.reserve(len * 2);
    for (int i = 0; i < len; i++) {
        s += HEX_TBL[b[i] >> 4];
        s += HEX_TBL[b[i] & 0x0F];
    }
    return s;
}

// ── Bech32 decoder ──────────────────────────────────────────────────────────

String LnurlAuth::decodeLnurl(const char* lnurl) {
    String s = String(lnurl);
    s.toLowerCase();
    // Strip prefix
    if (s.startsWith("lightning:")) s = s.substring(10);

    // Last '1' is bech32 separator
    int sep = s.lastIndexOf('1');
    if (sep < 4) return "";

    // Data: after sep, remove 6-char checksum
    String data = s.substring(sep + 1, s.length() - 6);
    int n = data.length();
    if (n == 0) return "";

    int maxOut = (n * 5) / 8 + 2;
    uint8_t* buf = (uint8_t*)malloc(maxOut + 1);
    if (!buf) return "";

    int acc = 0, bits = 0, idx = 0;
    bool ok = true;
    for (int i = 0; i < n; i++) {
        const char* p = strchr(BECH32_CHARSET, data[i]);
        if (!p) { ok = false; break; }
        acc = (acc << 5) | (int)(p - BECH32_CHARSET);
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            if (idx < maxOut) buf[idx++] = (uint8_t)((acc >> bits) & 0xFF);
        }
    }
    buf[idx] = '\0';
    String result = ok ? String((char*)buf) : String("");
    free(buf);
    return result;
}

// ── Key derivation ──────────────────────────────────────────────────────────

bool LnurlAuth::deriveLinkingKey(const char* masterKeyHex, const char* domain,
                                  uint8_t outLinkingKey[32]) {
    uint8_t masterKey[32];
    if (!hexToBytes(masterKeyHex, masterKey, 32)) {
        lastError = "masterKey hex invalide";
        return false;
    }

    // hashingKey = HMAC-SHA256(masterKey, "lnurlauth")
    uint8_t hashingKey[32];
    const mbedtls_md_info_t* md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    if (mbedtls_md_setup(&ctx, md, 1) != 0) {
        lastError = "HMAC setup failed";
        mbedtls_md_free(&ctx);
        return false;
    }
    mbedtls_md_hmac_starts(&ctx, masterKey, 32);
    mbedtls_md_hmac_update(&ctx, (const uint8_t*)"lnurlauth", 9);
    mbedtls_md_hmac_finish(&ctx, hashingKey);

    // linkingKey = HMAC-SHA256(hashingKey, domain)
    mbedtls_md_hmac_reset(&ctx);
    mbedtls_md_hmac_starts(&ctx, hashingKey, 32);
    mbedtls_md_hmac_update(&ctx, (const uint8_t*)domain, strlen(domain));
    mbedtls_md_hmac_finish(&ctx, outLinkingKey);
    mbedtls_md_free(&ctx);
    return true;
}

// ── DER signature encoding ──────────────────────────────────────────────────

String LnurlAuth::derEncodeSig(const uint8_t sig[64]) {
    // sig = r(32) || s(32)
    auto encInt = [](const uint8_t* v, uint8_t* out) -> int {
        int start = 0;
        while (start < 31 && v[start] == 0) start++;
        bool pad = (v[start] & 0x80) != 0;
        int vlen = 32 - start;
        out[0] = 0x02;
        out[1] = (uint8_t)(vlen + (pad ? 1 : 0));
        int off = 2;
        if (pad) out[off++] = 0x00;
        memcpy(out + off, v + start, vlen);
        return off + vlen;
    };

    uint8_t rBuf[36], sBuf[36];
    int rLen = encInt(sig,      rBuf);
    int sLen = encInt(sig + 32, sBuf);

    uint8_t der[72];
    der[0] = 0x30;
    der[1] = (uint8_t)(rLen + sLen);
    memcpy(der + 2, rBuf, rLen);
    memcpy(der + 2 + rLen, sBuf, sLen);
    return bytesToHex(der, 2 + rLen + sLen);
}

// ── Sign k1 ─────────────────────────────────────────────────────────────────

bool LnurlAuth::signK1(const uint8_t linkingKey[32], const char* k1Hex,
                        String& outSigHex, String& outPubHex) {
    uint8_t msg[32];
    if (!hexToBytes(k1Hex, msg, 32)) {
        lastError = "k1 hex invalide (besoin 64 chars)";
        return false;
    }

    // Derive compressed pubkey
    uint8_t pubFull[64];
    if (!uECC_compute_public_key(linkingKey, pubFull, uECC_secp256k1())) {
        lastError = "uECC pubkey derivation failed";
        return false;
    }
    // Compressed: 02/03 prefix + x(32)
    uint8_t compressed[33];
    compressed[0] = (pubFull[63] & 1) ? 0x03 : 0x02;
    memcpy(compressed + 1, pubFull, 32);
    outPubHex = bytesToHex(compressed, 33);

    // ECDSA sign (compact 64 bytes r||s)
    uint8_t sig[64];
    if (!uECC_sign(linkingKey, msg, 32, sig, uECC_secp256k1())) {
        lastError = "uECC_sign failed";
        return false;
    }
    outSigHex = derEncodeSig(sig);
    return true;
}

// ── HTTP helpers ─────────────────────────────────────────────────────────────

static bool parseUrl(const String& url, String& host, int& port, String& path) {
    String u = url;
    port = 443;
    if (u.startsWith("https://")) u = u.substring(8);
    else if (u.startsWith("http://")) { u = u.substring(7); port = 80; }
    int sl = u.indexOf('/');
    if (sl < 0) { host = u; path = "/"; }
    else { host = u.substring(0, sl); path = u.substring(sl); }
    int col = host.indexOf(':');
    if (col > 0) { port = host.substring(col+1).toInt(); host = host.substring(0, col); }
    return host.length() > 0;
}

static String readHttpBody(WiFiClientSecure& ws, int timeoutMs = 8000) {
    // Skip headers
    unsigned long t0 = millis();
    String hdr = "";
    while (millis() - t0 < (unsigned long)timeoutMs) {
        while (ws.available()) {
            char c = ws.read();
            hdr += c;
            if (hdr.endsWith("\r\n\r\n")) goto hdr_done;
        }
        delay(5);
    }
    ws.stop();
    return "";
hdr_done:
    String body = "";
    t0 = millis();
    while ((ws.connected() || ws.available()) && millis() - t0 < (unsigned long)timeoutMs) {
        while (ws.available()) { body += (char)ws.read(); t0 = millis(); }
        delay(5);
    }
    ws.stop();
    return body;
}

String LnurlAuth::httpGet(const String& url) {
    String host, path; int port;
    if (!parseUrl(url, host, port, path)) { lastError = "URL invalide"; return ""; }
    WiFiClientSecure ws;
    ws.setInsecure();
    if (!ws.connect(host.c_str(), port, 8000)) {
        lastError = "TCP echoue: " + host;
        return "";
    }
    String req = "GET " + path + " HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
    ws.print(req);
    return readHttpBody(ws);
}

String LnurlAuth::httpPost(const String& url, const String& body, const char* bearerToken) {
    String host, path; int port;
    if (!parseUrl(url, host, port, path)) { lastError = "URL invalide"; return ""; }
    WiFiClientSecure ws;
    ws.setInsecure();
    if (!ws.connect(host.c_str(), port, 10000)) {
        lastError = "TCP echoue: " + host;
        return "";
    }
    String req = "POST " + path + " HTTP/1.1\r\n";
    req += "Host: " + host + "\r\n";
    req += "Content-Type: application/json\r\n";
    if (bearerToken && strlen(bearerToken) > 0) {
        req += "Authorization: Bearer ";
        req += bearerToken;
        req += "\r\n";
    }
    req += "Content-Length: " + String(body.length()) + "\r\n";
    req += "Connection: close\r\n\r\n";
    req += body;
    ws.print(req);
    return readHttpBody(ws, 15000);
}

// ── Full authenticate flow ──────────────────────────────────────────────────

String LnurlAuth::authenticate(const char* lnurlOrUrl) {
    // Decode if bech32 lnurl
    String callbackUrl;
    String input = String(lnurlOrUrl);
    input.toLowerCase();
    if (input.startsWith("lnurl")) {
        callbackUrl = decodeLnurl(lnurlOrUrl);
        if (callbackUrl.isEmpty()) {
            lastError = "Decodage LNURL echoue";
            return "";
        }
    } else {
        callbackUrl = input;
    }
    Serial.printf("LnurlAuth: callback = %s\n", callbackUrl.c_str());

    // Extract k1 from URL query param
    int k1Pos = callbackUrl.indexOf("k1=");
    if (k1Pos < 0) { lastError = "k1 non trouve dans l'URL"; return ""; }
    String k1Part = callbackUrl.substring(k1Pos + 3);
    int k1End = k1Part.indexOf('&');
    String k1Hex = (k1End > 0) ? k1Part.substring(0, k1End) : k1Part;
    if (k1Hex.length() != 64) { lastError = "k1 invalide (longueur " + String(k1Hex.length()) + ")"; return ""; }

    // Extract domain
    String dom = callbackUrl;
    if (dom.startsWith("https://")) dom = dom.substring(8);
    else if (dom.startsWith("http://")) dom = dom.substring(7);
    int domEnd = dom.indexOf('/');
    if (domEnd > 0) dom = dom.substring(0, domEnd);
    // Remove port
    int domCol = dom.indexOf(':');
    if (domCol > 0) dom = dom.substring(0, domCol);

    Serial.printf("LnurlAuth: domain=%s k1=%s\n", dom.c_str(), k1Hex.c_str());

    // Need nostr_privkey as master key
    const char* masterKeyHex = configManager.config.nostr_privkey;
    if (strlen(masterKeyHex) != 64) {
        lastError = "nostr_privkey non configure (requis pour LNURL-auth)";
        return "";
    }

    // Derive linking key
    uint8_t linkingKey[32];
    if (!deriveLinkingKey(masterKeyHex, dom.c_str(), linkingKey)) return "";

    // Sign k1
    String sigHex, pubHex;
    if (!signK1(linkingKey, k1Hex.c_str(), sigHex, pubHex)) return "";

    // Build auth URL
    String authUrl = callbackUrl;
    authUrl += "&sig=" + sigHex;
    authUrl += "&key=" + pubHex;
    Serial.printf("LnurlAuth: GET %s\n", authUrl.c_str());

    String resp = httpGet(authUrl);
    Serial.printf("LnurlAuth: response=%s\n", resp.c_str());
    return resp;
}
