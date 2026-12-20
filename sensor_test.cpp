#include "sensor_test.h"
#include <Arduino.h>

namespace {
const unsigned long EXIT_HOLD_MS = 2000;
}

SensorTest::SensorTest(BoardDriver* bd) : boardDriver(bd), centreHeldSince(0), exitRequested(false) {
}

void SensorTest::begin() {
    Serial.println("Starting Sensor Test Mode...");
    Serial.println("Place pieces on the board to see them light up!");
    Serial.println("This mode continuously displays detected pieces.");
    Serial.println("To leave: put pieces on d4, e4, d5 and e5 for two seconds.");
    centreHeldSince = 0;
    exitRequested = false;
    
    boardDriver->clearAllLEDs();
}

void SensorTest::update() {
    // Update previous sensor state before reading new state
    boardDriver->updateSensorPrev();
    
    // Read current sensor state
    boardDriver->readSensors();
    
    // Check for piece lifting (transition from present to not present)
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            bool wasPresent = boardDriver->getSensorPrev(row, col);
            bool isPresent = boardDriver->getSensorState(row, col);
            
            // Detect piece lift: was present, now not present
            if (wasPresent && !isPresent) {
                char file = 'a' + col;
                int rank = 1 + row;
                
                // Debug output
                Serial.print("Piece lifted: ");
                Serial.print(file);
                Serial.print(rank);
                Serial.print(" (file=");
                Serial.print(file);
                Serial.print(", rank=");
                Serial.print(rank);
                Serial.print(", row=");
                Serial.print(row);
                Serial.print(", col=");
                Serial.print(col);
                Serial.println(")");
            }
        }
    }
    
    // Clear all LEDs first
    boardDriver->clearAllLEDs();
    
    // Light up squares where pieces are detected
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            if (boardDriver->getSensorState(row, col)) {
                // Light up detected pieces in white
                boardDriver->setSquareLED(row, col, 0, 0, 0, 255);
            }
        }
    }
    
    // Exit gesture: all four centre squares occupied for a while.
    bool centreFull = boardDriver->getSensorState(3, 3) && boardDriver->getSensorState(3, 4) &&
                      boardDriver->getSensorState(4, 3) && boardDriver->getSensorState(4, 4);
    if (!centreFull) {
        centreHeldSince = 0;
    } else if (centreHeldSince == 0) {
        centreHeldSince = millis();
    } else if (millis() - centreHeldSince > EXIT_HOLD_MS && !exitRequested) {
        Serial.println("Leaving sensor test.");
        exitRequested = true;
    }
    if (centreFull) {
        // Show progress: centre squares turn green while held.
        for (int row = 3; row <= 4; row++)
            for (int col = 3; col <= 4; col++) boardDriver->setSquareLED(row, col, 0, 255, 0);
    }

    // Show the updated LED state
    boardDriver->showLEDs();
    
    // Print board state periodically for debugging
    static unsigned long lastPrint = 0;
    if (millis() - lastPrint > 2000) { // Print every 2 seconds
        boardDriver->printOccupancy();
        lastPrint = millis();
    }
    
    delay(100); // Small delay to prevent overwhelming the system
}

bool SensorTest::isActive() {
    return true; // Always active once started
}

void SensorTest::reset() {
    boardDriver->clearAllLEDs();
    Serial.println("Sensor test reset - ready for testing!");
}