#include "stockfish_api.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

namespace stockfish {

namespace {

void setError(Result& out, const char* message) {
    snprintf(out.error, sizeof(out.error), "%s", message);
}

bool startsWithNoCase(const char* text, const char* prefix) {
    for (; *prefix; text++, prefix++)
        if (tolower((unsigned char)*text) != tolower((unsigned char)*prefix)) return false;
    return true;
}

// Finds the value of "key" in a flat JSON object; returns a pointer to the
// first character of the value, or nullptr.
const char* findValue(const char* json, const char* key) {
    std::string quoted = std::string("\"") + key + "\"";
    const char* p = strstr(json, quoted.c_str());
    if (!p) return nullptr;
    p += quoted.size();
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return nullptr;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

bool isNull(const char* value) { return value && strncmp(value, "null", 4) == 0; }

// Reads a JSON string value (no escape handling beyond \" needed here).
bool readString(const char* value, char* out, size_t outSize) {
    if (!value || *value != '"') return false;
    value++;
    size_t n = 0;
    while (*value && *value != '"') {
        if (*value == '\\' && value[1]) value++;
        if (n + 1 < outSize) out[n++] = *value;
        value++;
    }
    out[n] = '\0';
    return *value == '"';
}

// Reads a number, also accepting a number inside quotes ("mate":"3").
bool readNumber(const char* value, float& out) {
    if (!value || isNull(value)) return false;
    if (*value == '"') value++;
    char* end = nullptr;
    out = strtof(value, &end);
    return end != value;
}

// Decodes a chunked transfer-encoded body.
std::string dechunk(const char* body) {
    std::string out;
    const char* p = body;
    while (*p) {
        char* end = nullptr;
        unsigned long size = strtoul(p, &end, 16);
        if (end == p) break;
        p = strstr(end, "\n");
        if (!p) break;
        p++;
        if (size == 0) break;
        size_t available = strlen(p);
        if (size > available) size = available;
        out.append(p, size);
        p += size;
        while (*p == '\r' || *p == '\n') p++;
    }
    return out;
}

bool isUciMove(const char* m) {
    size_t len = strlen(m);
    if (len != 4 && len != 5) return false;
    if (m[0] < 'a' || m[0] > 'h' || m[2] < 'a' || m[2] > 'h') return false;
    if (m[1] < '1' || m[1] > '8' || m[3] < '1' || m[3] > '8') return false;
    return len == 4 || strchr("qrbn", m[4]) != nullptr;
}

}  // namespace

float Result::centipawns() const {
    if (hasMate) return mate >= 0 ? 10000.0f : -10000.0f;
    return hasEvaluation ? evaluation * 100.0f : 0.0f;
}

void buildRequestPath(const char* apiPath, const char* fen, int depth, char* out, size_t outSize) {
    if (depth < 1) depth = 1;
    if (depth > MAX_DEPTH) depth = MAX_DEPTH;
    std::string path = apiPath;
    path += "?fen=";
    for (const char* c = fen; *c; c++) {
        if (isalnum((unsigned char)*c) || *c == '-' || *c == '.' || *c == '_') {
            path += *c;
        } else {
            char hex[4];
            snprintf(hex, sizeof(hex), "%%%02X", (unsigned char)*c);
            path += hex;
        }
    }
    path += "&depth=" + std::to_string(depth);
    snprintf(out, outSize, "%s", path.c_str());
}

bool parseResponse(const char* response, Result& out) {
    out = Result();
    if (!response || !*response) {
        setError(out, "empty response");
        return false;
    }

    std::string body;
    if (strncmp(response, "HTTP/", 5) == 0) {
        const char* space = strchr(response, ' ');
        int status = space ? atoi(space + 1) : 0;
        const char* headersEnd = strstr(response, "\r\n\r\n");
        size_t separator = 4;
        if (!headersEnd) {
            headersEnd = strstr(response, "\n\n");
            separator = 2;
        }
        if (!headersEnd) {
            setError(out, "incomplete HTTP response");
            return false;
        }
        bool chunked = false;
        for (const char* line = response; line && line < headersEnd; line = strchr(line, '\n')) {
            if (*line == '\n') line++;
            if (startsWithNoCase(line, "transfer-encoding:") && strstr(line, "chunked") &&
                strstr(line, "chunked") < headersEnd)
                chunked = true;
        }
        const char* rawBody = headersEnd + separator;
        body = chunked ? dechunk(rawBody) : std::string(rawBody);
        if (status != 200) {
            char message[64];
            snprintf(message, sizeof(message), "HTTP status %d", status);
            setError(out, message);
            // Still try to read an API error message below.
            const char* err = findValue(body.c_str(), "error");
            if (err) readString(err, out.error, sizeof(out.error));
            return false;
        }
    } else {
        body = response;
    }

    const char* json = strchr(body.c_str(), '{');
    if (!json) {
        setError(out, "no JSON in response");
        return false;
    }

    const char* success = findValue(json, "success");
    if (success && strncmp(success, "true", 4) != 0) {
        const char* err = findValue(json, "error");
        if (!err || !readString(err, out.error, sizeof(out.error))) setError(out, "API reported failure");
        return false;
    }

    float number;
    if (readNumber(findValue(json, "evaluation"), number)) {
        out.hasEvaluation = true;
        out.evaluation = number;
    }
    if (readNumber(findValue(json, "mate"), number)) {
        out.hasMate = true;
        out.mate = (int)number;
    }

    char bestmove[64];
    if (!readString(findValue(json, "bestmove"), bestmove, sizeof(bestmove))) {
        setError(out, "no bestmove in response");
        return false;
    }
    // "bestmove e7e5 ponder g1f3" or just "e7e5"
    const char* move = bestmove;
    if (strncmp(move, "bestmove", 8) == 0) move += 8;
    while (*move == ' ') move++;
    size_t len = strcspn(move, " ");
    if (len >= sizeof(out.bestMove)) len = 0;
    memcpy(out.bestMove, move, len);
    out.bestMove[len] = '\0';
    if (!isUciMove(out.bestMove)) {
        setError(out, "invalid bestmove");
        out.bestMove[0] = '\0';
        return false;
    }
    return true;
}

}  // namespace stockfish
