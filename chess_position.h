// Chess rules core: board position, legal move generation, FEN.
//
// Plain C++ without Arduino dependencies so it can be unit tested on the host.
//
// Squares are numbered 0..63 with square = rank * 8 + file, where file 0 is the
// a-file and rank 0 is rank 1 (so a1 = 0, h1 = 7, a8 = 56, h8 = 63).
// Pieces use FEN letters: uppercase = white, lowercase = black, ' ' = empty.
#ifndef CHESS_POSITION_H
#define CHESS_POSITION_H

#include <stddef.h>
#include <stdint.h>

namespace chess {

const int NO_SQUARE = -1;

inline int fileOf(int square) { return square & 7; }
inline int rankOf(int square) { return square >> 3; }
inline int makeSquare(int file, int rank) { return rank * 8 + file; }
inline bool onBoard(int file, int rank) { return file >= 0 && file < 8 && rank >= 0 && rank < 8; }

// Parses "e4" into a square index; returns NO_SQUARE on bad input.
int parseSquare(const char* text);
// Writes "e4" (plus terminator) into out, which must hold 3 chars.
void squareName(int square, char* out);

inline bool isWhitePiece(char piece) { return piece >= 'A' && piece <= 'Z'; }
inline bool isBlackPiece(char piece) { return piece >= 'a' && piece <= 'z'; }
// Uppercase piece type ('P', 'N', ...) or ' ' for an empty square.
inline char pieceType(char piece) { return isBlackPiece(piece) ? (char)(piece - 'a' + 'A') : piece; }

enum MoveFlags : uint8_t {
    MOVE_CAPTURE = 1,
    MOVE_EN_PASSANT = 2,
    MOVE_CASTLE = 4,
    MOVE_DOUBLE_PUSH = 8,
    MOVE_PROMOTION = 16,
};

struct Move {
    int8_t from = NO_SQUARE;
    int8_t to = NO_SQUARE;
    char promotion = ' ';  // Uppercase piece type ('Q', 'R', 'B', 'N') or ' '
    uint8_t flags = 0;

    bool isCapture() const { return flags & MOVE_CAPTURE; }
    bool isEnPassant() const { return flags & MOVE_EN_PASSANT; }
    bool isCastle() const { return flags & MOVE_CASTLE; }
    bool isPromotion() const { return flags & MOVE_PROMOTION; }
    bool isValid() const { return from != NO_SQUARE; }
    bool sameAs(const Move& other) const {
        return from == other.from && to == other.to && promotion == other.promotion;
    }
};

struct MoveList {
    static const int CAPACITY = 256;  // Max legal moves in any position is 218
    Move moves[CAPACITY];
    int count = 0;

    void add(const Move& move) {
        if (count < CAPACITY) moves[count++] = move;
    }
    const Move& operator[](int i) const { return moves[i]; }
};

enum CastlingRights : uint8_t {
    CASTLE_WHITE_KINGSIDE = 1,
    CASTLE_WHITE_QUEENSIDE = 2,
    CASTLE_BLACK_KINGSIDE = 4,
    CASTLE_BLACK_QUEENSIDE = 8,
    CASTLE_ALL = 15,
};

// Squares a capture removes a piece from, and where the castling rook goes.
struct MoveEffects {
    int capturedSquare = NO_SQUARE;  // Differs from move.to for en passant
    int rookFrom = NO_SQUARE;
    int rookTo = NO_SQUARE;
};

class Position {
   public:
    char board[64];
    bool whiteToMove;
    uint8_t castling;    // CastlingRights bits
    int8_t enPassant;    // Target square behind a pawn that just moved two squares, or NO_SQUARE
    int halfmoveClock;   // Plies since the last capture or pawn move
    int fullmoveNumber;  // Starts at 1, increments after black moves

    Position();  // Empty board, white to move, no castling rights
    static Position initial();

    // Parses a FEN string. Missing trailing fields get defaults. Returns false
    // (and leaves the position unchanged) if the placement field is invalid.
    bool fromFEN(const char* fen);
    // Writes the full FEN into out (at most outSize bytes, always terminated).
    void toFEN(char* out, size_t outSize) const;

    char at(int square) const { return board[square]; }
    char at(const char* squareText) const { return board[parseSquare(squareText)]; }
    void set(int square, char piece) { board[square] = piece; }
    void set(const char* squareText, char piece) { board[parseSquare(squareText)] = piece; }
    void clear();

    // Bit n set when square n holds a piece.
    uint64_t occupancy() const;

    int kingSquare(bool white) const;
    bool isAttacked(int square, bool byWhite) const;
    bool inCheck() const;  // Side to move is in check

    void legalMoves(MoveList& list) const;
    void legalMovesFrom(int from, MoveList& list) const;
    bool hasLegalMove() const;

    // Looks up the legal move from -> to. For promotions, promotion selects the
    // piece ('Q' when ' ' is given). Returns false if there is no such move.
    bool findLegalMove(int from, int to, char promotion, Move& out) const;
    // Parses a UCI move like "e2e4" or "e7e8q" and checks it is legal.
    bool parseUciMove(const char* uci, Move& out) const;
    static void moveToUci(const Move& move, char* out);  // out must hold 6 chars

    MoveEffects effectsOf(const Move& move) const;
    // Applies a move returned by the generator. Does not validate legality.
    void makeMove(const Move& move);

    // Neither side can possibly deliver mate (K vs K, K+minor vs K,
    // or kings with bishops all on one square colour).
    bool insufficientMaterial() const;

    // Hash of the parts of the position that matter for repetition
    // (placement, side to move, castling rights, en passant square).
    uint64_t repetitionKey() const;

    bool samePlacement(const Position& other) const;

   private:
    void pseudoLegalMovesFrom(int from, MoveList& list) const;
    void addPawnMoves(int from, MoveList& list) const;
    void addCastlingMoves(int from, MoveList& list) const;
    void addPromotions(int from, int to, uint8_t flags, MoveList& list) const;
    bool leavesKingInCheck(const Move& move) const;
    bool enPassantCapturePossible(int target) const;
};

}  // namespace chess

#endif  // CHESS_POSITION_H
