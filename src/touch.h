// touch.h - Support tactile FT6336G pour SATOSHI AGENT AI ES3C28P
#ifndef TOUCH_H
#define TOUCH_H

#include <Arduino.h>
#include <Wire.h>
#include "config.h"

#define FT6336G_ADDR 0x38

class TouchController {
public:
    TouchController();

    bool begin();
    bool touched();
    void getPoint(int16_t &x, int16_t &y);

    // Derniere position touchee (meme apres release)
    int16_t getLastX() const { return lastX; }
    int16_t getLastY() const { return lastY; }

private:
    uint8_t readRegister(uint8_t reg);
    TwoWire* wire;
    int16_t lastX;
    int16_t lastY;
};

extern TouchController touch;

#endif
