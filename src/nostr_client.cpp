// nostr_client.cpp - Client Nostr vocal pour SATOSHI
// Reutilise: schnorr.h, mbedtls SHA256, micro-ecc secp256k1
#include "nostr_client.h"
#include "config.h"
#include "schnorr.h"
#include "nwc_api.h"
#include <ArduinoJson.h>
#include "mbedtls/sha256.h"
#include "uECC.h"
#include <esp_random.h>

NostrClient nostrClient;

// ── Utilitaires crypto ───────────────────────────────────────────────────────

void NostrClient::bytesToHex(const uint8_t* bytes, int len, char* out) {
    static const char* HEX_CHARS = "0123456789abcdef";
    for (int i = 0; i < len; i++) {
        out[i*2]     = HEX_CHARS[bytes[i] >> 4];
        out[i*2 + 1] = HEX_CHARS[bytes[i] & 0x0F];
    }
    out[len*2] = '\0';
}

bool NostrClient::hexToBytes(const char* hex, uint8_t* out, int len) {
    if (!hex || (int)strlen(hex) < len*2) return false;
    for (int i = 0; i < len; i++) {
        char hi = hex[i*2], lo = hex[i*2+1];
        auto hv = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        int h = hv(hi), l = hv(lo);
        if (h < 0 || l < 0) return false;
        out[i] = (uint8_t)((h << 4) | l);
    }
    return true;
}

void NostrClient::sha256hex(const String& input, char out[65]) {
    uint8_t hash[32];
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    mbedtls_sha256_update(&ctx, (const uint8_t*)input.c_str(), input.length());
    mbedtls_sha256_finish(&ctx, hash);
    mbedtls_sha256_free(&ctx);
    bytesToHex(hash, 32, out);
}

bool NostrClient::derivePublicKey() {
    uint8_t fullPub[64];
    if (!uECC_compute_public_key(_privkey, fullPub, uECC_secp256k1())) {
        _lastError = "Erreur derivation pubkey secp256k1";
        return false;
    }
    memcpy(_pubkey, fullPub, 32);  // X-only (Nostr NIP-01)
    char hexBuf[65];
    bytesToHex(_pubkey, 32, hexBuf);
    _pubkeyHex = String(hexBuf);
    return true;
}

bool NostrClient::buildAndSignEvent(int kind, const String& tagsJson,
                                     const String& content, String& outJson) {
    unsigned long ts = (unsigned long)(millis() / 1000UL + 1700000000UL);

    // Serialisation canonique NIP-01
    // [0, pubkey, created_at, kind, tags, content]
    // Le contenu doit etre echappe JSON
    String escapedContent = "";
    for (int i = 0; i < (int)content.length(); i++) {
        char c = content[i];
        if (c == '"')       escapedContent += "\\\"";
        else if (c == '\\') escapedContent += "\\\\";
        else if (c == '\n') escapedContent += "\\n";
        else                escapedContent += c;
    }
    String canonical = "[0,\"" + _pubkeyHex + "\"," +
                       String(ts) + "," + String(kind) + "," +
                       tagsJson + ",\"" + escapedContent + "\"]";

    char idHex[65];
    sha256hex(canonical, idHex);

    // Schnorr sign
    uint8_t msgBytes[32];
    hexToBytes(idHex, msgBytes, 32);
    uint8_t auxRand[32];
    esp_fill_random(auxRand, 32);
    uint8_t sig[64];
    if (!schnorr_sign(_privkey, msgBytes, auxRand, sig)) {
        _lastError = "Erreur schnorr_sign";
        return false;
    }
    char sigHex[129];
    bytesToHex(sig, 64, sigHex);

    // Construire l'event JSON manuellement (evite probleme serialized() avec ArduinoJson 7)
    outJson = "{\"id\":\"" + String(idHex) + "\","
              "\"pubkey\":\"" + _pubkeyHex + "\","
              "\"created_at\":" + String(ts) + ","
              "\"kind\":" + String(kind) + ","
              "\"tags\":" + tagsJson + ","
              "\"content\":\"";
    // Echapper le contenu
    for (int i = 0; i < (int)content.length(); i++) {
        char c = content[i];
        if (c == '"')       outJson += "\\\"";
        else if (c == '\\') outJson += "\\\\";
        else if (c == '\n') outJson += "\\n";
        else                outJson += c;
    }
    outJson += "\","
               "\"sig\":\"" + String(sigHex) + "\"}";
    return true;
}

// ── WebSocket brut (pattern nwc_api.cpp) ───────────────────────────────────

