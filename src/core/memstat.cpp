#include "core/memstat.h"

#include <stdio.h>
#include <string.h>

#include "platform/platform.h"

namespace core {
namespace mem {
namespace {

struct Source {
    const char* name;
    SizeFn fn;
    const void* ctx;
};
struct Scene {
    const char* name;
    uint32_t peak;
};

Source g_src[8];
int g_nsrc = 0;
Scene g_scenes[24];
int g_nscenes = 0;
int g_scene = -1;
uint32_t g_peak = 0, g_logged = 0, g_last = 0;
constexpr uint32_t kStep = 256u << 10;

void sources(char* buf, size_t n) {
    size_t at = 0;
    buf[0] = 0;
    for (int i = 0; i < g_nsrc && at < n; ++i) {
        int w = snprintf(buf + at, n - at, "%s%s %u", i ? ", " : "", g_src[i].name,
                         unsigned(g_src[i].fn(g_src[i].ctx) / 1024));
        if (w < 0) break;
        at += size_t(w);
    }
}

}  // namespace

void addSource(const char* name, SizeFn fn, const void* ctx) {
    if (g_nsrc < 8) g_src[g_nsrc++] = Source{name, fn, ctx};
}

void setScene(const char* scene) {
    if (g_scene >= 0 && strcmp(g_scenes[g_scene].name, scene) == 0) return;
    int i = 0;
    while (i < g_nscenes && strcmp(g_scenes[i].name, scene) != 0) ++i;
    if (i == g_nscenes) {
        if (g_nscenes == 24) return;
        g_scenes[g_nscenes++] = Scene{scene, 0};
    }
    g_scene = i;
    char s[160];
    sources(s, sizeof s);
    plat::log("mem: scene %s, heap %u KB, free %u KB (%s)", scene, unsigned(plat::heapUsedBytes() / 1024),
              unsigned(plat::freeMemBytes() / 1024), s);
}

void checkpoint(const char* what) {
    uint32_t used = plat::heapUsedBytes();
    plat::log("mem: %s: heap %u KB (%+d KB), free %u KB", what, unsigned(used / 1024),
              int(int64_t(used) - int64_t(g_last)) / 1024, unsigned(plat::freeMemBytes() / 1024));
    g_last = used;
    if (used > g_peak) g_peak = used;
}

void tick() {
    uint32_t used = plat::heapUsedBytes();
    if (g_scene >= 0 && used > g_scenes[g_scene].peak) g_scenes[g_scene].peak = used;
    if (used <= g_peak) return;
    g_peak = used;
    if (used < g_logged + kStep) return;
    g_logged = used;
    char s[160];
    sources(s, sizeof s);
    plat::log("mem: new peak %u KB in %s, free %u KB (%s)", unsigned(used / 1024),
              g_scene >= 0 ? g_scenes[g_scene].name : "boot", unsigned(plat::freeMemBytes() / 1024), s);
}

void report() {
    for (int i = 0; i < g_nscenes; ++i)
        plat::log("mem: peak %-10s %u KB", g_scenes[i].name, unsigned(g_scenes[i].peak / 1024));
    plat::log("mem: peak overall %u KB", unsigned(g_peak / 1024));
}

uint32_t peak() { return g_peak; }

}  // namespace mem
}  // namespace core
