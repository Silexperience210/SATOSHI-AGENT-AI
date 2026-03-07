// nwc_api.h - Nostr Wallet Connect (NIP-47) pour SATOSHI
// Compatible: Alby Hub, Zeus, Mutiny, Coinos
#ifndef NWC_API_H
#define NWC_API_H

#include <Arduino.h>
#include <WiFiClientSecure.h>
#include "config.h"

// Reutiliser les memes structs que lnbits_api.h pour compatibilite
struct NWCBalance {
    bool valid;
    int64_t balance;  // en millisatoshis
};

struct NWCInvoice {
    bool valid;
    String payment_hash;
    String payment_request;  // BOLT11
    int64_t amount;          // en sats
};

struct NWCPayResult {
    bool valid;
    String preimage;
    String error;
};

class NWCClient {
public:
    NWCClient();

    // Initialisation a partir du NWC string stocke en config
    bool begin();
    bool isConfigured() const;
    bool isConnected() const;

    // Commandes NIP-47
    bool getBalance(NWCBalance& out);
    bool makeInvoice(int64_t sats, const char* desc, String& bolt11Out);
    bool payInvoice(const char* bolt11, String& preimageOut);
    bool payLnAddress(const char* lnAddress, int64_t sats);

    // Pour alertes: dernier paiement recu
    bool checkIncomingPayment(int64_t& amountSatsOut);

    String getLastError() { return lastError; }
    String formatBalance();

    // Balence cache
    NWCBalance cachedBalance;

private:
    // Parsing NWC string
    bool parseNWCString(const String& nwcStr);
    String relayUrl;
    String walletPubkeyHex;
    String clientPrivkeyHex;

    // Crypto NIP-04
    uint8_t walletPubkeyBytes[32];
    uint8_t clientPrivkeyBytes[32];
    uint8_t sharedSecret[32];

    bool computeSharedSecret();
    String encryptNIP04(const String& plaintext);
    String decryptNIP04(const String& encoded);

    // NIP-01 event helpers
    String buildEventId(const String& pubkey, long long created_at,
                        int kind, const String& tags, const String& content);
    String signEvent(const String& eventId);
    String sendNIP47Request(const String& method, const String& paramsJson);

    // WebSocket via raw TCP
    WiFiClientSecure* wsClient;
    bool wsConnect();
    void wsDisconnect();
    bool wsSend(const String& msg);
    String wsReceiveUntil(const char* needle, unsigned long timeoutMs);
    bool wsConnected;

    // Base64
    String base64Encode(const uint8_t* data, size_t len);
    bool base64Decode(const String& encoded, uint8_t* out, size_t& outLen);

    // Hex
    bool hexToBytes(const String& hex, uint8_t* out, size_t len);
    String bytesToHex(const uint8_t* data, size_t len);

    // SHA-256
    void sha256(const uint8_t* data, size_t len, uint8_t* out);
    void sha256str(const String& s, uint8_t* out);

    // AES-256-CBC
    bool aes256cbcEncrypt(const uint8_t* key, const uint8_t* iv,
                          const uint8_t* plain, size_t plainLen,
                          uint8_t* cipher, size_t& cipherLen);
    bool aes256cbcDecrypt(const uint8_t* key, const uint8_t* iv,
                          const uint8_t* cipher, size_t cipherLen,
                          uint8_t* plain, size_t& plainLen);

    // ECDH secp256k1 via uECC
    bool ecdhSharedSecret(const uint8_t* privkey32, const uint8_t* pubkeyX32,
                          uint8_t* sharedOut32);

    String lastError;
    String clientPubkeyHex;  // pubkey correspondant a clientPrivkeyHex
    int64_t lastPaymentId;   // pour detecter nouveaux paiements recus
};

extern NWCClient nwcAPI;

#endif
