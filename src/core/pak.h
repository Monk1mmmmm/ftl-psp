// FTLPSP.PAK reader. Format: docs/formats/pak.md.
#pragma once
#include <stdint.h>
#include <stdio.h>

namespace core {

enum PakType : uint16_t { PAK_RAW = 0, PAK_TEX = 1, PAK_DATA = 2, PAK_FONT = 3, PAK_SOUND = 4, PAK_MUSIC = 5 };

struct PakEntry {
    uint32_t hash, nameOff, offset, size, rawSize;
    uint16_t type, flags;
};
static_assert(sizeof(PakEntry) == 24, "toc layout");

uint32_t fnv1a32(const char* s);

class Pak {
public:
    ~Pak() { close(); }
    bool open(const char* path);
    void close();
    bool isOpen() const { return f_ != nullptr; }

    const PakEntry* find(const char* name) const;
    // dst must hold e.rawSize bytes.
    bool read(const PakEntry& e, void* dst) const;

    int count() const { return int(count_); }
    const PakEntry& entry(int i) const { return toc_[i]; }
    const char* name(const PakEntry& e) const { return names_ + e.nameOff; }

private:
    FILE* f_ = nullptr;
    uint32_t count_ = 0;
    PakEntry* toc_ = nullptr;
    char* names_ = nullptr;
};

}  // namespace core
