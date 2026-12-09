// Interned immutable string: one pointer (4 bytes on the PSP) into a shared append-only pool, so
// equal strings are stored once. For load-once data (events, text); never freed. Not thread-safe:
// create Str on the main thread only. See docs/memory.md.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <string>

namespace core {

inline constexpr char kStrEmpty[1] = "";  // the one empty string (Str compares pointers)

class Str {
public:
    Str() = default;
    Str(const char* s) : p_(intern(s)) {}          // NOLINT: implicit on purpose (drop-in for std::string)
    Str(const std::string& s) : p_(intern(s.c_str())) {}  // NOLINT

    const char* c_str() const { return p_; }
    bool empty() const { return !*p_; }
    size_t size() const { return strlen(p_); }
    std::string str() const { return p_; }
    operator std::string() const { return p_; }  // NOLINT

    // The interned copy of s, or nullptr if s was never interned (lookups that must not grow the pool).
    static const char* find(const char* s);
    static const char* intern(const char* s);
    static size_t poolBytes();  // text + table

    friend bool operator==(const Str& a, const Str& b) { return a.p_ == b.p_; }
    friend bool operator!=(const Str& a, const Str& b) { return a.p_ != b.p_; }
    friend bool operator==(const Str& a, const char* b) { return strcmp(a.p_, b) == 0; }
    friend bool operator!=(const Str& a, const char* b) { return strcmp(a.p_, b) != 0; }
    friend bool operator==(const char* a, const Str& b) { return strcmp(a, b.p_) == 0; }
    friend bool operator!=(const char* a, const Str& b) { return strcmp(a, b.p_) != 0; }
    friend bool operator==(const Str& a, const std::string& b) { return b == a.p_; }
    friend bool operator!=(const Str& a, const std::string& b) { return b != a.p_; }
    friend bool operator==(const std::string& a, const Str& b) { return a == b.p_; }
    friend bool operator!=(const std::string& a, const Str& b) { return a != b.p_; }
    friend std::string operator+(const std::string& a, const Str& b) { return a + b.p_; }
    friend std::string operator+(const Str& a, const std::string& b) { return a.p_ + b; }
    friend std::string operator+(const char* a, const Str& b) { return std::string(a) + b.p_; }
    friend std::string operator+(const Str& a, const char* b) { return std::string(a.p_) + b; }

private:
    const char* p_ = kStrEmpty;
};

// Hash for maps keyed by interned pointers (Str::c_str() / Str::find()).
struct PtrHash {
    size_t operator()(const char* p) const { return size_t(reinterpret_cast<uintptr_t>(p) * 2654435761u); }
};

}  // namespace core
