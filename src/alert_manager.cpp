// alert_manager.cpp - Alertes proactives SATOSHI
#include "alert_manager.h"
#include "nwc_api.h"

AlertManager alertManager;

AlertManager::AlertManager() {
    lastPrice = 0.0f;
    lastBlockHeight = 0;
    for (int i = 0; i < 8; i++) lastMinerOnline[i] = true;
    priceHighAlertFired = false;
    priceLowAlertFired  = false;
    lastPriceCheck   = 0;
    lastBlockCheck   = 0;
    lastMinerCheck   = 0;
    lastPaymentCheck = 0;
    initialized = false;
}

void AlertManager::begin() {
    // Snapshot initial pour eviter des fausses alertes au demarrage
    BitcoinPrice price = bitcoinAPI.getPrice();
    if (price.valid) lastPrice = price.usd;

    int bh = bitcoinAPI.getBlockHeight();
    if (bh > 0) lastBlockHeight = bh;

    initialized = true;
    Serial.println("AlertManager: initialise");
}

bool AlertManager::checkAll(String& msgOut) {
    if (!initialized) return false;

    unsigned long now = millis();

    // Prix BTC
    if (now - lastPriceCheck >= ALERT_PRICE_INTERVAL_MS) {
        lastPriceCheck = now;
        if (checkPrice(msgOut)) return true;
    }

    // Nouveau bloc
    if (now - lastBlockCheck >= ALERT_BLOCK_INTERVAL_MS) {
        lastBlockCheck = now;
        if (checkNewBlock(msgOut)) return true;
    }

    // Mineurs
    if (now - lastMinerCheck >= ALERT_MINER_INTERVAL_MS) {
        lastMinerCheck = now;
        if (checkMiners(msgOut)) return true;
    }

    // Paiements entrants NWC — désactivé (list_transactions bloque 15s et crashe)
    // Utiliser "quel est mon solde" par commande vocale à la place
    // if (now - lastPaymentCheck >= 30000) {
    //     lastPaymentCheck = now;
    //     if (checkIncomingPayment(msgOut)) return true;
    // }

    return false;
}

bool AlertManager::checkPrice(String& msgOut) {
    // Rafraichir le prix
    if (!bitcoinAPI.fetchPrice()) return false;

    BitcoinPrice price = bitcoinAPI.getPrice();
    if (!price.valid) return false;

    float newPrice = price.usd;
    float high = configManager.config.price_alert_high;
    float low  = configManager.config.price_alert_low;

    bool triggered = false;

    // Alerte haut (seuil > 0 et prix franchit a la hausse)
    if (high > 0 && newPrice >= high && lastPrice < high && !priceHighAlertFired) {
        char buf[80];
        snprintf(buf, sizeof(buf), "Bitcoin passe les %.0f dollars!", high);
        msgOut = String(buf);
        priceHighAlertFired = true;
        priceLowAlertFired  = false;
        triggered = true;
    }
    // Alerte bas (seuil > 0 et prix franchit a la baisse)
    else if (low > 0 && newPrice <= low && lastPrice > low && !priceLowAlertFired) {
        char buf[80];
        snprintf(buf, sizeof(buf), "Bitcoin descend sous %.0f dollars!", low);
        msgOut = String(buf);
        priceLowAlertFired  = true;
        priceHighAlertFired = false;
        triggered = true;
    }

    // Reset les alertes si on repasse dans la zone neutre
    if (high > 0 && low > 0 && newPrice < high && newPrice > low) {
        priceHighAlertFired = false;
        priceLowAlertFired  = false;
    }

    lastPrice = newPrice;
    return triggered;
}

bool AlertManager::checkNewBlock(String& msgOut) {
    if (!bitcoinAPI.fetchBlockHeight()) return false;

    int newHeight = bitcoinAPI.getBlockHeight();
    if (newHeight <= 0) return false;

    if (lastBlockHeight > 0 && newHeight > lastBlockHeight) {
        char buf[80];
        snprintf(buf, sizeof(buf), "Bloc numero %d mine!", newHeight);
        msgOut = String(buf);
        lastBlockHeight = newHeight;
        return true;
    }

    lastBlockHeight = newHeight;
    return false;
}

bool AlertManager::checkMiners(String& msgOut) {
    if (miningManager.getMinerCount() == 0) return false;

    // Rafraichir les stats
    miningManager.refreshAll();

    for (int i = 0; i < miningManager.getMinerCount() && i < 8; i++) {
        BitaxeMinerInfo* miner = miningManager.getMiner(i);
        if (!miner) continue;

        // Un mineur est "online" si valid=true et hashrate > 0
        bool isOnline = miner->valid && miner->hashrate > 0;
        const char* minerName = miner->hostname[0] ? miner->hostname : miner->ip;

        // Miner passe offline
        if (lastMinerOnline[i] && !isOnline) {
            char buf[80];
            snprintf(buf, sizeof(buf), "Attention! Ton mineur %s est hors ligne!", minerName);
            msgOut = String(buf);
            lastMinerOnline[i] = false;
            return true;
        }

        // Miner repasse online
        if (!lastMinerOnline[i] && isOnline) {
            char buf[80];
            snprintf(buf, sizeof(buf), "Ton mineur %s est de nouveau en ligne!", minerName);
            msgOut = String(buf);
            lastMinerOnline[i] = true;
            return true;
        }

        lastMinerOnline[i] = isOnline;

        // Temperature critique (> 75°C)
        if (isOnline && miner->tempChip > 75.0f) {
            char buf[80];
            snprintf(buf, sizeof(buf), "Temperature critique sur %s: %.0f degres!",
                     minerName, miner->tempChip);
            msgOut = String(buf);
            return true;
        }
    }

    return false;
}

bool AlertManager::checkIncomingPayment(String& msgOut) {
    if (!nwcAPI.isConfigured()) return false;

    int64_t amountSats = 0;
    if (nwcAPI.checkIncomingPayment(amountSats)) {
        char buf[80];
        snprintf(buf, sizeof(buf), "Tu viens de recevoir %lld sats!", amountSats);
        msgOut = String(buf);
        return true;
    }

    return false;
}
