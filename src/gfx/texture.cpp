#include "gfx/texture.h"

#include <malloc.h>
#include <stdlib.h>
#include <string.h>

namespace gfx {

namespace {
struct TexHeader {
    char magic[2];
    uint8_t psm, flags;
    uint16_t w, h, tw, th, origW, origH, clutCount, bufW, bufH;
    uint8_t pad[10];
};
static_assert(sizeof(TexHeader) == 32, "tex header layout");
}  // namespace

const char* psmName(uint8_t psm) {
    switch (psm) {
        case plat::PSM_5650: return "5650";
        case plat::PSM_5551: return "5551";
        case plat::PSM_4444: return "4444";
        case plat::PSM_8888: return "8888";
        case plat::PSM_T8: return "T8";
    }
    return "?";
}

bool loadTexture(const core::Pak& pak, const char* name, Texture& out) {
    out = Texture{};
    const core::PakEntry* e = pak.find(name);
    if (!e || e->type != core::PAK_TEX || e->rawSize < sizeof(TexHeader)) {
        plat::log("texture: missing %s", name);
        return false;
    }
    void* mem = memalign(64, e->rawSize);
    if (!mem) {
        plat::log("texture: OOM %s (%u bytes)", name, unsigned(e->rawSize));
        return false;
    }
    if (!pak.read(*e, mem)) {
        free(mem);
        return false;
    }
    TexHeader hd;
    memcpy(&hd, mem, sizeof hd);
    if (hd.magic[0] != 'T' || hd.magic[1] != 'X') {
        plat::log("texture: bad header %s", name);
        free(mem);
        return false;
    }
    const uint8_t* p = static_cast<const uint8_t*>(mem) + sizeof(TexHeader);
    plat::TexDesc d{};
    d.psm = hd.psm;
    d.swizzled = hd.flags & 1;
    d.w = hd.w;
    d.h = hd.h;
    d.tw = hd.tw;
    d.th = hd.th;
    d.bufW = hd.bufW;
    d.bufH = hd.bufH;
    d.clutCount = hd.clutCount;
    d.clut = hd.clutCount ? p : nullptr;
    d.pixels = p + hd.clutCount * 4;
    out.handle = plat::createTexture(d);
    if (!out.handle) {
        free(mem);
        return false;
    }
    out.psm = hd.psm;
    out.w = hd.w;
    out.h = hd.h;
    out.origW = hd.origW;
    out.origH = hd.origH;
    out.bytes = e->rawSize;
    out.mem = mem;
    out.bufW = hd.bufW;
    out.swizzled = d.swizzled;
    out.clutCount = hd.clutCount;
    return true;
}

bool inkRect(const Texture& t, int u0, int v0, int u1, int v1, int& x0, int& y0, int& x1, int& y1) {
    if (!t.mem || !t.bufW) return false;
    const uint8_t* base = static_cast<const uint8_t*>(t.mem) + sizeof(TexHeader);
    const uint8_t* clut = base;
    const uint8_t* px = base + t.clutCount * 4;
    const int bpp = t.psm == plat::PSM_8888 ? 4 : t.psm == plat::PSM_T8 ? 1 : 2;
    const int rowBytes = t.bufW * bpp;
    auto at = [&](int x, int y) -> const uint8_t* {
        const int bx = x * bpp;
        if (!t.swizzled) return px + y * rowBytes + bx;
        // PSP swizzle: 16-byte x 8-row blocks, row-major.
        return px + ((y >> 3) * (rowBytes >> 4) + (bx >> 4)) * 128 + (y & 7) * 16 + (bx & 15);
    };
    auto alpha = [&](int x, int y) -> int {
        const uint8_t* p = at(x, y);
        switch (t.psm) {
            case plat::PSM_8888: return p[3];
            case plat::PSM_4444: return (p[1] >> 4) * 17;
            case plat::PSM_5551: return (p[1] & 0x80) ? 255 : 0;
            case plat::PSM_T8: return p[0] < t.clutCount ? clut[p[0] * 4 + 3] : 0;
            default: return 255;
        }
    };
    if (u0 < 0) u0 = 0;
    if (v0 < 0) v0 = 0;
    if (u1 > t.w) u1 = t.w;
    if (v1 > t.h) v1 = t.h;
    x0 = y0 = 1 << 20;
    x1 = y1 = -1;
    for (int y = v0; y < v1; ++y)
        for (int x = u0; x < u1; ++x)
            if (alpha(x, y) >= 16) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    if (x1 < 0) return false;
    ++x1;
    ++y1;
    return true;
}

void freeTexture(Texture& t) {
    if (t.handle) plat::destroyTexture(t.handle);
    free(t.mem);
    t = Texture{};
}

}  // namespace gfx
