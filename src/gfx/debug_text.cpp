#include "gfx/debug_text.h"

#include <stdarg.h>
#include <stdio.h>

namespace gfx {
namespace {

// Each glyph: 5 octal digits, one per row (top->bottom); bit 2 = left column.
struct G { char c; uint16_t bits; };
constexpr G kGlyphs[] = {
    {'A', 025755}, {'B', 065656}, {'C', 034443}, {'D', 065556}, {'E', 074647}, {'F', 074644},
    {'G', 034553}, {'H', 055755}, {'I', 072227}, {'J', 011152}, {'K', 055655}, {'L', 044447},
    {'M', 057755}, {'N', 065555}, {'O', 025552}, {'P', 065644}, {'Q', 025563}, {'R', 065655},
    {'S', 034216}, {'T', 072222}, {'U', 055557}, {'V', 055552}, {'W', 055775}, {'X', 055255},
    {'Y', 055222}, {'Z', 071247}, {'0', 075557}, {'1', 026227}, {'2', 061247}, {'3', 061216},
    {'4', 055711}, {'5', 074616}, {'6', 034757}, {'7', 071222}, {'8', 075757}, {'9', 075716},
    {'.', 000002}, {':', 002020}, {'-', 000700}, {'/', 011244}, {'%', 051245}, {'(', 012221},
    {')', 042224}, {'!', 022202}, {'?', 061202}, {'+', 002720}, {'=', 007070}, {',', 000024},
    {'_', 000007}, {'[', 032223}, {']', 062226}, {'>', 042124}, {'<', 012421}, {'#', 057575},
    {'\'', 022000}, {'"', 055000}, {'*', 052500},
};

uint16_t g_table[64];  // ASCII 32..95
bool g_init = false;

void initTable() {
    for (const G& g : kGlyphs) g_table[g.c - 32] = g.bits;
    g_init = true;
}

}  // namespace

void QuadBatch::rect(int x, int y, int w, int h, uint32_t abgr) {
    if (n_ == kMax) flush();
    q_[n_++] = {int16_t(x), int16_t(y), int16_t(w), int16_t(h), abgr};
}

void QuadBatch::flush() {
    plat::drawQuads(q_, n_);
    n_ = 0;
}

int debugText(QuadBatch& b, int x, int y, const char* s, uint32_t abgr, int scale) {
    if (!g_init) initTable();
    const int x0 = x;
    for (; *s; ++s) {
        char c = *s;
        if (c == '\n') { x = x0; y += 6 * scale; continue; }
        if (c >= 'a' && c <= 'z') c -= 32;
        uint16_t bits = (c >= 32 && c < 96) ? g_table[c - 32] : 0;
        for (int row = 0; row < 5; ++row) {
            int r = (bits >> (3 * (4 - row))) & 7;
            // merge horizontal runs into one quad
            for (int col = 0; col < 3;) {
                if (!(r & (4 >> col))) { ++col; continue; }
                int start = col;
                while (col < 3 && (r & (4 >> col))) ++col;
                b.rect(x + start * scale, y + row * scale, (col - start) * scale, scale, abgr);
            }
        }
        x += 4 * scale;
    }
    return x - x0;
}

int debugTextf(QuadBatch& b, int x, int y, uint32_t abgr, int scale, const char* fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    return debugText(b, x, y, buf, abgr, scale);
}

}  // namespace gfx
