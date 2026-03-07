// SATOSHI AGENT AI - Assistant Bitcoin Vocal pour ESP32-S3
// main.cpp - Version avec wake word "SATOSHI"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include "config.h"
#include "display.h"
#include "captive_portal.h"
#include "claude_api.h"
#include "bitcoin_api.h"
#include "audio.h"
#include "tts_groq.h"
#include "tts_google.h"
#include "whisper_api.h"
#include "wake_word.h"
#include "touch.h"
// es8311.h remplacé par freenove_es8311.h dans audio.cpp
#include "keyboard.h"
#include "rgb_led.h"
#include "mining_manager.h"
#include "guy_fawkes.h"
#include "braiins_api.h"
#include "nwc_api.h"
#include "conversation_memory.h"
#include "alert_manager.h"
#include "tts_cache.h"
// ── Features Next Level ────────────────────────────────────────────────────
#include "fear_greed.h"
#include "price_history.h"
#include "semantic_memory.h"
#include "nostr_client.h"
#include "nostr_relay.h"
// ── Finance décarbonatée ────────────────────────────────────────────────────
#include "lnurl_auth.h"
#include "boltz_api.h"
#include "lnmarkets_api.h"

// États de l'application
enum AppState {
    STATE_INIT,
    STATE_SETUP_PORTAL,
    STATE_CONNECTING,
    STATE_FETCHING_DATA,
    STATE_READY,
    STATE_WAKE_LISTENING,    // Écoute du wake word
    STATE_COMMAND_LISTENING, // Enregistrement de la commande
    STATE_TRANSCRIBING,
    STATE_PROCESSING,
    STATE_SPEAKING,
    STATE_ERROR
};

AppState currentState = STATE_INIT;
unsigned long stateTimer = 0;
unsigned long lastDataRefresh = 0;
unsigned long lastLevelUpdate = 0;
unsigned long lastBlinkTime = 0;
unsigned long nextBlinkDelay = 0;  // Délai avant prochain clignement
int wifiRetryCount = 0;
const int MAX_WIFI_RETRIES = 20;
const unsigned long DATA_REFRESH_INTERVAL = 60000;

// Watchdog — 120s pour couvrir VAD(6s)+Groq(2s)+Claude(30s)+TTS(9s×N phrases)
#define WDT_TIMEOUT_S 120

// Reconnexion WiFi sans reset config
bool isFirstConnection = true;
unsigned long lastWifiReconnectAttempt = 0;
int wifiReconnectBackoffMs = 5000;  // Backoff initial: 5s

// Pin du bouton (backup si wake word ne fonctionne pas)
#define BUTTON_PIN 0  // Boot button sur ESP32-S3

String lastUserMessage = "";
String lastResponse = "";
bool buttonPressed = false;
bool useWakeWord = true;   // Activer wake word "SATOSHI"
String serialBuffer = "";  // Buffer pour commandes serie

// ── Display mode (Feature 3) ───────────────────────────────────────────────
enum DisplayMode { DISPLAY_READY, DISPLAY_DASH, DISPLAY_FACE };
DisplayMode displayMode = DISPLAY_READY;
unsigned long lastDashRefresh = 0;
#define DASH_REFRESH_MS 10000

// ── Fear & Greed refresh ───────────────────────────────────────────────────
unsigned long lastFearGreedFetch = 0;
#define FEAR_GREED_INTERVAL_MS 3600000UL  // 1h

void connectToWiFi();
void processSerialCommand();
void processVoiceCommand();
void askClaude(const String& question);
void refreshBitcoinData();
String buildBitcoinContext();
void handleMiningMenu();
bool delayWithTouchCheck(unsigned long ms);  // forward decl
bool askVoiceConfirmation(const String& question);  // forward decl
bool inMiningMenu = false;

// Fonction TTS avec cache SPIFFS — Google fr-FR-Neural2-D ou Groq Orpheus
bool speakText(const char* text, uint8_t** outBuffer, size_t* outSize) {
    // 1. Chercher en cache (évite l'appel API si déjà synthétisé)
    if (ttsCache.get(text, outBuffer, outSize)) {
        return true;
    }
    bool ok = false;
    // 2. Google TTS en priorité si configuré (vraie voix française)
    if (configManager.config.tts_provider == TTS_PROVIDER_GOOGLE
        && strlen(configManager.config.google_tts_key) > 0) {
        Serial.println("TTS: Appel Google fr-FR-Neural2-D");
        esp_task_wdt_reset();
        ok = getGoogleTTSWavBuffer(text, outBuffer, outSize);
        if (!ok) Serial.println("TTS: Google echec, fallback Groq");
    }
    // 3. Fallback (ou provider=Groq) — Orpheus anglais
    if (!ok) {
        Serial.println("TTS: Appel Groq Orpheus");
        resetTTSRateLimitInfo();
        esp_task_wdt_reset();
        ok = getTTSWavBuffer(text, outBuffer, outSize);
    }
    // 4. Sauvegarder en cache pour la prochaine fois
    if (ok) ttsCache.put(text, *outBuffer, *outSize);
    return ok;
}

// Phase 2a: TTS phrase-par-phrase — latence percue divisee par 3
// Retourne true si interrompu par touch
bool speakTextSentences(const String& fullText) {
    if (fullText.length() == 0) return false;

    // Separateurs de phrases
    const char* SEPS = ".!?\n";

    String sentence = "";
    int len = fullText.length();
    bool interrupted = false;

    for (int i = 0; i <= len; i++) {
        char c = (i < len) ? fullText[i] : '\0';

        bool isSep = (c == '\0' || strchr(SEPS, c) != nullptr);

        if (isSep) {
            if (c != '\0') sentence += c;  // inclure le separateur

            sentence.trim();
            // Ignorer les phrases trop courtes (bruit, ponctuation seule)
            if (sentence.length() >= 5) {
                Serial.printf("TTS phrase: %s\n", sentence.c_str());

                esp_task_wdt_reset();  // Reset WDT avant chaque appel TTS (API peut prendre 5-10s)
                uint8_t* buf = nullptr;
                size_t sz = 0;
                if (speakText(sentence.c_str(), &buf, &sz)) {
                    // Lire sample rate AVANT de liberer le buffer
                    unsigned long dur = 0;
                    if (sz > 44) {
                        uint32_t sr = (uint32_t)buf[24] | ((uint32_t)buf[25]<<8) |
                                      ((uint32_t)buf[26]<<16) | ((uint32_t)buf[27]<<24);
                        if (sr == 0) sr = 24000;
                        dur = ((sz - 44) * 1000UL) / (sr * 2);
                    }
                    audioManager.playAudio(buf, sz);
                    free(buf);
                    buf = nullptr;
                    esp_task_wdt_reset();  // Reset WDT apres lecture audio

                    if (dur > 0 && delayWithTouchCheck(dur + 100)) {
                        interrupted = true;
                        break;
                    }
                }
            }

            sentence = "";

            if (touch.touched()) {
                interrupted = true;
                break;
            }
        } else {
            sentence += c;
        }
    }

    return interrupted;
}

// Confirmation vocale : joue la question, écoute "oui"/"non"/"annule"
// Retourne true si l'utilisateur confirme, false sinon
bool askVoiceConfirmation(const String& question) {
    esp_task_wdt_reset();  // Reset avant TTS question
    // Jouer la question
    speakTextSentences(question);
    delay(200);

    display.showListening();
    Serial.println("Confirmation: en attente oui/non...");

    esp_task_wdt_reset();  // Reset avant enregistrement (5s VAD)
    // Enregistrement court (5s max, 600ms silence)
    if (!audioManager.startRecordingWithVAD(5000, 600)) {
        Serial.println("Confirmation: erreur micro");
        return false;
    }

    size_t audioSize = audioManager.getRecordingSize();
    if (audioSize < 1000) {
        Serial.println("Confirmation: silence → annulé");
        return false;
    }

    esp_task_wdt_reset();  // Reset avant transcription Whisper
    // Transcrire
    String transcription;
    if (!whisperAPI.transcribe(audioManager.getRecordingBuffer(), audioSize, transcription)) {
        Serial.println("Confirmation: transcription échouée → annulé");
        return false;
    }

    Serial.println("Confirmation reçue: " + transcription);
    transcription.toLowerCase();
    transcription.trim();

    // Mots affirmatifs
    bool confirmed = transcription.indexOf("oui") >= 0 ||
                     transcription.indexOf("yes") >= 0 ||
                     transcription.indexOf("ok") >= 0 ||
                     transcription.indexOf("confirme") >= 0 ||
                     transcription.indexOf("d'accord") >= 0;

    if (confirmed) {
        Serial.println("Confirmation: OUI");
    } else {
        Serial.println("Confirmation: NON / annulé");
        display.showMessage("ANNULÉ", "Paiement annulé");
        delay(1500);
    }
    return confirmed;
}

// Délai interruptible par touch - retourne true si interrompu
bool delayWithTouchCheck(unsigned long ms) {
    unsigned long start = millis();
    while (millis() - start < ms) {
        if (touch.touched()) {
            Serial.println("Touch détecté - interruption!");
            delay(150);  // Debounce
            return true;  // Interrompu
        }
        delay(20);
    }
    return false;  // Pas interrompu
}

// Variable globale pour signaler interruption
volatile bool dialogueInterrupted = false;

