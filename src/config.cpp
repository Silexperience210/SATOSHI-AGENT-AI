// config.cpp - Implementation configuration SATOSHI AGENT AI
#include "config.h"

ConfigManager configManager;

// Cle Google TTS par defaut (Vertex AI) - SUPPRIMEE pour securite
#define DEFAULT_GOOGLE_TTS_KEY ""

void ConfigManager::begin() {
    prefs.begin("satoshi", false);

    // Charger depuis la memoire flash (NVS)
    String ssid = prefs.getString("wifi_ssid", "");
    String pass = prefs.getString("wifi_pass", "");
    String anthropic = prefs.getString("anthropic", "");
    String groq = prefs.getString("groq", "");
    String googleTts = prefs.getString("google_tts", DEFAULT_GOOGLE_TTS_KEY);
    String lnHost = prefs.getString("lnbits_host", "");
    String lnInv = prefs.getString("lnbits_inv", "");
    String lnAdm = prefs.getString("lnbits_adm", "");
    String braiins = prefs.getString("braiins", "");
    String nwcStr = prefs.getString("nwc_string", "");
    String nostrPrivkey = prefs.getString("nostr_privkey", "");
    String nostrRelay   = prefs.getString("nostr_relay", "wss://relay.damus.io");
    String lnmToken     = prefs.getString("lnm_token", "");
    float priceHigh = prefs.getFloat("price_hi", 0.0f);
    float priceLow  = prefs.getFloat("price_lo", 0.0f);
    uint8_t ttsProvider = prefs.getUChar("tts_provider", TTS_PROVIDER_GROQ);

    strncpy(config.wifi_ssid, ssid.c_str(), 63);
    strncpy(config.wifi_password, pass.c_str(), 63);
    strncpy(config.anthropic_key, anthropic.c_str(), 127);
    strncpy(config.groq_key, groq.c_str(), 127);
    strncpy(config.google_tts_key, googleTts.c_str(), 127);
    strncpy(config.lnbits_host, lnHost.c_str(), 127);
    strncpy(config.lnbits_invoice_key, lnInv.c_str(), 127);
    strncpy(config.lnbits_admin_key, lnAdm.c_str(), 127);
    strncpy(config.braiins_token, braiins.c_str(), 127);
    strncpy(config.nwc_string, nwcStr.c_str(), 511);
    strncpy(config.nostr_privkey, nostrPrivkey.c_str(), 63);
    strncpy(config.nostr_relay, nostrRelay.c_str(), 127);
    strncpy(config.lnm_token, lnmToken.c_str(), 511);
    config.price_alert_high = priceHigh;
    config.price_alert_low  = priceLow;
    config.tts_provider = ttsProvider;
    config.configured = prefs.getBool("configured", false);

    Serial.println("Configuration chargee depuis NVS");
    Serial.printf("WiFi SSID: %s\n", config.wifi_ssid[0] ? config.wifi_ssid : "(vide)");
    Serial.printf("TTS Provider: %s\n", ttsProvider == TTS_PROVIDER_GOOGLE ? "Google" : "Groq");
    Serial.printf("Configured: %s\n", config.configured ? "oui" : "non");
    // Ne jamais afficher les cles API en clair
    Serial.printf("Anthropic key: %s\n", strlen(config.anthropic_key) > 4 ? "[defini]" : "(vide)");
    Serial.printf("Groq key: %s\n", strlen(config.groq_key) > 4 ? "[defini]" : "(vide)");
    Serial.printf("NWC: %s\n", strlen(config.nwc_string) > 10 ? "[configure]" : "(non configure)");
    Serial.printf("LNbits host: %s\n", config.lnbits_host[0] ? config.lnbits_host : "(vide)");
}

void ConfigManager::save() {
    prefs.putString("wifi_ssid", config.wifi_ssid);
    prefs.putString("wifi_pass", config.wifi_password);
    prefs.putString("anthropic", config.anthropic_key);
    prefs.putString("groq", config.groq_key);
    prefs.putString("google_tts", config.google_tts_key);
    prefs.putString("lnbits_host", config.lnbits_host);
    prefs.putString("lnbits_inv", config.lnbits_invoice_key);
    prefs.putString("lnbits_adm", config.lnbits_admin_key);
    prefs.putString("braiins", config.braiins_token);
    prefs.putString("nwc_string", config.nwc_string);
    prefs.putString("nostr_privkey", config.nostr_privkey);
    prefs.putString("nostr_relay", config.nostr_relay);
    prefs.putString("lnm_token", config.lnm_token);
    prefs.putFloat("price_hi", config.price_alert_high);
    prefs.putFloat("price_lo", config.price_alert_low);
    prefs.putUChar("tts_provider", config.tts_provider);
    prefs.putBool("configured", true);
    config.configured = true;

    Serial.println("Configuration sauvegardee");
}

void ConfigManager::reset() {
    prefs.clear();
    memset(&config, 0, sizeof(config));
    config.configured = false;
    Serial.println("Configuration reinitalisee");
}

bool ConfigManager::isConfigured() {
    return config.configured &&
           strlen(config.wifi_ssid) > 0 &&
           strlen(config.anthropic_key) > 0;
}
