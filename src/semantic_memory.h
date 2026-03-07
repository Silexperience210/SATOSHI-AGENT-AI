// semantic_memory.h - Memoire semantique persistante (faits sur l'utilisateur)
#ifndef SEMANTIC_MEMORY_H
#define SEMANTIC_MEMORY_H

#include <Arduino.h>
#include <SPIFFS.h>

#define SEMANTIC_MEMORY_MAX_FACTS 30
#define SEMANTIC_MEMORY_FACT_LEN  120
#define SEMANTIC_MEMORY_FILE      "/satoshi_facts.json"

class SemanticMemory {
public:
    SemanticMemory();

    bool begin();
    void clear();

    // Ajoute un fait (LRU: evince le plus ancien si plein)
    void addFact(const String& fact);

    // Retourne une chaine multi-lignes: "- fait1\n- fait2\n..."
    String getFactsForPrompt() const;

    int count() const { return _count; }

    // Extrait des faits depuis un echange via Claude API (appel mini-prompt)
    // Appel synchrone court (max_tokens=50)
    void extractFromExchange(const String& question, const String& response,
                             const char* anthropicKey);

private:
    struct Fact {
        char text[SEMANTIC_MEMORY_FACT_LEN];
        unsigned long ts;
    };
    Fact _facts[SEMANTIC_MEMORY_MAX_FACTS];
    int  _count;

    void save();
    void load();
};

extern SemanticMemory semanticMemory;

#endif
