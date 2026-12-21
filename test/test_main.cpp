#include "minitest.h"

#include <exception>

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0;
    int failed = 0;
    for (const auto& test : minitest::registry()) {
        if (filter && !std::strstr(test.name, filter)) continue;
        run++;
        minitest::failuresInCurrentTest() = 0;
        try {
            test.fn();
        } catch (const minitest::RequireFailed&) {
            // Already reported.
        } catch (const std::exception& e) {
            minitest::reportFailure(test.file, test.line, std::string("exception: ") + e.what());
        }
        if (minitest::failuresInCurrentTest() > 0) {
            failed++;
            std::printf("FAIL  %s  (%s:%d)\n", test.name, test.file, test.line);
        }
    }
    std::printf("\n%d tests, %d passed, %d failed\n", run, run - failed, failed);
    return failed == 0 ? 0 : 1;
}
