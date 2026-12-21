// Host-side stand-in for the parts of the Arduino core used by the firmware
// sources under test, plus a small simulation of the board hardware (sensor
// matrix behind a 74HC594 shift register). See hardware_sim.h.
#pragma once

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

typedef uint8_t byte;

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1

void pinMode(int pin, int mode);
void digitalWrite(int pin, int value);
int digitalRead(int pin);
void delayMicroseconds(unsigned int us);

// Tests control time explicitly through hostSetMillis()/hostAdvanceMillis().
unsigned long millis();
void hostSetMillis(unsigned long now);
void hostAdvanceMillis(unsigned long delta);
inline void delay(unsigned long ms) { hostAdvanceMillis(ms); }

// Minimal Arduino String on top of std::string.
class String {
   public:
    String() {}
    String(const char* s) : s_(s ? s : "") {}
    String(const std::string& s) : s_(s) {}
    explicit String(char c) : s_(1, c) {}
    String(int v) : s_(std::to_string(v)) {}
    String(unsigned int v) : s_(std::to_string(v)) {}
    String(long v) : s_(std::to_string(v)) {}
    String(unsigned long v) : s_(std::to_string(v)) {}
    String(float v, int decimals = 2) {
        char buf[32];
        snprintf(buf, sizeof(buf), "%.*f", decimals, v);
        s_ = buf;
    }

    unsigned int length() const { return (unsigned int)s_.size(); }
    const char* c_str() const { return s_.c_str(); }
    char charAt(unsigned int i) const { return i < s_.size() ? s_[i] : 0; }
    char operator[](unsigned int i) const { return charAt(i); }

    int indexOf(const String& what, unsigned int from = 0) const { return find(s_.find(what.s_, from)); }
    int indexOf(const char* what, unsigned int from = 0) const { return find(s_.find(what, from)); }
    int indexOf(char what, unsigned int from = 0) const { return find(s_.find(what, from)); }
    String substring(unsigned int from) const { return from >= s_.size() ? String() : String(s_.substr(from)); }
    String substring(unsigned int from, unsigned int to) const {
        if (from >= s_.size() || to <= from) return String();
        return String(s_.substr(from, to - from));
    }
    void trim() {
        size_t a = s_.find_first_not_of(" \t\r\n");
        size_t b = s_.find_last_not_of(" \t\r\n");
        s_ = a == std::string::npos ? "" : s_.substr(a, b - a + 1);
    }
    void replace(const String& from, const String& to) {
        if (from.s_.empty()) return;
        size_t pos = 0;
        while ((pos = s_.find(from.s_, pos)) != std::string::npos) {
            s_.replace(pos, from.s_.size(), to.s_);
            pos += to.s_.size();
        }
    }
    bool startsWith(const String& p) const { return s_.compare(0, p.s_.size(), p.s_) == 0; }
    float toFloat() const { return (float)atof(s_.c_str()); }
    long toInt() const { return atol(s_.c_str()); }

    String& operator+=(const String& o) {
        s_ += o.s_;
        return *this;
    }
    String& operator+=(const char* o) {
        s_ += o;
        return *this;
    }
    String& operator+=(char c) {
        s_ += c;
        return *this;
    }
    friend String operator+(const String& a, const String& b) { return String(a.s_ + b.s_); }
    friend String operator+(const String& a, const char* b) { return String(a.s_ + b); }
    friend String operator+(const char* a, const String& b) { return String(a + b.s_); }
    friend String operator+(const String& a, char b) { return String(a.s_ + b); }
    bool operator==(const String& o) const { return s_ == o.s_; }
    bool operator==(const char* o) const { return s_ == o; }
    bool operator!=(const String& o) const { return s_ != o.s_; }

    const std::string& str() const { return s_; }

   private:
    std::string s_;
    static int find(size_t pos) { return pos == std::string::npos ? -1 : (int)pos; }
};

// Serial output is collected so tests can inspect it (hostSerialOutput()).
struct HostSerial {
    void print(const char* s) { out() += s; }
    void print(const String& s) { out() += s.str(); }
    void print(char c) { out() += c; }
    void print(int v) { out() += std::to_string(v); }
    void print(unsigned int v) { out() += std::to_string(v); }
    void print(long v) { out() += std::to_string(v); }
    void print(unsigned long v) { out() += std::to_string(v); }
    void print(double v, int decimals = 2) { out() += String((float)v, decimals).str(); }
    template <typename T>
    void println(const T& v) {
        print(v);
        out() += "\n";
    }
    void println(double v, int decimals) {
        print(v, decimals);
        out() += "\n";
    }
    void println() { out() += "\n"; }
    template <typename... Args>
    void printf(const char* fmt, Args... args) {
        char buf[256];
        snprintf(buf, sizeof(buf), fmt, args...);
        out() += buf;
    }
    std::string& out();
};

extern HostSerial Serial;
std::string& hostSerialOutput();
