// semantic_memory.cpp - Memoire semantique persistante (SPIFFS JSON)
#include "semantic_memory.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

SemanticMemory semanticMemory;

SemanticMemory::SemanticMemory() : _count(0) {
    memset(_facts, 0, sizeof(_facts));
}

bool SemanticMemory::begin() {
    if (!SPIFFS.begin(true)) {
        Serial.println("SemanticMemory: SPIFFS non disponible");
        return false;
    }
    load();
    Serial.printf("SemanticMemory: %d faits charges\n", _count);
    return true;
}

void SemanticMemory::clear() {
    _count = 0;
    memset(_facts, 0, sizeof(_facts));
    if (SPIFFS.exists(SEMANTIC_MEMORY_FILE)) {
        SPIFFS.remove(SEMANTIC_MEMORY_FILE);
    }
}

void SemanticMemory::addFact(const String& fact) {
    if (fact.length() == 0 || fact.length() >= SEMANTIC_MEMORY_FACT_LEN) return;

    // Verifier doublons (simple comparaison)
    for (int i = 0; i < _count; i++) {
        if (String(_facts[i].text).equalsIgnoreCase(fact)) return;
    }

    if (_count < SEMANTIC_MEMORY_MAX_FACTS) {
        strncpy(_facts[_count].text, fact.c_str(), SEMANTIC_MEMORY_FACT_LEN - 1);
        _facts[_count].ts = millis();
        _count++;
    } else {
        // LRU: decaler tous vers l'avant, ecrire en dernier
        for (int i = 0; i < SEMANTIC_MEMORY_MAX_FACTS - 1; i++) {
            _facts[i] = _facts[i + 1];
        }
        strncpy(_facts[SEMANTIC_MEMORY_MAX_FACTS - 1].text, fact.c_str(),
                SEMANTIC_MEMORY_FACT_LEN - 1);
        _facts[SEMANTIC_MEMORY_MAX_FACTS - 1].ts = millis();
    }
    save();
}

String SemanticMemory::getFactsForPrompt() const {
    if (_count == 0) return "";
    String out = "\nFAITS CONNUS SUR L'UTILISATEUR:\n";
    for (int i = 0; i < _count; i++) {
        out += "- ";
        out += _facts[i].text;
        out += "\n";
    }
    return out;
}

void SemanticMemory::save() {
    File f = SPIFFS.open(SEMANTIC_MEMORY_FILE, "w");
    if (!f) return;

    JsonDocument doc;
    JsonArray arr = doc["facts"].to<JsonArray>();
    for (int i = 0; i < _count; i++) {
        arr.add(_facts[i].text);
    }
    serializeJson(doc, f);
    f.close();
}

void SemanticMemory::load() {
    if (!SPIFFS.exists(SEMANTIC_MEMORY_FILE)) return;
    File f = SPIFFS.open(SEMANTIC_MEMORY_FILE, "r");
    if (!f) return;

    JsonDocument doc;
    if (deserializeJson(doc, f) != DeserializationError::Ok) {
        f.close();
        return;
    }
    f.close();

    JsonArray arr = doc["facts"].as<JsonArray>();
    _count = 0;
    for (JsonVariant v : arr) {
        if (_count >= SEMANTIC_MEMORY_MAX_FACTS) break;
        String s = v.as<String>();
        strncpy(_facts[_count].text, s.c_str(), SEMANTIC_MEMORY_FACT_LEN - 1);
        _facts[_count].ts = 0;
        _count++;
    }
}

void SemanticMemory::extractFromExchange(const String& question,
                                          const String& response,
                                          const char* anthropicKey) {
    if (!anthropicKey || strlen(anthropicKey) == 0) return;
    if (question.length() == 0 || response.length() == 0) return;

    // Construire mini-prompt d'extraction de faits
    String systemPrompt = "Tu es un extracteur de faits. "
        "Analyse l'echange et extrait 0 a 2 faits DURABLES et IMPORTANTS sur l'utilisateur. "
        "Reponds UNIQUEMENT en JSON valide: [{\"fait\":\"...\"}] ou []. "
        "Exemple valide: [{\"fait\":\"Possede 3 Bitaxe Gamma\"},{\"fait\":\"Prefere sats\"}]";

    String userContent = "Q: " + question.substring(0, 200) +
                         "\nR: " + response.substring(0, 200);

    JsonDocument reqDoc;
    reqDoc["model"] = "claude-haiku-4-5-20251001";
    reqDoc["max_tokens"] = 80;
    reqDoc["system"] = systemPrompt;
    JsonArray msgs = reqDoc["messages"].to<JsonArray>();
    JsonObject msg = msgs.add<JsonObject>();
    msg["role"] = "user";
    msg["content"] = userContent;

    String body;
    serializeJson(reqDoc, body);

    WiFiClientSecure client;
    client.setInsecure();
    HTTPClient https;
    https.setTimeout(8000);

    if (!https.begin(client, "https://api.anthropic.com/v1/messages")) return;
    https.addHeader("Content-Type", "application/json");
    https.addHeader("x-api-key", anthropicKey);
    https.addHeader("anthropic-version", "2023-06-01");

    int code = https.POST(body);
    if (code != 200) {
        https.end();
        return;
    }

    String resp = https.getString();
    https.end();

    // Extraire le texte de la reponse Claude
    JsonDocument respDoc;
    if (deserializeJson(respDoc, resp) != DeserializationError::Ok) return;

    String text = respDoc["content"][0]["text"].as<String>();
    if (text.length() == 0) return;

    // Parser le JSON retourne par Claude
    // Trouver le tableau JSON dans la reponse
    int arrStart = text.indexOf('[');
    int arrEnd = text.lastIndexOf(']');
    if (arrStart < 0 || arrEnd < arrStart) return;

    String jsonStr = text.substring(arrStart, arrEnd + 1);
    JsonDocument factsDoc;
    if (deserializeJson(factsDoc, jsonStr) != DeserializationError::Ok) return;

    JsonArray factsArr = factsDoc.as<JsonArray>();
    for (JsonVariant v : factsArr) {
        String fait = v["fait"].as<String>();
        if (fait.length() > 2 && fait.length() < SEMANTIC_MEMORY_FACT_LEN) {
            Serial.printf("SemanticMemory: +fait [%s]\n", fait.c_str());
            addFact(fait);
        }
    }
}
