// rgb_led.cpp - Gestion LED RGB WS2812 pour Freenove ESP32-S3
#include "rgb_led.h"
#include "config.h"
#include "esp32-hal-rgb-led.h"  // Arduino ESP32 RGB LED driver (neopixelWrite)

RGBLed rgbLed;

RGBLed::RGBLed() {
    initialized = false;
    currentStatus = LED_OFF;
    lastUpdate = 0;
    phase = 0;
    blinkState = false;
}

void RGBLed::begin() {
    initialized = true;
    off();
    Serial.printf("RGB LED initialisee sur GPIO%d\n", PIN_RGB_LED);
}

void RGBLed::sendPixel(uint8_t r, uint8_t g, uint8_t b) {
    if (!initialized) return;
    rgbLedWrite(PIN_RGB_LED, r, g, b);
}

// Courbe de respiration sinusoidale (min..max)
uint8_t RGBLed::breathe(uint8_t minVal, uint8_t maxVal, uint8_t ph) {
    float s = (sinf(ph * 2.0f * PI / 255.0f) + 1.0f) / 2.0f;
    return (uint8_t)(minVal + s * (maxVal - minVal));
}

void RGBLed::setColor(uint8_t r, uint8_t g, uint8_t b) {
    sendPixel(r, g, b);
}

void RGBLed::setOrange(uint8_t brightness) {
    uint8_t r = (255 * brightness) / 255;
    uint8_t g = (100 * brightness) / 255;
    sendPixel(r, g, 0);
}

void RGBLed::setGreen(uint8_t brightness) {
    sendPixel(0, brightness, 0);
}

void RGBLed::setRed(uint8_t brightness) {
    sendPixel(brightness, 0, 0);
}

void RGBLed::setBlue(uint8_t brightness) {
    sendPixel(0, 0, brightness);
}

void RGBLed::setPurple(uint8_t brightness) {
    sendPixel(brightness / 2, 0, brightness);
}

void RGBLed::setYellow(uint8_t brightness) {
    sendPixel(brightness, brightness / 2, 0);
}

void RGBLed::off() {
    sendPixel(0, 0, 0);
}

void RGBLed::pulseOrange(uint8_t amplitude) {
    uint8_t minBright = 10;
    uint8_t brightness = minBright + ((amplitude * (255 - minBright)) / 255);
    setOrange(brightness);
}

void RGBLed::setStatus(LedStatus status) {
    currentStatus = status;
    phase = 0;
    lastUpdate = 0;

    // Actions immediates selon statut
    switch (status) {
        case LED_OFF:            off(); break;
        case LED_RECORDING:      setRed(200); break;
        case LED_WIFI_CONNECTED: setGreen(180); delay(300); off(); break;
        case LED_RELAY:          setColor(80, 0, 180); break;  // Violet fixe relay
        default: break;
    }
}

void RGBLed::update() {
    if (!initialized) return;

    unsigned long now = millis();

    switch (currentStatus) {
        case LED_WIFI_CONNECTING: {
            // Bleu clignotant lent (500ms on/off)
            if (now - lastUpdate > 500) {
                blinkState = !blinkState;
                blinkState ? setBlue(120) : off();
                lastUpdate = now;
            }
            break;
        }
        case LED_IDLE: {
            // Respiration orange tres douce (3s par cycle)
            if (now - lastUpdate > 20) {
                phase += 2;
                uint8_t b = breathe(5, 40, phase);
                setOrange(b);
                lastUpdate = now;
            }
            break;
        }
        case LED_LISTENING: {
            // Pulsation bleue (1s par cycle)
            if (now - lastUpdate > 15) {
                phase += 4;
                uint8_t b = breathe(30, 200, phase);
                setBlue(b);
                lastUpdate = now;
            }
            break;
        }
        case LED_THINKING: {
            // Pulsation violette (0.8s par cycle)
            if (now - lastUpdate > 12) {
                phase += 5;
                uint8_t b = breathe(20, 180, phase);
                setPurple(b);
                lastUpdate = now;
            }
            break;
        }
        case LED_DIALOGUE: {
            // Respiration orange forte amplitude 40->255, periode ~600ms
            // 600ms / 12ms = 50 iterations, 255/50 = 5.1 => phase += 5
            if (now - lastUpdate > 12) {
                phase += 5;
                uint8_t b = breathe(40, 255, phase);
                setOrange(b);
                lastUpdate = now;
            }
            break;
        }
        case LED_SPEAKING: {
            // Pulsation orange rapide
            if (now - lastUpdate > 15) {
                phase += 4;
                uint8_t b = breathe(40, 220, phase);
                setOrange(b);
                lastUpdate = now;
            }
            break;
        }
        case LED_ERROR: {
            // Rouge clignotant rapide (150ms)
            if (now - lastUpdate > 150) {
                blinkState = !blinkState;
                blinkState ? setRed(255) : off();
                lastUpdate = now;
            }
            break;
        }
        default:
            break;
    }
}

void RGBLed::flashSuccess() {
    for (int i = 0; i < 2; i++) {
        setGreen(200);
        delay(150);
        off();
        delay(100);
    }
}

void RGBLed::flashError() {
    for (int i = 0; i < 3; i++) {
        setRed(255);
        delay(100);
        off();
        delay(80);
    }
}
