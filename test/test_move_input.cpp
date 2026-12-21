// Tests for chess::MoveInput: turning sensor occupancy changes into moves.
#include "minitest.h"

#include "move_input.h"

#include <string>
#include <vector>

using chess::Hint;
using chess::MoveInput;
using chess::Move;
using chess::Position;

namespace {

int sq(const char* name) { return chess::parseSquare(name); }
uint64_t bit(const char* name) { return (uint64_t)1 << sq(name); }

std::string uci(const Move& m) {
    char buf[6];
    Position::moveToUci(m, buf);
    return buf;
}

// Drives a MoveInput with simulated sensor readings and time.
struct Sim {
    MoveInput input;
    Position pos;
    uint64_t sensors;
    unsigned long now = 1000;
    std::vector<std::string> moves;  // Completed moves, in order

    explicit Sim(const Position& p, bool requireSync = false) : pos(p), sensors(p.occupancy()) {
        input.begin(pos, requireSync);
        tick(0);
    }

    // Advances time in 10 ms steps, feeding the current sensor state.
    void wait(unsigned long ms) {
        for (unsigned long t = 0; t < ms; t += 10) tick(10);
    }
    void tick(unsigned long ms) {
        now += ms;
        Move m;
        if (input.update(sensors, now, m)) {
            moves.push_back(uci(m));
            pos.makeMove(m);
            input.begin(pos, false);
        }
    }

    void lift(const char* square, unsigned long holdMs = 100) {
        sensors &= ~bit(square);
        wait(holdMs);
    }
    void place(const char* square, unsigned long holdMs = 100) {
        sensors |= bit(square);
        wait(holdMs);
    }
    // Lift then place, then wait for the move to settle.
    void move(const char* from, const char* to) {
        lift(from);
        place(to);
        wait(MoveInput::SETTLE_MS + 50);
    }
    Hint hint(const char* square) const { return input.hint(sq(square)); }
};

Position fen(const char* text) {
    Position p;
    REQUIRE(p.fromFEN(text));
    return p;
}

using Moves = std::vector<std::string>;

}  // namespace

TEST_CASE("input: sync mode until the board matches, then play") {
    MoveInput input;
    input.begin(Position::initial(), true);
    Move m;
    input.update(0, 0, m);  // Empty board
    CHECK(input.mode() == MoveInput::Mode::Sync);
    CHECK(input.hint(sq("e1")) == Hint::Missing);
    CHECK(input.hint(sq("e4")) == Hint::None);

    uint64_t occ = bit("e1") | bit("e4");
    input.update(occ, 100, m);
    input.update(occ, 200, m);
    CHECK(input.hint(sq("e1")) == Hint::Present);
    CHECK(input.hint(sq("e4")) == Hint::Misplaced);

    occ = Position::initial().occupancy();
    input.update(occ, 300, m);
    input.update(occ, 400, m);
    CHECK(input.mode() == MoveInput::Mode::Play);
    CHECK(input.boardMatches());
    CHECK(input.hint(sq("e1")) == Hint::None);
}

TEST_CASE("input: quiet move with hints while the piece is lifted") {
    Sim s(Position::initial());
    s.lift("e2");
    CHECK(s.hint("e2") == Hint::Origin);
    CHECK(s.hint("e3") == Hint::Destination);
    CHECK(s.hint("e4") == Hint::Destination);
    CHECK(s.hint("d3") == Hint::None);
    s.place("e4");
    CHECK(s.moves.empty());  // Not settled yet
    s.wait(MoveInput::SETTLE_MS);
    CHECK(s.moves == (Moves{"e2e4"}));
    CHECK(s.hint("e4") == Hint::None);
}

TEST_CASE("input: putting the piece back cancels") {
    Sim s(Position::initial());
    s.lift("g1", 500);
    s.place("g1", 1000);
    CHECK(s.moves.empty());
    CHECK(s.hint("g1") == Hint::None);
    CHECK(s.input.boardMatches());
}

