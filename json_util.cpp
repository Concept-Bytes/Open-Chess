#include "json_util.h"

#include <stdlib.h>
#include <string.h>

namespace json {

namespace {

const char* skipSpace(const char* p) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}

// Returns a pointer to the value for key, or nullptr. Only looks at keys of
// the outermost object, so a key inside a nested value or string is not
// matched by accident.
const char* findValue(const char* body, const char* key) {
    if (!body || !key) return nullptr;
    const char* p = skipSpace(body);
    if (*p != '{') return nullptr;
    p++;
    size_t keyLen = strlen(key);
    int depth = 0;
    bool expectKey = true;
    while (*p) {
        p = skipSpace(p);
        if (*p == '"') {
            // A string: either a key (at depth 0, where a key is expected) or a value.
            const char* start = ++p;
            while (*p && *p != '"') {
                if (*p == '\\' && p[1]) p++;
                p++;
            }
            if (!*p) return nullptr;
            size_t len = (size_t)(p - start);
            p++;
            if (depth == 0 && expectKey) {
                p = skipSpace(p);
                if (*p != ':') return nullptr;
                p++;
                if (len == keyLen && strncmp(start, key, keyLen) == 0) return skipSpace(p);
                expectKey = false;
            }
            continue;
        }
        if (*p == '{' || *p == '[') depth++;
        else if (*p == '}' || *p == ']') {
            if (depth == 0) return nullptr;
            depth--;
        } else if (*p == ',' && depth == 0) {
            expectKey = true;
        }
        p++;
    }
    return nullptr;
}

}  // namespace

void appendString(String& out, const char* s) {
    out += '"';
    for (; s && *s; s++) {
        char c = *s;
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if ((unsigned char)c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += c;
                }
        }
    }
    out += '"';
}

bool getString(const char* body, const char* key, char* out, size_t outSize) {
    const char* p = findValue(body, key);
    if (!p || *p != '"' || outSize == 0) return false;
    p++;
    size_t n = 0;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            char e = *p++;
            switch (e) {
                case 'n': c = '\n'; break;
                case 'r': c = '\r'; break;
                case 't': c = '\t'; break;
                case 'b': c = '\b'; break;
                case 'f': c = '\f'; break;
                case 'u': {
                    // Only ASCII escapes are kept; others become '?'.
                    char hex[5] = {0};
                    for (int i = 0; i < 4; i++) {
                        if (!p[i]) return false;
                        hex[i] = p[i];
                    }
                    p += 4;
                    long v = strtol(hex, nullptr, 16);
                    c = (v > 0 && v < 0x80) ? (char)v : '?';
                    break;
                }
                case '\0': return false;
                default: c = e; break;  // \" \\ \/
            }
        }
        if (n + 1 >= outSize) return false;
        out[n++] = c;
    }
    if (*p != '"') return false;
    out[n] = '\0';
    return true;
}

bool getInt(const char* body, const char* key, long& out) {
    const char* p = findValue(body, key);
    if (!p) return false;
    if (*p == '"') p++;
    char* end = nullptr;
    long v = strtol(p, &end, 10);
    if (end == p) return false;
    out = v;
    return true;
}

bool getBool(const char* body, const char* key, bool& out) {
    const char* p = findValue(body, key);
    if (!p) return false;
    if (strncmp(p, "true", 4) == 0 || *p == '1') {
        out = true;
        return true;
    }
    if (strncmp(p, "false", 5) == 0 || *p == '0') {
        out = false;
        return true;
    }
    return false;
}

}  // namespace json