bool NostrClient::parseRelayUrl(const char* url, String& host, int& port,
                                 String& path, bool& tls) {
    String u = String(url);
    if (u.startsWith("wss://")) {
        tls = true;
        u = u.substring(6);
        port = 443;
    } else if (u.startsWith("ws://")) {
        tls = false;
        u = u.substring(5);
        port = 80;
    } else {
        return false;
    }
    int slashIdx = u.indexOf('/');
    if (slashIdx < 0) {
        host = u;
        path = "/";
    } else {
        host = u.substring(0, slashIdx);
        path = u.substring(slashIdx);
    }
    int colonIdx = host.indexOf(':');
    if (colonIdx > 0) {
        port = host.substring(colonIdx + 1).toInt();
        host = host.substring(0, colonIdx);
    }
    return host.length() > 0;
}

bool NostrClient::wsConnect(const char* relay) {
    wsDisconnect();
    String host, path;
    int port;
    bool tls;
    if (!parseRelayUrl(relay, host, port, path, tls)) {
        _lastError = "URL relay invalide";
        return false;
    }

    _ws = new WiFiClientSecure();
    _ws->setInsecure();

    if (!_ws->connect(host.c_str(), port, 5000)) {
        _lastError = "Connexion TCP echouee: " + host;
        delete _ws; _ws = nullptr;
        return false;
    }

    // WebSocket upgrade handshake
    String wsKey = "dGhlIHNhbXBsZSBub25jZQ==";  // clé fixe (suffisant pour relay simple)
    String req = "GET " + path + " HTTP/1.1\r\n";
    req += "Host: " + host + "\r\n";
    req += "Upgrade: websocket\r\n";
    req += "Connection: Upgrade\r\n";
    req += "Sec-WebSocket-Key: " + wsKey + "\r\n";
    req += "Sec-WebSocket-Version: 13\r\n\r\n";
    _ws->print(req);

    // Lire la reponse HTTP
    unsigned long t0 = millis();
    String resp = "";
    while (millis() - t0 < 5000) {
        while (_ws->available()) {
            char c = _ws->read();
            resp += c;
            if (resp.endsWith("\r\n\r\n")) goto handshake_done;
        }
        delay(5);
    }
    _lastError = "Timeout handshake WS";
    wsDisconnect();
    return false;

handshake_done:
    if (resp.indexOf("101") < 0) {
        _lastError = "WS upgrade echoue";
        wsDisconnect();
        return false;
    }
    return true;
}

bool NostrClient::wsSend(const String& msg) {
    if (!_ws) return false;
    size_t len = msg.length();
    // Frame WebSocket non masque (text frame, opcode 0x1)
    _ws->write(0x81);  // FIN + text opcode
    if (len <= 125) {
        _ws->write((uint8_t)len);
    } else {
        _ws->write(0x7E);
        _ws->write((uint8_t)(len >> 8));
        _ws->write((uint8_t)(len & 0xFF));
    }
    _ws->write((const uint8_t*)msg.c_str(), len);
    return true;
}

String NostrClient::wsReceiveUntil(const char* marker, unsigned long timeoutMs) {
    if (!_ws) return "";
    String result = "";
    unsigned long t0 = millis();

    while (millis() - t0 < timeoutMs) {
        if (!_ws->available()) { delay(5); continue; }

        // Lire frame WebSocket
        uint8_t b1 = _ws->read();
        if (!_ws->available()) { delay(2); continue; }
        uint8_t b2 = _ws->read();

        uint8_t opcode = b1 & 0x0F;
        if (opcode == 0x8) break;  // close frame

        uint64_t payloadLen = b2 & 0x7F;
        if (payloadLen == 126) {
            uint8_t hi = _ws->read(), lo = _ws->read();
            payloadLen = ((uint16_t)hi << 8) | lo;
        } else if (payloadLen == 127) {
            // Skip 8-byte extended length (not expected)
            for (int i = 0; i < 8; i++) _ws->read();
            payloadLen = 4096;
        }

        // Lire payload (pas de masquage coté serveur)
        String frame = "";
        uint64_t read = 0;
        t0 = millis(); // reset timeout pour lire payload
        while (read < payloadLen && millis() - t0 < 3000) {
            if (_ws->available()) {
                frame += (char)_ws->read();
                read++;
            } else delay(2);
        }

        if (opcode == 0x1 || opcode == 0x0) {  // text or continuation
            result += frame;
            if (result.indexOf(marker) >= 0) break;
        }
        t0 = millis();
    }
    return result;
}

