#include "core/owner.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/sha256.h"
#include "platform/platform.h"

namespace core {

bool parseOwnerMeta(const char* text, size_t n, OwnerMeta& out) {
    bool magic = false, haveName = false, haveHash = false;
    size_t i = 0;
    while (i < n) {
        size_t e = i;
        while (e < n && text[e] != '\n') ++e;
        size_t len = e - i;
        if (len && text[i + len - 1] == '\r') --len;
        char line[128];
        if (len < sizeof line) {
            memcpy(line, text + i, len);
            line[len] = 0;
            if (strcmp(line, "ftlpsp-owner 1") == 0) magic = true;
            else if (strncmp(line, "name=", 5) == 0) {
                const char* nm = line + 5;
                size_t l = strlen(nm);
                // A bare file name only: no path tricks.
                if (l > 0 && l < sizeof out.name && !strchr(nm, '/') && !strchr(nm, '\\') && !strchr(nm, ':') &&
                    strcmp(nm, "..") != 0) {
                    memcpy(out.name, nm, l + 1);
                    haveName = true;
                }
            } else if (strncmp(line, "sha256=", 7) == 0) {
                haveHash = fromHex(line + 7, out.hash, 32);
            }
        }
        i = e + 1;
    }
    return magic && haveName && haveHash;
}

bool readOwnerMeta(const Pak& pak, OwnerMeta& out) {
    const PakEntry* e = pak.find("meta/owner.txt");
    if (!e || e->rawSize == 0 || e->rawSize > 1024) return false;
    char buf[1024];
    if (!pak.read(*e, buf)) return false;
    return parseOwnerMeta(buf, e->rawSize, out);
}

bool hashFile(const char* path, uint8_t out[32], OwnerProgress progress, void* user) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    uint64_t total = 0;
    if (fseek(f, 0, SEEK_END) == 0) {
        long sz = ftell(f);
        total = sz > 0 ? uint64_t(sz) : 0;
        fseek(f, 0, SEEK_SET);
    }
    static uint8_t chunk[64 * 1024];
    Sha256 h;
    uint64_t done = 0, lastReport = 0;
    for (;;) {
        size_t n = fread(chunk, 1, sizeof chunk, f);
        if (n) h.update(chunk, n);
        done += n;
        if (progress && done - lastReport >= 512 * 1024) {
            lastReport = done;
            progress(done, total, user);
        }
        if (n < sizeof chunk) break;
    }
    const bool ok = !ferror(f);
    fclose(f);
    if (ok) h.final(out);
    return ok;
}

OwnerResult verifyOwner(const OwnerMeta& meta, const char* dir, OwnerProgress progress, void* user) {
    char path[320];
    snprintf(path, sizeof path, "%s%s", dir, meta.name);
    uint8_t got[32];
    if (!hashFile(path, got, progress, user)) return OwnerResult::Missing;
    return memcmp(got, meta.hash, 32) == 0 ? OwnerResult::Ok : OwnerResult::Mismatch;
}

OwnerResult checkOwner(const Pak& pak, const char* dir, OwnerMeta& meta, OwnerProgress progress, void* user) {
    if (!readOwnerMeta(pak, meta)) return OwnerResult::NoMeta;
    return verifyOwner(meta, dir, progress, user);
}

}  // namespace core
