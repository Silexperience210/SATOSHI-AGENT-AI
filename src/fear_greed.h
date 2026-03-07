// fear_greed.h - Fear & Greed Index via api.alternative.me
#ifndef FEAR_GREED_H
#define FEAR_GREED_H

#include <Arduino.h>

class FearGreedAPI {
public:
    FearGreedAPI();

    // Fetch depuis https://api.alternative.me/fng/?limit=1
    bool fetch();

    // Retourne 0-100, ou -1 si jamais fetche
    int getValue() const { return value; }

    // "Extreme Fear", "Fear", "Neutral", "Greed", "Extreme Greed"
    String getClassification() const { return classification; }

    // Formatte pour le context Claude: "SENTIMENT MARCHE: Greed (65/100)"
    String formatForContext() const;

    // Couleur RGB565 basee sur la valeur (rouge->vert)
    uint16_t getColor() const;

    bool isValid() const { return value >= 0; }

private:
    int value;
    String classification;
};

extern FearGreedAPI fearGreedAPI;

#endif
