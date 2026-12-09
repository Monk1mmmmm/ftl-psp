#include "core/str.h"

#include <stdint.h>
#include <stdlib.h>

namespace core {
namespace {

constexpr size_t kChunk = 16 * 1024;
char* g_chunk = nullptr;  // current chunk (chunks are never freed)
size_t g_used = kChunk, g_chunkBytes = 0;
const char** g_table = nullptr;  // open addressing, power-of-two size
size_t g_cap = 0, g_count = 0;

uint32_t hashOf(const char* s) {
    uint32_t h = 2166136261u;
    for (; *s; ++s) h = (h ^ uint8_t(*s)) * 16777619u;
    return h;
}

const char** slot(const char* s, uint32_t h) {
    size_t i = h & (g_cap - 1);
    while (g_table[i] && strcmp(g_table[i], s) != 0) i = (i + 1) & (g_cap - 1);
    return &g_table[i];
}

void grow() {
    size_t old = g_cap;
    const char** t = g_table;
    g_cap = old ? old * 2 : 1024;
    g_table = static_cast<const char**>(calloc(g_cap, sizeof(const char*)));
    for (size_t i = 0; i < old; ++i)
        if (t[i]) *slot(t[i], hashOf(t[i])) = t[i];
    free(t);
}

char* store(const char* s, size_t n) {
    if (n + 1 > kChunk) {  // big string: own block
        char* p = static_cast<char*>(malloc(n + 1));
        g_chunkBytes += n + 1;
        memcpy(p, s, n + 1);
        return p;
    }
    if (g_used + n + 1 > kChunk) {
        g_chunk = static_cast<char*>(malloc(kChunk));
        g_chunkBytes += kChunk;
        g_used = 0;
    }
    char* p = g_chunk + g_used;
    memcpy(p, s, n + 1);
    g_used += n + 1;
    return p;
}

}  // namespace

const char* Str::find(const char* s) {
    if (!s || !*s) return kStrEmpty;
    if (!g_cap) return nullptr;
    return *slot(s, hashOf(s));
}

const char* Str::intern(const char* s) {
    if (!s || !*s) return kStrEmpty;
    if ((g_count + 1) * 4 > g_cap * 3) grow();
    const char** e = slot(s, hashOf(s));
    if (!*e) {
        *e = store(s, strlen(s));
        ++g_count;
    }
    return *e;
}

size_t Str::poolBytes() { return g_chunkBytes + g_cap * sizeof(const char*); }

}  // namespace core
