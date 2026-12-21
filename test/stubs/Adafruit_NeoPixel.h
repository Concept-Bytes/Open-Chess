// Host stand-in for Adafruit_NeoPixel: keeps the pixel colours in memory so
// tests can check which LEDs are lit (see hardware_sim.h).
#pragma once

#include <cstdint>
#include <vector>

#define NEO_GRBW 0
#define NEO_KHZ800 0

class Adafruit_NeoPixel {
   public:
    Adafruit_NeoPixel(uint16_t n, int16_t pin, int type) : pending(n, 0) { instance() = this; }
    void begin() {}
    void show() { shown = pending; }
    void setBrightness(uint8_t) {}
    void setPixelColor(uint16_t i, uint32_t color) {
        if (i < pending.size()) pending[i] = color;
    }
    uint32_t getPixelColor(uint16_t i) const { return i < pending.size() ? pending[i] : 0; }
    // Raw pixel buffer, 4 bytes per pixel like the real GRBW strip.
    uint8_t* getPixels() { return reinterpret_cast<uint8_t*>(pending.data()); }
    static uint32_t Color(uint8_t r, uint8_t g, uint8_t b, uint8_t w = 0) {
        return ((uint32_t)w << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
    }

    // What the LEDs currently show (as of the last show()).
    std::vector<uint32_t> shown;
    static Adafruit_NeoPixel*& instance() {
        static Adafruit_NeoPixel* strip = nullptr;
        return strip;
    }

   private:
    std::vector<uint32_t> pending;
};
