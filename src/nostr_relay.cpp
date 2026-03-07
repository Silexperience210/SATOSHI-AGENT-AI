// nostr_relay.cpp - Relay Nostr embarque NIP-01
#include "nostr_relay.h"
#include <SPIFFS.h>
#include <ArduinoJson.h>

NostrRelay nostrRelay;

// Pointeur global pour le callback static (WebSocketsServer requiert function ptr)
static NostrRelay* _relayInstance = nullptr;
static void relayEventCallback(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
    if (_relayInstance) _relayInstance->onEvent(num, type, payload, length);
}

NostrRelay::NostrRelay()
    : _wsServer(RELAY_PORT), _running(false), _eventCount(0) {
    memset(_subs, 0, sizeof(_subs));
}

bool NostrRelay::start(const String& localIp) {
    if (_running) return true;

    // Creer le repertoire de stockage
    if (!SPIFFS.begin(true)) {
        Serial.println("NostrRelay: SPIFFS non disponible");
        return false;
    }
    if (!SPIFFS.exists(RELAY_EVENTS_DIR)) {
        // SPIFFS n'a pas de vraie notion de repertoire, les chemins sont plats
    }
    _eventCount = countEvents();
    Serial.printf("NostrRelay: %d events en memoire\n", _eventCount);

    _relayInstance = this;
    _wsServer.begin();
    _wsServer.onEvent(relayEventCallback);

    _running = true;
    _address = "ws://" + localIp + ":" + String(RELAY_PORT);
    Serial.printf("NostrRelay: demarrage %s\n", _address.c_str());
    return true;
}

void NostrRelay::stop() {
    if (!_running) return;
    _wsServer.close();
    _running = false;
    Serial.println("NostrRelay: arrete");
}

void NostrRelay::loop() {
    if (_running) _wsServer.loop();
}

// ── Handlers WebSocket ───────────────────────────────────────────────────────

void NostrRelay::onEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
    switch (type) {
        case WStype_CONNECTED:
            Serial.printf("NostrRelay: client %d connecte\n", num);
            sendNotice(num, "Bienvenue sur SATOSHI Relay");
            break;
        case WStype_DISCONNECTED:
            Serial.printf("NostrRelay: client %d deconnecte\n", num);
            // Liberer subscriptions de ce client
            for (int i = 0; i < RELAY_MAX_SUBS; i++) {
                if (_subs[i].active && _subs[i].client == num) {
                    _subs[i].active = false;
                }
            }
            break;
        case WStype_TEXT: {
            String msg = String((char*)payload).substring(0, (int)length);
            // NIP-01: ["EVENT", {...}], ["REQ", sub, filters...], ["CLOSE", sub]
            JsonDocument doc;
            if (deserializeJson(doc, msg) != DeserializationError::Ok) {
                sendNotice(num, "JSON invalide");
                return;
            }
            JsonArray arr = doc.as<JsonArray>();
            if (arr.isNull() || arr.size() < 2) {
                sendNotice(num, "Format invalide");
                return;
            }
            String cmd = arr[0].as<String>();
            if (cmd == "EVENT") {
                String eventJson;
                serializeJson(arr[1], eventJson);
                handleEvent(num, eventJson);
            } else if (cmd == "REQ" && arr.size() >= 3) {
                String subId = arr[1].as<String>();
                String filtersJson;
                serializeJson(arr[2], filtersJson);
                handleReq(num, subId, filtersJson);
            } else if (cmd == "CLOSE" && arr.size() >= 2) {
                handleClose(arr[1].as<String>());
            }
            break;
        }
        default: break;
    }
}

void NostrRelay::handleEvent(uint8_t num, const String& eventJson) {
    JsonDocument doc;
    if (deserializeJson(doc, eventJson) != DeserializationError::Ok) {
        sendNotice(num, "Event JSON invalide");
        return;
    }

    String id = doc["id"].as<String>();
    if (id.length() != 64) {
        sendOK(num, id, false, "id invalide");
        return;
    }

    // ID 8 chars (suffisant pour fichier SPIFFS unique)
    String id8 = id.substring(0, 8);

    if (storeEvent(id8, eventJson)) {
        sendOK(num, id, true);
        broadcastToSubs(eventJson);
        Serial.printf("NostrRelay: event %s stocke\n", id8.c_str());
    } else {
        sendOK(num, id, false, "stockage echoue");
    }
}

