// tts_cache.h - Cache TTS sur SPIFFS
// SHA256 du texte → /tts/{hash8}.wav
// Evite de rappeler l'API TTS pour les phrases répétées (prix, confirmations, etc.)
#ifndef TTS_CACHE_H
#define TTS_CACHE_H

#include <Arduino.h>
#include <SPIFFS.h>
#include "mbedtls/sha256.h"

// Limite cache : 50 fichiers max (nettoyage FIFO sur débordement)
#define TTS_CACHE_MAX_FILES 50
#define TTS_CACHE_DIR "/tts"

class TTSCache {
public:
    // Initialiser SPIFFS et créer le répertoire cache
    // Appeler après SPIFFS.begin(true)
    bool begin();

    // Chercher une phrase en cache
    // Retourne true et remplit outBuffer/outSize si trouvé (outBuffer doit être free()'d)
    bool get(const char* text, uint8_t** outBuffer, size_t* outSize);

    // Sauvegarder une réponse TTS en cache
    bool put(const char* text, const uint8_t* wavData, size_t wavSize);

    // Vider tout le cache
    void clear();

    // Nombre de fichiers en cache
    int count();

private:
    // SHA256 du texte → 8 premiers hex chars → clé de fichier
    void hashText(const char* text, char* outHex9);  // 8 chars + null

    // Chemin complet du fichier cache
    void cachePath(const char* text, char* outPath, size_t pathLen);

    // Supprimer le fichier le plus ancien si cache plein
    void evictOldest();

    bool initialized = false;
};

extern TTSCache ttsCache;

#endif
