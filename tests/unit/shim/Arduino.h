// Minimal Arduino.h for host unit tests: the slice of String (and helpers) that the firmware's
// pure-logic files use. Semantics follow Arduino's WString where the firmware relies on them
// (indexOf returns -1 when absent, substring clamps, trim strips whitespace at both ends).
// Extend it when a new file under test needs more.
#pragma once

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string>

inline bool isAlphaNumeric(int c) { return isalnum(c) != 0; }

class String {
public:
    String() = default;
    String(const char *s) : s_(s ? s : "") {}
    String(const std::string &s) : s_(s) {}
    explicit String(char c) : s_(1, c) {}
    explicit String(int v) : s_(std::to_string(v)) {}
    explicit String(unsigned int v) : s_(std::to_string(v)) {}
    explicit String(long v) : s_(std::to_string(v)) {}
    explicit String(unsigned long v) : s_(std::to_string(v)) {}

    unsigned int length() const { return (unsigned int)s_.size(); }
    const char *c_str() const { return s_.c_str(); }
    char charAt(unsigned int i) const { return i < s_.size() ? s_[i] : 0; }
    char operator[](unsigned int i) const { return charAt(i); }

    int indexOf(char c, unsigned int from = 0) const { return pos(s_.find(c, from)); }
    int indexOf(const String &t, unsigned int from = 0) const { return pos(s_.find(t.s_, from)); }

    String substring(unsigned int from) const { return substring(from, length()); }
    String substring(unsigned int from, unsigned int to) const {
        if (from > to) std::swap(from, to);
        if (from >= s_.size()) return String();
        if (to > s_.size()) to = (unsigned int)s_.size();
        return String(s_.substr(from, to - from));
    }

    bool startsWith(const String &p) const { return s_.compare(0, p.s_.size(), p.s_) == 0; }
    bool endsWith(const String &p) const {
        return p.s_.size() <= s_.size() && s_.compare(s_.size() - p.s_.size(), p.s_.size(), p.s_) == 0;
    }

    void trim() {
        size_t b = 0, e = s_.size();
        while (b < e && isspace((unsigned char)s_[b])) b++;
        while (e > b && isspace((unsigned char)s_[e - 1])) e--;
        s_ = s_.substr(b, e - b);
    }

    String &operator+=(const String &o) {
        s_ += o.s_;
        return *this;
    }
    String &operator+=(const char *o) {
        s_ += o;
        return *this;
    }
    String &operator+=(char c) {
        s_ += c;
        return *this;
    }

    friend String operator+(const String &a, const String &b) { return String(a.s_ + b.s_); }
    friend String operator+(const String &a, const char *b) { return String(a.s_ + b); }
    friend String operator+(const char *a, const String &b) { return String(a + b.s_); }

    bool operator==(const String &o) const { return s_ == o.s_; }
    bool operator==(const char *o) const { return s_ == o; }
    bool operator!=(const String &o) const { return s_ != o.s_; }
    bool operator!=(const char *o) const { return s_ != o; }
    bool operator<(const String &o) const { return s_ < o.s_; }

private:
    static int pos(size_t p) { return p == std::string::npos ? -1 : (int)p; }
    std::string s_;
};
