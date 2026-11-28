// Tiny line-based text serialization for save files.
// One record per line: "<key> <v1> <v2> ...". Strings are %-escaped (space, %, newline),
// so tokens never contain whitespace. Unknown keys are skipped by readers, which keeps old
// saves loadable when fields are added.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

namespace core {

class SaveWriter {
public:
    SaveWriter& key(const char* k) {
        if (!out_.empty() && out_.back() != '\n') out_ += '\n';
        out_ += k;
        return *this;
    }
    SaveWriter& i(long long v) {
        char b[32];
        snprintf(b, sizeof b, " %lld", v);
        out_ += b;
        return *this;
    }
    SaveWriter& u64(uint64_t v) {
        char b[32];
        snprintf(b, sizeof b, " %llu", (unsigned long long)v);
        out_ += b;
        return *this;
    }
    SaveWriter& f(float v) {
        char b[48];
        snprintf(b, sizeof b, " %.9g", double(v));
        out_ += b;
        return *this;
    }
    SaveWriter& s(const std::string& v) {
        out_ += ' ';
        if (v.empty()) {
            out_ += "%-";  // empty string marker
            return *this;
        }
        for (char c : v) {
            if (c == ' ' || c == '%' || c == '\n' || c == '\r' || c == '\t') {
                char b[4];
                snprintf(b, sizeof b, "%%%02X", unsigned(uint8_t(c)));
                out_ += b;
            } else {
                out_ += c;
            }
        }
        return *this;
    }
    std::string& str() {
        if (!out_.empty() && out_.back() != '\n') out_ += '\n';
        return out_;
    }

private:
    std::string out_;
};

class SaveReader {
public:
    explicit SaveReader(const std::string& text) : text_(text) {}

    // Advances to the next non-empty line. Returns false at end.
    bool next() {
        tok_.clear();
        while (pos_ < text_.size()) {
            size_t e = text_.find('\n', pos_);
            if (e == std::string::npos) e = text_.size();
            split(pos_, e);
            pos_ = e + 1;
            if (!tok_.empty()) return true;
        }
        return false;
    }
    // Line key (first token).
    const std::string& key() const {
        static const std::string none;
        return tok_.empty() ? none : tok_[0];
    }
    bool is(const char* k) const { return !tok_.empty() && tok_[0] == k; }
    int count() const { return tok_.empty() ? 0 : int(tok_.size()) - 1; }  // values after the key
    long long i(int k) const { return k + 1 < int(tok_.size()) ? strtoll(tok_[size_t(k + 1)].c_str(), nullptr, 10) : 0; }
    uint64_t u64(int k) const {
        return k + 1 < int(tok_.size()) ? strtoull(tok_[size_t(k + 1)].c_str(), nullptr, 10) : 0;
    }
    float f(int k) const { return k + 1 < int(tok_.size()) ? strtof(tok_[size_t(k + 1)].c_str(), nullptr) : 0.0f; }
    std::string s(int k) const {
        if (k + 1 >= int(tok_.size())) return std::string();
        const std::string& t = tok_[size_t(k + 1)];
        if (t == "%-") return std::string();
        std::string r;
        for (size_t j = 0; j < t.size(); ++j) {
            if (t[j] == '%' && j + 2 < t.size()) {
                char h[3] = {t[j + 1], t[j + 2], 0};
                r += char(strtol(h, nullptr, 16));
                j += 2;
            } else {
                r += t[j];
            }
        }
        return r;
    }

private:
    void split(size_t b, size_t e) {
        size_t j = b;
        while (j < e) {
            while (j < e && (text_[j] == ' ' || text_[j] == '\r' || text_[j] == '\t')) ++j;
            size_t s = j;
            while (j < e && text_[j] != ' ' && text_[j] != '\r' && text_[j] != '\t') ++j;
            if (j > s) tok_.push_back(text_.substr(s, j - s));
        }
    }
    const std::string& text_;
    size_t pos_ = 0;
    std::vector<std::string> tok_;
};

}  // namespace core
