#ifndef BOARD_DRIVER_H
#define BOARD_DRIVER_H

#include <Arduino.h>
#include <Adafruit_NeoPixel.h>

// ---------------------------
// Hardware Configuration
// ---------------------------

// if ESP32 use pin D8, otherwise 17
#if defined(ESP32)
    #define LED_PIN D8
#else
    #define LED_PIN     17       // Pin for NeoPixels
#endif

#define NUM_ROWS    8
#define NUM_COLS    8
#define LED_COUNT   (NUM_ROWS * NUM_COLS)
// LED drive per square (0-255). Dark squares need more light to look as
// bright as light ones, and blue shows through them the least.
#define LIGHT_SQUARE_GAIN      125
#define DARK_SQUARE_GAIN       210
#define DARK_SQUARE_BLUE_GAIN  255

// Sensor scanning: wait after selecting a row, then take a majority vote of
// several samples per square.
#define ROW_SETTLE_US   300
#define SENSOR_SAMPLES  3
#define SAMPLE_GAP_US   50

// Shift Register (74HC594) Pins
#define SER_PIN     2   // Serial data input (74HC594 pin 14)
#define SRCLK_PIN   3   // Shift register clock (pin 11)
#define RCLK_PIN    4   // Latch clock (pin 12)

// Column Input Pins (D6..D13)
#define COL_PINS {6, 7, 8, 9, 10, 11, 12, 13}

// ---------------------------
// Board Driver Class
// ---------------------------
//
// All public functions use standard board coordinates:
//   row = rank index (0 = rank 1, 7 = rank 8)
//   col = file index (0 = a-file, 7 = h-file)
// The mapping to the physical sensor matrix and LED strip lives in
// physicalColumn() and getPixelIndex() only.
class BoardDriver {
private:
    Adafruit_NeoPixel strip;
    int colPins[NUM_COLS];
    byte rowPatterns[8];
    bool sensorState[8][8];
    bool sensorPrev[8][8];
    
    // Copy of the last frame sent to the strip (4 bytes per GRBW pixel).
    uint8_t lastShown[LED_COUNT * 4];
    unsigned long lastShowAt;
    static const unsigned long LED_REFRESH_MS = 2000;
    void pushFrame();

    void loadShiftRegister(byte data);
    int getPixelIndex(int row, int col);
    static bool isDarkSquare(int row, int col) { return (row + col) % 2 == 0; }  // a1 is dark
    static uint8_t applyGain(uint8_t value, uint8_t gain);
    // The sensor columns and LED strip run from the h-file to the a-file.
    static int physicalColumn(int file) { return 7 - file; }

public:
    BoardDriver();
    void begin();
    void readSensors();
    // Occupancy of the last readSensors() as a bitmask: bit (row * 8 + col).
    uint64_t getOccupancy();
    bool getSensorState(int row, int col);
    bool getSensorPrev(int row, int col);
    void updateSensorPrev();
    
    // LED Control
    void clearAllLEDs();
    void setSquareLED(int row, int col, uint32_t color);
    void setSquareLED(int row, int col, uint8_t r, uint8_t g, uint8_t b, uint8_t w = 0);
    void showLEDs();
    
    // Animation Functions
    void fireworkAnimation();
    void captureAnimation();
    void promotionAnimation(int col);
    void blinkSquare(int row, int col, int times = 3);
    void highlightSquare(int row, int col, uint32_t color);
    
    // Prints the sensor grid (rank 8 at the top, a-file on the left).
    void printOccupancy();
};

#endif // BOARD_DRIVER_H
