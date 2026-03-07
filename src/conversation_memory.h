// conversation_memory.h - Memoire conversationnelle persistante sur SPIFFS
// Stocke les 5 derniers echanges user/SATOSHI en JSON
#ifndef CONVERSATION_MEMORY_H
#define CONVERSATION_MEMORY_H

#include <Arduino.h>
#include <SPIFFS.h>
#include <ArduinoJson.h>

#define MEMORY_MAX_EXCHANGES 5
#define MEMORY_FILE "/satoshi_memory.json"

struct Exchange {
    String user;
    String satoshi;
};

class ConversationMemory {
public:
    ConversationMemory();

    bool begin();

    // Ajouter un echange (LRU: supprime le plus ancien si > 5)
    void save(const String& userMsg, const String& satoshiMsg);

    // Obtenir l'historique formate pour le system prompt Claude
    String getHistoryForPrompt() const;

    // Nombre d'echanges stockes
    int count() const { return numExchanges; }

    // Vider la memoire
    void clear();

private:
    Exchange exchanges[MEMORY_MAX_EXCHANGES];
    int numExchanges;
    bool spiffsOk;

    void load();
    void persist();
};

extern ConversationMemory conversationMemory;

#endif
