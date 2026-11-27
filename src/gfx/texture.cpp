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
    return true;
}

void freeTexture(Texture& t) {
    if (t.handle) plat::destroyTexture(t.handle);
    free(t.mem);
    t = Texture{};
}

}  // namespace gfx
