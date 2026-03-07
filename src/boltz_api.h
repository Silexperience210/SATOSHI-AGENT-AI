// boltz_api.h - Boltz Exchange v2 (submarine swaps Lightning ↔ on-chain)
// API: https://api.boltz.exchange/v2
#ifndef BOLTZ_API_H
#define BOLTZ_API_H

#include <Arduino.h>

#define BOLTZ_BASE_URL  "https://api.boltz.exchange"
#define BOLTZ_MAX_SATS  10000000  // 0.1 BTC max par swap

class BoltzAPI {
public:
    // Reverse swap: paye un invoice Lightning → recoit BTC on-chain
    // invoiceAmount = sats, claimAddress = adresse BTC on-chain
    // outInvoice = invoice Lightning a payer
    // outSwapId, outOnchainAmount = details du swap
    bool createReverseSwap(uint32_t invoiceAmount, const char* claimAddress,
                           String& outInvoice, String& outSwapId,
                           uint32_t& outOnchainAmount, String& outClaimPubkey);

    // Submarine swap: envoie BTC on-chain → recoit paiement Lightning
    // bolt11 = invoice Lightning a payer par Boltz
    // outAddress = adresse on-chain ou envoyer
    // outExpectedAmount = montant exact a envoyer en sats
    bool createSubmarineSwap(const char* bolt11, String& outSwapId,
                              String& outAddress, uint32_t& outExpectedAmount);

    // Verifie le statut d'un swap
    // outStatus = "swap.created", "transaction.confirmed", "invoice.settled", etc.
    bool getSwapStatus(const char* swapId, String& outStatus, String& outDetails);

    // Recupere les taux de frais Boltz
    // outFeePercent = frais en % (ex: 0.5)
    bool getRates(float& outFeePercent);

    String lastError;

private:
    String httpGet(const String& path);
    String httpPost(const String& path, const String& body);
    // Genere une paire de cles ephemere pour le HTLC du swap
    void generateEphemeralKey(uint8_t privkey[32], String& pubkeyHex);
};

extern BoltzAPI boltzAPI;
#endif