void setup() {
    Serial.begin(115200);
    delay(500);

    // Watchdog 30s (API ESP-IDF >= 5.x)
    // Arduino framework may already init TWDT — reconfigure in that case
    esp_task_wdt_config_t wdtCfg = {
        .timeout_ms = WDT_TIMEOUT_S * 1000,
        .idle_core_mask = 0,
        .trigger_panic = true
    };
    esp_err_t wdtErr = esp_task_wdt_init(&wdtCfg);
    if (wdtErr == ESP_ERR_INVALID_STATE) {
        esp_task_wdt_reconfigure(&wdtCfg);
    }
    // Désabonner les tâches IDLE du WDT (Arduino les ajoute, mais elles
    // starvident quand loop() fait de longs appels HTTP → WDT IDLE0 trigger)
    TaskHandle_t idle0 = xTaskGetIdleTaskHandleForCPU(0);
    TaskHandle_t idle1 = xTaskGetIdleTaskHandleForCPU(1);
    if (idle0) esp_task_wdt_delete(idle0);
    if (idle1) esp_task_wdt_delete(idle1);
    esp_task_wdt_add(NULL);  // Abonner uniquement loop()

    Serial.println("\n\n========================================");
    Serial.println("   SATOSHI AGENT AI - Assistant Bitcoin Vocal");
    Serial.println("     Version SATOSHI AGENT AI ESP32-S3 2.8\"");
    Serial.println("========================================\n");

    // Bouton pour activer l'écoute (backup)
    pinMode(BUTTON_PIN, INPUT_PULLUP);

    // Initialiser l'écran
    esp_task_wdt_reset();
    Serial.println("Initialisation de l'écran...");
    if (!display.begin()) {
        Serial.println("ERREUR: Échec initialisation écran!");
        while (1) delay(1000);
    }
    Serial.printf("Écran OK - %dx%d\n", SCREEN_WIDTH, SCREEN_HEIGHT);
    esp_task_wdt_reset();

    // Afficher l'écran de bienvenue
    display.showWelcome();
    delay(1000);
    esp_task_wdt_reset();

    // Charger la configuration
    Serial.println("Chargement de la configuration...");
    configManager.begin();
    esp_task_wdt_reset();

    // Vérifier si configuration nécessaire
    if (!configManager.isConfigured()) {
        Serial.println("Première utilisation - démarrage du portail de configuration");
        currentState = STATE_SETUP_PORTAL;
        captivePortal.begin();
    } else {
        Serial.println("Configuration trouvée - connexion au WiFi");
        currentState = STATE_CONNECTING;
        connectToWiFi();
    }
}

void connectToWiFi() {
    display.showConnecting(configManager.config.wifi_ssid);
    rgbLed.setStatus(LED_WIFI_CONNECTING);

    WiFi.disconnect(true);
    delay(100);
    WiFi.mode(WIFI_STA);
    WiFi.begin(configManager.config.wifi_ssid, configManager.config.wifi_password);

    Serial.printf("Connexion a %s...\n", configManager.config.wifi_ssid);
    wifiRetryCount = 0;
    stateTimer = millis();
    wifiReconnectBackoffMs = 5000;
}

void refreshBitcoinData() {
    Serial.println("\n--- Rafraîchissement données Bitcoin ---");

    display.showMessage("SATOSHI", "Mise à jour...");

    bitcoinAPI.fetchPrice();
    bitcoinAPI.fetchFees();
    bitcoinAPI.fetchBlockHeight();
    bitcoinAPI.fetchMempoolInfo();
    bitcoinAPI.fetchHashRate();
    bitcoinAPI.fetchLightningStats();

    // Rafraichir le solde NWC si configure
    if (nwcAPI.isConfigured()) {
        NWCBalance bal;
        nwcAPI.getBalance(bal);
    }

    String context = buildBitcoinContext();
    claudeAPI.updateBitcoinContext(context);

    // Feature 3: pousser le prix dans l'historique sparkline
    BitcoinPrice pr = bitcoinAPI.getPrice();
    if (pr.valid && pr.usd > 0) {
        priceHistory.push(pr.usd);
        priceHistory.save();
    }

    // Feature 6a: Fear & Greed (max 1 fois par heure)
    unsigned long now = millis();
    if (now - lastFearGreedFetch > FEAR_GREED_INTERVAL_MS || lastFearGreedFetch == 0) {
        fearGreedAPI.fetch();
        lastFearGreedFetch = now;
        // Injecter dans Claude
        String fgCtx = fearGreedAPI.formatForContext();
        if (fgCtx.length() > 0) claudeAPI.setFearGreedContext(fgCtx);
    }

    lastDataRefresh = millis();
    Serial.println("--- Données mises à jour ---\n");
}

// Helper: afficher le dashboard avec toutes les donnees courantes
static void showDashboardNow() {
    BitcoinPrice price = bitcoinAPI.getPrice();
    BitcoinFees  fees  = bitcoinAPI.getFees();
    HashRateInfo hr    = bitcoinAPI.getHashRateInfo();

    // Variation prix sur 1h (premier point du sparkline vs dernier)
    float pricePct = 0.0f;
    if (priceHistory.size() >= 2) {
        float first = priceHistory.get(0);
        float last  = priceHistory.get(priceHistory.size() - 1);
        if (first > 0) pricePct = (last - first) / first * 100.0f;
    }

    // Copier sparkline dans buffer local
    float spBuf[60];
    int spN = priceHistory.size();
    for (int i = 0; i < spN && i < 60; i++) spBuf[i] = priceHistory.get(i);

    double hashEH = hr.valid ? hr.currentHashrate / 1e18 : 0.0;

    display.showDashboard(
        price.valid ? price.usd : 0.0f,
        pricePct,
        bitcoinAPI.getBlockHeight(),
        fees.valid ? fees.economyFee  : 0,
        fees.valid ? fees.hourFee     : 0,
        fees.valid ? fees.fastestFee  : 0,
        bitcoinAPI.getLastBlockDetectedAt(),
        hashEH,
        fearGreedAPI.getValue(),
        fearGreedAPI.getClassification().c_str(),
        spBuf, spN
    );
}

String buildBitcoinContext() {
    String context = "";

    BitcoinPrice price = bitcoinAPI.getPrice();
    if (price.valid) {
        char buf[128];
        snprintf(buf, sizeof(buf), "- Prix: $%.0f USD / %.0f EUR\n", price.usd, price.eur);
        context += buf;
    }

    BitcoinFees fees = bitcoinAPI.getFees();
    if (fees.valid) {
        char buf[128];
        snprintf(buf, sizeof(buf), "- Frais: Rapide %d sat/vB, Normal %d sat/vB\n",
                 fees.fastestFee, fees.hourFee);
        context += buf;
    }

    int blockHeight = bitcoinAPI.getBlockHeight();
    if (blockHeight > 0) {
        char buf[64];
        snprintf(buf, sizeof(buf), "- Bloc: #%d\n", blockHeight);
        context += buf;
    }

    MempoolInfo mempool = bitcoinAPI.getMempoolInfo();
    if (mempool.valid) {
        char buf[128];
        snprintf(buf, sizeof(buf), "- Mempool: %d tx (%.1f MB)\n",
                 mempool.count, mempool.vsize / 1000000.0f);
        context += buf;
    }

    HashRateInfo hashrate = bitcoinAPI.getHashRateInfo();
    if (hashrate.valid) {
        char buf[128];
        snprintf(buf, sizeof(buf), "- Hashrate: %s\n", bitcoinAPI.formatHashRate().c_str());
        context += buf;
    }

    LightningStats lightning = bitcoinAPI.getLightningStats();
    if (lightning.valid) {
        char buf[128];
        snprintf(buf, sizeof(buf), "- Lightning: %d noeuds, %.0f BTC\n",
                 lightning.nodeCount, BitcoinAPI::satsToBTC(lightning.totalCapacity));
        context += buf;
    }

    // Solde wallet NWC
    if (nwcAPI.isConfigured() && nwcAPI.cachedBalance.valid) {
        char buf[128];
        snprintf(buf, sizeof(buf), "- Wallet NWC: %s\n", nwcAPI.formatBalance().c_str());
        context += buf;
    }

    return context;
}

void processVoiceCommand() {
    // Afficher l'état d'écoute
    display.showListening();
    currentState = STATE_COMMAND_LISTENING;

    Serial.println("Parlez maintenant...");

    // Enregistrement avec VAD (arrêt automatique après silence)
    // Max 10 secondes, arrêt après 800ms de silence
    if (!audioManager.startRecordingWithVAD(10000, 800)) {
        Serial.println("Erreur: impossible de démarrer l'enregistrement");
        display.showError("Erreur micro");
        delay(2000);
        currentState = STATE_READY;
        return;
    }

    // L'enregistrement s'arrête automatiquement quand l'utilisateur finit de parler
    size_t audioSize = audioManager.getRecordingSize();
    Serial.printf("Enregistrement terminé: %d bytes\n", audioSize);

    if (audioSize < 2000) {
        Serial.println("Audio trop court");
        display.showError("Parlez plus longtemps");
        delay(2000);
        currentState = STATE_READY;
        return;
    }

    // Transcrire l'audio
    display.showThinking();
    currentState = STATE_TRANSCRIBING;

    String transcription;
    if (!whisperAPI.transcribe(audioManager.getRecordingBuffer(), audioSize, transcription)) {
        Serial.println("Erreur transcription: " + whisperAPI.getLastError());
        display.showError("Erreur transcription");
        delay(2000);
        currentState = STATE_READY;
        return;
    }

    Serial.println("Transcription: " + transcription);

    // Vérifier si c'est du silence (transcription vide ou juste des points/espaces)
    String trimmed = transcription;
    trimmed.trim();
    // Retirer les points et espaces
    String cleaned = "";
    for (int i = 0; i < trimmed.length(); i++) {
        char c = trimmed.charAt(i);
        if (c != '.' && c != ' ' && c != ',') {
            cleaned += c;
        }
    }

    if (cleaned.length() < 2) {
        // Silence détecté - sortir du mode dialogue
        Serial.println("Silence détecté - fin du dialogue");
        display.showMessage("SATOSHI", "À bientôt!");
        delay(1000);
        currentState = STATE_READY;
        return;
    }

    // Vérifier si c'est juste le wake word seul
    String lowerTranscription = transcription;
    lowerTranscription.toLowerCase();
    if (lowerTranscription == "satoshi" || lowerTranscription == "satoshi." ||
        lowerTranscription == "satoshi!" || lowerTranscription == "satoshi?") {
        // C'était juste le wake word, attendre la commande
        display.showMessage("SATOSHI", "Je vous écoute...");
        delay(500);
        processVoiceCommand();  // Réécouter pour la vraie commande
        return;
    }

    // Retirer "satoshi" du début si présent
    if (lowerTranscription.startsWith("satoshi ")) {
        transcription = transcription.substring(8);
    } else if (lowerTranscription.startsWith("satoshi, ")) {
        transcription = transcription.substring(9);
    }

    // Envoyer a Claude
    askClaude(transcription);
}