TEST_CASE("input: sliding a pawn over e3 to e4 is one move") {
    Sim s(Position::initial());
    s.lift("e2", 50);
    s.place("e3", 120);  // Passes over e3 briefly
    s.lift("e3", 20);
    s.place("e4");
    s.wait(MoveInput::SETTLE_MS + 50);
    CHECK(s.moves == (Moves{"e2e4"}));
}

TEST_CASE("input: sensor glitches shorter than the debounce time are ignored") {
    Sim s(Position::initial());
    s.lift("a2", 30);
    s.place("a2", 30);
    s.lift("a2", 30);
    s.place("a2", 500);
    CHECK(s.moves.empty());
    CHECK(s.hint("a2") == Hint::None);
}

TEST_CASE("input: capture lifting the capturing piece first") {
    Sim s(Position::initial());
    s.move("e2", "e4");
    s.move("d7", "d5");
    s.lift("e4");
    CHECK(s.hint("d5") == Hint::Capture);
    s.lift("d5");
    s.place("d5");
    s.wait(MoveInput::SETTLE_MS);
    CHECK(s.moves == (Moves{"e2e4", "d7d5", "e4d5"}));
}

TEST_CASE("input: capture lifting the captured piece first") {
    Sim s(Position::initial());
    s.move("e2", "e4");
    s.move("d7", "d5");
    s.lift("d5", 1000);  // Take the black pawn off and think a while
    CHECK(s.hint("d5") == Hint::Capture);
    CHECK(s.moves.size() == 2u);
    s.lift("e4");
    s.place("d5");
    s.wait(MoveInput::SETTLE_MS);
    CHECK(s.moves == (Moves{"e2e4", "d7d5", "e4d5"}));
}

TEST_CASE("input: holding the capturing piece does not complete a capture") {
    Sim s(Position::initial());
    s.move("e2", "e4");
    s.move("d7", "d5");
    s.lift("e4", 5000);
    CHECK(s.moves.size() == 2u);
    CHECK(s.hint("e4") == Hint::Origin);
}

