// price_history.cpp - Ring buffer pour sparkline prix BTC
#include "price_history.h"

PriceHistory priceHistory;

PriceHistory::PriceHistory() : head(0), count(0) {
    memset(data, 0, sizeof(data));
}

bool PriceHistory::begin() {
    if (!SPIFFS.begin(true)) {
        Serial.println("PriceHistory: SPIFFS non disponible");
        return false;
    }
    load();
    return true;
}

void PriceHistory::push(float price) {
    if (price <= 0) return;
    data[head] = price;
    head = (head + 1) % PRICE_HISTORY_SIZE;
    if (count < PRICE_HISTORY_SIZE) count++;
}

// index 0 = le plus ancien, size-1 = le plus recent
float PriceHistory::get(int i) const {
    if (count == 0 || i < 0 || i >= count) return 0;
    if (count < PRICE_HISTORY_SIZE) {
        return data[i];
    }
    // Buffer plein: head pointe sur le plus ancien
    return data[(head + i) % PRICE_HISTORY_SIZE];
}

float PriceHistory::getMin() const {
    if (count == 0) return 0;
    float m = get(0);
    for (int i = 1; i < count; i++) {
        float v = get(i);
        if (v > 0 && v < m) m = v;
    }
    return m;
}

float PriceHistory::getMax() const {
    if (count == 0) return 0;
    float m = get(0);
    for (int i = 1; i < count; i++) {
        float v = get(i);
        if (v > m) m = v;
    }
    return m;
}

void PriceHistory::save() {
    File f = SPIFFS.open(PRICE_HISTORY_FILE, "w");
    if (!f) return;
    f.write((uint8_t*)&head, sizeof(head));
    f.write((uint8_t*)&count, sizeof(count));
    f.write((uint8_t*)data, sizeof(data));
    f.close();
}

void PriceHistory::load() {
    if (!SPIFFS.exists(PRICE_HISTORY_FILE)) return;
    File f = SPIFFS.open(PRICE_HISTORY_FILE, "r");
    if (!f) return;
    f.read((uint8_t*)&head, sizeof(head));
    f.read((uint8_t*)&count, sizeof(count));
    f.read((uint8_t*)data, sizeof(data));
    f.close();
    // Validation simple
    if (count < 0 || count > PRICE_HISTORY_SIZE) { count = 0; head = 0; }
    if (head < 0 || head >= PRICE_HISTORY_SIZE) head = 0;
    Serial.printf("PriceHistory: %d points charges\n", count);
}
