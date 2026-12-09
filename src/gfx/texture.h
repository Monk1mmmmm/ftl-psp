// Texture loaded from a PAK TEX entry. The whole payload lives in one aligned
// block (header + CLUT + pixels); the PSP GE samples it in place.
#pragma once
#include <stdint.h>

#include "core/pak.h"
#include "platform/platform.h"

namespace gfx {

struct Texture {
    plat::TexHandle handle = 0;
    uint8_t psm = 0;
    uint16_t w = 0, h = 0;          // stored content size (screen pixels)
    uint16_t origW = 0, origH = 0;  // size in original game art (1280x720 space)
    uint32_t bytes = 0;
    void* mem = nullptr;
    uint16_t bufW = 0;     // stored row stride in pixels
    bool swizzled = false;
    uint16_t clutCount = 0;

    bool valid() const { return handle != 0; }
    // Scale from original-art pixels to stored pixels.
    float sx() const { return origW ? float(w) / origW : 1.0f; }
    float sy() const { return origH ? float(h) / origH : 1.0f; }
};

bool loadTexture(const core::Pak& pak, const char* name, Texture& out);
void freeTexture(Texture& t);
// Bounding box of the pixels with alpha >= 16 inside [u0,u1) x [v0,v1) (stored pixels). Reads the
// texture memory kept in RAM (no GPU). Returns false if that part is fully transparent.
bool inkRect(const Texture& t, int u0, int v0, int u1, int v1, int& x0, int& y0, int& x1, int& y1);

const char* psmName(uint8_t psm);

}  // namespace gfx
