// Tests for chess::Position: FEN, move generation (perft), and rule details.
#include "minitest.h"

#include "chess_position.h"

#include <set>
#include <string>

using chess::Move;
using chess::MoveList;
using chess::Position;

namespace {

uint64_t perft(const Position& pos, int depth) {
    MoveList list;
    pos.legalMoves(list);
    if (depth == 1) return (uint64_t)list.count;
    uint64_t nodes = 0;
    for (int i = 0; i < list.count; i++) {
        Position next = pos;
        next.makeMove(list[i]);
        nodes += perft(next, depth - 1);
    }
    return nodes;
}

Position fen(const char* text) {
    Position p;
    REQUIRE(p.fromFEN(text));
    return p;
}

std::string toFEN(const Position& p) {
    char buf[100];
    p.toFEN(buf, sizeof(buf));
    return buf;
}

std::set<std::string> uciMovesFrom(const Position& p, const char* square) {
    MoveList list;
    p.legalMovesFrom(chess::parseSquare(square), list);
    std::set<std::string> out;
    for (int i = 0; i < list.count; i++) {
        char uci[6];
        Position::moveToUci(list[i], uci);
        out.insert(uci);
    }
    return out;
}

Position play(Position p, std::initializer_list<const char*> moves) {
    for (const char* uci : moves) {
        Move m;
        REQUIRE(p.parseUciMove(uci, m));
        p.makeMove(m);
    }
    return p;
}

using Set = std::set<std::string>;

const char* KIWIPETE = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";

}  // namespace

// Perft node counts from https://www.chessprogramming.org/Perft_Results

TEST_CASE("perft: initial position") {
    Position p = Position::initial();
    CHECK_EQ(perft(p, 1), 20u);
    CHECK_EQ(perft(p, 2), 400u);
    CHECK_EQ(perft(p, 3), 8902u);
    CHECK_EQ(perft(p, 4), 197281u);
}

TEST_CASE("perft: kiwipete (castling, en passant, promotions, pins)") {
    Position p = fen(KIWIPETE);
    CHECK_EQ(perft(p, 1), 48u);
    CHECK_EQ(perft(p, 2), 2039u);
    CHECK_EQ(perft(p, 3), 97862u);
}

TEST_CASE("perft: position 3 (en passant discovered checks)") {
    Position p = fen("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1");
    CHECK_EQ(perft(p, 1), 14u);
    CHECK_EQ(perft(p, 2), 191u);
    CHECK_EQ(perft(p, 3), 2812u);
    CHECK_EQ(perft(p, 4), 43238u);
}

TEST_CASE("perft: position 4 (promotion captures, black castling)") {
    Position p = fen("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1");
    CHECK_EQ(perft(p, 1), 6u);
    CHECK_EQ(perft(p, 2), 264u);
    CHECK_EQ(perft(p, 3), 9467u);
}

TEST_CASE("perft: position 5") {
    Position p = fen("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8");
    CHECK_EQ(perft(p, 1), 44u);
    CHECK_EQ(perft(p, 2), 1486u);
    CHECK_EQ(perft(p, 3), 62379u);
}

TEST_CASE("perft: position 6") {
    Position p = fen("r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10");
    CHECK_EQ(perft(p, 1), 46u);
    CHECK_EQ(perft(p, 2), 2079u);
    CHECK_EQ(perft(p, 3), 89890u);
}

