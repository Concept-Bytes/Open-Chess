#ifndef JSON_UTIL_H
#define JSON_UTIL_H

#include <Arduino.h>
#include <stddef.h>

// Small helpers for the web API: enough JSON to read flat request bodies
// like {"fen":"...","white":2} and to write escaped strings.
namespace json {

// Appends s as a quoted, escaped JSON string.
void appendString(String& out, const char* s);

// Finds "key" at the top level of a flat object and copies its string value
// (unescaped) into out. Returns false if missing, not a string or too long.
bool getString(const char* body, const char* key, char* out, size_t outSize);

// Reads a number (or a quoted number) for key.
bool getInt(const char* body, const char* key, long& out);

// Reads true/false (also 1/0) for key.
bool getBool(const char* body, const char* key, bool& out);

}  // namespace json

#endif  // JSON_UTIL_H
