// End-to-end tests for UnifiedChessGame on simulated hardware: pieces are
// placed and lifted on the simulated sensor matrix and the game is driven
// through its normal update() loop, exactly as on the board.
#include "minitest.h"

#include "Arduino.h"
#include "board_driver.h"
#include "hardware_sim.h"
#include "unified_chess_game.h"

#include <string>
#include <vector>

namespace {

int sq(const char* name) { return chess::parseSquare(name); }

struct GameFixture {
    BoardDriver driver;
    UnifiedChessGame game;

    GameFixture(PlayerType white = PLAYER_HUMAN, PlayerType black = PLAYER_HUMAN) : game(&driver) {
        hostSetMillis(1000);
        hostSerialOutput().clear();
        hw::setOccupancy(0);
        driver.begin();
        game.begin(white, black);
    }

    void run(unsigned long ms) {
        for (unsigned long t = 0; t < ms; t += 10) {
            game.update();
            hostAdvanceMillis(10);
        }
    }
    void setUpInitialPosition() {
        hw::setOccupancy(chess::Position::initial().occupancy());
        run(500);
    }
    void lift(const char* square) {
        hw::lift(sq(square));
        run(150);
    }
    void place(const char* square) {
        hw::place(sq(square));
        run(150);
    }
    void move(const char* from, const char* to) {
        lift(from);
        place(to);
        run(400);
    }
    // Captured piece first, then the capturing piece.
    void capture(const char* from, const char* to) {
        lift(to);
        lift(from);
        place(to);
        run(400);
    }
    std::string fen() { return game.getFEN().c_str(); }
    std::string pgn() { return game.getPGN().c_str(); }
    bool logged(const char* text) { return hostSerialOutput().find(text) != std::string::npos; }
    uint32_t led(const char* square) { return hw::ledAt(sq(square)); }
};

const char* AFTER_E4 = "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1";

}  // namespace

TEST_CASE("game: setup LEDs show where the pieces belong") {
    GameFixture f;
    f.run(200);
    // Empty board: dim white where white pieces go, dim blue for black.
    CHECK(hw::white(f.led("e1")) > 0);
    CHECK(hw::blue(f.led("e8")) > 0);
    CHECK_EQ(f.led("e4"), 0u);

    f.place("e4");  // A piece where none belongs: red
    CHECK(hw::red(f.led("e4")) > 0);
    f.lift("e4");

    f.place("e1");  // Placed piece: full brightness
    CHECK_EQ(hw::white(f.led("e1")), DARK_SQUARE_GAIN);  // e1 is a dark square

    f.setUpInitialPosition();
    CHECK(f.logged("Board setup complete"));
    f.run(100);
    CHECK_EQ(f.led("e1"), 0u);
    CHECK_EQ(f.led("e4"), 0u);
}

TEST_CASE("game: a move on the board updates FEN and PGN") {
    GameFixture f;
    f.setUpInitialPosition();
    f.lift("e2");
    CHECK(hw::white(f.led("e2")) > 0);  // Origin
    CHECK(hw::white(f.led("e3")) > 0);  // Destinations
    CHECK(hw::white(f.led("e4")) > 0);
    CHECK_EQ(f.led("d3"), 0u);
    f.place("e4");
    f.run(400);
    CHECK_STR(f.fen(), AFTER_E4);
    CHECK_STR(f.pgn(), "1. e4");
    CHECK_EQ(f.led("e4"), 0u);
}

