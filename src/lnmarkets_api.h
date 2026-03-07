// lnmarkets_api.h - LN Markets API v2 (trading Bitcoin sur Lightning)
// Auth: LNURL-auth automatique via cle Nostr — zero token a configurer
// Docs: https://docs.lnmarkets.com/api/v2
#ifndef LNMARKETS_API_H
#define LNMARKETS_API_H

#include <Arduino.h>

#define LNM_BASE_URL  "https://api.lnmarkets.com"
#define LNM_MAX_TOKEN_LEN 512

struct LnmTrade {
    char  id[64];
    char  side[8];     // "b" (buy/long) or "s" (sell/short)
    float quantity;    // USD
    float leverage;
    float pl;          // Profit/Loss USD
    float price;       // Entry price
    bool  running;
};

struct LnmUser {
    int64_t balance;   // sats
    char    username[64];
    bool    valid;
};

class LnMarketsAPI {
public:
    // Authenticate via LNURL-auth (auto — utilise nostr_privkey)
    // Stocke le JWT dans configManager.config.lnm_token
    bool auth();
    bool isAuthenticated() const;
    void clearToken();

    // User info + solde
    bool getUser(LnmUser& out);

    // Futures trading
    // side: "b" (long/buy) ou "s" (short/sell)
    // quantity: USD (ex: 50 = $50)
    // leverage: 1-100
    bool openFutures(const char* side, float quantity, float leverage,
                     String& outTradeId, float& outEntryPrice);
    bool closeFutures(const char* tradeId);
    bool closeAllFutures();
    bool listFutures(String& outSummary);   // Retourne resume lisible
    bool getFuturesTicker(float& outLastPrice, float& outFunding);

    // Deposit / Withdraw
    // deposit: retourne invoice Lightning a payer
    bool depositSats(uint32_t sats, String& outInvoice);
    // withdraw: envoie vers bolt11 ou LNURL
    bool withdrawSats(uint32_t sats, String& outLnurlWithdraw);

    String lastError;

private:
    // API call avec Bearer token automatique
    String apiGet(const String& endpoint);
    String apiPost(const String& endpoint, const String& body);
    String apiDelete(const String& endpoint, const String& body);

    // Ensure auth — auto-reauthentifie si token expire
    bool ensureAuth();

    // Parse JSON error
    String parseError(const String& resp);
};

extern LnMarketsAPI lnMarketsAPI;
#endif
