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

    bool valid() const { return handle != 0; }
    // Scale from original-art pixels to stored pixels.
    float sx() const { return origW ? float(w) / origW : 1.0f; }
    float sy() const { return origH ? float(h) / origH : 1.0f; }
};

bool loadTexture(const core::Pak& pak, const char* name, Texture& out);
void freeTexture(Texture& t);

const char* psmName(uint8_t psm);

}  // namespace gfx