TEST_CASE("input: castling king first, then rook") {
    Sim s(fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
    s.lift("e1");
    CHECK(s.hint("g1") == Hint::Destination);
    CHECK(s.hint("c1") == Hint::Destination);
    s.place("g1", 1000);  // King on g1, rook not moved yet: not a move on its own
    CHECK(s.moves.empty());
    s.lift("h1");
    CHECK(s.hint("f1") == Hint::MoveTo);
    s.place("f1");
    s.wait(MoveInput::SETTLE_MS);
    CHECK(s.moves == (Moves{"e1g1"}));
    CHECK_EQ(s.pos.at("f1"), 'R');
}

TEST_CASE("input: queenside castling with king and rook lifted together") {
    Sim s(fen("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1"));
    s.lift("e8");
    s.lift("a8");
    CHECK(s.hint("e8") == Hint::Origin);
    s.place("c8");
    s.place("d8");
    s.wait(MoveInput::SETTLE_MS);
    CHECK(s.moves == (Moves{"e8c8"}));
}

TEST_CASE("input: en passant, removing the captured pawn last or first") {
    const char* start = "rnbqkbnr/1pp1pppp/p7/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3";
    {
        Sim s(fen(start));
        s.lift("e5");
        CHECK(s.hint("d6") == Hint::Capture);
        CHECK(s.hint("d5") == Hint::RemovePiece);
        s.place("d6", 1000);
        CHECK(s.moves.empty());  // Pawn on d5 still there
        s.lift("d5");
        s.wait(MoveInput::SETTLE_MS);
        CHECK(s.moves == (Moves{"e5d6"}));
    }
    {
        Sim s(fen(start));
        s.lift("d5");
        s.lift("e5");
        s.place("d6");
        s.wait(MoveInput::SETTLE_MS);
        CHECK(s.moves == (Moves{"e5d6"}));
    }
}

TEST_CASE("input: promotion becomes a queen") {
    Sim s(fen("8/4P3/8/8/8/8/k7/4K3 w - - 0 1"));
    s.move("e7", "e8");
    CHECK(s.moves == (Moves{"e7e8q"}));
    CHECK_EQ(s.pos.at("e8"), 'Q');
}

TEST_CASE("input: illegal placement is flagged and not accepted") {
    Sim s(Position::initial());
    s.lift("g1");
    s.place("g3", 1000);
    CHECK(s.moves.empty());
    CHECK(s.hint("g3") == Hint::Misplaced);
    CHECK(s.hint("g1") == Hint::Origin);
    // Correct it.
    s.lift("g3");
    s.place("f3");
    s.wait(MoveInput::SETTLE_MS);
    CHECK(s.moves == (Moves{"g1f3"}));
}

TEST_CASE("input: lifting an opponent piece that cannot be captured asks to put it back") {
    Sim s(Position::initial());
    s.lift("e7", 500);
    CHECK(s.hint("e7") == Hint::Missing);
    s.place("e7");
    CHECK(s.hint("e7") == Hint::None);
    CHECK(s.moves.empty());
}

TEST_CASE("input: two own pieces lifted at once") {
    Sim s(Position::initial());
    s.lift("b1");
    s.lift("g1");
    CHECK(s.hint("b1") == Hint::Missing);
    CHECK(s.hint("g1") == Hint::Missing);
    s.place("b1");
    CHECK(s.hint("g1") == Hint::Origin);
}

TEST_CASE("input: required move guides the player and rejects other moves") {
    Sim s(Position::initial());
    Move bot;
    REQUIRE(s.pos.parseUciMove("g1f3", bot));
    s.input.setRequiredMove(bot);
    s.tick(10);
    CHECK(s.hint("g1") == Hint::MoveFrom);
    CHECK(s.hint("f3") == Hint::MoveTo);

    s.move("e2", "e4");  // Legal, but not the required move
    CHECK(s.moves.empty());
    CHECK(s.hint("e2") == Hint::Missing);
    CHECK(s.hint("e4") == Hint::Misplaced);
    s.lift("e4");
    s.place("e2");
    s.move("g1", "f3");
    CHECK(s.moves == (Moves{"g1f3"}));
}

TEST_CASE("input: required capture needs the captured piece removed") {
    Sim s(fen("4k3/8/8/3p4/4P3/8/8/4K3 w - - 0 1"));
    Move bot;
    REQUIRE(s.pos.parseUciMove("e4d5", bot));
    s.input.setRequiredMove(bot);
    s.tick(10);
    CHECK(s.hint("d5") == Hint::RemovePiece);
    s.lift("e4", 2000);
    CHECK(s.moves.empty());
    s.lift("d5");
    CHECK(s.hint("d5") == Hint::MoveTo);
    s.place("d5");
    s.wait(MoveInput::SETTLE_MS);
    CHECK(s.moves == (Moves{"e4d5"}));
}

TEST_CASE("input: required castling shows the rook") {
    Sim s(fen("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1"));
    Move bot;
    REQUIRE(s.pos.parseUciMove("e8g8", bot));
    s.input.setRequiredMove(bot);
    s.tick(10);
    CHECK(s.hint("e8") == Hint::MoveFrom);
    CHECK(s.hint("g8") == Hint::MoveTo);
    CHECK(s.hint("h8") == Hint::MoveFrom);
    CHECK(s.hint("f8") == Hint::MoveTo);
    s.move("e8", "g8");
    s.move("h8", "f8");
    CHECK(s.moves == (Moves{"e8g8"}));
}

TEST_CASE("input: after undo the board must match before moves are detected") {
    // White played e2e4; the game undoes it while the pawn is still on e4.
    Sim s(Position::initial());
    s.move("e2", "e4");
    REQUIRE(s.moves.size() == 1u);
    s.pos = Position::initial();
    s.input.begin(s.pos, true);
    s.wait(1000);
    // The physical board shows exactly the position after e2e4, which would
    // match the legal move e2e4 - but it must not be replayed.
    CHECK(s.moves.size() == 1u);
    CHECK(s.input.mode() == MoveInput::Mode::Sync);
    CHECK(s.hint("e2") == Hint::Missing);
    CHECK(s.hint("e4") == Hint::Misplaced);
    s.lift("e4");
    s.place("e2");
    CHECK(s.input.mode() == MoveInput::Mode::Play);
    s.move("d2", "d4");
    CHECK(s.moves == (Moves{"e2e4", "d2d4"}));
}

TEST_CASE("input: no detection while waiting for the next position") {
    MoveInput input;
    Position p = Position::initial();
    input.begin(p, false);
    Move m;
    uint64_t occ = p.occupancy();
    unsigned long t = 0;
    input.update(occ, t, m);
    occ = (occ & ~bit("e2")) | bit("e4");
    bool done = false;
    for (int i = 0; i < 100 && !done; i++) done = input.update(occ, t += 10, m);
    REQUIRE(done);
    CHECK(input.mode() == MoveInput::Mode::WaitingForPosition);
    // Further changes are ignored until begin() is called.
    occ = (occ & ~bit("e7")) | bit("e5");
    for (int i = 0; i < 100; i++) CHECK(!input.update(occ, t += 10, m));
}

TEST_CASE("input: resync uses fresh readings, not the last stable one") {
    // The board matched, then pieces were moved while nobody was polling the
    // input (move detection paused). A resync must not trust the old reading.
    Sim s(Position::initial());
    s.wait(200);
    s.sensors = (s.sensors & ~bit("d2")) | bit("d4");  // d2-d4 played while paused
    s.input.begin(s.pos, true);
    s.wait(1000);
    CHECK(s.moves.empty());
    CHECK(s.input.mode() == MoveInput::Mode::Sync);
    CHECK(s.hint("d4") == Hint::Misplaced);
    s.lift("d4");
    s.place("d2");
    CHECK(s.input.mode() == MoveInput::Mode::Play);
}

TEST_CASE("input: locked input accepts no moves and shows differences") {
    Sim s(Position::initial());
    s.input.lock();
    s.tick(10);
    CHECK(s.input.isLocked());
    CHECK(!s.input.hasRequiredMove());
    s.move("e2", "e4");
    CHECK(s.moves.empty());
    CHECK(s.hint("e2") == Hint::Missing);
    CHECK(s.hint("e4") == Hint::Misplaced);
    s.lift("e4");
    s.place("e2");
    CHECK(s.hint("e2") == Hint::None);
    s.input.clearRequiredMove();
    s.move("e2", "e4");
    CHECK(s.moves == (Moves{"e2e4"}));
}

TEST_CASE("input: a flickering sensor elsewhere does not block move detection") {
    // A marginal sensor under a piece that is not moving drops out now and
    // then. The move on the other side of the board must still be detected.
    Sim s(Position::initial());
    uint64_t a8 = bit("a8");
    auto flickerWait = [&](unsigned long ms) {
        for (unsigned long t = 0; t < ms; t += 10) {
            s.sensors = ((t / 10) % 3 == 0) ? (s.sensors & ~a8) : (s.sensors | a8);
            s.tick(10);
        }
        s.sensors |= a8;
    };
    s.sensors &= ~bit("e2");
    flickerWait(150);
    s.sensors |= bit("e4");
    flickerWait(MoveInput::SETTLE_MS + 200);
    CHECK(s.moves == (Moves{"e2e4"}));
    CHECK(s.hint("a8") == Hint::None);
}

TEST_CASE("input: a single-sample glitch does not count as a lift") {
    Sim s(Position::initial());
    s.sensors &= ~bit("e2");
    s.tick(10);
    s.sensors |= bit("e2");
    s.wait(200);
    CHECK(s.hint("e2") == Hint::None);
    CHECK(s.hint("e4") == Hint::None);
}
