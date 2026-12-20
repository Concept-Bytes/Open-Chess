// Minimal single-header test framework for host-side tests.
//
//   TEST_CASE("name") { CHECK(a == b); CHECK_EQ(a, b); REQUIRE(ptr); }
//
// Each test file is compiled together with test_main.cpp, which runs all
// registered tests. Run a subset with: ./run_tests <substring>
#pragma once

#include <cstdio>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace minitest {

struct TestCase {
    const char* name;
    const char* file;
    int line;
    void (*fn)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar {
    Registrar(const char* name, const char* file, int line, void (*fn)()) {
        registry().push_back({name, file, line, fn});
    }
};

struct RequireFailed {};

inline int& failuresInCurrentTest() {
    static int failures = 0;
    return failures;
}

inline void reportFailure(const char* file, int line, const std::string& message) {
    std::printf("  %s:%d: FAILED: %s\n", file, line, message.c_str());
    failuresInCurrentTest()++;
}

template <typename T>
std::string toString(const T& value) {
    std::ostringstream out;
    out << value;
    return out.str();
}
inline std::string toString(char value) {
    std::string s = "'";
    s += value;
    return s + "'";
}
inline std::string toString(bool value) { return value ? "true" : "false"; }
inline std::string toString(const char* value) { return value ? "\"" + std::string(value) + "\"" : "nullptr"; }
inline std::string toString(const std::string& value) { return "\"" + value + "\""; }

}  // namespace minitest

#define MINITEST_CONCAT2(a, b) a##b
#define MINITEST_CONCAT(a, b) MINITEST_CONCAT2(a, b)

#define TEST_CASE(name)                                                                     \
    static void MINITEST_CONCAT(minitest_fn_, __LINE__)();                                  \
    static minitest::Registrar MINITEST_CONCAT(minitest_reg_, __LINE__)(                    \
        name, __FILE__, __LINE__, &MINITEST_CONCAT(minitest_fn_, __LINE__));                \
    static void MINITEST_CONCAT(minitest_fn_, __LINE__)()

#define CHECK(expr)                                                         \
    do {                                                                    \
        if (!(expr)) minitest::reportFailure(__FILE__, __LINE__, #expr);    \
    } while (0)

#define REQUIRE(expr)                                                       \
    do {                                                                    \
        if (!(expr)) {                                                      \
            minitest::reportFailure(__FILE__, __LINE__, #expr);             \
            throw minitest::RequireFailed();                                \
        }                                                                   \
    } while (0)

#define CHECK_EQ(actual, expected)                                                          \
    do {                                                                                    \
        auto minitest_a = (actual);                                                         \
        auto minitest_e = (expected);                                                       \
        if (!(minitest_a == minitest_e))                                                    \
            minitest::reportFailure(__FILE__, __LINE__,                                     \
                                    std::string(#actual " == " #expected "  (got ") +       \
                                        minitest::toString(minitest_a) + ", expected " +   \
                                        minitest::toString(minitest_e) + ")");              \
    } while (0)

// Compare C strings by content.
#define CHECK_STR(actual, expected)                                                         \
    do {                                                                                    \
        std::string minitest_a = (actual);                                                  \
        std::string minitest_e = (expected);                                                \
        if (minitest_a != minitest_e)                                                       \
            minitest::reportFailure(__FILE__, __LINE__,                                     \
                                    std::string(#actual "  (got \"") + minitest_a +         \
                                        "\", expected \"" + minitest_e + "\")");            \
    } while (0)
