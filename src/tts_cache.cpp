// tts_cache.cpp - Cache TTS SPIFFS
#include "tts_cache.h"
#include <FS.h>

TTSCache ttsCache;

// ----------------------------------------------------------------
bool TTSCache::begin() {
    if (!SPIFFS.begin(true)) {
        Serial.println("TTS Cache: SPIFFS init echoue");
        return false;
    }
    if (!SPIFFS.exists(TTS_CACHE_DIR)) {
        // SPIFFS ne supporte pas les vrais répertoires, on simule via préfixe
        // Rien à créer explicitement
    }
    initialized = true;
    Serial.printf("TTS Cache: pret (%d fichiers)\n", count());
    return true;
}

// ----------------------------------------------------------------
void TTSCache::hashText(const char* text, char* outHex9) {
    uint8_t sha[32];
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);  // 0 = SHA256 (pas SHA224)
    mbedtls_sha256_update(&ctx, (const unsigned char*)text, strlen(text));
    mbedtls_sha256_finish(&ctx, sha);
    mbedtls_sha256_free(&ctx);

    // 4 premiers octets → 8 hex chars
    snprintf(outHex9, 9, "%02x%02x%02x%02x", sha[0], sha[1], sha[2], sha[3]);
}

// ----------------------------------------------------------------
void TTSCache::cachePath(const char* text, char* outPath, size_t pathLen) {
    char hex[9];
    hashText(text, hex);
    snprintf(outPath, pathLen, "%s/%s.wav", TTS_CACHE_DIR, hex);
}

// ----------------------------------------------------------------
bool TTSCache::get(const char* text, uint8_t** outBuffer, size_t* outSize) {
    if (!initialized) return false;

    char path[64];
    cachePath(text, path, sizeof(path));

    if (!SPIFFS.exists(path)) return false;

    File f = SPIFFS.open(path, "r");
    if (!f) return false;

    size_t sz = f.size();
    if (sz == 0) { f.close(); return false; }

    uint8_t* buf = (uint8_t*)malloc(sz);
    if (!buf) { f.close(); return false; }

    size_t rd = f.read(buf, sz);
    f.close();

    if (rd != sz) {
        free(buf);
        return false;
    }

    *outBuffer = buf;
    *outSize = sz;
    Serial.printf("TTS Cache HIT: %s (%d bytes)\n", path, sz);
    return true;
}

// ----------------------------------------------------------------
bool TTSCache::put(const char* text, const uint8_t* wavData, size_t wavSize) {
    if (!initialized || !wavData || wavSize == 0) return false;

    // Eviction si cache plein
    if (count() >= TTS_CACHE_MAX_FILES) {
        evictOldest();
    }

    char path[64];
    cachePath(text, path, sizeof(path));

    File f = SPIFFS.open(path, "w");
    if (!f) {
        Serial.printf("TTS Cache: impossible d'ouvrir %s en ecriture\n", path);
        return false;
    }

    size_t written = f.write(wavData, wavSize);
    f.close();

    if (written != wavSize) {
        SPIFFS.remove(path);
        Serial.println("TTS Cache: ecriture incomplete, fichier supprime");
        return false;
    }

    Serial.printf("TTS Cache SAVE: %s (%d bytes)\n", path, wavSize);
    return true;
}

// ----------------------------------------------------------------
void TTSCache::clear() {
    if (!initialized) return;

    File root = SPIFFS.open("/");
    if (!root || !root.isDirectory()) return;

    File f = root.openNextFile();
    while (f) {
        String name = f.name();
        f.close();
        if (name.startsWith("/tts/") && name.endsWith(".wav")) {
            SPIFFS.remove(name);
        }
        f = root.openNextFile();
    }
    Serial.println("TTS Cache: vide");
}

// ----------------------------------------------------------------
int TTSCache::count() {
    if (!initialized) return 0;
    int n = 0;
    File root = SPIFFS.open("/");
    if (!root || !root.isDirectory()) return 0;
    File f = root.openNextFile();
    while (f) {
        String name = f.name();
        f.close();
        if (name.startsWith("/tts/") && name.endsWith(".wav")) n++;
        f = root.openNextFile();
    }
    return n;
}

// ----------------------------------------------------------------
void TTSCache::evictOldest() {
    // Supprimer le premier fichier .wav trouvé (SPIFFS FIFO approximatif)
    File root = SPIFFS.open("/");
    if (!root || !root.isDirectory()) return;
    File f = root.openNextFile();
    while (f) {
        String name = f.name();
        f.close();
        if (name.startsWith("/tts/") && name.endsWith(".wav")) {
            SPIFFS.remove(name);
            Serial.printf("TTS Cache EVICT: %s\n", name.c_str());
            return;
        }
        f = root.openNextFile();
    }
}