void NostrRelay::handleReq(uint8_t num, const String& subId, const String& filtersJson) {
    // Enregistrer subscription
    int slot = -1;
    for (int i = 0; i < RELAY_MAX_SUBS; i++) {
        if (!_subs[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        // Remplacer le plus ancien
        slot = 0;
        _subs[0].active = false;
    }
    _subs[slot].client = num;
    strncpy(_subs[slot].subId, subId.c_str(), 31);
    _subs[slot].active = true;

    // Envoyer les events existants (simple: tous les events sans filtrage avance)
    // Lister les fichiers /relay/
    File root = SPIFFS.open("/");
    if (root && root.isDirectory()) {
        File f = root.openNextFile();
        int sent = 0;
        while (f && sent < 50) {  // max 50 events par REQ
            String fname = String(f.name());
            if (fname.startsWith("/relay_") || fname.startsWith("relay_")) {
                String content = f.readString();
                if (content.length() > 10) {
                    // Envoyer au client
                    String envelope = "[\"EVENT\",\"" + subId + "\"," + content + "]";
                    _wsServer.sendTXT(num, envelope);
                    sent++;
                }
            }
            f = root.openNextFile();
        }
    }

    sendEOSE(num, subId);
    Serial.printf("NostrRelay: REQ %s enregistre (client %d)\n", subId.c_str(), num);
}

void NostrRelay::handleClose(const String& subId) {
    for (int i = 0; i < RELAY_MAX_SUBS; i++) {
        if (_subs[i].active && String(_subs[i].subId) == subId) {
            _subs[i].active = false;
            Serial.printf("NostrRelay: sub %s fermee\n", subId.c_str());
        }
    }
}

// ── Stockage SPIFFS ──────────────────────────────────────────────────────────

bool NostrRelay::storeEvent(const String& eventId8, const String& json) {
    // Eviction si necessaire
    if (_eventCount >= RELAY_MAX_EVENTS) {
        evictOldest();
    }

    String path = "/relay_" + eventId8 + ".json";
    if (SPIFFS.exists(path)) return true;  // Deja present (dedup)

    File f = SPIFFS.open(path, "w");
    if (!f) return false;
    f.print(json);
    f.close();
    _eventCount++;
    return true;
}

void NostrRelay::broadcastToSubs(const String& eventJson) {
    for (int i = 0; i < RELAY_MAX_SUBS; i++) {
        if (!_subs[i].active) continue;
        String envelope = "[\"EVENT\",\"" + String(_subs[i].subId) + "\"," + eventJson + "]";
        _wsServer.sendTXT(_subs[i].client, envelope);
    }
}

void NostrRelay::evictOldest() {
    // Supprimer le premier fichier trouve
    File root = SPIFFS.open("/");
    if (!root || !root.isDirectory()) return;
    File f = root.openNextFile();
    while (f) {
        String fname = String(f.name());
        if (fname.startsWith("/relay_") || fname.startsWith("relay_")) {
            f.close();
            SPIFFS.remove(fname.startsWith("/") ? fname : "/" + fname);
            _eventCount--;
            return;
        }
        f = root.openNextFile();
    }
}

int NostrRelay::countEvents() {
    int cnt = 0;
    File root = SPIFFS.open("/");
    if (!root || !root.isDirectory()) return 0;
    File f = root.openNextFile();
    while (f) {
        String fname = String(f.name());
        if (fname.indexOf("relay_") >= 0) cnt++;
        f = root.openNextFile();
    }
    return cnt;
}

// ── Helpers NIP-01 ───────────────────────────────────────────────────────────

void NostrRelay::sendOK(uint8_t num, const String& id, bool ok, const char* msg) {
    String resp = "[\"OK\",\"" + id + "\"," + (ok ? "true" : "false") + ",\"" + String(msg) + "\"]";
    _wsServer.sendTXT(num, resp);
}

void NostrRelay::sendNotice(uint8_t num, const char* msg) {
    String resp = "[\"NOTICE\",\"" + String(msg) + "\"]";
    _wsServer.sendTXT(num, resp);
}

void NostrRelay::sendEOSE(uint8_t num, const String& subId) {
    String resp = "[\"EOSE\",\"" + subId + "\"]";
    _wsServer.sendTXT(num, resp);
}
