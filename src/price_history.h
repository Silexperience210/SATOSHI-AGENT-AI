// price_history.h - Ring buffer 60 points pour sparkline BTC
#ifndef PRICE_HISTORY_H
#define PRICE_HISTORY_H

#include <Arduino.h>
#include <SPIFFS.h>

#define PRICE_HISTORY_SIZE 60
#define PRICE_HISTORY_FILE "/price_hist.bin"

class PriceHistory {
public:
    PriceHistory();

    bool begin();                    // Init SPIFFS + charger
    void push(float price);          // Ajouter un prix (pousse les anciens)
    float get(int i) const;          // Lire index 0=le plus ancien, size-1=le plus recent
    int size() const { return count; }
    float getMin() const;
    float getMax() const;
    void save();                     // Sauvegarder dans SPIFFS

private:
    float data[PRICE_HISTORY_SIZE];
    int head;   // Index du prochain slot à ecrire (ring buffer)
    int count;  // Nombre d'elements valides
    void load();
};

extern PriceHistory priceHistory;

#endif
