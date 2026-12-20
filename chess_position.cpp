#include "chess_position.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace chess {

namespace {

const int KNIGHT_STEPS[8][2] = {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}};
const int KING_STEPS[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
const int ROOK_DIRS[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
const int BISHOP_DIRS[4][2] = {{1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

const int SQ_A1 = 0, SQ_E1 = 4, SQ_H1 = 7;
const int SQ_A8 = 56, SQ_E8 = 60, SQ_H8 = 63;

bool isPieceLetter(char c) { return c != '\0' && strchr("PNBRQKpnbrqk", c) != nullptr; }

bool sameColor(char a, char b) {
    return (isWhitePiece(a) && isWhitePiece(b)) || (isBlackPiece(a) && isBlackPiece(b));
}

char colored(char type, bool white) { return white ? type : (char)(type - 'A' + 'a'); }

// Castling right lost when a piece moves from or to this square.
uint8_t rightsTouchedBy(int square) {
    switch (square) {
        case SQ_A1: return CASTLE_WHITE_QUEENSIDE;
        case SQ_H1: return CASTLE_WHITE_KINGSIDE;
        case SQ_E1: return CASTLE_WHITE_KINGSIDE | CASTLE_WHITE_QUEENSIDE;
        case SQ_A8: return CASTLE_BLACK_QUEENSIDE;
        case SQ_H8: return CASTLE_BLACK_KINGSIDE;
        case SQ_E8: return CASTLE_BLACK_KINGSIDE | CASTLE_BLACK_QUEENSIDE;
        default: return 0;
    }
}

}  // namespace

int parseSquare(const char* text) {
    if (!text || text[0] < 'a' || text[0] > 'h' || text[1] < '1' || text[1] > '8') return NO_SQUARE;
    return makeSquare(text[0] - 'a', text[1] - '1');
}

void squareName(int square, char* out) {
    if (square < 0 || square > 63) {
        out[0] = '-';
        out[1] = '\0';
        return;
    }
    out[0] = (char)('a' + fileOf(square));
    out[1] = (char)('1' + rankOf(square));
    out[2] = '\0';
}

Position::Position() { clear(); }

void Position::clear() {
    for (char& sq : board) sq = ' ';
    whiteToMove = true;
    castling = 0;
    enPassant = NO_SQUARE;
    halfmoveClock = 0;
    fullmoveNumber = 1;
}

Position Position::initial() {
    Position p;
    p.fromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    return p;
}

bool Position::fromFEN(const char* fen) {
    if (!fen) return false;
    while (*fen == ' ') fen++;

    Position p;
    int rank = 7;
    int file = 0;
    const char* c = fen;
    for (; *c && *c != ' '; c++) {
        if (*c == '/') {
            if (file != 8 || rank == 0) return false;
            rank--;
            file = 0;
        } else if (*c >= '1' && *c <= '8') {
            file += *c - '0';
            if (file > 8) return false;
        } else if (isPieceLetter(*c)) {
            if (file > 7) return false;
            p.board[makeSquare(file, rank)] = *c;
            file++;
        } else {
            return false;
        }
    }
    if (rank != 0 || file != 8) return false;

    // Optional fields: side, castling, en passant, halfmove, fullmove.
    char side[4] = "w", castle[8] = "-", ep[4] = "-";
    int halfmove = 0, fullmove = 1;
    sscanf(c, " %3s %7s %3s %d %d", side, castle, ep, &halfmove, &fullmove);

    if (side[0] != 'w' && side[0] != 'b') return false;
    p.whiteToMove = side[0] == 'w';
    for (const char* r = castle; *r; r++) {
        if (*r == 'K') p.castling |= CASTLE_WHITE_KINGSIDE;
        if (*r == 'Q') p.castling |= CASTLE_WHITE_QUEENSIDE;
        if (*r == 'k') p.castling |= CASTLE_BLACK_KINGSIDE;
        if (*r == 'q') p.castling |= CASTLE_BLACK_QUEENSIDE;
    }
    // Drop rights that the placement makes impossible (e.g. after a board edit).
    if (p.board[SQ_E1] != 'K') p.castling &= ~(CASTLE_WHITE_KINGSIDE | CASTLE_WHITE_QUEENSIDE);
    if (p.board[SQ_H1] != 'R') p.castling &= ~CASTLE_WHITE_KINGSIDE;
    if (p.board[SQ_A1] != 'R') p.castling &= ~CASTLE_WHITE_QUEENSIDE;
    if (p.board[SQ_E8] != 'k') p.castling &= ~(CASTLE_BLACK_KINGSIDE | CASTLE_BLACK_QUEENSIDE);
    if (p.board[SQ_H8] != 'r') p.castling &= ~CASTLE_BLACK_KINGSIDE;
    if (p.board[SQ_A8] != 'r') p.castling &= ~CASTLE_BLACK_QUEENSIDE;

    int epSquare = parseSquare(ep);
    if (epSquare != NO_SQUARE && rankOf(epSquare) == (p.whiteToMove ? 5 : 2)) p.enPassant = (int8_t)epSquare;
    p.halfmoveClock = halfmove < 0 ? 0 : halfmove;
    p.fullmoveNumber = fullmove < 1 ? 1 : fullmove;

    *this = p;
    return true;
}

void Position::toFEN(char* out, size_t outSize) const {
    char buf[100];
    int n = 0;
    for (int rank = 7; rank >= 0; rank--) {
        int empty = 0;
        for (int file = 0; file < 8; file++) {
            char piece = board[makeSquare(file, rank)];
            if (piece == ' ') {
                empty++;
                continue;
            }
            if (empty) buf[n++] = (char)('0' + empty);
            empty = 0;
            buf[n++] = piece;
        }
        if (empty) buf[n++] = (char)('0' + empty);
        if (rank > 0) buf[n++] = '/';
    }
    buf[n++] = ' ';
    buf[n++] = whiteToMove ? 'w' : 'b';
    buf[n++] = ' ';
    if (castling == 0) buf[n++] = '-';
    if (castling & CASTLE_WHITE_KINGSIDE) buf[n++] = 'K';
    if (castling & CASTLE_WHITE_QUEENSIDE) buf[n++] = 'Q';
    if (castling & CASTLE_BLACK_KINGSIDE) buf[n++] = 'k';
    if (castling & CASTLE_BLACK_QUEENSIDE) buf[n++] = 'q';
    buf[n++] = ' ';
    char ep[3];
    squareName(enPassant, ep);
    buf[n] = '\0';
    snprintf(out, outSize, "%s%s %d %d", buf, ep, halfmoveClock, fullmoveNumber);
}

uint64_t Position::occupancy() const {
    uint64_t bits = 0;
    for (int sq = 0; sq < 64; sq++)
        if (board[sq] != ' ') bits |= (uint64_t)1 << sq;
    return bits;
}

int Position::kingSquare(bool white) const {
    char king = white ? 'K' : 'k';
    for (int sq = 0; sq < 64; sq++)
        if (board[sq] == king) return sq;
    return NO_SQUARE;
}

bool Position::isAttacked(int square, bool byWhite) const {
    int file = fileOf(square);
    int rank = rankOf(square);

    // Pawns attack diagonally forward, so look one rank "behind" the square.
    int pawnRank = byWhite ? rank - 1 : rank + 1;
    char pawn = byWhite ? 'P' : 'p';
    for (int df = -1; df <= 1; df += 2)
        if (onBoard(file + df, pawnRank) && board[makeSquare(file + df, pawnRank)] == pawn) return true;

    char knight = byWhite ? 'N' : 'n';
    for (const auto& step : KNIGHT_STEPS) {
        int f = file + step[0], r = rank + step[1];
        if (onBoard(f, r) && board[makeSquare(f, r)] == knight) return true;
    }

    char king = byWhite ? 'K' : 'k';
    for (const auto& step : KING_STEPS) {
        int f = file + step[0], r = rank + step[1];
        if (onBoard(f, r) && board[makeSquare(f, r)] == king) return true;
    }

    char rook = byWhite ? 'R' : 'r';
    char bishop = byWhite ? 'B' : 'b';
    char queen = byWhite ? 'Q' : 'q';
    for (const auto& dir : ROOK_DIRS) {
        for (int f = file + dir[0], r = rank + dir[1]; onBoard(f, r); f += dir[0], r += dir[1]) {
            char piece = board[makeSquare(f, r)];
            if (piece == ' ') continue;
            if (piece == rook || piece == queen) return true;
            break;
        }
    }
    for (const auto& dir : BISHOP_DIRS) {
        for (int f = file + dir[0], r = rank + dir[1]; onBoard(f, r); f += dir[0], r += dir[1]) {
            char piece = board[makeSquare(f, r)];
            if (piece == ' ') continue;
            if (piece == bishop || piece == queen) return true;
            break;
        }
    }
    return false;
}

bool Position::inCheck() const {
    int king = kingSquare(whiteToMove);
    return king != NO_SQUARE && isAttacked(king, !whiteToMove);
}

void Position::addPromotions(int from, int to, uint8_t flags, MoveList& list) const {
    static const char PROMOTIONS[4] = {'Q', 'R', 'B', 'N'};
    for (char promo : PROMOTIONS) {
        Move m;
        m.from = (int8_t)from;
        m.to = (int8_t)to;
        m.promotion = promo;
        m.flags = flags | MOVE_PROMOTION;
        list.add(m);
    }
}

void Position::addPawnMoves(int from, MoveList& list) const {
    bool white = isWhitePiece(board[from]);
    int dir = white ? 1 : -1;
    int file = fileOf(from);
    int rank = rankOf(from);
    int startRank = white ? 1 : 6;
    int lastRank = white ? 7 : 0;

    int oneRank = rank + dir;
    if (!onBoard(file, oneRank)) return;

    auto add = [&](int to, uint8_t flags) {
        if (rankOf(to) == lastRank) {
            addPromotions(from, to, flags, list);
        } else {
            Move m;
            m.from = (int8_t)from;
            m.to = (int8_t)to;
            m.flags = flags;
            list.add(m);
        }
    };

    int one = makeSquare(file, oneRank);
    if (board[one] == ' ') {
        add(one, 0);
        int two = makeSquare(file, rank + 2 * dir);
        if (rank == startRank && board[two] == ' ') add(two, MOVE_DOUBLE_PUSH);
    }
    for (int df = -1; df <= 1; df += 2) {
        if (!onBoard(file + df, oneRank)) continue;
        int to = makeSquare(file + df, oneRank);
        char target = board[to];
        if (target != ' ' && !sameColor(target, board[from])) {
            add(to, MOVE_CAPTURE);
        } else if (to == enPassant && target == ' ') {
            add(to, MOVE_CAPTURE | MOVE_EN_PASSANT);
        }
    }
}

void Position::addCastlingMoves(int from, MoveList& list) const {
    bool white = board[from] == 'K';
    int home = white ? SQ_E1 : SQ_E8;
    if (from != home) return;
    bool enemy = !white;
    uint8_t kingside = white ? CASTLE_WHITE_KINGSIDE : CASTLE_BLACK_KINGSIDE;
    uint8_t queenside = white ? CASTLE_WHITE_QUEENSIDE : CASTLE_BLACK_QUEENSIDE;
    char rook = white ? 'R' : 'r';
    int base = white ? 0 : 56;

    if (!(castling & (kingside | queenside))) return;
    if (isAttacked(from, enemy)) return;

    // King passes f1 and lands on g1; both must be empty and not attacked.
    if ((castling & kingside) && board[base + 7] == rook && board[base + 5] == ' ' && board[base + 6] == ' ' &&
        !isAttacked(base + 5, enemy) && !isAttacked(base + 6, enemy)) {
        Move m;
        m.from = (int8_t)from;
        m.to = (int8_t)(base + 6);
        m.flags = MOVE_CASTLE;
        list.add(m);
    }
    // King passes d1 and lands on c1; b1 only needs to be empty.
    if ((castling & queenside) && board[base + 0] == rook && board[base + 1] == ' ' && board[base + 2] == ' ' &&
        board[base + 3] == ' ' && !isAttacked(base + 3, enemy) && !isAttacked(base + 2, enemy)) {
        Move m;
        m.from = (int8_t)from;
        m.to = (int8_t)(base + 2);
        m.flags = MOVE_CASTLE;
        list.add(m);
    }
}

void Position::pseudoLegalMovesFrom(int from, MoveList& list) const {
    char piece = board[from];
    if (piece == ' ') return;
    int file = fileOf(from);
    int rank = rankOf(from);

    auto addTarget = [&](int to) {
        Move m;
        m.from = (int8_t)from;
        m.to = (int8_t)to;
        m.flags = board[to] == ' ' ? 0 : MOVE_CAPTURE;
        list.add(m);
    };
    auto addSteps = [&](const int (*steps)[2], int count) {
        for (int i = 0; i < count; i++) {
            int f = file + steps[i][0], r = rank + steps[i][1];
            if (!onBoard(f, r)) continue;
            int to = makeSquare(f, r);
            if (!sameColor(board[to], piece)) addTarget(to);
        }
    };
    auto addSlides = [&](const int (*dirs)[2], int count) {
        for (int i = 0; i < count; i++) {
            for (int f = file + dirs[i][0], r = rank + dirs[i][1]; onBoard(f, r); f += dirs[i][0], r += dirs[i][1]) {
                int to = makeSquare(f, r);
                if (board[to] == ' ') {
                    addTarget(to);
                    continue;
                }
                if (!sameColor(board[to], piece)) addTarget(to);
                break;
            }
        }
    };

    switch (pieceType(piece)) {
        case 'P': addPawnMoves(from, list); break;
        case 'N': addSteps(KNIGHT_STEPS, 8); break;
        case 'B': addSlides(BISHOP_DIRS, 4); break;
        case 'R': addSlides(ROOK_DIRS, 4); break;
        case 'Q':
            addSlides(ROOK_DIRS, 4);
            addSlides(BISHOP_DIRS, 4);
            break;
        case 'K':
            addSteps(KING_STEPS, 8);
            addCastlingMoves(from, list);
            break;
    }
}

bool Position::leavesKingInCheck(const Move& move) const {
    Position after = *this;
    after.makeMove(move);
    int king = after.kingSquare(whiteToMove);
    return king != NO_SQUARE && after.isAttacked(king, !whiteToMove);
}

void Position::legalMovesFrom(int from, MoveList& list) const {
    list.count = 0;
    if (from < 0 || from > 63) return;
    char piece = board[from];
    if (piece == ' ' || isWhitePiece(piece) != whiteToMove) return;
    MoveList pseudo;
    pseudoLegalMovesFrom(from, pseudo);
    for (int i = 0; i < pseudo.count; i++)
        if (!leavesKingInCheck(pseudo[i])) list.add(pseudo[i]);
}

void Position::legalMoves(MoveList& list) const {
    list.count = 0;
    MoveList fromSquare;
    for (int sq = 0; sq < 64; sq++) {
        if (board[sq] == ' ' || isWhitePiece(board[sq]) != whiteToMove) continue;
        legalMovesFrom(sq, fromSquare);
        for (int i = 0; i < fromSquare.count; i++) list.add(fromSquare[i]);
    }
}

bool Position::hasLegalMove() const {
    MoveList fromSquare;
    for (int sq = 0; sq < 64; sq++) {
        if (board[sq] == ' ' || isWhitePiece(board[sq]) != whiteToMove) continue;
        legalMovesFrom(sq, fromSquare);
        if (fromSquare.count > 0) return true;
    }
    return false;
}

bool Position::findLegalMove(int from, int to, char promotion, Move& out) const {
    MoveList list;
    legalMovesFrom(from, list);
    char wanted = promotion == ' ' ? 'Q' : pieceType(promotion);
    for (int i = 0; i < list.count; i++) {
        const Move& m = list[i];
        if (m.to != to) continue;
        if (m.isPromotion() && m.promotion != wanted) continue;
        out = m;
        return true;
    }
    return false;
}

bool Position::parseUciMove(const char* uci, Move& out) const {
    if (!uci || strlen(uci) < 4) return false;
    int from = parseSquare(uci);
    int to = parseSquare(uci + 2);
    if (from == NO_SQUARE || to == NO_SQUARE) return false;
    char promotion = ' ';
    if (uci[4] != '\0' && uci[4] != ' ') {
        promotion = pieceType(uci[4]);
        if (!strchr("QRBN", promotion)) return false;
    }
    return findLegalMove(from, to, promotion, out);
}

void Position::moveToUci(const Move& move, char* out) {
    squareName(move.from, out);
    squareName(move.to, out + 2);
    if (move.isPromotion()) {
        out[4] = (char)(move.promotion - 'A' + 'a');
        out[5] = '\0';
    }
}

MoveEffects Position::effectsOf(const Move& move) const {
    MoveEffects fx;
    if (move.isEnPassant()) {
        fx.capturedSquare = makeSquare(fileOf(move.to), rankOf(move.from));
    } else if (move.isCapture()) {
        fx.capturedSquare = move.to;
    }
    if (move.isCastle()) {
        int base = rankOf(move.from) * 8;
        bool kingside = fileOf(move.to) == 6;
        fx.rookFrom = base + (kingside ? 7 : 0);
        fx.rookTo = base + (kingside ? 5 : 3);
    }
    return fx;
}

bool Position::enPassantCapturePossible(int target) const {
    // Called with the side that may capture already to move.
    char pawn = whiteToMove ? 'P' : 'p';
    int pawnRank = rankOf(target) + (whiteToMove ? -1 : 1);
    int file = fileOf(target);
    for (int df = -1; df <= 1; df += 2)
        if (onBoard(file + df, pawnRank) && board[makeSquare(file + df, pawnRank)] == pawn) return true;
    return false;
}

void Position::makeMove(const Move& move) {
    char piece = board[move.from];
    MoveEffects fx = effectsOf(move);
    bool white = isWhitePiece(piece);

    if (fx.capturedSquare != NO_SQUARE) board[fx.capturedSquare] = ' ';
    board[move.to] = move.isPromotion() ? colored(move.promotion, white) : piece;
    board[move.from] = ' ';
    if (fx.rookFrom != NO_SQUARE) {
        board[fx.rookTo] = board[fx.rookFrom];
        board[fx.rookFrom] = ' ';
    }

    castling &= ~(rightsTouchedBy(move.from) | rightsTouchedBy(move.to));
    halfmoveClock = (pieceType(piece) == 'P' || move.isCapture()) ? 0 : halfmoveClock + 1;
    if (!white) fullmoveNumber++;
    whiteToMove = !whiteToMove;

    enPassant = NO_SQUARE;
    if (move.flags & MOVE_DOUBLE_PUSH) {
        int target = (move.from + move.to) / 2;
        if (enPassantCapturePossible(target)) enPassant = (int8_t)target;
    }
}

bool Position::insufficientMaterial() const {
    int minors = 0;
    int knights = 0;
    int lightBishops = 0;
    int darkBishops = 0;
    for (int sq = 0; sq < 64; sq++) {
        char type = pieceType(board[sq]);
        switch (type) {
            case 'P':
            case 'R':
            case 'Q': return false;
            case 'N':
                knights++;
                minors++;
                break;
            case 'B':
                minors++;
                if ((fileOf(sq) + rankOf(sq)) % 2) lightBishops++;
                else darkBishops++;
                break;
            default: break;
        }
    }
    if (minors <= 1) return true;
    // Only bishops, all on the same colour: no mate is possible.
    return knights == 0 && (lightBishops == 0 || darkBishops == 0);
}

uint64_t Position::repetitionKey() const {
    uint64_t hash = 1469598103934665603ULL;  // FNV-1a
    auto mix = [&](uint8_t byte) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    };
    for (char sq : board) mix((uint8_t)sq);
    mix(whiteToMove ? 1 : 0);
    mix(castling);
    mix((uint8_t)enPassant);
    return hash;
}

bool Position::samePlacement(const Position& other) const { return memcmp(board, other.board, sizeof(board)) == 0; }

}  // namespace chess
