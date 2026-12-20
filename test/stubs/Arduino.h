// Host-side stand-in for the parts of Arduino.h used by the game logic.
// Only what the tested sources need: Serial printing (silenced) and millis().
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

struct HostSerial {
    template <typename T>
    void print(const T&) {}
    template <typename T>
    void print(const T&, int) {}
    template <typename T>
    void println(const T&) {}
    template <typename T>
    void println(const T&, int) {}
    void println() {}
    template <typename... Args>
    void printf(const char*, Args...) {}
};

extern HostSerial Serial;

// Tests control time explicitly through hostSetMillis()/hostAdvanceMillis().
unsigned long millis();
void hostSetMillis(unsigned long now);
void hostAdvanceMillis(unsigned long delta);
inline void delay(unsigned long ms) { hostAdvanceMillis(ms); }
