// Characterization tests for ChessEngine (move generation and rule checks).
#include "minitest.h"

#include "chess_engine.h"

#include <set>
#include <string>

namespace {

// Board coordinates as used by the firmware: row 0 = rank 1, col 0 = h-file.
int rowOf(const char* sq) { return sq[1] - '1'; }
int colOf(const char* sq) { return 7 - (sq[0] - 'a'); }
std::string squareName(int row, int col) {
    std::string s;
    s += (char)('a' + (7 - col));
    s += (char)('1' + row);
    return s;
}

struct TestBoard {
    char b[8][8];
    TestBoard() { clear(); }
    void clear() {
        for (auto& row : b)
            for (char& c : row) c = ' ';
    }
    void put(const char* sq, char piece) { b[rowOf(sq)][colOf(sq)] = piece; }
    char at(const char* sq) const { return b[rowOf(sq)][colOf(sq)]; }
    static TestBoard initial() {
        TestBoard t;
        const char* back = "RNBQKBNR";  // a..h
        for (int f = 0; f < 8; f++) {
            char sq1[3] = {(char)('a' + f), '1', 0};
            char sq2[3] = {(char)('a' + f), '2', 0};
            char sq7[3] = {(char)('a' + f), '7', 0};
            char sq8[3] = {(char)('a' + f), '8', 0};
            t.put(sq1, back[f]);
            t.put(sq2, 'P');
            t.put(sq7, 'p');
            t.put(sq8, back[f] + ('a' - 'A'));
        }
        return t;
    }
};

std::set<std::string> movesFrom(ChessEngine& engine, const TestBoard& t, const char* sq, const GameState* gs) {
    int count = 0;
    int moves[28][2];
    engine.getPossibleMoves(t.b, rowOf(sq), colOf(sq), count, moves, gs);
    std::set<std::string> result;
    for (int i = 0; i < count; i++) result.insert(squareName(moves[i][0], moves[i][1]));
    return result;
}

int totalMoves(ChessEngine& engine, const TestBoard& t, char color, const GameState* gs) {
    int total = 0;
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++) {
            char p = t.b[r][c];
            if (p == ' ') continue;
            bool white = p >= 'A' && p <= 'Z';
            if ((color == 'w') != white) continue;
            int count = 0;
            int moves[28][2];
            engine.getPossibleMoves(t.b, r, c, count, moves, gs);
            total += count;
        }
    return total;
}

using Set = std::set<std::string>;

}  // namespace

TEST_CASE("engine: initial position has 20 moves for each side") {
    ChessEngine engine;
    GameState gs;
    TestBoard t = TestBoard::initial();
    CHECK_EQ(totalMoves(engine, t, 'w', &gs), 20);
    gs.isWhiteTurn = false;
    CHECK_EQ(totalMoves(engine, t, 'b', &gs), 20);
}

TEST_CASE("engine: initial position has king on e1 and queen on d1") {
    TestBoard t = TestBoard::initial();
    CHECK_EQ(t.at("e1"), 'K');
    CHECK_EQ(t.at("d1"), 'Q');
    CHECK_EQ(t.at("e8"), 'k');
    CHECK_EQ(t.at("d8"), 'q');
}

TEST_CASE("engine: knight and pawn moves from the initial position") {
    ChessEngine engine;
    GameState gs;
    TestBoard t = TestBoard::initial();
    CHECK(movesFrom(engine, t, "b1", &gs) == (Set{"a3", "c3"}));
    CHECK(movesFrom(engine, t, "e2", &gs) == (Set{"e3", "e4"}));
    CHECK(movesFrom(engine, t, "d7", &gs) == (Set{"d6", "d5"}));
    CHECK(movesFrom(engine, t, "a1", &gs).empty());
}

TEST_CASE("engine: pinned piece cannot leave the pin line") {
    ChessEngine engine;
    GameState gs;
    TestBoard t;
    t.put("e1", 'K');
    t.put("e2", 'N');  // pinned by rook on e8
    t.put("e8", 'r');
    t.put("a8", 'k');
    CHECK(movesFrom(engine, t, "e2", &gs).empty());
}

TEST_CASE("engine: king cannot step into check") {
    ChessEngine engine;
    GameState gs;
    gs.whiteCanCastleKingside = gs.whiteCanCastleQueenside = false;
    TestBoard t;
    t.put("e1", 'K');
    t.put("d8", 'r');  // covers the d-file
    t.put("h8", 'k');
    Set moves = movesFrom(engine, t, "e1", &gs);
    CHECK(moves.count("d1") == 0);
    CHECK(moves.count("d2") == 0);
    CHECK(moves.count("f1") == 1);
}

