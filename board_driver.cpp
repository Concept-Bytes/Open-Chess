#include "board_driver.h"
#include <math.h>
#include <string.h>

// ---------------------------
// BoardDriver Implementation
// ---------------------------

BoardDriver::BoardDriver() : strip(LED_COUNT, LED_PIN, NEO_GRBW + NEO_KHZ800), lastShowAt(0) {
    memset(lastShown, 0, sizeof(lastShown));
    // Initialize column pins
    int tempColPins[NUM_COLS] = COL_PINS;
    for (int i = 0; i < NUM_COLS; i++) {
        colPins[i] = tempColPins[i];
    }
    
    // Initialize row patterns (LSB-first for shift register)
    rowPatterns[0] = 0x01; // row 0
    rowPatterns[1] = 0x02; // row 1
    rowPatterns[2] = 0x04; // row 2
    rowPatterns[3] = 0x08; // row 3
    rowPatterns[4] = 0x10; // row 4
    rowPatterns[5] = 0x20; // row 5
    rowPatterns[6] = 0x40; // row 6
    rowPatterns[7] = 0x80; // row 7
}

void BoardDriver::begin() {
    // Initialize NeoPixel strip
    strip.begin();
    pushFrame(); // turn off all pixels
    strip.setBrightness(255);  // Brightness is applied per square, see setSquareLED()

    // Setup shift register control pins
    pinMode(SER_PIN,   OUTPUT);
    pinMode(SRCLK_PIN, OUTPUT);
    pinMode(RCLK_PIN,  OUTPUT);

    // Setup column input pins
    for (int c = 0; c < NUM_COLS; c++) {
        pinMode(colPins[c], INPUT);
    }

    // Initialize shift register to no row active
    loadShiftRegister(0x00);
    
    // Initialize sensor arrays
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            sensorState[row][col] = false;
            sensorPrev[row][col] = false;
        }
    }
}

void BoardDriver::loadShiftRegister(byte data) {
    digitalWrite(RCLK_PIN, LOW);
    for (int i = 0; i < 8; i++) {
        bool bitVal = (data & (1 << i)) != 0;
        digitalWrite(SER_PIN, bitVal ? HIGH : LOW);
        digitalWrite(SRCLK_PIN, HIGH);
        delayMicroseconds(10);
        digitalWrite(SRCLK_PIN, LOW);
        delayMicroseconds(10);
    }
    digitalWrite(RCLK_PIN, HIGH);
    delayMicroseconds(10);
    digitalWrite(RCLK_PIN, LOW);
}

void BoardDriver::readSensors() {
    for (int row = 0; row < 8; row++) {
        loadShiftRegister(rowPatterns[row]);
        delayMicroseconds(ROW_SETTLE_US);
        // Majority of a few samples per square: a single bad read (supply dip
        // from the LEDs or the WiFi radio) does not decide the result.
        uint8_t votes[NUM_COLS] = {0};
        for (int sample = 0; sample < SENSOR_SAMPLES; sample++) {
            if (sample > 0) delayMicroseconds(SAMPLE_GAP_US);
            for (int pin = 0; pin < NUM_COLS; pin++)
                if (digitalRead(colPins[pin]) == LOW) votes[pin]++;
        }
        for (int pin = 0; pin < NUM_COLS; pin++)
            sensorState[row][physicalColumn(pin)] = votes[pin] * 2 > SENSOR_SAMPLES;
    }
    loadShiftRegister(0x00);
}

uint64_t BoardDriver::getOccupancy() {
    uint64_t occupancy = 0;
    for (int row = 0; row < 8; row++)
        for (int col = 0; col < 8; col++)
            if (sensorState[row][col]) occupancy |= (uint64_t)1 << (row * 8 + col);
    return occupancy;
}

bool BoardDriver::getSensorState(int row, int col) {
    return sensorState[row][col];
}

bool BoardDriver::getSensorPrev(int row, int col) {
    return sensorPrev[row][col];
}

void BoardDriver::updateSensorPrev() {
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            sensorPrev[row][col] = sensorState[row][col];
        }
    }
}

int BoardDriver::getPixelIndex(int row, int col) {
    return physicalColumn(col) * NUM_COLS + (7 - row);
}

void BoardDriver::clearAllLEDs() {
    for (int i = 0; i < LED_COUNT; i++) {
        strip.setPixelColor(i, 0);
    }
    pushFrame();
}

