#include "chess_game_record.h"

#include <stdio.h>
#include <string.h>

namespace chess {

const char* gameStatusName(GameStatus status) {
    switch (status) {
        case GameStatus::Ongoing: return "ongoing";
        case GameStatus::Checkmate: return "checkmate";
        case GameStatus::Stalemate: return "stalemate";
        case GameStatus::FiftyMoveRule: return "draw by fifty-move rule";
        case GameStatus::ThreefoldRepetition: return "draw by threefold repetition";
        case GameStatus::InsufficientMaterial: return "draw by insufficient material";
    }
    return "unknown";
}

void moveToSan(const Position& before, const Move& move, char* out) {
    int n = 0;
    char type = pieceType(before.at(move.from));

    if (move.isCastle()) {
        strcpy(out, fileOf(move.to) == 6 ? "O-O" : "O-O-O");
        n = (int)strlen(out);
    } else {
        char square[3];
        if (type == 'P') {
            if (move.isCapture()) {
                out[n++] = (char)('a' + fileOf(move.from));
                out[n++] = 'x';
            }
        } else {
            out[n++] = type;
            // Disambiguate between identical pieces that can reach the same square.
            MoveList all;
            before.legalMoves(all);
            bool clash = false, sameFile = false, sameRank = false;
            for (int i = 0; i < all.count; i++) {
                const Move& other = all[i];
                if (other.to != move.to || other.from == move.from) continue;
                if (before.at(other.from) != before.at(move.from)) continue;
                clash = true;
                if (fileOf(other.from) == fileOf(move.from)) sameFile = true;
                if (rankOf(other.from) == rankOf(move.from)) sameRank = true;
            }
            if (clash) {
                if (!sameFile) {
                    out[n++] = (char)('a' + fileOf(move.from));
                } else if (!sameRank) {
                    out[n++] = (char)('1' + rankOf(move.from));
                } else {
                    squareName(move.from, square);
                    out[n++] = square[0];
                    out[n++] = square[1];
                }
            }
            if (move.isCapture()) out[n++] = 'x';
        }
        squareName(move.to, square);
        out[n++] = square[0];
        out[n++] = square[1];
        if (move.isPromotion()) {
            out[n++] = '=';
            out[n++] = move.promotion;
        }
    }

    Position after = before;
    after.makeMove(move);
    if (after.inCheck()) out[n++] = after.hasLegalMove() ? '+' : '#';
    out[n] = '\0';
}

GameRecord::GameRecord() { reset(); }

void GameRecord::reset(const Position& startPosition) {
    start = startPosition;
    current = startPosition;
    count = 0;
    keys[0] = current.repetitionKey();
}

bool GameRecord::play(const Move& move) {
    if (count >= MAX_PLIES) return false;
    Move legal;
    // Use the generated move so flags (castle, en passant...) are always right.
    if (!current.findLegalMove(move.from, move.to, move.promotion, legal)) return false;
    moves[count++] = legal;
    current.makeMove(legal);
    keys[count] = current.repetitionKey();
    return true;
}

bool GameRecord::undo() {
    if (count == 0) return false;
    count--;
    current = start;
    for (int i = 0; i < count; i++) current.makeMove(moves[i]);
    return true;
}

GameStatus GameRecord::status() const {
    if (!current.hasLegalMove()) return current.inCheck() ? GameStatus::Checkmate : GameStatus::Stalemate;
    if (current.insufficientMaterial()) return GameStatus::InsufficientMaterial;
    if (current.halfmoveClock >= 100) return GameStatus::FiftyMoveRule;
    int repetitions = 0;
    for (int i = 0; i <= count; i++)
        if (keys[i] == keys[count]) repetitions++;
    if (repetitions >= 3) return GameStatus::ThreefoldRepetition;
    return GameStatus::Ongoing;
}

const char* GameRecord::result() const {
    GameStatus s = status();
    if (s == GameStatus::Ongoing) return "*";
    if (s == GameStatus::Checkmate) return current.whiteToMove ? "0-1" : "1-0";
    return "1/2-1/2";
}

size_t GameRecord::writePgn(char* out, size_t outSize) const {
    if (outSize == 0) return 0;
    size_t len = 0;
    out[0] = '\0';
    auto append = [&](const char* text) {
        size_t textLen = strlen(text);
        if (len + textLen + 1 > outSize) textLen = outSize - len - 1;
        memcpy(out + len, text, textLen);
        len += textLen;
        out[len] = '\0';
    };

    Position pos = start;
    for (int i = 0; i < count; i++) {
        char token[24];
        if (pos.whiteToMove) {
            snprintf(token, sizeof(token), "%s%d. ", i > 0 ? " " : "", pos.fullmoveNumber);
            append(token);
        } else if (i == 0) {
            snprintf(token, sizeof(token), "%d... ", pos.fullmoveNumber);
            append(token);
        } else {
            append(" ");
        }
        moveToSan(pos, moves[i], token);
        append(token);
        pos.makeMove(moves[i]);
    }
    if (isOver()) {
        if (count > 0) append(" ");
        append(result());
    }
    return len;
}

}  // namespace chess
