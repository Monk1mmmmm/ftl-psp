// SHA-256 vectors and the owner-check metadata parse / compare logic.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "core/owner.h"
#include "core/sha256.h"

extern int g_fail, g_pass;
#define OCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

void hexOf(const void* d, size_t n, char* out) {
    core::Sha256 h;
    h.update(d, n);
    uint8_t dig[32];
    h.final(dig);
    core::toHex(dig, 32, out);
}

const char kEmpty[] = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
const char kAbc[] = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
const char kMillion[] = "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0";

}  // namespace

void testOwner() {
    char hex[65];
    hexOf("", 0, hex);
    OCHECK(strcmp(hex, kEmpty) == 0);
    hexOf("abc", 3, hex);
    OCHECK(strcmp(hex, kAbc) == 0);
    {  // 1M 'a', fed in odd-sized pieces
        core::Sha256 h;
        char piece[1000];
        memset(piece, 'a', sizeof piece);
        for (int i = 0; i < 1000; ++i) h.update(piece, sizeof piece);
        uint8_t d[32];
        h.final(d);
        core::toHex(d, 32, hex);
        OCHECK(strcmp(hex, kMillion) == 0);
    }
    {  // 56-byte message (padding crosses a block) split byte by byte
        const char* m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
        core::Sha256 h;
        for (size_t i = 0; i < strlen(m); ++i) h.update(m + i, 1);
        uint8_t d[32];
        h.final(d);
        core::toHex(d, 32, hex);
        OCHECK(strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0);
    }

    // Metadata parsing.
    core::OwnerMeta m;
    char txt[256];
    snprintf(txt, sizeof txt, "ftlpsp-owner 1\nname=FTLGame.exe\nsha256=%s\n", kAbc);
    OCHECK(core::parseOwnerMeta(txt, strlen(txt), m));
    OCHECK(strcmp(m.name, "FTLGame.exe") == 0);
    core::toHex(m.hash, 32, hex);
    OCHECK(strcmp(hex, kAbc) == 0);
    snprintf(txt, sizeof txt, "ftlpsp-owner 1\r\nname=FTL\r\nsha256=%s\r\n", kAbc);  // CRLF, no final newline issues
    OCHECK(core::parseOwnerMeta(txt, strlen(txt), m) && strcmp(m.name, "FTL") == 0);
    snprintf(txt, sizeof txt, "name=FTLGame.exe\nsha256=%s\n", kAbc);  // no magic
    OCHECK(!core::parseOwnerMeta(txt, strlen(txt), m));
    snprintf(txt, sizeof txt, "ftlpsp-owner 1\nname=../x.exe\nsha256=%s\n", kAbc);  // path in name
    OCHECK(!core::parseOwnerMeta(txt, strlen(txt), m));
    snprintf(txt, sizeof txt, "ftlpsp-owner 1\nname=a.exe\nsha256=%.63s\n", kAbc);  // short hash
    OCHECK(!core::parseOwnerMeta(txt, strlen(txt), m));
    snprintf(txt, sizeof txt, "ftlpsp-owner 1\nname=a.exe\nsha256=%sXX\n", kAbc);  // long hash
    OCHECK(!core::parseOwnerMeta(txt, strlen(txt), m));
    OCHECK(!core::parseOwnerMeta("", 0, m));

    // Compare against real files in a temp dir.
    char dir[] = "/tmp/ftlpsp_owner_XXXXXX";
    OCHECK(mkdtemp(dir) != nullptr);
    char dirSlash[64], path[128];
    snprintf(dirSlash, sizeof dirSlash, "%s/", dir);
    snprintf(path, sizeof path, "%sfake.exe", dirSlash);
    core::OwnerMeta want;
    snprintf(txt, sizeof txt, "ftlpsp-owner 1\nname=fake.exe\nsha256=%s\n", kAbc);
    OCHECK(core::parseOwnerMeta(txt, strlen(txt), want));
    OCHECK(core::verifyOwner(want, dirSlash) == core::OwnerResult::Missing);
    FILE* f = fopen(path, "wb");
    OCHECK(f != nullptr);
    if (f) {
        fwrite("abd", 1, 3, f);
        fclose(f);
        OCHECK(core::verifyOwner(want, dirSlash) == core::OwnerResult::Mismatch);
        f = fopen(path, "wb");
        fwrite("abc", 1, 3, f);
        fclose(f);
        OCHECK(core::verifyOwner(want, dirSlash) == core::OwnerResult::Ok);
        // A file bigger than the chunk size, multi-chunk streaming.
        f = fopen(path, "wb");
        for (int i = 0; i < 1000; ++i) {
            char piece[1000];
            memset(piece, 'a', sizeof piece);
            fwrite(piece, 1, sizeof piece, f);
        }
        fclose(f);
        uint8_t d[32];
        OCHECK(core::hashFile(path, d));
        core::toHex(d, 32, hex);
        OCHECK(strcmp(hex, kMillion) == 0);
        remove(path);
    }
    rmdir(dir);
}