void BoardDriver::setSquareLED(int row, int col, uint32_t color) {
    setSquareLED(row, col, (color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF, (color >> 24) & 0xFF);
}

uint8_t BoardDriver::applyGain(uint8_t value, uint8_t gain) {
    return (uint8_t)(((uint16_t)value * gain + 127) / 255);
}

void BoardDriver::setSquareLED(int row, int col, uint8_t r, uint8_t g, uint8_t b, uint8_t w) {
    // Dark squares let less light through than light ones, blue the least:
    // give them more drive so the board looks even.
    bool dark = isDarkSquare(row, col);
    uint8_t gain = dark ? DARK_SQUARE_GAIN : LIGHT_SQUARE_GAIN;
    uint8_t blueGain = dark ? DARK_SQUARE_BLUE_GAIN : LIGHT_SQUARE_GAIN;
    strip.setPixelColor(getPixelIndex(row, col),
                        strip.Color(applyGain(r, gain), applyGain(g, gain), applyGain(b, blueGain),
                                    applyGain(w, gain)));
}

void BoardDriver::pushFrame() {
    strip.show();
    memcpy(lastShown, strip.getPixels(), sizeof(lastShown));
    lastShowAt = millis();
}

void BoardDriver::showLEDs() {
    // Only send a frame that changed (plus a periodic refresh). Every frame
    // sent is a chance for WiFi interrupts to garble the timing-critical LED
    // signal, which shows up as flicker on an otherwise static board.
    if (memcmp(strip.getPixels(), lastShown, sizeof(lastShown)) == 0 &&
        millis() - lastShowAt < LED_REFRESH_MS)
        return;
    pushFrame();
}

void BoardDriver::highlightSquare(int row, int col, uint32_t color) {
    setSquareLED(row, col, color);
    showLEDs();
}

void BoardDriver::blinkSquare(int row, int col, int times) {
    for (int i = 0; i < times; i++) {
        setSquareLED(row, col, strip.Color(0, 0, 0, 255));
        pushFrame();
        delay(200);
        setSquareLED(row, col, 0);
        pushFrame();
        delay(200);
    }
}

void BoardDriver::fireworkAnimation() {
    float centerX = 3.5;
    float centerY = 3.5;
    
    // Expansion phase:
    for (float radius = 0; radius < 6; radius += 0.5) {
        for (int row = 0; row < 8; row++) {
            for (int col = 0; col < 8; col++) {
                float dx = col - centerX;
                float dy = row - centerY;
                float dist = sqrt(dx * dx + dy * dy);
                if (fabs(dist - radius) < 0.5)
                    setSquareLED(row, col, strip.Color(0, 0, 0, 255));
                else
                    setSquareLED(row, col, 0);
            }
        }
        pushFrame();
        delay(100);
    }
    
    // Contraction phase:
    for (float radius = 6; radius > 0; radius -= 0.5) {
        for (int row = 0; row < 8; row++) {
            for (int col = 0; col < 8; col++) {
                float dx = col - centerX;
                float dy = row - centerY;
                float dist = sqrt(dx * dx + dy * dy);
                if (fabs(dist - radius) < 0.5)
                    setSquareLED(row, col, strip.Color(0, 0, 0, 255));
                else
                    setSquareLED(row, col, 0);
            }
        }
        pushFrame();
        delay(100);
    }
    
    // Second expansion phase:
    for (float radius = 0; radius < 6; radius += 0.5) {
        for (int row = 0; row < 8; row++) {
            for (int col = 0; col < 8; col++) {
                float dx = col - centerX;
                float dy = row - centerY;
                float dist = sqrt(dx * dx + dy * dy);
                if (fabs(dist - radius) < 0.5)
                    setSquareLED(row, col, strip.Color(0, 0, 0, 255));
                else
                    setSquareLED(row, col, 0);
            }
        }
        pushFrame();
        delay(100);
    }
    
    // Clear all LEDs
    clearAllLEDs();
}

void BoardDriver::captureAnimation() {
    float centerX = 3.5;
    float centerY = 3.5;
    
    // Pulsing outward animation
    for (int pulse = 0; pulse < 3; pulse++) {
        for (int row = 0; row < 8; row++) {
            for (int col = 0; col < 8; col++) {
                float dx = col - centerX;
                float dy = row - centerY;
                float dist = sqrt(dx * dx + dy * dy);
                
                // Create a pulsing effect around the center
                float pulseWidth = 1.5 + pulse;
                
                if (dist >= pulseWidth - 0.5 && dist <= pulseWidth + 0.5) {
                    // Alternate between red and orange for capture effect
                    uint32_t color = (pulse % 2 == 0) 
                        ? strip.Color(255, 0, 0, 0)   // Red
                        : strip.Color(255, 165, 0, 0); // Orange
                    setSquareLED(row, col, color);
                } else {
                    setSquareLED(row, col, 0);
                }
            }
        }
        pushFrame();
        delay(150);
    }
    
    // Clear LEDs
    clearAllLEDs();
}

void BoardDriver::promotionAnimation(int col) {
    const uint32_t PROMOTION_COLOR = strip.Color(255, 215, 0, 50); // Gold with white
    
    // Column-based waterfall animation
    for (int step = 0; step < 16; step++) {
        for (int row = 0; row < 8; row++) {
            
            // Create a golden wave moving up and down the column
            if ((step + row) % 8 < 4) {
                setSquareLED(row, col, PROMOTION_COLOR);
            } else {
                setSquareLED(row, col, 0);
            }
        }
        pushFrame();
        delay(100);
    }
    
    // Clear the animation
    for (int row = 0; row < 8; row++) {
        setSquareLED(row, col, 0);
    }
    pushFrame();
}

void BoardDriver::printOccupancy() {
    Serial.println("  a b c d e f g h");
    for (int row = 7; row >= 0; row--) {
        Serial.print(row + 1);
        for (int col = 0; col < 8; col++) {
            Serial.print(sensorState[row][col] ? " X" : " .");
        }
        Serial.print("  ");
        Serial.println(row + 1);
    }
    Serial.println("  a b c d e f g h");
}
