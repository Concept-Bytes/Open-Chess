#ifndef SENSOR_TEST_H
#define SENSOR_TEST_H

#include "board_driver.h"

// ---------------------------
// Sensor Test Mode Class
// ---------------------------
class SensorTest {
private:
    BoardDriver* boardDriver;
    unsigned long centreHeldSince;
    bool exitRequested;


public:
    SensorTest(BoardDriver* bd);
    void begin();
    void update();
    bool isActive();
    void reset();
    // Pieces on d4, e4, d5 and e5 for two seconds: leave the sensor test.
    bool wantsExit() const { return exitRequested; }
};

#endif // SENSOR_TEST_H