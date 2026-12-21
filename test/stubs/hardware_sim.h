// Simulated board hardware for host tests.
//
// The sensor matrix is modelled the way the PCB is wired: the 74HC594 shift
// register selects one row (shifted in LSB first on SER/SRCLK, latched on
// RCLK) and the eight column pins read LOW where a magnet is present.
// Physical column c is the c-th entry of COL_PINS, which is the h-file for
// c = 0 (the board is mirrored relative to the strip/sensor numbering).
//
// LEDs are read back from the NeoPixel stub using the strip layout
// pixel = physicalColumn * 8 + (7 - row).
#pragma once

#include <cstdint>

namespace hw {

// Places/removes magnets by logical square (0 = a1 ... 63 = h8).
void setOccupancy(uint64_t occupancy);
uint64_t occupancy();
void place(int square);
void lift(int square);

// Colour shown on a logical square (0 when off), as packed WRGB.
uint32_t ledAt(int square);
inline uint8_t red(uint32_t c) { return (c >> 16) & 0xff; }
inline uint8_t green(uint32_t c) { return (c >> 8) & 0xff; }
inline uint8_t blue(uint32_t c) { return c & 0xff; }
inline uint8_t white(uint32_t c) { return (c >> 24) & 0xff; }

}  // namespace hw