TEST_CASE("fen: round trip of the initial position and kiwipete") {
    CHECK_STR(toFEN(Position::initial()), "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    CHECK_STR(toFEN(fen(KIWIPETE)), KIWIPETE);
    CHECK_STR(toFEN(fen("8/8/8/8/8/8/8/K6k b - - 12 40")), "8/8/8/8/8/8/8/K6k b - - 12 40");
}

TEST_CASE("fen: squares map to standard coordinates") {
    Position p = Position::initial();
    CHECK_EQ(p.at("e1"), 'K');
    CHECK_EQ(p.at("d1"), 'Q');
    CHECK_EQ(p.at("a1"), 'R');
    CHECK_EQ(p.at("h8"), 'r');
    CHECK_EQ(p.at(0), 'R');   // a1
    CHECK_EQ(p.at(4), 'K');   // e1
    CHECK_EQ(p.at(60), 'k');  // e8
}

TEST_CASE("fen: placement only gets default fields") {
    Position p = fen("4k3/8/8/8/8/8/8/4K3");
    CHECK(p.whiteToMove);
    CHECK_EQ((int)p.castling, 0);
    CHECK_EQ((int)p.enPassant, chess::NO_SQUARE);
    CHECK_EQ(p.fullmoveNumber, 1);
}

TEST_CASE("fen: rejects malformed placement") {
    Position p = Position::initial();
    CHECK(!p.fromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP w KQkq - 0 1"));   // 7 ranks
    CHECK(!p.fromFEN("rnbqkbnr/ppppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w - - 0 1"));  // 9 files
    CHECK(!p.fromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNX w - - 0 1"));
    CHECK(!p.fromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR x - - 0 1"));
    CHECK(!p.fromFEN(""));
    // Failed parses leave the position untouched.
    CHECK_STR(toFEN(p), "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

TEST_CASE("fen: castling rights that do not match the placement are dropped") {
    Position p = fen("4k3/8/8/8/8/8/8/R3K3 w KQkq - 0 1");
    CHECK_EQ((int)p.castling, (int)chess::CASTLE_WHITE_QUEENSIDE);
}

TEST_CASE("attacks: pawns attack diagonally, not forward") {
    Position p = fen("4k3/8/8/8/4p3/8/8/4K3 w - - 0 1");
    CHECK(p.isAttacked(chess::parseSquare("d3"), false));
    CHECK(p.isAttacked(chess::parseSquare("f3"), false));
    CHECK(!p.isAttacked(chess::parseSquare("e3"), false));
    CHECK(!p.isAttacked(chess::parseSquare("d5"), false));
}

TEST_CASE("castling: not through a square attacked by a pawn") {
    // Black pawn on g2 attacks f1 and h1: white may not castle kingside.
    Position p = fen("4k3/8/8/8/8/8/6p1/R3K2R w KQ - 0 1");
    Set moves = uciMovesFrom(p, "e1");
    CHECK(moves.count("e1g1") == 0);
    CHECK(moves.count("e1c1") == 1);
}

TEST_CASE("castling: b-file attack does not prevent queenside castling") {
    Position p = fen("1r2k3/8/8/8/8/8/8/R3K3 w Q - 0 1");
    CHECK(uciMovesFrom(p, "e1").count("e1c1") == 1);
    // But a piece on b1 does.
    p.set("b1", 'N');
    CHECK(uciMovesFrom(p, "e1").count("e1c1") == 0);
}

TEST_CASE("castling: move places the rook and clears rights") {
    Position p = play(fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"), {"e1g1", "e8c8"});
    CHECK_EQ(p.at("g1"), 'K');
    CHECK_EQ(p.at("f1"), 'R');
    CHECK_EQ(p.at("h1"), ' ');
    CHECK_EQ(p.at("c8"), 'k');
    CHECK_EQ(p.at("d8"), 'r');
    CHECK_EQ(p.at("a8"), ' ');
    CHECK_EQ((int)p.castling, 0);
}

TEST_CASE("castling: capturing a rook removes the right") {
    Position p = play(fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"), {"a1a8"});
    CHECK_EQ((int)p.castling, (int)(chess::CASTLE_WHITE_KINGSIDE | chess::CASTLE_BLACK_KINGSIDE));
}

TEST_CASE("en passant: capture removes the passed pawn and is only available once") {
    Position p = play(Position::initial(), {"e2e4", "a7a6", "e4e5", "d7d5"});
    CHECK_STR(toFEN(p), "rnbqkbnr/1pp1pppp/p7/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3");
    Move m;
    REQUIRE(p.parseUciMove("e5d6", m));
    CHECK(m.isEnPassant());
    chess::MoveEffects fx = p.effectsOf(m);
    CHECK_EQ(fx.capturedSquare, chess::parseSquare("d5"));
    Position after = p;
    after.makeMove(m);
    CHECK_EQ(after.at("d5"), ' ');
    CHECK_EQ(after.at("d6"), 'P');

    // If white plays something else first, the right is gone.
    Position later = play(p, {"h2h3", "h7h6"});
    CHECK(!later.parseUciMove("e5d6", m));
}

TEST_CASE("en passant: square only recorded when a capture is possible") {
    Position p = play(Position::initial(), {"e2e4"});
    CHECK_EQ((int)p.enPassant, chess::NO_SQUARE);
}

TEST_CASE("en passant: not allowed when it exposes the king") {
    // Classic horizontal pin along the 5th rank.
    Position p = fen("8/8/8/KPp4r/8/8/8/7k w - c6 0 1");
    CHECK(uciMovesFrom(p, "b5").count("b5c6") == 0);
}

TEST_CASE("promotion: all four pieces, UCI letter selects the piece") {
    Position p = fen("8/4P3/8/8/8/8/k7/4K3 w - - 0 1");
    CHECK(uciMovesFrom(p, "e7") == (Set{"e7e8q", "e7e8r", "e7e8b", "e7e8n"}));
    Move m;
    REQUIRE(p.parseUciMove("e7e8n", m));
    p.makeMove(m);
    CHECK_EQ(p.at("e8"), 'N');
    // Without a letter the move is ambiguous for UCI but findLegalMove defaults to queen.
    Position q = fen("8/4P3/8/8/8/8/k7/4K3 w - - 0 1");
    REQUIRE(q.findLegalMove(chess::parseSquare("e7"), chess::parseSquare("e8"), ' ', m));
    CHECK_EQ(m.promotion, 'Q');
}

TEST_CASE("uci: rejects illegal and malformed moves") {
    Position p = Position::initial();
    Move m;
    CHECK(!p.parseUciMove("e2e5", m));
    CHECK(!p.parseUciMove("e7e5", m));  // wrong side
    CHECK(!p.parseUciMove("z2e4", m));
    CHECK(!p.parseUciMove("e2", m));
    CHECK(!p.parseUciMove(nullptr, m));
    CHECK(p.parseUciMove("g1f3", m));
}

TEST_CASE("clocks: halfmove and fullmove counters") {
    Position p = play(Position::initial(), {"g1f3", "g8f6", "f3g1"});
    CHECK_EQ(p.halfmoveClock, 3);
    CHECK_EQ(p.fullmoveNumber, 2);
    p = play(p, {"e7e5"});
    CHECK_EQ(p.halfmoveClock, 0);
    CHECK_EQ(p.fullmoveNumber, 3);
}

TEST_CASE("status: check, mate and stalemate") {
    Position mate = play(Position::initial(), {"f2f3", "e7e5", "g2g4", "d8h4"});
    CHECK(mate.inCheck());
    CHECK(!mate.hasLegalMove());

    Position stalemate = fen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
    CHECK(!stalemate.inCheck());
    CHECK(!stalemate.hasLegalMove());

    CHECK(Position::initial().hasLegalMove());
}

TEST_CASE("status: insufficient material") {
    CHECK(fen("8/8/8/4k3/8/8/8/4K3 w - - 0 1").insufficientMaterial());
    CHECK(fen("8/8/8/4k3/8/8/8/4KN2 w - - 0 1").insufficientMaterial());
    CHECK(fen("8/8/8/4k3/8/8/8/4KB2 w - - 0 1").insufficientMaterial());
    // Bishops on the same colour squares (f1 and c8 are both light).
    CHECK(fen("2b5/8/8/4k3/8/8/8/4KB2 w - - 0 1").insufficientMaterial());
    // Opposite coloured bishops can mate (in theory).
    CHECK(!fen("1b6/8/8/4k3/8/8/8/4KB2 w - - 0 1").insufficientMaterial());
    CHECK(!fen("8/8/8/4k3/8/8/8/4KNN1 w - - 0 1").insufficientMaterial());
    CHECK(!fen("8/8/8/4k3/8/8/4P3/4K3 w - - 0 1").insufficientMaterial());
    CHECK(!Position::initial().insufficientMaterial());
}

TEST_CASE("repetition key: same for transposed positions, differs by side to move") {
    Position a = play(Position::initial(), {"g1f3", "g8f6", "f3g1", "f6g8"});
    Position b = Position::initial();
    CHECK(a.repetitionKey() == b.repetitionKey());
    Position c = play(Position::initial(), {"g1f3"});
    Position d = play(Position::initial(), {"g1f3", "g8f6", "f3g1", "f6g8", "g1f3"});
    CHECK(c.repetitionKey() == d.repetitionKey());
    CHECK(c.repetitionKey() != a.repetitionKey());
}

TEST_CASE("occupancy: bit per occupied square") {
    Position p = fen("8/8/8/8/8/8/8/R6K w - - 0 1");
    CHECK_EQ(p.occupancy(), (uint64_t)((1ULL << 0) | (1ULL << 7)));
}
