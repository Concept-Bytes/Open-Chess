// Tests for the stockfish.online response parser and request builder.
// The sample responses were recorded from the live API.
#include "minitest.h"

#include "stockfish_api.h"

#include <cmath>
#include <string>

using stockfish::Result;

namespace {

const char* OPENING_BODY =
    "{\"success\":true,\"evaluation\":0.52,\"mate\":null,\"bestmove\":\"bestmove e7e5 ponder g1f3\","
    "\"continuation\":\"e7e5 g1f3 b8c6 b1c3 f8b4 c3d5 b4c5 d2d4 c5d4 c2c3\"}";
const char* MATE_BODY =
    "{\"success\":true,\"evaluation\":null,\"mate\":\"1\",\"bestmove\":\"bestmove d1d8\",\"continuation\":\"d1d8\"}";
const char* UNDERPROMOTION_BODY =
    "{\"success\":true,\"evaluation\":6.07,\"mate\":null,\"bestmove\":\"bestmove e7e8r ponder h8g7\","
    "\"continuation\":\"e7e8r h8g7 e8e1 g7f6 e1d1 f6e6\"}";
const char* DEPTH_ERROR_BODY = "{\"success\":false, \"error\":\"Depth must be less than 16\"}";

bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

}  // namespace

TEST_CASE("stockfish: bare JSON body with evaluation in pawns") {
    Result r;
    REQUIRE(stockfish::parseResponse(OPENING_BODY, r));
    CHECK_STR(r.bestMove, "e7e5");
    CHECK(r.hasEvaluation);
    CHECK(near(r.evaluation, 0.52f));
    CHECK(!r.hasMate);
    CHECK(near(r.centipawns(), 52.0f));
}

TEST_CASE("stockfish: evaluations keep sign and integer part") {
    // The old parser skipped one character too many: 1.36 became .36 and
    // -0.75 became 0.75.
    Result r;
    REQUIRE(stockfish::parseResponse("{\"success\":true,\"evaluation\":1.36,\"mate\":null,\"bestmove\":\"bestmove a2a3\"}", r));
    CHECK(near(r.evaluation, 1.36f));
    REQUIRE(stockfish::parseResponse("{\"success\":true,\"evaluation\":-0.75,\"mate\":null,\"bestmove\":\"bestmove a2a3\"}", r));
    CHECK(near(r.evaluation, -0.75f));
    CHECK(near(r.centipawns(), -75.0f));
    REQUIRE(stockfish::parseResponse("{\"success\":true,\"evaluation\":12.5,\"mate\":null,\"bestmove\":\"bestmove a2a3\"}", r));
    CHECK(near(r.centipawns(), 1250.0f));
}

TEST_CASE("stockfish: mate given as a quoted number") {
    Result r;
    REQUIRE(stockfish::parseResponse(MATE_BODY, r));
    CHECK_STR(r.bestMove, "d1d8");
    CHECK(!r.hasEvaluation);
    CHECK(r.hasMate);
    CHECK_EQ(r.mate, 1);
    CHECK(near(r.centipawns(), 10000.0f));
    REQUIRE(stockfish::parseResponse("{\"success\":true,\"evaluation\":null,\"mate\":-3,\"bestmove\":\"bestmove h7h6\"}", r));
    CHECK_EQ(r.mate, -3);
    CHECK(near(r.centipawns(), -10000.0f));
}

TEST_CASE("stockfish: underpromotion keeps the piece letter") {
    Result r;
    REQUIRE(stockfish::parseResponse(UNDERPROMOTION_BODY, r));
    CHECK_STR(r.bestMove, "e7e8r");
}

TEST_CASE("stockfish: API error is reported") {
    Result r;
    CHECK(!stockfish::parseResponse(DEPTH_ERROR_BODY, r));
    CHECK_STR(r.error, "Depth must be less than 16");
}

TEST_CASE("stockfish: full HTTP response with headers") {
    std::string response =
        "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 152\r\nConnection: close\r\n\r\n";
    response += OPENING_BODY;
    Result r;
    REQUIRE(stockfish::parseResponse(response.c_str(), r));
    CHECK_STR(r.bestMove, "e7e5");
}

TEST_CASE("stockfish: chunked transfer encoding") {
    std::string body = OPENING_BODY;
    std::string first = body.substr(0, 40), second = body.substr(40);
    char sizes[2][16];
    snprintf(sizes[0], sizeof(sizes[0]), "%zx", first.size());
    snprintf(sizes[1], sizeof(sizes[1]), "%zx", second.size());
    std::string response = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
    response += std::string(sizes[0]) + "\r\n" + first + "\r\n" + sizes[1] + "\r\n" + second + "\r\n0\r\n\r\n";
    Result r;
    REQUIRE(stockfish::parseResponse(response.c_str(), r));
    CHECK_STR(r.bestMove, "e7e5");
    CHECK(near(r.evaluation, 0.52f));
}

TEST_CASE("stockfish: HTTP errors and garbage") {
    Result r;
    CHECK(!stockfish::parseResponse("HTTP/1.1 502 Bad Gateway\r\n\r\n<html>oops</html>", r));
    CHECK_STR(r.error, "HTTP status 502");
    CHECK(!stockfish::parseResponse("HTTP/1.1 200 OK\r\nContent-Type: text/html", r));  // Cut off
    CHECK(!stockfish::parseResponse("", r));
    CHECK(!stockfish::parseResponse(nullptr, r));
    CHECK(!stockfish::parseResponse("{\"success\":true,\"evaluation\":0.1}", r));
    CHECK_STR(r.error, "no bestmove in response");
    CHECK(!stockfish::parseResponse("{\"success\":true,\"bestmove\":\"bestmove (none)\"}", r));
    CHECK(!stockfish::parseResponse("{\"success\":true,\"bestmove\":\"bestmove e7e9\"}", r));
}

TEST_CASE("stockfish: request path encodes the FEN and clamps depth") {
    char path[256];
    stockfish::buildRequestPath("/api/s/v2.php", "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1", 12,
                                path, sizeof(path));
    CHECK_STR(path,
              "/api/s/v2.php?fen=rnbqkbnr%2Fpppppppp%2F8%2F8%2F4P3%2F8%2FPPPP1PPP%2FRNBQKBNR%20b%20KQkq%20e3%200%201"
              "&depth=12");
    stockfish::buildRequestPath("/p", "8/8/8/8/8/8/8/8 w - - 0 1", 30, path, sizeof(path));
    CHECK(std::string(path).find("&depth=15") != std::string::npos);
    CHECK(std::string(path).find("%20-%20-%20") != std::string::npos);
}
