#include "minitest.h"
#include "../json_util.h"

TEST_CASE("json: escapes strings") {
    String out;
    json::appendString(out, "a\"b\\c\nd");
    CHECK_STR(out.c_str(), "\"a\\\"b\\\\c\\nd\"");
}

TEST_CASE("json: reads strings, numbers and bools") {
    const char* body = "{ \"fen\" : \"8/8/8 w - -\", \"white\":2, \"black\":\"3\", \"paused\":true }";
    char fen[32];
    REQUIRE(json::getString(body, "fen", fen, sizeof(fen)));
    CHECK_STR(fen, "8/8/8 w - -");
    long v = 0;
    CHECK(json::getInt(body, "white", v));
    CHECK_EQ(v, 2);
    CHECK(json::getInt(body, "black", v));
    CHECK_EQ(v, 3);
    bool b = false;
    CHECK(json::getBool(body, "paused", b));
    CHECK(b);
    CHECK(!json::getInt(body, "missing", v));
}

TEST_CASE("json: only top-level keys match") {
    const char* body = "{\"note\":\"\\\"fen\\\":\\\"x\\\"\",\"inner\":{\"fen\":\"nested\"},\"fen\":\"top\"}";
    char fen[16];
    REQUIRE(json::getString(body, "fen", fen, sizeof(fen)));
    CHECK_STR(fen, "top");
}

TEST_CASE("json: unescapes and rejects overlong values") {
    char out[8];
    CHECK(json::getString("{\"s\":\"a\\\"b\\u0041\"}", "s", out, sizeof(out)));
    CHECK_STR(out, "a\"bA");
    CHECK(!json::getString("{\"s\":\"0123456789\"}", "s", out, sizeof(out)));
    CHECK(!json::getString("{\"s\":12}", "s", out, sizeof(out)));
    CHECK(!json::getString("not json", "s", out, sizeof(out)));
}