void NostrClient::wsDisconnect() {
    if (_ws) {
        _ws->stop();
        delete _ws;
        _ws = nullptr;
    }
}

// ── API publique ─────────────────────────────────────────────────────────────

NostrClient::NostrClient() : _configured(false), _ws(nullptr) {
    memset(_privkey, 0, 32);
    memset(_pubkey, 0, 32);
}

bool NostrClient::begin() {
    const char* keyHex = configManager.config.nostr_privkey;

    if (strlen(keyHex) == 64) {
        // Cle configuree: decoder hex
        if (!hexToBytes(keyHex, _privkey, 32)) {
            _lastError = "nostr_privkey hex invalide";
            return false;
        }
    } else {
        // Generer une cle aleatoire
        Serial.println("NostrClient: generation cle aleatoire...");
        esp_fill_random(_privkey, 32);
        char hexBuf[65];
        bytesToHex(_privkey, 32, hexBuf);
        strncpy(configManager.config.nostr_privkey, hexBuf, 63);
        configManager.save();
        Serial.printf("NostrClient: cle generee %s\n", hexBuf);
    }

    if (!derivePublicKey()) return false;

    _configured = true;
    Serial.printf("NostrClient: npub=%s\n", _pubkeyHex.c_str());

    // Relay par defaut si vide
    if (strlen(configManager.config.nostr_relay) == 0) {
        strncpy(configManager.config.nostr_relay, "wss://relay.damus.io", 127);
    }
    return true;
}

bool NostrClient::postNote(const char* content) {
    if (!_configured) { _lastError = "Non configure"; return false; }

    String eventJson;
    if (!buildAndSignEvent(1, "[]", String(content), eventJson)) return false;

    const char* relay = configManager.config.nostr_relay;
    if (!wsConnect(relay)) return false;

    // NIP-01: ["EVENT", event_object]
    String msg = "[\"EVENT\"," + eventJson + "]";
    bool ok = wsSend(msg);
    if (ok) {
        String resp = wsReceiveUntil("OK", 4000);
        ok = (resp.indexOf("\"OK\"") >= 0 || resp.indexOf("OK") >= 0);
        if (!ok) Serial.printf("NostrClient postNote: %s\n", resp.c_str());
    }
    wsDisconnect();
    return ok;
}

bool NostrClient::readMentions(String& out, int n) {
    if (!_configured) { _lastError = "Non configure"; return false; }

    const char* relay = configManager.config.nostr_relay;
    if (!wsConnect(relay)) return false;

    // REQ: [kind:1, #p = notre pubkey, limit n]
    String subId = "satoshi-" + String(millis());
    String filter = "{\"kinds\":[1],\"#p\":[\"" + _pubkeyHex + "\"],\"limit\":" + String(n) + "}";
    String req = "[\"REQ\",\"" + subId + "\"," + filter + "]";
    wsSend(req);

    out = "";
    unsigned long t0 = millis();
    int count = 0;
    while (millis() - t0 < 6000 && count < n) {
        String frame = wsReceiveUntil("EVENT", 2000);
        if (frame.isEmpty()) break;

        // Parser les events recus
        int eStart = frame.indexOf("{\"id\":");
        if (eStart >= 0) {
            JsonDocument doc;
            String eventStr = frame.substring(eStart);
            int eEnd = eventStr.indexOf('}');
            // Trouver la fin du JSON
            int depth = 0, end = 0;
            for (int i = 0; i < (int)eventStr.length(); i++) {
                if (eventStr[i] == '{') depth++;
                else if (eventStr[i] == '}') { depth--; if (depth == 0) { end = i + 1; break; } }
            }
            if (end > 0 && deserializeJson(doc, eventStr.substring(0, end)) == DeserializationError::Ok) {
                String content = doc["content"].as<String>();
                String pubkey  = doc["pubkey"].as<String>().substring(0, 8);
                out += "- " + pubkey + "... : " + content.substring(0, 80) + "\n";
                count++;
            }
        }
    }

    // Fermer la subscription
    String close = "[\"CLOSE\",\"" + subId + "\"]";
    wsSend(close);
    wsDisconnect();
    return count > 0;
}

bool NostrClient::zapProfile(const char* npub, int64_t sats) {
    // Simplification: utilise NWC direct si disponible
    // (NIP-57 complet necessite LNURL lookup)
    _lastError = "Zap simplifie non implemente (NIP-57 requis)";
    Serial.printf("NostrClient: zap %lld sats a %s (non implemente)\n", sats, npub);
    return false;
}