TEST_CASE("engine: castling both sides when path is clear") {
    ChessEngine engine;
    GameState gs;
    TestBoard t;
    t.put("e1", 'K');
    t.put("a1", 'R');
    t.put("h1", 'R');
    t.put("e8", 'k');
    Set moves = movesFrom(engine, t, "e1", &gs);
    CHECK(moves.count("g1") == 1);
    CHECK(moves.count("c1") == 1);
}

TEST_CASE("engine: no castling out of check or through an attacked square") {
    ChessEngine engine;
    GameState gs;
    TestBoard t;
    t.put("e1", 'K');
    t.put("a1", 'R');
    t.put("h1", 'R');
    t.put("a8", 'k');
    t.put("f8", 'r');  // attacks f1
    Set moves = movesFrom(engine, t, "e1", &gs);
    CHECK(moves.count("g1") == 0);
    CHECK(moves.count("c1") == 1);

    t.put("f8", ' ');
    t.put("e8", 'r');  // gives check
    moves = movesFrom(engine, t, "e1", &gs);
    CHECK(moves.count("g1") == 0);
    CHECK(moves.count("c1") == 0);
}

TEST_CASE("engine: castling rights are lost after king or rook moves") {
    ChessEngine engine;
    GameState gs;
    TestBoard t = TestBoard::initial();
    engine.updateGameStateAfterMove(t.b, rowOf("h1"), colOf("h1"), rowOf("h2"), colOf("h2"), 'R', ' ', gs);
    CHECK(!gs.whiteCanCastleKingside);
    CHECK(gs.whiteCanCastleQueenside);
    engine.updateGameStateAfterMove(t.b, rowOf("e8"), colOf("e8"), rowOf("e7"), colOf("e7"), 'k', ' ', gs);
    CHECK(!gs.blackCanCastleKingside);
    CHECK(!gs.blackCanCastleQueenside);
}

TEST_CASE("engine: en passant is offered right after a double pawn push") {
    ChessEngine engine;
    GameState gs;
    TestBoard t;
    t.put("e1", 'K');
    t.put("e8", 'k');
    t.put("e5", 'P');
    t.put("d7", 'p');
    // Black plays d7-d5.
    t.put("d7", ' ');
    t.put("d5", 'p');
    engine.updateGameStateAfterMove(t.b, rowOf("d7"), colOf("d7"), rowOf("d5"), colOf("d5"), 'p', ' ', gs);
    CHECK_EQ(gs.enPassantRow, rowOf("d6"));
    CHECK_EQ(gs.enPassantCol, colOf("d6"));
    Set moves = movesFrom(engine, t, "e5", &gs);
    CHECK(moves == (Set{"e6", "d6"}));
}

TEST_CASE("engine: fool's mate is checkmate") {
    ChessEngine engine;
    GameState gs;
    TestBoard t = TestBoard::initial();
    t.put("f2", ' ');
    t.put("f3", 'P');
    t.put("g2", ' ');
    t.put("g4", 'P');
    t.put("e7", ' ');
    t.put("e5", 'p');
    t.put("d8", ' ');
    t.put("h4", 'q');
    gs.isWhiteTurn = true;
    CHECK_EQ(engine.getGameResult(t.b, &gs), GAME_CHECKMATE);
}

TEST_CASE("engine: stalemate and check are detected") {
    ChessEngine engine;
    GameState gs;
    gs.whiteCanCastleKingside = gs.whiteCanCastleQueenside = false;
    gs.blackCanCastleKingside = gs.blackCanCastleQueenside = false;
    TestBoard t;
    t.put("h8", 'k');
    t.put("f7", 'Q');
    t.put("g6", 'K');
    gs.isWhiteTurn = false;
    CHECK_EQ(engine.getGameResult(t.b, &gs), GAME_STALEMATE);

    t.put("f7", ' ');
    t.put("e8", 'Q');
    CHECK_EQ(engine.getGameResult(t.b, &gs), GAME_CHECKMATE);

    t.put("g6", ' ');
    t.put("a1", 'K');
    CHECK_EQ(engine.getGameResult(t.b, &gs), GAME_CHECK);
}

TEST_CASE("engine: pawn promotion detection") {
    ChessEngine engine;
    CHECK(engine.isPawnPromotion('P', 7));
    CHECK(!engine.isPawnPromotion('P', 6));
    CHECK(engine.isPawnPromotion('p', 0));
    CHECK(!engine.isPawnPromotion('Q', 7));
    CHECK_EQ(engine.getPromotedPiece('P'), 'Q');
    CHECK_EQ(engine.getPromotedPiece('p'), 'q');
}
