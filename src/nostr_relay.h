// nostr_relay.h - Relay Nostr embarque NIP-01 (WebSocketsServer)
#ifndef NOSTR_RELAY_H
#define NOSTR_RELAY_H

#include <Arduino.h>
#include <WebSocketsServer.h>

#define RELAY_MAX_EVENTS  200
#define RELAY_MAX_SUBS      8
#define RELAY_EVENT_ID_LEN  9   // 8 hex chars + '\0'
#define RELAY_PORT         8080
#define RELAY_EVENTS_DIR  "/relay"

struct RelaySub {
    uint8_t  client;
    char     subId[32];
    bool     active;
};

class NostrRelay {
public:
    NostrRelay();

    bool start(const String& localIp);
    void stop();
    void loop();
    bool isRunning() const { return _running; }
    String getAddress() const { return _address; }

    // Public pour le callback static C
    void onEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length);

private:
    WebSocketsServer _wsServer;
    bool             _running;
    String           _address;
    RelaySub         _subs[RELAY_MAX_SUBS];
    int              _eventCount;
    void handleEvent(uint8_t num, const String& json);
    void handleReq(uint8_t num, const String& subId, const String& filtersJson);
    void handleClose(const String& subId);

    bool  storeEvent(const String& eventId8, const String& json);
    void  broadcastToSubs(const String& eventJson);
    void  evictOldest();
    int   countEvents();

    void  sendOK(uint8_t num, const String& id, bool ok, const char* msg = "");
    void  sendNotice(uint8_t num, const char* msg);
    void  sendEOSE(uint8_t num, const String& subId);
};

extern NostrRelay nostrRelay;

#endif
