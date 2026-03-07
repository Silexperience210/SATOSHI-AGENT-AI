// conversation_memory.cpp - Memoire conversationnelle SPIFFS
#include "conversation_memory.h"

ConversationMemory conversationMemory;

ConversationMemory::ConversationMemory() {
    numExchanges = 0;
    spiffsOk = false;
}

bool ConversationMemory::begin() {
    if (!SPIFFS.begin(true)) {  // true = formater si echec
        Serial.println("ConvMemory: Echec SPIFFS");
        spiffsOk = false;
        return false;
    }
    spiffsOk = true;
    Serial.println("ConvMemory: SPIFFS OK");
    load();
    return true;
}

void ConversationMemory::load() {
    numExchanges = 0;
    if (!spiffsOk) return;

    if (!SPIFFS.exists(MEMORY_FILE)) {
        Serial.println("ConvMemory: pas de fichier memoire (premier demarrage)");
        return;
    }

    File f = SPIFFS.open(MEMORY_FILE, "r");
    if (!f) {
        Serial.println("ConvMemory: impossible d'ouvrir le fichier");
        return;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, f);
    f.close();

    if (err) {
        Serial.println("ConvMemory: JSON invalide, on efface");
        SPIFFS.remove(MEMORY_FILE);
        return;
    }

    JsonArray arr = doc["exchanges"].as<JsonArray>();
    for (JsonObject ex : arr) {
        if (numExchanges >= MEMORY_MAX_EXCHANGES) break;
        exchanges[numExchanges].user    = ex["user"].as<String>();
        exchanges[numExchanges].satoshi = ex["satoshi"].as<String>();
        numExchanges++;
    }

    Serial.printf("ConvMemory: %d echanges charges\n", numExchanges);
}

void ConversationMemory::persist() {
    if (!spiffsOk) return;

    File f = SPIFFS.open(MEMORY_FILE, "w");
    if (!f) {
        Serial.println("ConvMemory: impossible d'ecrire");
        return;
    }

    JsonDocument doc;
    JsonArray arr = doc["exchanges"].to<JsonArray>();

    for (int i = 0; i < numExchanges; i++) {
        JsonObject ex = arr.add<JsonObject>();
        ex["user"]    = exchanges[i].user;
        ex["satoshi"] = exchanges[i].satoshi;
    }

    serializeJson(doc, f);
    f.close();
    Serial.printf("ConvMemory: %d echanges sauvegardes\n", numExchanges);
}

void ConversationMemory::save(const String& userMsg, const String& satoshiMsg) {
    // Tronquer a 200 chars pour economiser la memoire flash
    String u = userMsg.substring(0, min((int)userMsg.length(), 200));
    String s = satoshiMsg.substring(0, min((int)satoshiMsg.length(), 200));

    if (numExchanges >= MEMORY_MAX_EXCHANGES) {
        // Decaler: supprimer le plus ancien (index 0)
        for (int i = 0; i < MEMORY_MAX_EXCHANGES - 1; i++) {
            exchanges[i] = exchanges[i + 1];
        }
        numExchanges = MEMORY_MAX_EXCHANGES - 1;
    }

    exchanges[numExchanges].user    = u;
    exchanges[numExchanges].satoshi = s;
    numExchanges++;

    persist();
}

String ConversationMemory::getHistoryForPrompt() const {
    if (numExchanges == 0) return "";

    String history = "\nHISTORIQUE (derniers echanges):\n";
    for (int i = 0; i < numExchanges; i++) {
        history += "User: " + exchanges[i].user + "\n";
        history += "SATOSHI: " + exchanges[i].satoshi + "\n";
    }
    history += "\n";
    return history;
}

void ConversationMemory::clear() {
    numExchanges = 0;
    if (spiffsOk && SPIFFS.exists(MEMORY_FILE)) {
        SPIFFS.remove(MEMORY_FILE);
    }
    Serial.println("ConvMemory: memoire effacee");
}
