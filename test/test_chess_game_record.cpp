// Tests for chess::GameRecord: undo, draw rules, SAN and PGN.
#include "minitest.h"

#include "chess_game_record.h"

#include <string>

using chess::GameRecord;
using chess::GameStatus;
using chess::Move;
using chess::Position;

namespace {

Position fen(const char* text) {
    Position p;
    REQUIRE(p.fromFEN(text));
    return p;
}

void playAll(GameRecord& game, std::initializer_list<const char*> moves) {
    for (const char* uci : moves) {
        Move m;
        if (!game.position().parseUciMove(uci, m)) {
            minitest::reportFailure(__FILE__, __LINE__, std::string("illegal move in test: ") + uci);
            throw minitest::RequireFailed();
        }
        REQUIRE(game.play(m));
    }
}

std::string san(const char* fenText, const char* uci) {
    Position p = fen(fenText);
    Move m;
    REQUIRE(p.parseUciMove(uci, m));
    char out[16];
    chess::moveToSan(p, m, out);
    return out;
}

std::string pgn(const GameRecord& game) {
    char buf[2048];
    game.writePgn(buf, sizeof(buf));
    return buf;
}

std::string fenOf(const Position& p) {
    char buf[100];
    p.toFEN(buf, sizeof(buf));
    return buf;
}

}  // namespace

TEST_CASE("record: play rejects illegal moves") {
    GameRecord game;
    Move m;
    m.from = (int8_t)chess::parseSquare("e2");
    m.to = (int8_t)chess::parseSquare("e5");
    CHECK(!game.play(m));
    CHECK_EQ(game.plyCount(), 0);
}

TEST_CASE("record: undo restores the exact position including rights and en passant") {
    GameRecord game;
    playAll(game, {"e2e4", "a7a6", "e4e5", "d7d5"});
    std::string beforeCapture = fenOf(game.position());
    playAll(game, {"e5d6"});  // en passant
    CHECK(game.undo());
    CHECK_STR(fenOf(game.position()), beforeCapture);

    playAll(game, {"g1f3", "b8c6", "f1e2", "c6b4", "e1g1"});  // castle
    std::string afterCastle = fenOf(game.position());
    CHECK(game.undo());
    CHECK_EQ(game.position().at("e1"), 'K');
    CHECK_EQ(game.position().at("h1"), 'R');
    CHECK(game.position().castling & chess::CASTLE_WHITE_KINGSIDE);
    playAll(game, {"e1g1"});
    CHECK_STR(fenOf(game.position()), afterCastle);
}

TEST_CASE("record: undo of a promotion restores the pawn and captured piece") {
    GameRecord game;
    game.reset(fen("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1"));
    playAll(game, {"e7d8n"});
    CHECK_EQ(game.position().at("d8"), 'N');
    CHECK(game.undo());
    CHECK_EQ(game.position().at("e7"), 'P');
    CHECK_EQ(game.position().at("d8"), 'r');
    CHECK(!game.undo());
}

TEST_CASE("record: checkmate and result") {
    GameRecord game;
    playAll(game, {"f2f3", "e7e5", "g2g4", "d8h4"});
    CHECK(game.status() == GameStatus::Checkmate);
    CHECK_STR(game.result(), "0-1");
    CHECK(game.isOver());
}

TEST_CASE("record: stalemate") {
    GameRecord game;
    game.reset(fen("7k/8/5Q2/6K1/8/8/8/8 w - - 0 1"));
    playAll(game, {"f6f7"});
    CHECK(game.status() == GameStatus::Stalemate);
    CHECK_STR(game.result(), "1/2-1/2");
}

TEST_CASE("record: threefold repetition") {
    GameRecord game;
    playAll(game, {"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1"});
    CHECK(game.status() == GameStatus::Ongoing);
    playAll(game, {"f6g8"});  // initial position for the third time
    CHECK(game.status() == GameStatus::ThreefoldRepetition);
    CHECK(game.undo());
    CHECK(game.status() == GameStatus::Ongoing);
}

TEST_CASE("record: fifty-move rule") {
    GameRecord game;
    game.reset(fen("7k/8/8/8/8/8/8/R6K w - - 99 80"));
    CHECK(game.status() == GameStatus::Ongoing);
    playAll(game, {"a1a2"});
    CHECK(game.status() == GameStatus::FiftyMoveRule);
}