TEST_CASE("game: turns are enforced") {
    GameFixture f;
    f.setUpInitialPosition();
    f.move("e7", "e5");  // Black cannot move first
    CHECK_STR(f.fen(), "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    f.move("e5", "e7");
    f.move("e2", "e4");
    CHECK_STR(f.fen(), AFTER_E4);
}

TEST_CASE("game: captures in either order, castling and en passant") {
    GameFixture f;
    f.setUpInitialPosition();
    f.move("e2", "e4");
    f.move("d7", "d5");
    f.capture("e4", "d5");  // Captured pawn lifted first
    f.move("g8", "f6");
    f.move("g1", "f3");
    f.move("c7", "c5");
    // En passant: the pawn goes to c6, but the move only completes once the
    // captured pawn on c5 is taken off.
    f.move("d5", "c6");
    CHECK(f.pgn().find("dxc6") == std::string::npos);
    f.lift("c5");
    f.run(400);
    CHECK_STR(f.pgn(), "1. e4 d5 2. exd5 Nf6 3. Nf3 c5 4. dxc6");
    // Capture lifting the capturing knight first: holding it is not a move.
    f.lift("b8");
    f.run(1000);
    CHECK(f.pgn().find("Nxc6") == std::string::npos);
    f.lift("c6");
    f.place("c6");
    f.run(400);
    CHECK(f.pgn().find("Nxc6") != std::string::npos);
    f.move("f1", "e2");
    f.move("e7", "e6");
    f.move("e1", "g1");     // King first...
    CHECK(f.pgn().find("O-O") == std::string::npos);
    f.move("h1", "f1");     // ...then the rook
    CHECK(f.pgn().find("5. Be2 e6 6. O-O") != std::string::npos);
}

TEST_CASE("game: checkmate ends the game and shows the result on the kings") {
    GameFixture f;
    f.setUpInitialPosition();
    f.move("f2", "f3");
    f.move("e7", "e5");
    f.move("g2", "g4");
    f.move("d8", "h4");
    CHECK(f.game.isGameOver());
    CHECK_STR(f.pgn(), "1. f3 e5 2. g4 Qh4# 0-1");
    CHECK(f.logged("checkmate"));
    f.run(100);
    CHECK(hw::red(f.led("e1")) > 0 && hw::green(f.led("e1")) == 0);  // Loser
    CHECK(hw::green(f.led("e8")) > 0 && hw::red(f.led("e8")) == 0);  // Winner
    // No more moves are accepted.
    f.move("a2", "a3");
    CHECK_STR(f.pgn(), "1. f3 e5 2. g4 Qh4# 0-1");
}

TEST_CASE("game: undo restores the position and waits for the board") {
    GameFixture f;
    f.setUpInitialPosition();
    f.move("e2", "e4");
    f.move("e7", "e5");
    REQUIRE(f.game.undoLastMove());
    CHECK_STR(f.fen(), AFTER_E4);
    f.run(200);
    // The pawn is still on e5: flagged red, e7 shown as missing.
    CHECK(hw::red(f.led("e5")) > 0);
    CHECK(hw::blue(f.led("e7")) > 0);
    // Moves are not detected until the board matches again.
    f.move("e5", "e7");
    CHECK_STR(f.fen(), AFTER_E4);
    f.move("c7", "c5");
    CHECK_STR(f.pgn(), "1. e4 c5");
}

TEST_CASE("game: undo against a bot takes back the bot's reply too") {
    GameFixture f(PLAYER_HUMAN, PLAYER_BOT_EASY);  // No WiFi on the host: the bot never answers
    f.setUpInitialPosition();
    f.move("e2", "e4");
    CHECK(f.game.canUndo());
    REQUIRE(f.game.undoLastMove());
    CHECK_STR(f.fen(), "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

TEST_CASE("game: board edit from the web editor keeps the orientation") {
    GameFixture f;
    f.setUpInitialPosition();
    char edit[8][8];
    for (auto& row : edit)
        for (char& c : row) c = ' ';
    // Editor grid: row 0 is rank 8, column 0 is the a-file.
    edit[0][4] = 'k';  // e8
    edit[7][4] = 'K';  // e1
    edit[7][0] = 'R';  // a1
    edit[1][7] = 'p';  // h7
    f.game.setBoardFromEditor(edit);
    CHECK_STR(f.fen(), "4k3/7p/8/8/8/8/8/R3K3 w Q - 0 1");
    // The physical board must now be made to match before play continues.
    hw::setOccupancy((1ULL << sq("e8")) | (1ULL << sq("e1")) | (1ULL << sq("a1")) | (1ULL << sq("h7")));
    f.run(300);
    f.move("a1", "a7");
    CHECK_STR(f.pgn(), "1. Ra7");
}

TEST_CASE("game: board edit without both kings is rejected") {
    GameFixture f;
    f.setUpInitialPosition();
    char edit[8][8];
    for (auto& row : edit)
        for (char& c : row) c = ' ';
    edit[7][4] = 'K';
    f.game.setBoardFromEditor(edit);
    CHECK_STR(f.fen(), "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

TEST_CASE("game: lifting both kings returns to game selection") {
    GameFixture f;
    f.setUpInitialPosition();
    f.lift("e1");
    f.lift("e8");
    CHECK(!f.game.shouldReturnToGameSelection());
    f.run(2000);
    CHECK(f.game.shouldReturnToGameSelection());
}

TEST_CASE("game: resync after pausing waits for the board to match") {
    GameFixture f;
    f.setUpInitialPosition();
    // While paused, someone moves a pawn; on resume it is not taken as a move.
    hw::lift(sq("d2"));
    hw::place(sq("d4"));
    f.game.resyncBoard();
    f.run(1000);
    CHECK_STR(f.pgn(), "");
    f.move("d4", "d2");
    f.move("d2", "d4");
    CHECK_STR(f.pgn(), "1. d4");
}

TEST_CASE("game: the human cannot move the bot's pieces while it thinks") {
    GameFixture f(PLAYER_HUMAN, PLAYER_BOT_HARD);  // No WiFi on the host: the bot never answers
    f.setUpInitialPosition();
    f.move("e2", "e4");
    f.move("e7", "e5");
    CHECK_STR(f.pgn(), "1. e4");
    // Putting it back is fine and nothing was recorded.
    f.move("e5", "e7");
    CHECK_STR(f.fen(), AFTER_E4);
}

TEST_CASE("game: no moves are accepted after a draw") {
    GameFixture f;
    f.setUpInitialPosition();
    const char* moves[][2] = {{"g1", "f3"}, {"g8", "f6"}, {"f3", "g1"}, {"f6", "g8"},
                              {"g1", "f3"}, {"g8", "f6"}, {"f3", "g1"}, {"f6", "g8"}};
    for (auto& m : moves) f.move(m[0], m[1]);
    CHECK(f.game.isGameOver());
    CHECK(f.pgn().find("1/2-1/2") != std::string::npos);
    f.move("e2", "e4");
    CHECK(f.pgn().find("e4") == std::string::npos);
}

// ---------------------------------------------------------------------------
// Bot games with a fake engine
// ---------------------------------------------------------------------------

namespace {

struct FakeEngine : StockfishClient {
    std::vector<std::string> answers;  // UCI moves, or "!error" for a failure
    std::vector<std::string> requests;  // FENs asked for
    bool running = false;
    bool online = true;

    bool isOnline() override { return online; }
    bool start(const char* fen, int, unsigned long) override {
        requests.push_back(fen);
        running = true;
        return true;
    }
    State poll() override {
        if (!running) return State::Idle;
        if (answers.empty()) return State::Running;
        running = false;
        std::string answer = answers.front();
        answers.erase(answers.begin());
        if (answer[0] == '!') {
            snprintf(lastError, sizeof(lastError), "%s", answer.c_str() + 1);
            return State::Failed;
        }
        std::string body = "{\"success\":true,\"evaluation\":-0.3,\"mate\":null,\"bestmove\":\"bestmove " + answer + "\"}";
        stockfish::parseResponse(body.c_str(), lastResult);
        return State::Done;
    }
    void cancel() override { running = false; }
};

struct BotFixture : GameFixture {
    FakeEngine engine;
    BotFixture(PlayerType white, PlayerType black) : GameFixture(white, black) { game.useEngine(&engine); }
};

}  // namespace

TEST_CASE("bot: guides the player through the engine's reply") {
    BotFixture f(PLAYER_HUMAN, PLAYER_BOT_MEDIUM);
    f.setUpInitialPosition();
    f.move("e2", "e4");
    REQUIRE(f.engine.requests.size() == 1u);
    CHECK_STR(f.engine.requests[0], AFTER_E4);
    f.engine.answers.push_back("e7e5");
    f.run(100);
    CHECK_EQ(hw::white(f.led("e5")), DARK_SQUARE_GAIN);  // e5 is a dark square  // Destination lit
    CHECK(f.logged("Bot plays e5"));
    CHECK(f.game.getEvaluation() < 0);
    f.move("e7", "e5");
    CHECK_STR(f.pgn(), "1. e4 e5");
    // Human's turn again: moves are accepted.
    f.move("g1", "f3");
    CHECK_STR(f.pgn(), "1. e4 e5 2. Nf3");
    CHECK_EQ(f.engine.requests.size(), 2u);
}

TEST_CASE("bot: a different move than the engine's is not accepted") {
    BotFixture f(PLAYER_HUMAN, PLAYER_BOT_EASY);
    f.setUpInitialPosition();
    f.move("e2", "e4");
    f.engine.answers.push_back("e7e5");
    f.run(100);
    f.move("d7", "d5");
    CHECK_STR(f.pgn(), "1. e4");
    f.move("d5", "d7");
    f.move("e7", "e5");
    CHECK_STR(f.pgn(), "1. e4 e5");
}

TEST_CASE("bot: castling needs both king and rook moved") {
    BotFixture f(PLAYER_BOT_HARD, PLAYER_HUMAN);
    f.setUpInitialPosition();
    char edit[8][8];
    for (auto& row : edit)
        for (char& c : row) c = ' ';
    edit[0][4] = 'k';
    edit[7][4] = 'K';
    edit[7][7] = 'R';
    f.game.setBoardFromEditor(edit);
    hw::setOccupancy((1ULL << sq("e8")) | (1ULL << sq("e1")) | (1ULL << sq("h1")));
    f.engine.answers.push_back("e1g1");
    f.run(300);
    // The first request (initial position) was cancelled by the edit.
    REQUIRE(f.engine.requests.size() == 2u);
    CHECK_STR(f.engine.requests[1], "4k3/8/8/8/8/8/8/4K2R w K - 0 1");
    f.move("e1", "g1");
    CHECK_STR(f.pgn(), "");
    f.move("h1", "f1");
    CHECK_STR(f.pgn(), "1. O-O");
}

TEST_CASE("bot: a capture completes only when the captured piece is off") {
    BotFixture f(PLAYER_HUMAN, PLAYER_BOT_HARD);
    f.setUpInitialPosition();
    f.move("e2", "e4");
    f.engine.answers.push_back("d7d5");
    f.run(100);
    f.move("d7", "d5");
    f.move("g1", "f3");
    f.engine.answers.push_back("d5e4");
    f.run(100);
    f.lift("d5");
    f.run(2000);  // Holding the black pawn: not done yet
    CHECK_STR(f.pgn(), "1. e4 d5 2. Nf3");
    f.lift("e4");
    f.place("e4");
    f.run(400);
    CHECK_STR(f.pgn(), "1. e4 d5 2. Nf3 dxe4");
}

TEST_CASE("bot: illegal engine moves and network errors are retried") {
    BotFixture f(PLAYER_HUMAN, PLAYER_BOT_EASY);
    f.setUpInitialPosition();
    f.move("e2", "e4");
    f.engine.answers.push_back("e7e4");  // Illegal
    f.run(200);
    CHECK(f.logged("illegal move"));
    CHECK_EQ(f.engine.requests.size(), 1u);
    f.engine.answers.push_back("!timeout");
    f.run(6000);
    CHECK_EQ(f.engine.requests.size(), 2u);
    CHECK(f.logged("timeout"));
    f.engine.answers.push_back("c7c5");
    f.run(6000);
    CHECK_EQ(f.engine.requests.size(), 3u);
    f.move("c7", "c5");
    CHECK_STR(f.pgn(), "1. e4 c5");
}

TEST_CASE("bot: waits for WiFi instead of failing") {
    BotFixture f(PLAYER_BOT_EASY, PLAYER_HUMAN);
    f.engine.online = false;
    f.setUpInitialPosition();
    f.run(1000);
    CHECK(f.engine.requests.empty());
    CHECK(f.logged("waiting for WiFi"));
    f.engine.online = true;
    f.engine.answers.push_back("d2d4");
    f.run(100);
    REQUIRE(f.engine.requests.size() == 1u);
    f.move("d2", "d4");
    CHECK_STR(f.pgn(), "1. d4");
}

TEST_CASE("bot: bot against bot plays both sides") {
    BotFixture f(PLAYER_BOT_EASY, PLAYER_BOT_HARD);
    f.setUpInitialPosition();
    f.engine.answers = {"e2e4", "e7e5"};
    f.run(100);
    f.move("e2", "e4");
    f.run(100);
    f.move("e7", "e5");
    CHECK_STR(f.pgn(), "1. e4 e5");
    CHECK_EQ(f.engine.requests.size(), 3u);
}

// ---------------------------------------------------------------------------
// Edit mode, FEN loading and the web status
// ---------------------------------------------------------------------------

namespace {
std::string status(UnifiedChessGame& game) {
    String out;
    game.writeStatusJson(out);
    return out.c_str();
}
bool has(const std::string& haystack, const char* needle) { return haystack.find(needle) != std::string::npos; }
}  // namespace

TEST_CASE("edit mode: pieces can be moved freely, nothing is recorded") {
    GameFixture f;
    f.setUpInitialPosition();
    f.game.setEditMode(true);
    CHECK(has(status(f.game), "\"phase\":\"edit\""));
    f.move("e2", "e4");
    f.move("d7", "d5");
    CHECK_STR(f.pgn(), "");
    // LEDs compare sensors with the position: e2 missing (dim), e4 extra (red).
    f.run(200);
    CHECK(hw::red(f.led("e4")) > 0);
    CHECK(hw::white(f.led("e2")) > 0 && hw::white(f.led("e2")) < 255);
    CHECK_EQ(hw::white(f.led("e1")), DARK_SQUARE_GAIN);  // e1 is a dark square
}

TEST_CASE("edit mode: leaving it waits for the board to match") {
    GameFixture f;
    f.setUpInitialPosition();
    f.game.setEditMode(true);
    f.move("e2", "e4");  // Rearranged while editing
    f.game.setEditMode(false);
    f.run(500);
    CHECK(has(status(f.game), "\"phase\":\"sync\""));
    // A "move" now must not be recorded until the board is back in sync.
    f.move("e4", "e3");
    CHECK_STR(f.pgn(), "");
    f.move("e3", "e2");
    CHECK(has(status(f.game), "\"phase\":\"play\""));
    f.move("e2", "e4");
    CHECK_STR(f.pgn(), "1. e4");
}

TEST_CASE("edit mode: a new position loaded while editing is used afterwards") {
    GameFixture f;
    f.setUpInitialPosition();
    f.game.setEditMode(true);
    const char* error = nullptr;
    REQUIRE(f.game.loadFEN("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1", &error));
    hw::setOccupancy((1ULL << sq("e8")) | (1ULL << sq("e2")) | (1ULL << sq("e1")));
    f.run(300);
    f.game.setEditMode(false);
    f.run(500);
    f.move("e2", "e4");
    CHECK_STR(f.fen(), "4k3/8/8/8/4P3/8/8/4K3 b - - 0 1");
}

TEST_CASE("edit mode: cancels the bot and asks again afterwards") {
    BotFixture f(PLAYER_HUMAN, PLAYER_BOT_EASY);
    f.setUpInitialPosition();
    f.move("e2", "e4");
    REQUIRE(f.engine.requests.size() == 1u);
    CHECK(f.engine.running);
    f.game.setEditMode(true);
    CHECK(!f.engine.running);
    f.engine.answers.push_back("e7e5");
    f.run(1000);
    CHECK_EQ(f.engine.requests.size(), 1u);  // No requests while editing
    f.game.setEditMode(false);
    f.run(500);
    CHECK_EQ(f.engine.requests.size(), 2u);
    f.move("e7", "e5");
    CHECK_STR(f.pgn(), "1. e4 e5");
}

TEST_CASE("loadFEN: rejects impossible positions with a reason") {
    GameFixture f;
    f.setUpInitialPosition();
    const char* error = nullptr;
    CHECK(!f.game.loadFEN("not a fen", &error));
    CHECK_STR(error, "Invalid FEN");
    CHECK(!f.game.loadFEN("4k3/8/8/8/8/8/8/8 w - - 0 1", &error));
    CHECK_STR(error, "Each side needs exactly one king");
    CHECK(!f.game.loadFEN("4k2P/8/8/8/8/8/8/4K3 w - - 0 1", &error));
    CHECK_STR(error, "Pawns cannot stand on the first or last rank");
    CHECK(!f.game.loadFEN("4k3/8/8/8/8/8/8/4K2r b - - 0 1", &error));  // White to have moved, still in check
    CHECK_STR(error, "The side that just moved is in check");
    CHECK_STR(f.fen(), "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

TEST_CASE("status json: describes the game for the web page") {
    BotFixture f(PLAYER_HUMAN, PLAYER_BOT_MEDIUM);
    f.run(100);
    std::string s = status(f.game);
    CHECK(has(s, "\"phase\":\"setup\""));
    CHECK(has(s, "\"white\":0,\"black\":2"));
    // Setup hints: e1 missing ('m'), a1 is square 0.
    size_t hints = s.find("\"hints\":\"");
    REQUIRE(hints != std::string::npos);
    CHECK_EQ(s[hints + 9 + sq("e1")], 'm');

    f.setUpInitialPosition();
    f.move("e2", "e4");
    s = status(f.game);
    CHECK(has(s, "\"phase\":\"bot-thinking\""));
    CHECK(has(s, "\"lastMove\":\"e2e4\""));
    CHECK(has(s, "\"turn\":\"b\""));

    f.engine.answers.push_back("e7e5");
    f.run(100);
    s = status(f.game);
    CHECK(has(s, "\"phase\":\"bot-move\""));
    CHECK(has(s, "\"botMove\":\"e7e5\",\"botSan\":\"e5\""));
    CHECK(has(s, "\"evaluation\":-30"));
    CHECK(has(s, "\"pgn\":\"1. e4\""));
}

TEST_CASE("status json: game over") {
    GameFixture f;
    f.setUpInitialPosition();
    f.move("f2", "f3");
    f.move("e7", "e5");
    f.move("g2", "g4");
    f.move("d8", "h4");
    std::string s = status(f.game);
    CHECK(has(s, "\"phase\":\"game-over\""));
    CHECK(has(s, "\"status\":\"checkmate\",\"result\":\"0-1\""));
    CHECK(has(s, "\"check\":true"));
}

TEST_CASE("status json: includes the sensor occupancy") {
    GameFixture f;
    f.place("a1");
    f.place("h8");
    std::string s = status(f.game);
    size_t at = s.find("\"occupancy\":\"");
    REQUIRE(at != std::string::npos);
    std::string occ = s.substr(at + 13, 64);
    CHECK_EQ(occ[sq("a1")], '1');
    CHECK_EQ(occ[sq("h8")], '1');
    CHECK_EQ(occ[sq("e4")], '0');
}

TEST_CASE("leds: dark squares get more drive, blue the most") {
    BoardDriver driver;
    driver.begin();
    driver.setSquareLED(0, 0, 0, 0, 255, 255);  // a1: dark
    driver.setSquareLED(0, 1, 0, 0, 255, 255);  // b1: light
    driver.showLEDs();
    uint32_t dark = hw::ledAt(chess::parseSquare("a1"));
    uint32_t light = hw::ledAt(chess::parseSquare("b1"));
    CHECK_EQ(hw::white(light), LIGHT_SQUARE_GAIN);
    CHECK_EQ(hw::blue(light), LIGHT_SQUARE_GAIN);
    CHECK_EQ(hw::white(dark), DARK_SQUARE_GAIN);
    CHECK_EQ(hw::blue(dark), DARK_SQUARE_BLUE_GAIN);
    CHECK(hw::white(dark) > hw::white(light));
}
