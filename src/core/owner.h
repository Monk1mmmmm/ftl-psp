// Owner check: the PAK names the user's own game executable and its SHA-256; the game only runs
// if that exact file sits next to the PAK (docs/formats/pak.md, "meta/owner.txt").
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "core/pak.h"

namespace core {

struct OwnerMeta {
    char name[64];     // exe file name, no path
    uint8_t hash[32];  // SHA-256 of the exe
};

enum class OwnerResult : uint8_t { Ok, NoMeta, Missing, Mismatch };

// Parses the text of meta/owner.txt (not necessarily NUL-terminated).
bool parseOwnerMeta(const char* text, size_t n, OwnerMeta& out);
// Reads and parses the entry from the PAK; false for an old PAK without it.
bool readOwnerMeta(const Pak& pak, OwnerMeta& out);

// Streaming SHA-256 of a file in 64 KB chunks. `progress(done, total, user)` is called about every
// 512 KB (may be null). False if the file cannot be opened/read.
using OwnerProgress = void (*)(uint64_t done, uint64_t total, void* user);
bool hashFile(const char* path, uint8_t out[32], OwnerProgress progress = nullptr, void* user = nullptr);

// Looks for `meta.name` in `dir` (trailing slash included) and compares its hash.
OwnerResult verifyOwner(const OwnerMeta& meta, const char* dir, OwnerProgress progress = nullptr, void* user = nullptr);
// Whole check from the PAK.
OwnerResult checkOwner(const Pak& pak, const char* dir, OwnerMeta& meta, OwnerProgress progress = nullptr,
                       void* user = nullptr);

}  // namespace core
