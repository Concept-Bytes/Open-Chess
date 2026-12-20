// Request building and response parsing for the stockfish.online v2 API.
//
//   GET /api/s/v2.php?fen=<url-encoded FEN>&depth=<1..15>
//   {"success":true,"evaluation":0.52,"mate":null,
//    "bestmove":"bestmove e7e5 ponder g1f3","continuation":"e7e5 g1f3 ..."}
//   {"success":true,"evaluation":null,"mate":"1","bestmove":"bestmove d1d8",...}
//   {"success":false,"error":"Depth must be less than 16"}
//
// evaluation is in pawns and mate in moves, both from white's point of view.
//
// Plain C++ without Arduino dependencies so it can be unit tested on the host.
#ifndef STOCKFISH_API_H
#define STOCKFISH_API_H

#include <stddef.h>

namespace stockfish {

const int MAX_DEPTH = 15;  // The API rejects depth >= 16

struct Result {
    char bestMove[6] = "";      // UCI, e.g. "e7e8q"
    bool hasEvaluation = false;
    float evaluation = 0;       // Pawns, positive = white is better
    bool hasMate = false;
    int mate = 0;               // Moves to mate, positive = white mates
    char error[64] = "";        // Set when parsing fails or the API reports an error

    // Evaluation in centipawns for the evaluation bar; forced mates map to
    // +/-10000 so the bar goes all the way to the winning side.
    float centipawns() const;
};

// Writes "<path>?fen=<encoded>&depth=<depth>" into out (depth clamped to 1..MAX_DEPTH).
void buildRequestPath(const char* apiPath, const char* fen, int depth, char* out, size_t outSize);

// Parses a complete HTTP response (status line, headers and body, with or
// without chunked transfer encoding) or a bare JSON body. Returns true when
// it contains a successful result with a best move.
bool parseResponse(const char* response, Result& out);

}  // namespace stockfish

#endif  // STOCKFISH_API_H
