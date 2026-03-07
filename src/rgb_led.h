// rgb_led.h - Gestion LED RGB WS2812 pour Freenove ESP32-S3
#ifndef RGB_LED_H
#define RGB_LED_H

#include <Arduino.h>

// Etats LED pour signalisation visuelle
enum LedStatus {
    LED_OFF,
    LED_WIFI_CONNECTING,   // Bleu clignotant lent
    LED_WIFI_CONNECTED,    // Vert bref
    LED_IDLE,              // Orange très dim (respiration)
    LED_LISTENING,         // Bleu pulsant
    LED_RECORDING,         // Rouge fixe
    LED_THINKING,          // Violet pulsant
    LED_DIALOGUE,          // Orange fort (respiration 40-255, ~600ms) pendant dialogue IA
    LED_SPEAKING,          // Orange pulsant avec amplitude audio
    LED_RELAY,             // Violet fixe (relay Nostr actif)
    LED_ERROR,             // Rouge clignotant rapide
    LED_SUCCESS            // Vert bref x2
};

class RGBLed {
public:
    RGBLed();

    void begin();

    // Couleurs predefinies
    void setOrange(uint8_t brightness = 255);
    void setGreen(uint8_t brightness = 255);
    void setRed(uint8_t brightness = 255);
    void setBlue(uint8_t brightness = 255);
    void setPurple(uint8_t brightness = 255);
    void setYellow(uint8_t brightness = 255);
    void setColor(uint8_t r, uint8_t g, uint8_t b);
    void off();

    // Pulse avec amplitude audio (0-255)
    void pulseOrange(uint8_t amplitude);

    // Patterns non-bloquants (a appeler dans loop())
    void setStatus(LedStatus status);
    void update();  // Appeler dans loop() pour animer

    // Animations rapides bloquantes (courtes)
    void flashSuccess();   // Vert x2 rapide
    void flashError();     // Rouge x3 rapide

private:
    bool initialized;
    LedStatus currentStatus;
    unsigned long lastUpdate;
    uint8_t phase;         // Phase d'animation (0-255)
    bool blinkState;

    void sendPixel(uint8_t r, uint8_t g, uint8_t b);
    uint8_t breathe(uint8_t minVal, uint8_t maxVal, uint8_t phase);
};

extern RGBLed rgbLed;

#endif
