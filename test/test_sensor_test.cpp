#include "minitest.h"

#include "Arduino.h"
#include "board_driver.h"
#include "chess_position.h"
#include "hardware_sim.h"
#include "sensor_test.h"

namespace {
uint64_t bit(const char* name) { return 1ULL << chess::parseSquare(name); }
}

TEST_CASE("sensor test: covering the four centre squares leaves it") {
    hostSetMillis(1000);
    hw::setOccupancy(0);
    BoardDriver driver;
    driver.begin();
    SensorTest test(&driver);
    test.begin();

    hw::setOccupancy(bit("d4") | bit("e4") | bit("d5"));  // Three is not enough
    for (int i = 0; i < 40; i++) { test.update(); hostAdvanceMillis(100); }
    CHECK(!test.wantsExit());

    hw::setOccupancy(bit("d4") | bit("e4") | bit("d5") | bit("e5"));
    for (int i = 0; i < 10; i++) { test.update(); hostAdvanceMillis(100); }
    CHECK(!test.wantsExit());  // Not held long enough yet
    for (int i = 0; i < 15; i++) { test.update(); hostAdvanceMillis(100); }
    CHECK(test.wantsExit());

    test.begin();  // Starting again clears the request
    CHECK(!test.wantsExit());
}
