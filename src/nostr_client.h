// nostr_client.h - Client Nostr vocal (NIP-01, NIP-57 simplifie)
#ifndef NOSTR_CLIENT_H
#define NOSTR_CLIENT_H

#include <Arduino.h>
#include <WiFiClientSecure.h>

class NostrClient {
public:
    NostrClient();

    // Initialise: charge/genere les cles, verifie la config
    bool begin();

    bool isConfigured() const { return _configured; }

    // Retourne le npub hex (x-only pubkey, 32 bytes = 64 hex chars)
    String getMyNpub() const { return _pubkeyHex; }

    // Publie une note kind:1
    bool postNote(const char* content);

    // Lit les n dernières mentions de notre pubkey
    bool readMentions(String& out, int n = 3);

    // Zap simplifie: tente via LNURL + NWC (si disponible)
    bool zapProfile(const char* npub, int64_t sats);

    String getLastError() const { return _lastError; }

private:
    bool _configured;
    uint8_t _privkey[32];
    uint8_t _pubkey[32];
    String  _pubkeyHex;
    String  _lastError;

    // Connexion WebSocket TCP brute (pattern identique a nwc_api.cpp)
    WiFiClientSecure* _ws;
    bool wsConnect(const char* relay);
    bool wsSend(const String& msg);
    String wsReceiveUntil(const char* marker, unsigned long timeoutMs = 5000);
    void wsDisconnect();

    // Utilitaires crypto
    bool derivePublicKey();
    bool buildAndSignEvent(int kind, const String& tagsJson,
                           const String& content, String& outJson);
    void sha256hex(const String& input, char out[65]);
    void bytesToHex(const uint8_t* bytes, int len, char* out);
    bool hexToBytes(const char* hex, uint8_t* out, int len);

    // Parse relay URL
    bool parseRelayUrl(const char* url, String& host, int& port, String& path, bool& tls);
};

extern NostrClient nostrClient;

#endif