TEST_CASE("record: insufficient material after the last capture") {
    GameRecord game;
    game.reset(fen("7k/8/8/8/8/8/6r1/7K w - - 0 1"));
    CHECK(game.status() == GameStatus::Ongoing);
    playAll(game, {"h1g2"});  // K takes the last rook: K vs K
    CHECK(game.status() == GameStatus::InsufficientMaterial);
}

TEST_CASE("san: pieces, captures, castling, promotion, check and mate") {
    const char* start = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
    CHECK_STR(san(start, "e2e4"), "e4");
    CHECK_STR(san(start, "g1f3"), "Nf3");
    CHECK_STR(san("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", "e1g1"), "O-O");
    CHECK_STR(san("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", "e8c8"), "O-O-O");
    CHECK_STR(san("rnbqkbnr/1pp1pppp/p7/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3", "e5d6"), "exd6");
    CHECK_STR(san("3r3k/4P3/8/8/8/8/8/4K3 w - - 0 1", "e7d8n"), "exd8=N");
    CHECK_STR(san("7k/4P3/8/8/8/8/8/4K3 w - - 0 1", "e7e8q"), "e8=Q+");
    CHECK_STR(san("rnbqkbnr/pppp1ppp/8/4p3/6P1/5P2/PPPPP2P/RNBQKBNR b KQkq - 0 2", "d8h4"), "Qh4#");
    CHECK_STR(san("4k3/8/8/8/8/8/K7/R6r w - - 0 1", "a1h1"), "Rxh1");
}

TEST_CASE("san: disambiguation by file, rank or both") {
    // Knights on b1 and f3 can both reach d2.
    CHECK_STR(san("4k3/8/8/8/8/5N2/8/1N2K3 w - - 0 1", "b1d2"), "Nbd2");
    // Rooks on a1 and a5 share the a-file: use the rank.
    CHECK_STR(san("4k3/8/8/R7/8/8/8/R3K3 w - - 0 1", "a1a3"), "R1a3");
    // Queens on a1, a3 and c1 all reach b2: a1 shares file with a3 and rank with c1.
    CHECK_STR(san("4k3/8/8/8/8/Q7/8/Q1Q1K3 w - - 0 1", "a1b2"), "Qa1b2");
    // Only one knight can reach the square: no disambiguation needed.
    CHECK_STR(san("4k3/8/8/8/8/8/8/1N2KN2 w - - 0 1", "b1c3"), "Nc3");
    // A pinned piece does not count as a candidate.
    CHECK_STR(san("4k3/4r3/8/8/8/8/4N3/1N2K3 w - - 0 1", "b1c3"), "Nc3");
}

TEST_CASE("pgn: movetext with numbers and result") {
    GameRecord game;
    CHECK_STR(pgn(game), "");
    playAll(game, {"e2e4", "e7e5", "g1f3"});
    CHECK_STR(pgn(game), "1. e4 e5 2. Nf3");
    game.reset();
    playAll(game, {"f2f3", "e7e5", "g2g4", "d8h4"});
    CHECK_STR(pgn(game), "1. f3 e5 2. g4 Qh4# 0-1");
}

TEST_CASE("pgn: game starting with black to move") {
    GameRecord game;
    game.reset(fen("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1"));
    playAll(game, {"e7e5", "g1f3"});
    CHECK_STR(pgn(game), "1... e5 2. Nf3");
}

TEST_CASE("pgn: output is truncated safely") {
    GameRecord game;
    playAll(game, {"e2e4", "e7e5", "g1f3"});
    char buf[8];
    size_t len = game.writePgn(buf, sizeof(buf));
    CHECK_EQ(len, (size_t)7);
    CHECK_STR(buf, "1. e4 e");
}

TEST_CASE("record: history limit") {
    GameRecord game;
    const char* cycle[4] = {"g1f3", "g8f6", "f3g1", "f6g8"};
    int played = 0;
    Move m;
    while (played < GameRecord::MAX_PLIES + 10) {
        REQUIRE(game.position().parseUciMove(cycle[played % 4], m));
        if (!game.play(m)) break;
        played++;
    }
    CHECK_EQ(played, GameRecord::MAX_PLIES);
    CHECK_EQ(game.plyCount(), GameRecord::MAX_PLIES);
    // Undo makes room again.
    Move last = *game.lastMove();
    CHECK(game.undo());
    CHECK(game.play(last));
}
