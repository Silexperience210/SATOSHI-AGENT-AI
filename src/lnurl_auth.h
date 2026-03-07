// lnurl_auth.h - LNURL-auth engine (LUD-04) — authentification secp256k1 sans token
// Derives une cle de liaison par domaine depuis la cle Nostr existante
#ifndef LNURL_AUTH_H
#define LNURL_AUTH_H

#include <Arduino.h>
#include <WiFiClientSecure.h>

class LnurlAuth {
public:
    // Decode un LNURL bech32 ("lnurl1...") → URL callback
    static String decodeLnurl(const char* lnurl);

    // Derive une cle secp256k1 specifique au domaine
    // masterKeyHex = hex 64 chars (nostr_privkey), domain = "api.lnmarkets.com"
    bool deriveLinkingKey(const char* masterKeyHex, const char* domain,
                          uint8_t outLinkingKey[32]);

    // Signe k1 (32 bytes hex) avec ECDSA secp256k1, encode DER
    // outSigHex = signature DER hex (max ~144 chars)
    // outPubHex = pubkey compresse hex (66 chars)
    bool signK1(const uint8_t linkingKey[32], const char* k1Hex,
                String& outSigHex, String& outPubHex);

    // Flow LNURL-auth complet depuis un lnurl encode ou une URL directe
    // Retourne le body JSON de la reponse (contient token pour LN Markets)
    String authenticate(const char* lnurlOrUrl);

    // Helper: HTTP GET avec WiFiClientSecure, retourne body
    String httpGet(const String& url);
    // Helper: HTTP POST JSON, retourne body
    String httpPost(const String& url, const String& body,
                    const char* bearerToken = nullptr);

    String lastError;

private:
    // Encode compact sig(64) → DER hex string
    String derEncodeSig(const uint8_t sig[64]);
    // Decode hex string → bytes
    bool hexToBytes(const char* hex, uint8_t* out, int len);
    // Bytes → hex string
    String bytesToHex(const uint8_t* b, int len);
};

extern LnurlAuth lnurlAuth;
#endif
