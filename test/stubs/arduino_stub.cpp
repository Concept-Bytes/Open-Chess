#include "Arduino.h"

#include "Adafruit_NeoPixel.h"
#include "hardware_sim.h"

// Pins as wired on the board (see board_driver.h).
static const int SER = 2, SRCLK = 3, RCLK = 4;
static const int COL_PINS[8] = {6, 7, 8, 9, 10, 11, 12, 13};

HostSerial Serial;

std::string& HostSerial::out() { return hostSerialOutput(); }
std::string& hostSerialOutput() {
    static std::string output;
    return output;
}

static unsigned long hostNow = 0;

unsigned long millis() { return hostNow; }
void hostSetMillis(unsigned long now) { hostNow = now; }
void hostAdvanceMillis(unsigned long delta) { hostNow += delta; }
void delayMicroseconds(unsigned int) {}

// --- 74HC594 + sensor matrix -------------------------------------------------

static uint64_t magnets = 0;  // Logical squares with a piece
static int serLevel = 0, srclkLevel = 0, rclkLevel = 0;
static uint8_t shiftReg = 0, latched = 0;

void pinMode(int, int) {}

void digitalWrite(int pin, int value) {
    if (pin == SER) serLevel = value;
    if (pin == SRCLK) {
        // Data shifted in first ends up in the highest bit after 8 clocks,
        // matching the LSB-first loadShiftRegister() and rowPatterns[].
        if (value && !srclkLevel) shiftReg = (uint8_t)((shiftReg >> 1) | (serLevel ? 0x80 : 0));
        srclkLevel = value;
    }
    if (pin == RCLK) {
        if (value && !rclkLevel) latched = shiftReg;
        rclkLevel = value;
    }
}

int digitalRead(int pin) {
    int physicalColumn = -1;
    for (int c = 0; c < 8; c++)
        if (COL_PINS[c] == pin) physicalColumn = c;
    if (physicalColumn < 0) return HIGH;
    int file = 7 - physicalColumn;
    for (int row = 0; row < 8; row++) {
        if (!(latched & (1 << row))) continue;
        if (magnets & ((uint64_t)1 << (row * 8 + file))) return LOW;  // Hall sensor pulls low
    }
    return HIGH;
}

namespace hw {

void setOccupancy(uint64_t occupancy) { magnets = occupancy; }
uint64_t occupancy() { return magnets; }
void place(int square) { magnets |= (uint64_t)1 << square; }
void lift(int square) { magnets &= ~((uint64_t)1 << square); }

uint32_t ledAt(int square) {
    Adafruit_NeoPixel* strip = Adafruit_NeoPixel::instance();
    if (!strip || strip->shown.empty()) return 0;
    int row = square / 8, file = square % 8;
    int physicalColumn = 7 - file;
    return strip->shown[physicalColumn * 8 + (7 - row)];
}

}  // namespace hw
