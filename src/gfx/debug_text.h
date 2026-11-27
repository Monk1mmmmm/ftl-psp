// Tiny built-in 3x5 debug font (original glyphs), rendered as colored quads.
// For dev overlays only; real game text uses fonts converted from user data.
#pragma once
#include <stdint.h>

#include "platform/platform.h"

namespace gfx {

class QuadBatch {
public:
    static constexpr int kMax = 4096;
    void clear() { n_ = 0; }
    void rect(int x, int y, int w, int h, uint32_t abgr);
    void flush();
    int count() const { return n_; }

private:
    plat::Quad q_[kMax];
    int n_ = 0;
};

// Draws text at pixel scale `scale` (cell = 4x6 * scale). Returns advance width.
int debugText(QuadBatch& b, int x, int y, const char* s, uint32_t abgr, int scale = 1);
int debugTextf(QuadBatch& b, int x, int y, uint32_t abgr, int scale, const char* fmt, ...)
    __attribute__((format(printf, 6, 7)));

}  // namespace gfx
