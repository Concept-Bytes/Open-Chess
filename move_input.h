// Turns piece-presence sensor readings into chess moves.
//
// The board can only tell whether a square is occupied, not which piece is on
// it. MoveInput compares the (debounced) sensor occupancy with the occupancy
// every legal move would produce, so it does not depend on the order in which
// pieces are lifted and placed:
//
//  - quiet moves, captures (own piece or captured piece lifted first),
//    castling (king and rook), en passant (including removing the pawn) and
//    promotion (the pawn is replaced by a queen) are recognised;
//  - a capture is only accepted once the target square has been seen empty,
//    so lifting the capturing piece alone never completes it;
//  - a move is only accepted after the board has been stable for SETTLE_MS,
//    so sliding a piece across squares works.
//
// After setup, undo or a board edit the input starts in sync mode: it shows
// which squares differ from the expected position and only starts detecting
// moves once the physical board matches.
//
// For a move decided elsewhere (the bot, a remote player) setRequiredMove()
// makes the input guide the player through exactly that move.
//
// Plain C++ without Arduino dependencies so it can be unit tested on the host.
#ifndef MOVE_INPUT_H
#define MOVE_INPUT_H

#include "chess_position.h"

namespace chess {

enum class Hint : uint8_t {
    None,
    // Sync mode
    Present,      // Expected piece is on the square
    // Play mode, free move
    Origin,       // Square the lifted piece came from
    Destination,  // Legal destination (empty square)
    Capture,      // Legal capture target
    // Required move / castling rook / en passant pawn
    MoveFrom,     // Piece to pick up
    MoveTo,       // Where to put it
    RemovePiece,  // Piece that must be taken off the board
    // Problems
    Missing,      // A piece should be here: put it back
    Misplaced,    // No piece should be here: remove it
};

class MoveInput {
   public:
    // Each square is filtered on its own: its level rises while the sensor
    // reads occupied and falls while it reads empty, and the square only
    // changes state at the ends of the range. Brief dropouts on one square
    // neither register as a lift nor hold back the rest of the board.
    static const unsigned long DEBOUNCE_MS = 60;
    // Longest gap between samples that counts in full, so a single sample
    // after a pause cannot flip a square by itself.
    static const unsigned long MAX_SAMPLE_GAP_MS = 30;
    static const unsigned long SETTLE_MS = 300;

    enum class Mode : uint8_t { Sync, Play, WaitingForPosition };

    MoveInput();

    // Sets the expected position. With requireSync the board must first match
    // it before moves are detected (game start, undo, board edit). Clears any
    // required move.
    void begin(const Position& position, bool requireSync);

    // Only accept this move (legal in the current position). Used to guide
    // the player through a bot's move.
    void setRequiredMove(const Move& move);
    void clearRequiredMove();
    bool hasRequiredMove() const { return requiredSet && required.isValid(); }
    // Accept no moves at all (opponent thinking, game over). Differences from
    // the expected position are shown as Missing/Misplaced. Cleared by
    // clearRequiredMove(), setRequiredMove() or begin().
    void lock();
    bool isLocked() const { return requiredSet && !required.isValid(); }

    // Feeds a sensor sample (bit n = square n occupied). Returns true when a
    // move was completed; it is stored in completed. After that the input
    // waits for begin() with the position after the move.
    bool update(uint64_t sensors, unsigned long nowMs, Move& completed);

    Mode mode() const { return currentMode; }
    // True when the stable sensor reading equals the expected position.
    bool boardMatches() const { return haveStable && stable == expected; }
    uint64_t stableOccupancy() const { return stable; }
    const Position& position() const { return pos; }

    Hint hint(int square) const { return hints[square]; }
    // Incremented whenever any hint changes, so callers can redraw lazily.
    uint32_t hintsVersion() const { return version; }

   private:
    Position pos;
    uint64_t expected;
    Mode currentMode;

    uint8_t level[64];  // ms, 0..DEBOUNCE_MS
    unsigned long lastSample;
    uint64_t stable;
    bool haveStable;
    uint64_t touched;  // Expected-occupied squares seen empty during this move

    bool requiredSet;
    Move required;

    bool candidateSet;
    Move candidate;
    unsigned long candidateSince;

    Hint hints[64];
    uint32_t version;

    void onStableChange(unsigned long nowMs);
    bool findMatch(Move& out) const;
    uint64_t occupancyAfter(const Move& move) const;
    void recomputeHints();
    void computeSyncHints(Hint* out) const;
    void computeRequiredHints(Hint* out) const;
    void computeFreeHints(Hint* out) const;
};

}  // namespace chess

#endif  // MOVE_INPUT_H
