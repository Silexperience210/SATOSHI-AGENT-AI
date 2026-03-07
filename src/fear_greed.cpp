// fear_greed.cpp - Fear & Greed Index (api.alternative.me)
#include "fear_greed.h"
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>

FearGreedAPI fearGreedAPI;

FearGreedAPI::FearGreedAPI() : value(-1), classification("") {}

bool FearGreedAPI::fetch() {
    HTTPClient http;
    // L'API est disponible en HTTPS
    WiFiClientSecure client;
    client.setInsecure();

    if (!http.begin(client, "https://api.alternative.me/fng/?limit=1")) {
        Serial.println("FearGreed: connexion echouee");
        return false;
    }
    http.setTimeout(8000);
    int code = http.GET();
    if (code != 200) {
        Serial.printf("FearGreed: HTTP %d\n", code);
        http.end();
        return false;
    }

    String body = http.getString();
    http.end();

    // {"name":"...","data":[{"value":"65","value_classification":"Greed",...}],...}
    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok) {
        Serial.println("FearGreed: JSON erreur");
        return false;
    }

    JsonArray data = doc["data"].as<JsonArray>();
    if (data.isNull() || data.size() == 0) {
        Serial.println("FearGreed: data vide");
        return false;
    }

    value = data[0]["value"].as<String>().toInt();
    classification = data[0]["value_classification"].as<String>();

    Serial.printf("FearGreed: %d (%s)\n", value, classification.c_str());
    return true;
}

String FearGreedAPI::formatForContext() const {
    if (value < 0) return "";
    char buf[64];
    snprintf(buf, sizeof(buf), "SENTIMENT MARCHE: %s (%d/100)",
             classification.c_str(), value);
    return String(buf);
}

uint16_t FearGreedAPI::getColor() const {
    if (value < 0) return 0x7BEF;  // gris
    // 0=rouge, 50=jaune, 100=vert (RGB565)
    if (value < 25) return 0xF800;  // Rouge (Extreme Fear)
    if (value < 45) return 0xFB60;  // Orange (Fear)
    if (value < 55) return 0xFFE0;  // Jaune (Neutral)
    if (value < 75) return 0x87E0;  // Vert clair (Greed)
    return 0x07E0;                   // Vert vif (Extreme Greed)
}