// Parser et exécuter les actions de la réponse Claude
bool executeClaudeAction(const String& response) {
    bool actionExecuted = false;

    // === ACTION:PAY - Paiement Lightning ===
    int actionIdx = response.indexOf("ACTION:PAY:");
    if (actionIdx >= 0) {
        int lineEnd = response.indexOf('\n', actionIdx);
        if (lineEnd < 0) lineEnd = response.length();

        String actionLine = response.substring(actionIdx + 11, lineEnd);  // Apres "ACTION:PAY:"
        actionLine.trim();

        // Parser address:amount
        int colonIdx = actionLine.lastIndexOf(':');
        if (colonIdx > 0) {
            String address = actionLine.substring(0, colonIdx);
            String amountStr = actionLine.substring(colonIdx + 1);
            int64_t amount = amountStr.toInt();

            Serial.printf("ACTION PAIEMENT: %s -> %lld sats\n", address.c_str(), amount);

            if (amount > 0 && amount <= 100000 && address.length() >= 5) {
                // Confirmation vocale obligatoire avant paiement
                char confirmMsg[120];
                snprintf(confirmMsg, sizeof(confirmMsg),
                         "Confirmes-tu l'envoi de %lld sats a %s ? Dis oui pour confirmer.",
                         amount, address.c_str());
                bool confirmed = askVoiceConfirmation(String(confirmMsg));
                if (confirmed) {

                // Afficher confirmation visuelle
                char msg[100];
                snprintf(msg, sizeof(msg), "Envoi %lld sats\na %s", amount, address.c_str());
                display.showMessage("PAIEMENT", msg);
                delay(500);

                // Paiement via NWC
                bool success = false;
                String payError = "";
                if (nwcAPI.isConfigured()) {
                    if (address.startsWith("lnbc") || address.startsWith("LNBC")) {
                        String preimage;
                        success = nwcAPI.payInvoice(address.c_str(), preimage);
                        if (!success) payError = nwcAPI.getLastError();
                    } else if (address.indexOf('@') > 0) {
                        success = nwcAPI.payLnAddress(address.c_str(), amount);
                        if (!success) payError = nwcAPI.getLastError();
                    } else {
                        display.showError("Format adresse?");
                        delay(2000);
                    }
                } else {
                    display.showError("NWC non configure");
                    delay(2000);
                }

                if (success) {
                    Serial.println("Paiement réussi!");
                    display.showMessage("PAYÉ!", "Paiement envoyé");
                    delay(2000);
                    actionExecuted = true;
                } else if (payError.length() > 0) {
                    display.showError(payError.c_str());
                    delay(3000);
                }

                }  // if (confirmed)
            } else {
                display.showError("Montant invalide");
                delay(2000);
            }
        }
    }

    // === ACTION:RECEIVE - Recevoir des sats avec QR code ===
    actionIdx = response.indexOf("ACTION:RECEIVE:");
    if (actionIdx >= 0) {
        int lineEnd = response.indexOf('\n', actionIdx);
        if (lineEnd < 0) lineEnd = response.length();

        String amountStr = response.substring(actionIdx + 15, lineEnd);
        amountStr.trim();
        int64_t amount = amountStr.toInt();

        Serial.printf("ACTION RECEIVE: %lld sats\n", amount);

        if (amount <= 0) amount = 21;  // Default 21 sats si pas de montant

        display.showMessage("RECEIVE", "Création invoice...");

        String bolt11;
        bool invoiceOk = false;
        String invoiceError = "";
        if (nwcAPI.isConfigured()) {
            invoiceOk = nwcAPI.makeInvoice(amount, "SATOSHI Receive", bolt11);
            if (!invoiceOk) invoiceError = nwcAPI.getLastError();
        } else {
            invoiceError = "NWC non configure";
        }

        if (invoiceOk) {
            Serial.println("Invoice: " + bolt11);
            display.showInvoice(bolt11.c_str(), amount);

            // Jouer le TTS immédiatement après affichage du QR
            char ttsMsg[100];
            snprintf(ttsMsg, sizeof(ttsMsg), "Voici ton invoice Lightning de %lld sats!", amount);
            uint8_t* ttsBuffer = nullptr;
            size_t ttsSize = 0;
            if (speakText(ttsMsg, &ttsBuffer, &ttsSize)) {
                audioManager.playAudio(ttsBuffer, ttsSize);
                free(ttsBuffer);
            }

            // Attendre toucher pour fermer
            unsigned long startWait = millis();
            while (millis() - startWait < 120000) {  // 2 min timeout
                if (touch.touched()) {
                    delay(200);
                    break;
                }
                delay(100);
            }
            actionExecuted = true;
        } else {
            display.showError(invoiceError.c_str());
            delay(3000);
        }
    }

    // === ACTION:STATS - Afficher les statistiques ===
    actionIdx = response.indexOf("ACTION:STATS");
    if (actionIdx >= 0) {
        Serial.println("ACTION STATS");

        display.showMessage("STATS", "Chargement...");

        // Stats via NWC
        if (nwcAPI.isConfigured()) {
            NWCBalance bal;
            nwcAPI.getBalance(bal);
            char statsMsg[100];
            snprintf(statsMsg, sizeof(statsMsg), "Solde NWC:\n%s", nwcAPI.formatBalance().c_str());
            display.showMessage("WALLET NWC", statsMsg);
        } else {
            display.showError("NWC non configure");
        }

        // Attendre toucher
        {
            unsigned long startWait = millis();
            while (millis() - startWait < 10000) {
                if (touch.touched()) {
                    delay(200);
                    break;
                }
                delay(100);
            }
        }
        actionExecuted = true;
    }

    // === ACTION:MINING_STATUS - Afficher statut mining Bitaxe ===
    actionIdx = response.indexOf("ACTION:MINING_STATUS");
    if (actionIdx >= 0) {
        Serial.println("ACTION MINING_STATUS");

        // Rafraîchir les données mining si nécessaire
        if (miningManager.needsRefresh()) {
            display.showMessage("MINING", "Rafraîchissement...");
            miningManager.refreshAll();
        }

        // Afficher les stats mining
        display.showMiningStats();

        // TTS dès l'affichage des stats
        if (miningManager.getMinerCount() > 0) {
            MiningStats stats = miningManager.getAggregatedStats();
            char ttsMsg[200];
            snprintf(ttsMsg, sizeof(ttsMsg),
                "Mining: %d mineurs en ligne. Hashrate total %s. Consommation %.1f watts. Température moyenne %.0f degrés.",
                stats.onlineCount, miningManager.formatTotalHashrate().c_str(),
                stats.totalPower, stats.avgTemp);

            uint8_t* ttsBuffer = nullptr;
            size_t ttsSize = 0;
            if (speakText(ttsMsg, &ttsBuffer, &ttsSize)) {
                audioManager.playAudio(ttsBuffer, ttsSize);
                free(ttsBuffer);
            }
        } else {
            uint8_t* ttsBuffer = nullptr;
            size_t ttsSize = 0;
            if (speakText("Aucun mineur configuré.", &ttsBuffer, &ttsSize)) {
                audioManager.playAudio(ttsBuffer, ttsSize);
                free(ttsBuffer);
            }
        }

        // Attendre toucher
        unsigned long startWait = millis();
        while (millis() - startWait < 10000) {
            if (touch.touched()) {
                delay(200);
                break;
            }
            delay(100);
        }
        actionExecuted = true;
    }

    // === ACTION:NOSTR_POST - Publier une note Nostr ===
    actionIdx = response.indexOf("ACTION:NOSTR_POST:");
    if (actionIdx >= 0) {
        Serial.println("ACTION NOSTR_POST");
        int lineEnd = response.indexOf('\n', actionIdx);
        String noteContent = response.substring(actionIdx + 18,
                             lineEnd >= 0 ? lineEnd : response.length());
        noteContent.trim();

        display.showMessage("NOSTR", ("Post: " + noteContent.substring(0, 40)).c_str());
        bool ok = nostrClient.postNote(noteContent.c_str());

        uint8_t* ttsBuffer = nullptr;
        size_t ttsSize = 0;
        const char* msg = ok ? "Note publiee sur Nostr!" : "Erreur publication Nostr.";
        if (speakText(msg, &ttsBuffer, &ttsSize)) {
            audioManager.playAudio(ttsBuffer, ttsSize);
            free(ttsBuffer);
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:NOSTR_READ - Lire les mentions Nostr ===
    actionIdx = response.indexOf("ACTION:NOSTR_READ");
    if (actionIdx >= 0) {
        Serial.println("ACTION NOSTR_READ");
        display.showMessage("NOSTR", "Lecture mentions...");
        String mentions;
        bool ok = nostrClient.readMentions(mentions, 3);
        if (ok && mentions.length() > 0) {
            display.showMessage("NOSTR MENTIONS", mentions.c_str());
            // TTS resume
            uint8_t* ttsBuffer = nullptr;
            size_t ttsSize = 0;
            String ttsMsg = "Tu as " + String(mentions.length() > 0 ? "des" : "aucune") + " mentions recentes.";
            if (speakText(ttsMsg.c_str(), &ttsBuffer, &ttsSize)) {
                audioManager.playAudio(ttsBuffer, ttsSize);
                free(ttsBuffer);
            }
        } else {
            display.showMessage("NOSTR", "Aucune mention.");
        }
        delay(3000);
        actionExecuted = true;
    }

    // === ACTION:NOSTR_ZAP - Zapper un profil ===
    actionIdx = response.indexOf("ACTION:NOSTR_ZAP:");
    if (actionIdx >= 0) {
        Serial.println("ACTION NOSTR_ZAP");
        int lineEnd = response.indexOf('\n', actionIdx);
        String zapArgs = response.substring(actionIdx + 17,
                          lineEnd >= 0 ? lineEnd : response.length());
        zapArgs.trim();
        int colonPos = zapArgs.lastIndexOf(':');
        if (colonPos > 0) {
            String npub = zapArgs.substring(0, colonPos);
            int64_t sats = zapArgs.substring(colonPos + 1).toInt();
            display.showMessage("NOSTR ZAP", ("Zap " + String(sats) + " sats...").c_str());
            bool ok = nostrClient.zapProfile(npub.c_str(), sats);
            uint8_t* ttsBuffer = nullptr;
            size_t ttsSize = 0;
            const char* msg = ok ? "Zap envoye!" : "Zap non disponible.";
            if (speakText(msg, &ttsBuffer, &ttsSize)) {
                audioManager.playAudio(ttsBuffer, ttsSize);
                free(ttsBuffer);
            }
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:RELAY_START - Activer le relay Nostr ===
    actionIdx = response.indexOf("ACTION:RELAY_START");
    if (actionIdx >= 0) {
        Serial.println("ACTION RELAY_START");
        String localIp = WiFi.localIP().toString();
        if (nostrRelay.start(localIp)) {
            rgbLed.setStatus(LED_RELAY);
            String addr = nostrRelay.getAddress();
            display.showMessage("RELAY NOSTR", addr.c_str());
            uint8_t* ttsBuffer = nullptr;
            size_t ttsSize = 0;
            String msg = "Relay Nostr actif sur " + addr;
            if (speakText(msg.c_str(), &ttsBuffer, &ttsSize)) {
                audioManager.playAudio(ttsBuffer, ttsSize);
                free(ttsBuffer);
            }
        } else {
            display.showMessage("RELAY", "Erreur demarrage");
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:RELAY_STOP - Desactiver le relay Nostr ===
    actionIdx = response.indexOf("ACTION:RELAY_STOP");
    if (actionIdx >= 0) {
        Serial.println("ACTION RELAY_STOP");
        nostrRelay.stop();
        rgbLed.setStatus(LED_IDLE);
        display.showMessage("RELAY", "Relay arrete.");
        uint8_t* ttsBuffer = nullptr;
        size_t ttsSize = 0;
        if (speakText("Relay Nostr desactive.", &ttsBuffer, &ttsSize)) {
            audioManager.playAudio(ttsBuffer, ttsSize);
            free(ttsBuffer);
        }
        delay(1500);
        actionExecuted = true;
    }

    // === ACTION:BOLTZ_SWAP_OUT - Swap Lightning → on-chain ===
    actionIdx = response.indexOf("ACTION:BOLTZ_SWAP_OUT:");
    if (actionIdx >= 0) {
        int lineEnd = response.indexOf('\n', actionIdx);
        if (lineEnd < 0) lineEnd = response.length();
        String line = response.substring(actionIdx + 22, lineEnd);
        line.trim();
        int col = line.indexOf(':');
        if (col > 0) {
            uint32_t sats = line.substring(0, col).toInt();
            String btcAddr = line.substring(col + 1);
            btcAddr.trim();
            Serial.printf("ACTION BOLTZ_SWAP_OUT: %u sats → %s\n", sats, btcAddr.c_str());
            display.showMessage("BOLTZ SWAP", "Creation swap...");
            String invoice, swapId, claimPub;
            uint32_t onchainAmt;
            if (boltzAPI.createReverseSwap(sats, btcAddr.c_str(), invoice, swapId, onchainAmt, claimPub)) {
                // Payer l'invoice via NWC
                display.showMessage("BOLTZ SWAP", ("Invoice: " + invoice.substring(0,20) + "...").c_str());
                bool paid = false;
                if (nwcAPI.isConfigured()) {
                    String preimage;
                    paid = nwcAPI.payInvoice(invoice.c_str(), preimage);
                }
                char msg[120];
                if (paid) {
                    snprintf(msg, sizeof(msg), "Swap OK!\n%u sats → %s\nID: %s", onchainAmt, btcAddr.c_str(), swapId.c_str());
                    display.showMessage("BOLTZ ✓", msg);
                } else {
                    snprintf(msg, sizeof(msg), "Invoice a payer:\n%.60s", invoice.c_str());
                    display.showMessage("BOLTZ PAY", msg);
                }
                uint8_t* buf = nullptr; size_t sz = 0;
                String say = paid ? "Swap Boltz initie, paiement effectue!" : "Invoice Boltz genere, veuillez payer pour finaliser le swap.";
                if (speakText(say.c_str(), &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
            } else {
                display.showError(boltzAPI.lastError.c_str());
                uint8_t* buf = nullptr; size_t sz = 0;
                String err = "Erreur swap Boltz: " + boltzAPI.lastError;
                if (speakText(err.c_str(), &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
            }
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:BOLTZ_SWAP_IN - Swap on-chain → Lightning ===
    actionIdx = response.indexOf("ACTION:BOLTZ_SWAP_IN:");
    if (actionIdx >= 0) {
        int lineEnd = response.indexOf('\n', actionIdx);
        if (lineEnd < 0) lineEnd = response.length();
        String satsStr = response.substring(actionIdx + 21, lineEnd);
        satsStr.trim();
        uint32_t sats = satsStr.toInt();
        Serial.printf("ACTION BOLTZ_SWAP_IN: %u sats\n", sats);
        // D'abord on genere une invoice Lightning pour la valeur demandee
        display.showMessage("BOLTZ SWAP IN", "Generation invoice...");
        String bolt11 = "";
        if (nwcAPI.isConfigured()) {
            nwcAPI.makeInvoice((int64_t)sats, "Boltz swap in", bolt11);
        }
        if (!bolt11.isEmpty()) {
            String swapId, btcAddress;
            uint32_t expected;
            if (boltzAPI.createSubmarineSwap(bolt11.c_str(), swapId, btcAddress, expected)) {
                char msg[140];
                snprintf(msg, sizeof(msg), "Envoie %u sats on-chain a:\n%s\nSwap ID: %s", expected, btcAddress.c_str(), swapId.c_str());
                display.showMessage("BOLTZ SWAP IN", msg);
                uint8_t* buf = nullptr; size_t sz = 0;
                String say = "Swap Boltz cree. Envoie " + String(expected) + " satoshis on-chain a l'adresse affichee.";
                if (speakText(say.c_str(), &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
            } else {
                display.showError(boltzAPI.lastError.c_str());
            }
        } else {
            display.showError("Impossible de creer invoice NWC");
        }
        delay(3000);
        actionExecuted = true;
    }

    // === ACTION:BOLTZ_STATUS - Statut d'un swap ===
    actionIdx = response.indexOf("ACTION:BOLTZ_STATUS:");
    if (actionIdx >= 0) {
        int lineEnd = response.indexOf('\n', actionIdx);
        if (lineEnd < 0) lineEnd = response.length();
        String swapId = response.substring(actionIdx + 20, lineEnd);
        swapId.trim();
        String status, details;
        if (boltzAPI.getSwapStatus(swapId.c_str(), status, details)) {
            display.showMessage("BOLTZ STATUS", details.c_str());
            uint8_t* buf = nullptr; size_t sz = 0;
            if (speakText(details.c_str(), &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        } else {
            display.showError(boltzAPI.lastError.c_str());
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:LNM_AUTH - Connexion LN Markets ===
    actionIdx = response.indexOf("ACTION:LNM_AUTH");
    if (actionIdx >= 0) {
        Serial.println("ACTION LNM_AUTH");
        display.showMessage("LN MARKETS", "Authentification...\n(LNURL-auth Nostr)");
        bool ok = lnMarketsAPI.auth();
        uint8_t* buf = nullptr; size_t sz = 0;
        if (ok) {
            display.showMessage("LN MARKETS ✓", "Connecte!");
            if (speakText("Connexion LN Markets reussie via ta cle Nostr!", &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        } else {
            display.showError(("LNM: " + lnMarketsAPI.lastError).c_str());
            String err = "Echec connexion LN Markets: " + lnMarketsAPI.lastError;
            if (speakText(err.c_str(), &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:LNM_BALANCE - Solde LN Markets ===
    actionIdx = response.indexOf("ACTION:LNM_BALANCE");
    if (actionIdx >= 0) {
        Serial.println("ACTION LNM_BALANCE");
        LnmUser user;
        if (lnMarketsAPI.getUser(user)) {
            char msg[80];
            snprintf(msg, sizeof(msg), "Solde: %lld sats\nUser: %s", user.balance, user.username);
            display.showMessage("LN MARKETS", msg);
            uint8_t* buf = nullptr; size_t sz = 0;
            char say[80];
            snprintf(say, sizeof(say), "Solde LN Markets: %lld satoshis.", user.balance);
            if (speakText(say, &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        } else {
            display.showError(lnMarketsAPI.lastError.c_str());
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:LNM_FUTURES_OPEN - Ouvrir une position futures ===
    actionIdx = response.indexOf("ACTION:LNM_FUTURES_OPEN:");
    if (actionIdx >= 0) {
        int lineEnd = response.indexOf('\n', actionIdx);
        if (lineEnd < 0) lineEnd = response.length();
        String params = response.substring(actionIdx + 24, lineEnd);
        params.trim();
        // Format: buy/sell:quantity:leverage
        int c1 = params.indexOf(':'), c2 = params.lastIndexOf(':');
        if (c1 > 0 && c2 > c1) {
            String side = params.substring(0, c1);
            float qty = params.substring(c1 + 1, c2).toFloat();
            float lev = params.substring(c2 + 1).toFloat();
            // Normalise side: buy=b, sell=s
            String sideCode = (side == "buy" || side == "long") ? "b" : "s";
            String sideLabel = (sideCode == "b") ? "LONG" : "SHORT";
            char msg[80];
            snprintf(msg, sizeof(msg), "%s $%.0f x%.0f...", sideLabel.c_str(), qty, lev);
            display.showMessage("LN MARKETS", msg);
            String tradeId; float entryPrice;
            if (lnMarketsAPI.openFutures(sideCode.c_str(), qty, lev, tradeId, entryPrice)) {
                snprintf(msg, sizeof(msg), "%s $%.0f @$%.0f\nlev:%.0fx\nID:%s", sideLabel.c_str(), qty, entryPrice, lev, tradeId.substring(0,8).c_str());
                display.showMessage("LN MARKETS ✓", msg);
                uint8_t* buf = nullptr; size_t sz = 0;
                char say[120];
                snprintf(say, sizeof(say), "Position %s ouverte: %s dollars a %.0f au levier %.0f!", sideLabel.c_str(), String(qty).c_str(), entryPrice, lev);
                if (speakText(say, &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
            } else {
                display.showError(lnMarketsAPI.lastError.c_str());
                uint8_t* buf = nullptr; size_t sz = 0;
                String err = "Erreur ouverture position: " + lnMarketsAPI.lastError;
                if (speakText(err.c_str(), &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
            }
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:LNM_FUTURES_CLOSE - Fermer une position ===
    actionIdx = response.indexOf("ACTION:LNM_FUTURES_CLOSE:");
    if (actionIdx >= 0) {
        int lineEnd = response.indexOf('\n', actionIdx);
        if (lineEnd < 0) lineEnd = response.length();
        String tradeId = response.substring(actionIdx + 25, lineEnd);
        tradeId.trim();
        display.showMessage("LN MARKETS", ("Fermeture " + tradeId.substring(0,8) + "...").c_str());
        bool ok = lnMarketsAPI.closeFutures(tradeId.c_str());
        uint8_t* buf = nullptr; size_t sz = 0;
        if (ok) {
            display.showMessage("LN MARKETS ✓", "Position fermee!");
            if (speakText("Position fermee.", &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        } else {
            display.showError(lnMarketsAPI.lastError.c_str());
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:LNM_FUTURES_CLOSE_ALL - Fermer toutes les positions ===
    actionIdx = response.indexOf("ACTION:LNM_FUTURES_CLOSE_ALL");
    if (actionIdx >= 0) {
        display.showMessage("LN MARKETS", "Fermeture toutes\npositions...");
        bool ok = lnMarketsAPI.closeAllFutures();
        uint8_t* buf = nullptr; size_t sz = 0;
        if (ok) {
            display.showMessage("LN MARKETS ✓", "Tout ferme!");
            if (speakText("Toutes les positions ont ete fermees.", &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        } else {
            display.showError(lnMarketsAPI.lastError.c_str());
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:LNM_FUTURES_LIST - Lister les positions ===
    actionIdx = response.indexOf("ACTION:LNM_FUTURES_LIST");
    if (actionIdx >= 0) {
        String summary;
        if (lnMarketsAPI.listFutures(summary)) {
            display.showMessage("LN MARKETS", summary.c_str());
            uint8_t* buf = nullptr; size_t sz = 0;
            if (speakText(summary.c_str(), &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        } else {
            display.showError(lnMarketsAPI.lastError.c_str());
        }
        delay(3000);
        actionExecuted = true;
    }

    // === ACTION:LNM_TICKER - Prix futures et funding rate ===
    actionIdx = response.indexOf("ACTION:LNM_TICKER");
    if (actionIdx >= 0) {
        float price, funding;
        if (lnMarketsAPI.getFuturesTicker(price, funding)) {
            char msg[80];
            snprintf(msg, sizeof(msg), "BTC Futures: $%.0f\nFunding: %.4f%%/h", price, funding * 100.0f);
            display.showMessage("LN MARKETS", msg);
            uint8_t* buf = nullptr; size_t sz = 0;
            char say[80];
            snprintf(say, sizeof(say), "Bitcoin futures a %.0f dollars, funding %.4f pourcent par heure.", price, funding * 100.0f);
            if (speakText(say, &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        } else {
            display.showError("LNM ticker echec");
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:LNM_DEPOSIT - Deposer des sats ===
    actionIdx = response.indexOf("ACTION:LNM_DEPOSIT:");
    if (actionIdx >= 0) {
        int lineEnd = response.indexOf('\n', actionIdx);
        if (lineEnd < 0) lineEnd = response.length();
        String satsStr = response.substring(actionIdx + 19, lineEnd);
        satsStr.trim();
        uint32_t sats = satsStr.toInt();
        display.showMessage("LN MARKETS", ("Depot " + String(sats) + " sats...").c_str());
        String invoice;
        if (lnMarketsAPI.depositSats(sats, invoice)) {
            // Payer via NWC si configure
            bool paid = false;
            if (nwcAPI.isConfigured() && !invoice.isEmpty()) {
                String preimage;
                paid = nwcAPI.payInvoice(invoice.c_str(), preimage);
            }
            char msg[100];
            if (paid) {
                snprintf(msg, sizeof(msg), "Depot %u sats OK!", sats);
                display.showMessage("LN MARKETS ✓", msg);
            } else {
                snprintf(msg, sizeof(msg), "Payer:\n%.50s...", invoice.c_str());
                display.showMessage("LN MARKETS DEPOT", msg);
            }
            uint8_t* buf = nullptr; size_t sz = 0;
            String say = paid ? ("Depot de " + String(sats) + " satoshis effectue!") : ("Invoice de depot genere. " + String(sats) + " satoshis a payer.");
            if (speakText(say.c_str(), &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        } else {
            display.showError(lnMarketsAPI.lastError.c_str());
        }
        delay(2000);
        actionExecuted = true;
    }

    // === ACTION:LNM_WITHDRAW - Retirer des sats ===
    actionIdx = response.indexOf("ACTION:LNM_WITHDRAW:");
    if (actionIdx >= 0) {
        int lineEnd = response.indexOf('\n', actionIdx);
        if (lineEnd < 0) lineEnd = response.length();
        String satsStr = response.substring(actionIdx + 20, lineEnd);
        satsStr.trim();
        uint32_t sats = satsStr.toInt();
        display.showMessage("LN MARKETS", ("Retrait " + String(sats) + " sats...").c_str());
        String lnurlWithdraw;
        if (lnMarketsAPI.withdrawSats(sats, lnurlWithdraw)) {
            display.showMessage("LN MARKETS RETRAIT", ("LNURL:\n" + lnurlWithdraw.substring(0, 40)).c_str());
            uint8_t* buf = nullptr; size_t sz = 0;
            if (speakText("Retrait LN Markets initie.", &buf, &sz)) { audioManager.playAudio(buf, sz); free(buf); }
        } else {
            display.showError(lnMarketsAPI.lastError.c_str());
        }
        delay(2000);
        actionExecuted = true;
    }

    return actionExecuted;
}

void askClaude(const String& question) {
    lastUserMessage = question;
    currentState = STATE_PROCESSING;
    dialogueInterrupted = false;

    // Feature 1: LED orange fort pendant tout le dialogue
    rgbLed.setStatus(LED_DIALOGUE);

    // Feature 2: Afficher la face ₿ animée
    display.showFaceAnimated();

    // Feature 6b: Injecter la memoire semantique dans Claude
    claudeAPI.setSemanticContext(semanticMemory.getFactsForPrompt());

    if (millis() - lastDataRefresh > DATA_REFRESH_INTERVAL) {
        refreshBitcoinData();
    }

    // Mettre à jour le contexte mining si des mineurs sont configurés
    if (miningManager.getMinerCount() > 0) {
        if (miningManager.needsRefresh()) {
            miningManager.refreshAll();
        }
        claudeAPI.updateMiningContext(miningManager.formatMiningStatus());
    }

    // Phase 3: Injecter l'historique conversationnel
    claudeAPI.setConversationHistory(conversationMemory.getHistoryForPrompt());

    display.showThinking();
    Serial.println("Envoi a Claude (SSE streaming)...");

    // Phase 2b: SSE streaming — TTS phrase par phrase dès réception
    bool ttsPlayed = false;
    String response;
    bool ok = claudeAPI.sendMessageStreaming(question.c_str(), response,
        [&ttsPlayed](const String& sentence) {
            // Ne pas lire les lignes ACTION: à voix haute
            if (sentence.startsWith("ACTION:")) return;
            Serial.printf("SSE phrase: %s\n", sentence.c_str());
            uint8_t* buf = nullptr;
            size_t sz = 0;
            if (speakText(sentence.c_str(), &buf, &sz) && buf && sz > 0) {
                // Feature 2: calcul RMS pour lip-sync (512 premiers samples apres header WAV 44 bytes)
                if (sz > 44 + 512*2) {
                    const int16_t* samples = (const int16_t*)(buf + 44);
                    int32_t sumSq = 0;
                    for (int i = 0; i < 512; i++) sumSq += ((int32_t)samples[i] * samples[i]) >> 8;
                    float rmsF = sqrtf((float)sumSq / 512.0f);
                    uint8_t rms = (uint8_t)min(255.0f, rmsF);
                    display.updateFaceAmplitude(rms);
                }
                audioManager.playAudio(buf, sz);
                // Fermer la bouche apres lecture
                display.updateFaceAmplitude(0);
                free(buf);
                ttsPlayed = true;
            }
        });

    if (!ok) {
        Serial.println("SSE échoué — fallback non-streaming...");
        ok = claudeAPI.sendMessage(question.c_str(), response);
    }

    if (ok) {
        // Vérifier interruption touch
        if (touch.touched()) {
            Serial.println("Touch - retour menu");
            dialogueInterrupted = true;
            currentState = STATE_READY;
            display.showSatoshiReady();
            delay(200);
            return;
        }

        // Vérifier s'il y a une action à exécuter
        bool actionExecuted = executeClaudeAction(response);

        // Si action exécutée, vérifier touch avant de continuer
        if (actionExecuted && touch.touched()) {
            dialogueInterrupted = true;
            currentState = STATE_READY;
            display.showSatoshiReady();
            delay(200);
            return;
        }

        // Retirer la ligne ACTION de la réponse affichée
        String displayResponse = response;
        int actionIdx = displayResponse.indexOf("ACTION:");
        if (actionIdx >= 0) {
            int lineEnd = displayResponse.indexOf('\n', actionIdx);
            if (lineEnd >= 0) {
                displayResponse = displayResponse.substring(lineEnd + 1);
            } else {
                displayResponse = "";
            }
        }
        displayResponse.trim();

        lastResponse = displayResponse;
        Serial.println("\n--- Réponse SATOSHI ---");
        Serial.println(displayResponse);
        Serial.println("------------------------\n");

        // Retour LED IDLE apres dialogue
        rgbLed.setStatus(LED_IDLE);

        // Phase 3: Sauvegarder l'echange en memoire persistante
        conversationMemory.save(question, displayResponse);

        // Feature 6b: Extraire des faits semantiques (appel Claude Haiku asynchrone)
        semanticMemory.extractFromExchange(question, displayResponse,
                                            configManager.config.anthropic_key);

        display.showConversation(lastUserMessage.c_str(), lastResponse.c_str());

        // TTS déjà joué en streaming — fallback seulement si SSE a échoué
        if (!ttsPlayed && lastResponse.length() > 0) {
            bool touchedDuringTTS = speakTextSentences(lastResponse);
            if (touchedDuringTTS) {
                currentState = STATE_READY;
                display.showSatoshiReady();
                return;
            }
        }

        // Attendre touch ou timeout pour continuer dialogue
        Serial.println("\n*** Touchez pour finir, ou parlez... ***");
        display.showMessage("SATOSHI", "Touchez=fin\nParlez=continue");

        // Attendre 1.5 sec avec vérification touch
        if (delayWithTouchCheck(1500)) {
            // Touch détecté - fin dialogue
            currentState = STATE_READY;
            display.showSatoshiReady();
            return;
        }

        // Continuer le dialogue
        display.showMessage("SATOSHI", "Je t'écoute...");

        if (delayWithTouchCheck(300)) {
            currentState = STATE_READY;
            display.showSatoshiReady();
            return;
        }

        audioManager.playTestTone(880, 50);

        if (delayWithTouchCheck(100)) {
            currentState = STATE_READY;
            display.showSatoshiReady();
            return;
        }

        processVoiceCommand();
        return;

    } else {
        rgbLed.setStatus(LED_IDLE);
        Serial.println("Erreur Claude: " + claudeAPI.getLastError());
        display.showError(claudeAPI.getLastError().c_str());
        delay(3000);
    }

    currentState = STATE_READY;
}

void loop() {
    switch (currentState) {

        case STATE_SETUP_PORTAL:
            captivePortal.handleClient();

            if (captivePortal.isConfigurationComplete()) {
                Serial.println("Configuration terminée - redémarrage...");
                display.showMessage("OK!", "Redémarrage...");
                delay(2000);
                ESP.restart();
            }
            break;

        case STATE_CONNECTING:
            esp_task_wdt_reset();
            rgbLed.update();  // Anime LED bleue clignotante

            if (WiFi.status() == WL_CONNECTED) {
                String ip = WiFi.localIP().toString();
                Serial.printf("\nConnecte! IP: %s\n", ip.c_str());
                display.showConnected(ip.c_str());
                isFirstConnection = false;

                rgbLed.setStatus(LED_WIFI_CONNECTED);
                delay(400);

                // Initialiser les APIs
                claudeAPI.begin();
                bitcoinAPI.begin();
                whisperAPI.begin();
                miningManager.begin();

                // Démarrer l'audio I2S avec ES8311 codec EN PREMIER
                // (initialise Wire/I2C_NUM_0 pour ES8311 et touch)
                esp_task_wdt_reset();
                Serial.println("Démarrage Audio Manager (I2S + ES8311)...");
                if (!audioManager.begin()) {
                    Serial.println("ERREUR: Audio Manager init échoué!");
                } else {
                    Serial.println("Audio Manager OK");

                    // Mélodie de démarrage courte (volume 50%)
                    Serial.println("Mélodie de démarrage...");
                    audioManager.playTestTone(784, 100);   // G5 - note unique courte
                    Serial.println("Mélodie terminée");

                    Serial.println("\nUtilisez /record pour tester le microphone");
                    Serial.println("Puis /play pour rejouer l'enregistrement");
                }

                // Initialiser le tactile APRÈS audio (Wire déjà initialisé)
                touch.begin();

                // Scanner le bus I2C Wire pour trouver les devices
                Serial.println("Scan I2C Wire...");
                for (uint8_t addr = 1; addr < 127; addr++) {
                    Wire.beginTransmission(addr);
                    if (Wire.endTransmission() == 0) {
                        Serial.printf("  Device I2C trouvé à 0x%02X\n", addr);
                    }
                }

                // Initialiser le wake word detector
                if (useWakeWord) {
                    wakeWord.begin();
                }

                currentState = STATE_FETCHING_DATA;
            }
            else if (millis() - stateTimer > 500) {
                stateTimer = millis();
                wifiRetryCount++;
                Serial.print(".");

                if (wifiRetryCount >= MAX_WIFI_RETRIES) {
                    Serial.println("\nEchec connexion WiFi");
                    if (isFirstConnection) {
                        // Premiere connexion echouée → portail config
                        display.showError("WiFi non accessible");
                        delay(3000);
                        configManager.reset();
                        currentState = STATE_SETUP_PORTAL;
                        captivePortal.begin();
                    } else {
                        // Reconnexion échouée → on réessaie avec backoff
                        display.showError("WiFi perdu - retry...");
                        Serial.printf("Backoff %ds avant nouvelle tentative\n", wifiReconnectBackoffMs / 1000);
                        delay(wifiReconnectBackoffMs);
                        wifiReconnectBackoffMs = min(wifiReconnectBackoffMs * 2, 60000);  // max 60s
                        connectToWiFi();
                    }
                }
            }
            break;

        case STATE_FETCHING_DATA:
            esp_task_wdt_reset();
            refreshBitcoinData();
            esp_task_wdt_reset();

            // Phase 1: Initialiser NWC si configure
            if (nwcAPI.isConfigured()) {
                Serial.println("Initialisation NWC...");
                nwcAPI.begin();
            }

            // Phase 3: Initialiser la memoire conversationnelle (SPIFFS)
            conversationMemory.begin();

            // Fix 5: Initialiser le cache TTS SPIFFS
            ttsCache.begin();

            // Phase 4: Initialiser les alertes proactives
            alertManager.begin();

            // Feature 3: historique prix
            priceHistory.begin();

            // Feature 6b: memoire semantique
            semanticMemory.begin();

            // Feature 4: client Nostr
            nostrClient.begin();

            currentState = STATE_READY;
            rgbLed.setStatus(LED_IDLE);
            display.showSatoshiReady();

            Serial.println("\n========================================");
            Serial.println("SATOSHI est prêt!");
            Serial.printf("Bitcoin: %s | Bloc #%d\n",
                          bitcoinAPI.formatPrice("EUR").c_str(),
                          bitcoinAPI.getBlockHeight());
            if (useWakeWord) {
                Serial.println("Dites 'SATOSHI' pour parler");
            } else {
                Serial.println("Appuyez sur le bouton pour parler");
            }
            Serial.println("Tapez une question dans le terminal pour tester");
            Serial.println("========================================\n");

            // Message de bienvenue TTS (en français)
            {
                uint8_t* ttsBuffer = nullptr;
                size_t ttsSize = 0;
                Serial.println("TTS: Bonjour, je suis SATOSHI...");
                if (speakText("Bonjour! Je suis Satoshi, ton assistant Bitcoin. Dis mon nom pour me parler.", &ttsBuffer, &ttsSize)) {
                    audioManager.playAudio(ttsBuffer, ttsSize);
                    free(ttsBuffer);
                }
            }
            break;

        case STATE_READY:
            // Traiter les commandes série (test direct)
            processSerialCommand();

            // Gestion du clavier virtuel
            if (keyboard.isVisible()) {
                if (touch.touched()) {
                    int16_t tx, ty;
                    touch.getPoint(tx, ty);

                    // Traiter le toucher sur le clavier (retourne: -1=RETOUR, 0=rien, 1=OK)
                    int result = keyboard.handleTouch(tx, ty);

                    if (result == -1) {
                        // Bouton RETOUR appuyé - fermer le clavier
                        Serial.println("RETOUR appuyé - fermeture clavier");
                        keyboard.hide();
                        keyboard.clear();
                        display.showSatoshiReady();
                    }
                    else if (result == 1) {
                        // Entrée appuyée - envoyer la question
                        String question = keyboard.getText();
                        if (question.length() > 0) {
                            Serial.printf("Question clavier: %s\n", question.c_str());
                            keyboard.hide();

                            // Afficher la question
                            display.showMessage("VOUS", question.c_str());
                            delay(500);

                            // Envoyer a Claude
                            askClaude(question);

                            // Afficher la réponse
                            display.showResponse(lastResponse.c_str());

                            // Attendre toucher pour fermer
                            delay(500);
                            while (!touch.touched()) {
                                delay(50);
                            }
                        }

                        // Retour écran principal
                        keyboard.clear();
                        display.showSatoshiReady();
                    }

                    delay(150);  // Debounce clavier
                }
            } else {
                // Gestion des boutons tactiles (écran principal - mode PAYSAGE 320x240)
                // Boutons sur 2 lignes:
                // Ligne 1 (y=100-145): ECRIRE (x=10-155), INFO (x=165-310)
                // Ligne 2 (y=155-200): INVOICE (x=10-155), CONFIG (x=165-310)
                if (touch.touched()) {
                    int16_t tx, ty;
                    touch.getPoint(tx, ty);
                    Serial.printf("Touch: x=%d, y=%d\n", tx, ty);

                    // ── Feature 3: Swipe gauche (x<80) → Dashboard ──
                    if (tx < 80 && ty >= 0 && ty < 240) {
                        displayMode = DISPLAY_DASH;
                        showDashboardNow();
                        lastDashRefresh = millis();
                        delay(200);
                    }
                    // ── Feature 3: Swipe droit (x>240) → Face idle ──
                    else if (tx > 240 && ty >= 0 && ty < 240) {
                        displayMode = DISPLAY_FACE;
                        display.showFaceAnimated();
                        delay(200);
                    }
                    // ── Si en mode dashboard/face: tap central retour ──
                    else if (displayMode == DISPLAY_DASH || displayMode == DISPLAY_FACE) {
                        displayMode = DISPLAY_READY;
                        display.showSatoshiReady();
                        delay(200);
                    }
                    // Bouton ÉCRIRE: x=10-155, y=100-145
                    else if (tx >= 10 && tx <= 155 && ty >= 100 && ty <= 145) {
                        Serial.println("Bouton ÉCRIRE appuyé - ouverture clavier");
                        keyboard.clear();
                        keyboard.show();
                    }
                    // Bouton MINING: x=165-310, y=100-145
                    else if (tx >= 165 && tx <= 310 && ty >= 100 && ty <= 145) {
                        Serial.println("Bouton MINING appuyé!");
                        if (useWakeWord) {
                            wakeWord.pause();
                        }
                        handleMiningMenu();
                        display.showSatoshiReady();
                        if (useWakeWord) {
                            wakeWord.resume();
                        }
                    }
                    // Bouton INVOICE: x=10-155, y=155-200
                    else if (tx >= 10 && tx <= 155 && ty >= 155 && ty <= 200) {
                        Serial.println("Bouton INVOICE appuyé!");

                        // Créer une invoice de 21 sats
                        display.showMessage("INVOICE", "Création 21 sats...");

                        String bolt11;
                        bool invOk = false;
                        if (nwcAPI.isConfigured()) {
                            invOk = nwcAPI.makeInvoice(21, "SATOSHI 21 sats", bolt11);
                        }
                        if (invOk) {
                            Serial.println("Invoice créée: " + bolt11);
                            // Afficher le QR code et le BOLT11
                            display.showInvoice(bolt11.c_str(), 21);

                            // Attendre paiement ou toucher pour fermer
                            unsigned long startWait = millis();
                            while (millis() - startWait < 60000) {  // 60 sec timeout
                                if (touch.touched()) {
                                    delay(200);
                                    break;
                                }
                                delay(100);
                            }
                        } else {
                            display.showError("Erreur invoice");
                            delay(2000);
                        }

                        display.showSatoshiReady();
                    }
                    // Bouton PARLER: x=165-310, y=155-200 (remplace CONFIG)
                    else if (tx >= 165 && tx <= 310 && ty >= 155 && ty <= 200) {
                        Serial.println("Bouton PARLER appuyé - activation vocale directe");
                        if (useWakeWord) {
                            wakeWord.pause();
                        }
                        display.showMessage("SATOSHI", "Je vous écoute...");
                        delay(300);
                        processVoiceCommand();
                        display.showSatoshiReady();
                        if (useWakeWord) {
                            wakeWord.resume();
                        }
                    }

                    delay(200);  // Debounce
                }

                // Clignement aléatoire des yeux du masque
                if (millis() - lastBlinkTime > nextBlinkDelay) {
                    lastBlinkTime = millis();
                    // Prochain clignement dans 3 à 8 secondes
                    nextBlinkDelay = 3000 + random(5000);
                    // Clignement du masque mini (position: cx=50, cy=50, size=55)
                    guyFawkes.randomBlink(display.getGfx(), 50, 50, 55);
                }
            }

            // Mode Wake Word
            if (useWakeWord) {
                // Détection du wake word
                if (wakeWord.detect()) {
                    Serial.println("\n*** WAKE WORD DÉTECTÉ! ***");
                    wakeWord.pause();

                    // Afficher confirmation
                    display.showMessage("SATOSHI", "Oui?");
                    delay(300);

                    // Écouter la commande
                    processVoiceCommand();

                    // Reprendre l'écoute du wake word
                    display.showSatoshiReady();
                    wakeWord.resume();
                }

                // Afficher le niveau audio périodiquement
                if (millis() - lastLevelUpdate > 100) {
                    lastLevelUpdate = millis();
                    // Optionnel: afficher niveau audio sur l'ecran
                    // display.showVolumeLevel(wakeWord.getAudioLevel());
                }
            }

            // Bouton BOOT: appui court = parler, appui long (3s) = reset config
            if (digitalRead(BUTTON_PIN) == LOW && !buttonPressed) {
                buttonPressed = true;
                unsigned long pressStart = millis();
                delay(50);  // Debounce

                if (digitalRead(BUTTON_PIN) == LOW) {
                    // Attendre release ou long press
                    bool longPress = false;
                    while (digitalRead(BUTTON_PIN) == LOW) {
                        if (millis() - pressStart > 3000) {
                            // Long press détecté - reset config
                            longPress = true;
                            display.showMessage("RESET", "Config effacée...");
                            rgbLed.setRed(150);
                            delay(500);
                            configManager.reset();
                            rgbLed.off();
                            display.showMessage("OK", "Redémarrage...");
                            delay(1000);
                            ESP.restart();
                        }
                        // Afficher feedback visuel après 1.5s
                        if (millis() - pressStart > 1500 && millis() - pressStart < 1600) {
                            display.showMessage("BOOT", "Maintenir 3s\npour RESET");
                        }
                        delay(50);
                    }

                    // Appui court - activer commande vocale
                    if (!longPress) {
                        if (useWakeWord) {
                            wakeWord.pause();
                        }

                        display.showMessage("SATOSHI", "Je vous écoute...");
                        delay(300);
                        processVoiceCommand();

                        display.showSatoshiReady();
                        if (useWakeWord) {
                            wakeWord.resume();
                        }
                    }
                }
            }

            if (digitalRead(BUTTON_PIN) == HIGH) {
                buttonPressed = false;
            }

            // Vérifier la connexion WiFi (avec backoff)
            if (WiFi.status() != WL_CONNECTED) {
                unsigned long now = millis();
                if (now - lastWifiReconnectAttempt > (unsigned long)wifiReconnectBackoffMs) {
                    lastWifiReconnectAttempt = now;
                    Serial.println("WiFi deconnecte - tentative reconnexion...");
                    rgbLed.setStatus(LED_WIFI_CONNECTING);
                    if (useWakeWord) {
                        wakeWord.pause();
                    }
                    currentState = STATE_CONNECTING;
                    connectToWiFi();
                }
            }

            // Rafraîchir les données périodiquement
            if (millis() - lastDataRefresh > DATA_REFRESH_INTERVAL * 5) {
                bitcoinAPI.fetchPrice();
                bitcoinAPI.fetchFees();
                bitcoinAPI.fetchBlockHeight();
                String context = buildBitcoinContext();
                claudeAPI.updateBitcoinContext(context);
                lastDataRefresh = millis();
            }

            // Feature 5: Relay Nostr loop
            if (nostrRelay.isRunning()) {
                nostrRelay.loop();
            }

            // Feature 3: Dashboard refresh auto (toutes les 10s si en mode dash)
            if (displayMode == DISPLAY_DASH &&
                millis() - lastDashRefresh > DASH_REFRESH_MS) {
                lastDashRefresh = millis();
                showDashboardNow();
            }

            // Phase 4: Alertes proactives (prix, blocs, mineurs, paiements NWC)
            {
                String alertMsg;
                if (alertManager.checkAll(alertMsg) && alertMsg.length() > 0) {
                    Serial.println("ALERTE: " + alertMsg);
                    display.showMessage("SATOSHI", alertMsg.c_str());
                    rgbLed.setStatus(LED_ERROR);
                    // TTS de l'alerte phrase par phrase
                    speakTextSentences(alertMsg);
                    rgbLed.setStatus(LED_IDLE);
                    if (displayMode == DISPLAY_READY) display.showSatoshiReady();
                    else if (displayMode == DISPLAY_DASH) showDashboardNow();
                }
            }
            break;

        case STATE_WAKE_LISTENING:
        case STATE_COMMAND_LISTENING:
        case STATE_TRANSCRIBING:
        case STATE_PROCESSING:
        case STATE_SPEAKING:
            // Géré dans les fonctions respectives
            break;

        case STATE_ERROR:
            delay(100);
            break;

        default:
            break;
    }

    // Nourrir le watchdog + animer LED
    esp_task_wdt_reset();
    rgbLed.update();
    delay(10);
}

// Traitement des commandes série pour test direct
void processSerialCommand() {
    while (Serial.available()) {
        char c = Serial.read();
        if (c == '\n' || c == '\r') {
            if (serialBuffer.length() > 0) {
                Serial.println("\n>>> Commande série: " + serialBuffer);

                // Commandes spéciales de debug
                if (serialBuffer == "/mic" || serialBuffer == "/testmic") {
                    Serial.println("Test du micro GPIO2 (L420A7J1)...");
                    audioManager.testMicGPIO2();
                    display.showSatoshiReady();
                    serialBuffer = "";
                    return;
                }
                else if (serialBuffer == "/scanpdm") {
                    Serial.println("Scan des pins PDM...");
                    audioManager.scanPDMPins();
                    display.showSatoshiReady();
                    serialBuffer = "";
                    return;
                }
                else if (serialBuffer == "/scanamp") {
                    Serial.println("Scan des pins ampli...");
                    audioManager.scanI2SPins();
                    display.showSatoshiReady();
                    serialBuffer = "";
                    return;
                }
                else if (serialBuffer == "/testmicin" || serialBuffer == "/mic1" ||
                         serialBuffer == "/mic2" || serialBuffer == "/micboth") {
                    Serial.println("Commandes MIC non disponibles avec driver Freenove");
                    Serial.println("Utilisez /record pour tester le microphone");
                    serialBuffer = "";
                    return;
                }
                else if (serialBuffer == "/play") {
                    // Rejouer l'audio enregistré via le speaker
                    Serial.println("Lecture audio enregistré via speaker...");
                    audioManager.playRecordedAudio();
                    serialBuffer = "";
                    return;
                }
                else if (serialBuffer == "/record") {
                    // Enregistrer et afficher les statistiques détaillées
                    Serial.println("\n=== ENREGISTREMENT TEST (5 sec) ===");
                    Serial.println("Parlez pendant l'enregistrement...");
                    audioManager.startRecording();

                    uint8_t* buffer = audioManager.getRecordingBuffer();
                    size_t size = audioManager.getRecordingSize();
                    int16_t* samples = (int16_t*)buffer;
                    int numSamples = size / 2;

                    // Analyser le contenu
                    int32_t sum = 0;
                    int32_t sumAbs = 0;
                    int zeroCount = 0;
                    int silentCount = 0;  // samples < 100

                    for (int i = 0; i < numSamples; i++) {
                        sum += samples[i];
                        sumAbs += abs(samples[i]);
                        if (samples[i] == 0) zeroCount++;
                        if (abs(samples[i]) < 100) silentCount++;
                    }

                    Serial.printf("Samples: %d\n", numSamples);
                    Serial.printf("Moyenne: %d\n", (int)(sum / numSamples));
                    Serial.printf("Moyenne abs: %d\n", (int)(sumAbs / numSamples));
                    Serial.printf("Zeros: %d (%.1f%%)\n", zeroCount, 100.0f * zeroCount / numSamples);
                    Serial.printf("Silencieux (<100): %d (%.1f%%)\n", silentCount, 100.0f * silentCount / numSamples);

                    // Afficher les 50 premiers samples
                    Serial.println("\nPremiers 50 samples:");
                    for (int i = 0; i < 50 && i < numSamples; i++) {
                        Serial.printf("%6d ", samples[i]);
                        if ((i + 1) % 10 == 0) Serial.println();
                    }

                    // Afficher quelques samples au milieu (quand on parle)
                    int midStart = numSamples / 2 - 25;
                    Serial.printf("\nSamples milieu (%d-%d):\n", midStart, midStart + 50);
                    for (int i = midStart; i < midStart + 50 && i < numSamples; i++) {
                        Serial.printf("%6d ", samples[i]);
                        if ((i - midStart + 1) % 10 == 0) Serial.println();
                    }

                    Serial.println("\n=== FIN ENREGISTREMENT TEST ===\n");
                    serialBuffer = "";
                    return;
                }
                else if (serialBuffer == "/help") {
                    Serial.println("\n=== COMMANDES DISPONIBLES ===");
                    Serial.println("/mic       - Test micro GPIO2 (L420A7J1)");
                    Serial.println("/record    - Enregistrer et analyser audio");
                    Serial.println("/play      - Écouter l'audio enregistré via speaker");
                    Serial.println("/testmicin - Test entrées MIC ES8311");
                    Serial.println("/mic1      - Sélectionner MIC1 seul");
                    Serial.println("/mic2      - Sélectionner MIC2 seul");
                    Serial.println("/micboth   - Sélectionner MIC1+MIC2");
                    Serial.println("/scanpdm   - Scan complet pins PDM");
                    Serial.println("/scanamp   - Scan pins amplificateur");
                    Serial.println("/help      - Cette aide");
                    Serial.println("Autre      - Envoyer à Claude");
                    Serial.println("=============================\n");
                    serialBuffer = "";
                    return;
                }

                if (useWakeWord) {
                    wakeWord.pause();
                }

                // Envoyer directement a Claude (bypass Whisper)
                askClaude(serialBuffer);

                display.showSatoshiReady();
                if (useWakeWord) {
                    wakeWord.resume();
                }

                serialBuffer = "";
            }
        } else {
            serialBuffer += c;
        }
    }
}

// ============================================================
// Menu Mining - Gestion des mineurs Bitaxe
// ============================================================
void handleMiningMenu() {
    inMiningMenu = true;
    display.showMiningMenu();

    while (inMiningMenu) {
        if (touch.touched()) {
            int16_t tx, ty;
            touch.getPoint(tx, ty);
            Serial.printf("Mining touch: x=%d, y=%d\n", tx, ty);

            // Bouton STATS: x=10-155, y=50-90
            if (tx >= 10 && tx <= 155 && ty >= 50 && ty <= 90) {
                Serial.println("Mining: STATS");
                display.showMiningStats();

                // TTS dès l'affichage des stats
                if (miningManager.getMinerCount() > 0) {
                    MiningStats stats = miningManager.getAggregatedStats();
                    char ttsMsg[200];
                    snprintf(ttsMsg, sizeof(ttsMsg),
                        "Mining: %d mineurs en ligne. Hashrate total %s. Consommation %.1f watts. Température moyenne %.0f degrés.",
                        stats.onlineCount, miningManager.formatTotalHashrate().c_str(),
                        stats.totalPower, stats.avgTemp);

                    uint8_t* ttsBuffer = nullptr;
                    size_t ttsSize = 0;
                    if (speakText(ttsMsg, &ttsBuffer, &ttsSize)) {
                        audioManager.playAudio(ttsBuffer, ttsSize);
                        free(ttsBuffer);
                    }
                }

                // Attendre toucher pour fermer
                while (!touch.touched()) { delay(50); }
                delay(200);
                display.showMiningMenu();
            }
            // Bouton LISTE: x=165-310, y=50-90
            else if (tx >= 165 && tx <= 310 && ty >= 50 && ty <= 90) {
                Serial.println("Mining: LISTE");
                display.showMinersList();

                // Attendre toucher pour fermer
                while (!touch.touched()) { delay(50); }
                delay(200);
                display.showMiningMenu();
            }
            // Bouton AJOUTER: x=10-155, y=100-140
            else if (tx >= 10 && tx <= 155 && ty >= 100 && ty <= 140) {
                Serial.println("Mining: AJOUTER");

                // Afficher l'écran d'ajout et le clavier
                display.showAddMinerKeyboard();
                delay(300);

                keyboard.clear();
                keyboard.show();

                // Attendre l'entrée de l'IP
                bool done = false;
                while (!done) {
                    if (touch.touched()) {
                        int16_t kx, ky;
                        touch.getPoint(kx, ky);

                        int result = keyboard.handleTouch(kx, ky);

                        if (result == -1) {
                            // RETOUR
                            done = true;
                            keyboard.hide();
                            keyboard.clear();
                        }
                        else if (result == 1) {
                            // OK - ajouter le mineur
                            String ip = keyboard.getText();
                            if (ip.length() > 0) {
                                display.showMessage("MINING", "Connexion...");
                                keyboard.hide();

                                if (miningManager.addMiner(ip.c_str())) {
                                    display.showMessage("OK!", "Mineur ajouté!");
                                    delay(1500);
                                } else {
                                    display.showError("Erreur connexion");
                                    delay(2000);
                                }
                            }
                            done = true;
                            keyboard.clear();
                        }

                        delay(150);
                    }
                    delay(20);
                }

                display.showMiningMenu();
            }
            // Bouton REFRESH: x=165-310, y=100-140
            else if (tx >= 165 && tx <= 310 && ty >= 100 && ty <= 140) {
                Serial.println("Mining: REFRESH");
                display.showMessage("MINING", "Rafraîchissement...");

                miningManager.refreshAll();

                display.showMessage("OK!", "Données mises à jour");
                delay(1000);
                display.showMiningMenu();
            }
            // Bouton RETOUR: x=10-310, y=150-190
            else if (tx >= 10 && tx <= 310 && ty >= 150 && ty <= 190) {
                Serial.println("Mining: RETOUR");
                inMiningMenu = false;
            }

            delay(200);  // Debounce
        }

        delay(20);
    }
}
