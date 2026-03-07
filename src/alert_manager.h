// alert_manager.h - Alertes proactives SATOSHI
// Surveille prix BTC, nouveaux blocs, mineurs, paiements NWC
#ifndef ALERT_MANAGER_H
#define ALERT_MANAGER_H

#include <Arduino.h>
#include "config.h"
#include "bitcoin_api.h"
#include "mining_manager.h"

#define ALERT_CHECK_INTERVAL_MS  30000   // Verification toutes les 30s
#define ALERT_BLOCK_INTERVAL_MS  30000   // Nouveau bloc toutes les 30s
#define ALERT_PRICE_INTERVAL_MS  60000   // Prix toutes les 60s
#define ALERT_MINER_INTERVAL_MS  60000   // Mineurs toutes les 60s

class AlertManager {
public:
    AlertManager();

    void begin();

    // A appeler dans loop() (STATE_READY uniquement)
    // Retourne true et remplit msgOut si une alerte est declenchee
    bool checkAll(String& msgOut);

private:
    bool checkPrice(String& msgOut);
    bool checkNewBlock(String& msgOut);
    bool checkMiners(String& msgOut);
    bool checkIncomingPayment(String& msgOut);

    // Dernieres valeurs pour detection de changement
    float lastPrice;
    int   lastBlockHeight;
    bool  lastMinerOnline[8];  // jusqu'a 8 mineurs
    bool  priceHighAlertFired;
    bool  priceLowAlertFired;

    // Timers
    unsigned long lastPriceCheck;
    unsigned long lastBlockCheck;
    unsigned long lastMinerCheck;
    unsigned long lastPaymentCheck;

    bool initialized;
};

extern AlertManager alertManager;

#endif
