// Game history on top of chess::Position: move list, undo, draw rules and
// notation (SAN / PGN movetext).
//
// Plain C++ without Arduino dependencies so it can be unit tested on the host.
#ifndef CHESS_GAME_RECORD_H
#define CHESS_GAME_RECORD_H

#include "chess_position.h"

namespace chess {

enum class GameStatus : uint8_t {
    Ongoing,
    Checkmate,              // Side to move is mated
    Stalemate,
    FiftyMoveRule,          // 50 moves by each side without capture or pawn move
    ThreefoldRepetition,
    InsufficientMaterial,
};

const char* gameStatusName(GameStatus status);
inline bool isDraw(GameStatus status) {
    return status == GameStatus::Stalemate || status == GameStatus::FiftyMoveRule ||
           status == GameStatus::ThreefoldRepetition || status == GameStatus::InsufficientMaterial;
}

// Writes the SAN of move (legal in position before) into out, e.g. "Nbd7",
// "exd6", "O-O", "e8=Q+", "Qh4#". out must hold at least 10 chars.
void moveToSan(const Position& before, const Move& move, char* out);

class GameRecord {
   public:
    static const int MAX_PLIES = 600;

    GameRecord();

    // Starts a new game from the given position (initial position by default).
    void reset(const Position& start = Position::initial());

    const Position& position() const { return current; }
    const Position& startPosition() const { return start; }
    int plyCount() const { return count; }
    const Move& moveAt(int ply) const { return moves[ply]; }
    const Move* lastMove() const { return count > 0 ? &moves[count - 1] : nullptr; }

    // Plays a move. Returns false (and changes nothing) if it is not legal in
    // the current position or the history is full.
    bool play(const Move& move);
    // Takes back the last move. Returns false if there is nothing to undo.
    bool undo();

    GameStatus status() const;
    bool isOver() const { return status() != GameStatus::Ongoing; }
    // "1-0", "0-1", "1/2-1/2" or "*".
    const char* result() const;

    // PGN movetext, e.g. "1. e4 e5 2. Nf3 Nc6" with the result appended when
    // the game is over. Returns the length written (truncated to fit).
    size_t writePgn(char* out, size_t outSize) const;

   private:
    Position start;
    Position current;
    Move moves[MAX_PLIES];
    uint64_t keys[MAX_PLIES + 1];  // Repetition key of the position before each ply, plus current
    int count;
};

}  // namespace chess

#endif  // CHESS_GAME_RECORD_H
