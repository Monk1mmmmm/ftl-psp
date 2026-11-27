#include "core/pak.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "platform/platform.h"

namespace core {

namespace {
struct Header {
    char magic[4];
    uint32_t version, count, tocOff, namesOff, namesSize, flags, reserved;
};
static_assert(sizeof(Header) == 32, "header layout");
constexpr uint32_t kVersion = 1;
constexpr uint16_t kFlagZlib = 1;
}  // namespace

uint32_t fnv1a32(const char* s) {
    uint32_t h = 0x811C9DC5u;
    for (; *s; ++s) {
        h ^= uint8_t(*s);
        h *= 0x01000193u;
    }
    return h;
}

bool Pak::open(const char* path) {
    close();
    f_ = fopen(path, "rb");
    if (!f_) {
        plat::log("pak: cannot open %s", path);
        return false;
    }
    Header h;
    if (fread(&h, sizeof h, 1, f_) != 1 || memcmp(h.magic, "FPAK", 4) != 0 || h.version != kVersion) {
        plat::log("pak: bad header in %s", path);
        close();
        return false;
    }
    count_ = h.count;
    toc_ = static_cast<PakEntry*>(malloc(sizeof(PakEntry) * count_));
    names_ = static_cast<char*>(malloc(h.namesSize));
    bool ok = toc_ && names_ && fseek(f_, long(h.tocOff), SEEK_SET) == 0 &&
              fread(toc_, sizeof(PakEntry), count_, f_) == count_ && fseek(f_, long(h.namesOff), SEEK_SET) == 0 &&
              fread(names_, 1, h.namesSize, f_) == h.namesSize;
    if (!ok) {
        plat::log("pak: truncated %s", path);
        close();
        return false;
    }
    plat::log("pak: %s, %u entries", path, unsigned(count_));
    return true;
}

void Pak::close() {
    if (f_) fclose(f_);
    free(toc_);
    free(names_);
    f_ = nullptr;
    toc_ = nullptr;
    names_ = nullptr;
    count_ = 0;
}

const PakEntry* Pak::find(const char* name) const {
    uint32_t h = fnv1a32(name);
    // lower_bound on hash
    uint32_t lo = 0, hi = count_;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (toc_[mid].hash < h) lo = mid + 1;
        else hi = mid;
    }
    for (uint32_t i = lo; i < count_ && toc_[i].hash == h; ++i)
        if (strcmp(names_ + toc_[i].nameOff, name) == 0) return &toc_[i];
    return nullptr;
}

bool Pak::read(const PakEntry& e, void* dst) const {
    if (!f_ || fseek(f_, long(e.offset), SEEK_SET) != 0) return false;
    if (!(e.flags & kFlagZlib)) return fread(dst, 1, e.size, f_) == e.size;
    void* tmp = malloc(e.size);
    if (!tmp) return false;
    bool ok = fread(tmp, 1, e.size, f_) == e.size;
    if (ok) {
        uLongf out = e.rawSize;
        ok = uncompress(static_cast<Bytef*>(dst), &out, static_cast<const Bytef*>(tmp), e.size) == Z_OK && out == e.rawSize;
    }
    free(tmp);
    if (!ok) plat::log("pak: read failed for %s", name(e));
    return ok;
}

}  // namespace core
