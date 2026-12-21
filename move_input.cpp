#include "move_input.h"

#include <string.h>

namespace chess {

namespace {

inline uint64_t bit(int square) { return (uint64_t)1 << square; }
inline bool has(uint64_t set, int square) { return square >= 0 && (set & bit(square)) != 0; }

int popcount(uint64_t v) {
    int n = 0;
    while (v) {
        v &= v - 1;
        n++;
    }
    return n;
}

int firstSquare(uint64_t v) {
    for (int sq = 0; sq < 64; sq++)
        if (v & bit(sq)) return sq;
    return NO_SQUARE;
}

}  // namespace

MoveInput::MoveInput()
    : expected(0),
      currentMode(Mode::Sync),
      lastSample(0),
      stable(0),
      haveStable(false),
      touched(0),
      requiredSet(false),
      candidateSet(false),
      candidateSince(0),
      version(0) {
    for (Hint& h : hints) h = Hint::None;
    for (uint8_t& l : level) l = 0;
}

void MoveInput::begin(const Position& position, bool requireSync) {
    pos = position;
    expected = position.occupancy();
    requiredSet = false;
    candidateSet = false;
    touched = 0;
    if (requireSync) {
        // Decide from fresh readings: the last stable reading may be stale
        // (e.g. move detection was paused while pieces were moved).
        currentMode = Mode::Sync;
        haveStable = false;
    } else {
        currentMode = Mode::Play;
    }
    recomputeHints();
}

void MoveInput::setRequiredMove(const Move& move) {
    required = move;
    requiredSet = true;
    candidateSet = false;
    recomputeHints();
}

void MoveInput::lock() {
    required = Move();
    requiredSet = true;
    candidateSet = false;
    recomputeHints();
}

void MoveInput::clearRequiredMove() {
    requiredSet = false;
    candidateSet = false;
    recomputeHints();
}

bool MoveInput::update(uint64_t sensors, unsigned long nowMs, Move& completed) {
    if (!haveStable) {
        haveStable = true;
        stable = sensors;
        for (int sq = 0; sq < 64; sq++) level[sq] = has(stable, sq) ? DEBOUNCE_MS : 0;
        lastSample = nowMs;
        onStableChange(nowMs);
    } else {
        unsigned long dt = nowMs - lastSample;
        lastSample = nowMs;
        if (dt > MAX_SAMPLE_GAP_MS) dt = MAX_SAMPLE_GAP_MS;
        uint64_t next = stable;
        for (int sq = 0; sq < 64; sq++) {
            int l = level[sq];
            l += has(sensors, sq) ? (int)dt : -(int)dt;
            if (l <= 0) {
                l = 0;
                next &= ~((uint64_t)1 << sq);
            } else if (l >= (int)DEBOUNCE_MS) {
                l = DEBOUNCE_MS;
                next |= (uint64_t)1 << sq;
            }
            level[sq] = (uint8_t)l;
        }
        if (next != stable) {
            stable = next;
            onStableChange(nowMs);
        }
    }

    if (currentMode == Mode::Play && candidateSet && stable == occupancyAfter(candidate) &&
        nowMs - candidateSince >= SETTLE_MS) {
        completed = candidate;
        candidateSet = false;
        currentMode = Mode::WaitingForPosition;
        recomputeHints();
        return true;
    }
    return false;
}

void MoveInput::onStableChange(unsigned long nowMs) {
    if (currentMode == Mode::Sync) {
        if (stable == expected) {
            currentMode = Mode::Play;
            touched = 0;
        }
    } else if (currentMode == Mode::Play) {
        if (stable == expected) {
            touched = 0;  // Everything put back: start over
            candidateSet = false;
        } else {
            touched |= expected & ~stable;
            Move match;
            if (findMatch(match)) {
                if (!candidateSet || !candidate.sameAs(match)) {
                    candidate = match;
                    candidateSince = nowMs;
                }
                candidateSet = true;
            } else {
                candidateSet = false;
            }
        }
    }
    recomputeHints();
}

uint64_t MoveInput::occupancyAfter(const Move& move) const {
    MoveEffects fx = pos.effectsOf(move);
    uint64_t occ = expected;
    if (fx.capturedSquare != NO_SQUARE) occ &= ~bit(fx.capturedSquare);
    occ &= ~bit(move.from);
    occ |= bit(move.to);
    if (fx.rookFrom != NO_SQUARE) {
        occ &= ~bit(fx.rookFrom);
        occ |= bit(fx.rookTo);
    }
    return occ;
}

bool MoveInput::findMatch(Move& out) const {
    MoveList candidates;
    if (requiredSet) {
        if (!required.isValid()) return false;  // Locked
        candidates.add(required);
    } else {
        pos.legalMoves(candidates);
    }

    bool found = false;
    for (int i = 0; i < candidates.count; i++) {
        const Move& m = candidates[i];
        if (occupancyAfter(m) != stable) continue;
        // The captured piece must have been taken off at some point; otherwise
        // the player is just holding the capturing piece.
        if (m.isCapture() && !m.isEnPassant() && !has(touched, m.to)) continue;
        if (found) {
            if (out.from == m.from && out.to == m.to) continue;  // Other promotion piece
            return false;                                        // Ambiguous
        }
        out = m;
        found = true;
        // Promotions: the generator lists the queen first.
    }
    return found;
}

void MoveInput::recomputeHints() {
    Hint next[64];
    for (Hint& h : next) h = Hint::None;
    if (haveStable) {
        if (currentMode == Mode::Sync) {
            computeSyncHints(next);
        } else if (currentMode == Mode::Play) {
            if (requiredSet) {
                computeRequiredHints(next);
            } else if (stable != expected) {
                computeFreeHints(next);
            }
        }
    }
    if (memcmp(next, hints, sizeof(hints)) != 0) {
        memcpy(hints, next, sizeof(hints));
        version++;
    }
}

void MoveInput::computeSyncHints(Hint* out) const {
    for (int sq = 0; sq < 64; sq++) {
        bool want = has(expected, sq);
        bool got = has(stable, sq);
        if (want && got) out[sq] = Hint::Present;
        else if (want) out[sq] = Hint::Missing;
        else if (got) out[sq] = Hint::Misplaced;
    }
}

void MoveInput::computeRequiredHints(Hint* out) const {
    if (!required.isValid()) {  // Locked: only show differences
        for (int sq = 0; sq < 64; sq++) {
            if (has(expected, sq) && !has(stable, sq)) out[sq] = Hint::Missing;
            else if (!has(expected, sq) && has(stable, sq)) out[sq] = Hint::Misplaced;
        }
        return;
    }
    MoveEffects fx = pos.effectsOf(required);
    uint64_t target = occupancyAfter(required);
    uint64_t involved = bit(required.from) | bit(required.to);

    out[required.to] = Hint::MoveTo;
    // Keep showing the origin until the piece is lifted.
    if (has(stable, required.from)) out[required.from] = Hint::MoveFrom;
    if (fx.capturedSquare != NO_SQUARE) {
        involved |= bit(fx.capturedSquare);
        if (fx.capturedSquare != required.to && has(stable, fx.capturedSquare))
            out[fx.capturedSquare] = Hint::RemovePiece;
        // Normal capture: the captured piece is still on the target square.
        if (fx.capturedSquare == required.to && !has(touched, required.to)) out[required.to] = Hint::RemovePiece;
    }
    if (fx.rookFrom != NO_SQUARE) {
        involved |= bit(fx.rookFrom) | bit(fx.rookTo);
        if (has(stable, fx.rookFrom)) out[fx.rookFrom] = Hint::MoveFrom;
        if (!has(stable, fx.rookTo)) out[fx.rookTo] = Hint::MoveTo;
    }

    // Anything else that differs from the position after the move is a mistake.
    for (int sq = 0; sq < 64; sq++) {
        if (has(involved, sq)) continue;
        bool want = has(target, sq);
        bool got = has(stable, sq);
        if (want && !got) out[sq] = Hint::Missing;
        else if (!want && got) out[sq] = Hint::Misplaced;
    }
}

void MoveInput::computeFreeHints(Hint* out) const {
    uint64_t lifted = expected & ~stable;
    uint64_t added = stable & ~expected;
    uint64_t ownPieces = 0;
    for (int sq = 0; sq < 64; sq++) {
        char piece = pos.at(sq);
        if (piece != ' ' && isWhitePiece(piece) == pos.whiteToMove) ownPieces |= bit(sq);
    }
    uint64_t ownLifted = lifted & ownPieces;
    uint64_t oppLifted = lifted & ~ownPieces;

    // Which own piece is being moved? One lifted piece, or king + rook when castling.
    int origin = NO_SQUARE;
    uint64_t explained = 0;  // Lifted/added squares accounted for by the origin's moves
    if (popcount(ownLifted) == 1) {
        origin = firstSquare(ownLifted);
    } else if (popcount(ownLifted) == 2) {
        int king = pos.kingSquare(pos.whiteToMove);
        if (has(ownLifted, king)) origin = king;
    }

    MoveList moves;
    if (origin != NO_SQUARE) {
        pos.legalMovesFrom(origin, moves);
        out[origin] = Hint::Origin;
        explained |= bit(origin);
        for (int i = 0; i < moves.count; i++) {
            const Move& m = moves[i];
            MoveEffects fx = pos.effectsOf(m);
            out[m.to] = m.isCapture() ? Hint::Capture : Hint::Destination;
            explained |= bit(m.to);
            if (m.isEnPassant()) {
                explained |= bit(fx.capturedSquare);
                if (has(stable, fx.capturedSquare)) out[fx.capturedSquare] = Hint::RemovePiece;
            }
            if (m.isCastle() && has(lifted, fx.rookFrom)) {
                // Rook already lifted: show where it goes.
                explained |= bit(fx.rookFrom) | bit(fx.rookTo);
                out[fx.rookTo] = Hint::MoveTo;
            }
        }
    }

    // Opponent pieces taken off: fine if some legal move captures them.
    if (oppLifted) {
        MoveList all;
        pos.legalMoves(all);
        for (int sq = 0; sq < 64; sq++) {
            if (!has(oppLifted, sq) || has(explained, sq)) continue;
            bool capturable = false;
            for (int i = 0; i < all.count && !capturable; i++)
                capturable = all[i].isCapture() && pos.effectsOf(all[i]).capturedSquare == sq;
            if (capturable && origin == NO_SQUARE) {
                out[sq] = Hint::Capture;
                explained |= bit(sq);
            }
        }
    }

    for (int sq = 0; sq < 64; sq++) {
        if (has(explained, sq)) continue;
        if (has(lifted, sq)) out[sq] = Hint::Missing;
        else if (has(added, sq)) out[sq] = Hint::Misplaced;
    }
    // A piece set down on a square the lifted piece cannot reach.
    for (int sq = 0; sq < 64; sq++)
        if (has(added, sq) && out[sq] != Hint::Destination && out[sq] != Hint::MoveTo) out[sq] = Hint::Misplaced;
}

}  // namespace chess
