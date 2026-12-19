#include "gfx/button_icons.h"

#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#include "platform/platform.h"

namespace gfx {

namespace {

constexpr int kW = 256, kH = 16;

// 7x7 face symbols.
const char* const kCross[7] = {"#.....#", ".#...#.", "..#.#..", "...#...", "..#.#..", ".#...#.", "#.....#"};
const char* const kCircle[7] = {"..###..", ".#...#.", "#.....#", "#.....#", "#.....#", ".#...#.", "..###.."};
const char* const kSquare[7] = {"#######", "#.....#", "#.....#", "#.....#", "#.....#", "#.....#", "#######"};
const char* const kTri[7] = {"...#...", "...#...", "..#.#..", "..#.#..", ".#...#.", ".#...#.", "#######"};

// 3x5 letters for L/R/START/SELECT labels (same style as the debug font).
struct G3 { char c; const char* rows[5]; };
const G3 kLetters[] = {
    {'L', {"#..", "#..", "#..", "#..", "###"}}, {'R', {"##.", "#.#", "##.", "#.#", "#.#"}},
    {'S', {".##", "#..", ".#.", "..#", "##."}}, {'T', {"###", ".#.", ".#.", ".#.", ".#."}},
    {'A', {".#.", "#.#", "###", "#.#", "#.#"}}, {'E', {"###", "#..", "##.", "#..", "###"}},
    {'C', {".##", "#..", "#..", "#..", ".##"}},
};

struct Canvas {
    uint8_t* px;
    void set(int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
        if (x < 0 || y < 0 || x >= kW || y >= kH) return;
        uint8_t* p = px + (y * kW + x) * 4;
        // premultiplied
        p[0] = uint8_t(r * a / 255);
        p[1] = uint8_t(g * a / 255);
        p[2] = uint8_t(b * a / 255);
        p[3] = a;
    }
    void disc(int x0, int y0, int d) {  // d x d disc with rim
        float c = (d - 1) / 2.0f, r = d / 2.0f;
        for (int y = 0; y < d; ++y)
            for (int x = 0; x < d; ++x) {
                float dx = x - c, dy = y - c, q = dx * dx + dy * dy;
                if (q <= (r - 0.3f) * (r - 0.3f)) set(x0 + x, y0 + y, 38, 40, 48);
                if (q > (r - 1.3f) * (r - 1.3f) && q <= (r - 0.3f) * (r - 0.3f)) set(x0 + x, y0 + y, 120, 124, 136);
            }
    }
    void bitmap(int x0, int y0, const char* const* rows, int n, uint8_t r, uint8_t g, uint8_t b) {
        for (int y = 0; y < n; ++y)
            for (int x = 0; rows[y][x]; ++x)
                if (rows[y][x] == '#') set(x0 + x, y0 + y, r, g, b);
    }
    void pill(int x0, int y0, int w, int h) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                bool corner = (x == 0 || x == w - 1) && (y == 0 || y == h - 1);
                if (corner) continue;
                bool rim = x == 0 || y == 0 || x == w - 1 || y == h - 1;
                if (rim) set(x0 + x, y0 + y, 120, 124, 136);
                else set(x0 + x, y0 + y, 38, 40, 48);
            }
    }
    void text(int x0, int y0, const char* s) {
        for (; *s; ++s, x0 += 4)
            for (const G3& g : kLetters)
                if (g.c == *s) bitmap(x0, y0, g.rows, 5, 235, 235, 235);
    }
    // 11x11 d-pad; hi = bitmask of highlighted arms (1 up, 2 right, 4 down, 8 left)
    void dpad(int x0, int y0, int hi) {
        for (int y = 0; y < 11; ++y)
            for (int x = 0; x < 11; ++x) {
                bool v = x >= 4 && x <= 6, h = y >= 4 && y <= 6;
                if (!v && !h) continue;
                int arm = (v && y < 4) ? 1 : (h && x > 6) ? 2 : (v && y > 6) ? 4 : (h && x < 4) ? 8 : 0;
                bool edge = (v && (x == 4 || x == 6) && !h) || (h && (y == 4 || y == 6) && !v) ||
                            (v && (y == 0 || y == 10)) || (h && (x == 0 || x == 10));
                if (arm && (hi & arm)) set(x0 + x, y0 + y, 245, 245, 245);
                else if (edge) set(x0 + x, y0 + y, 120, 124, 136);
                else set(x0 + x, y0 + y, hi == 15 ? 200 : 70, hi == 15 ? 200 : 72, hi == 15 ? 205 : 84);
            }
    }
};

}  // namespace

static const struct {
    const char* name;
    int x, w;
} kLayout[] = {
    {"X", 0, 11},       {"O", 12, 11},     {"SQ", 24, 11},     {"TRI", 36, 11},   {"L", 48, 11},
    {"R", 60, 11},      {"START", 72, 23}, {"SELECT", 96, 27}, {"DPAD", 124, 11}, {"UP", 136, 11},
    {"DOWN", 148, 11},  {"LEFT", 160, 11}, {"RIGHT", 172, 11}, {"UPDOWN", 184, 11}, {"LEFTRIGHT", 196, 11},
    {"NUB", 208, 11},
};
constexpr int kIcons = sizeof kLayout / sizeof kLayout[0];

const ButtonIcons::Icon* ButtonIcons::find(const char* token, int len) const {
    static Icon icons[kIcons];
    static bool init = false;
    if (!init) {
        for (int i = 0; i < kIcons; ++i) icons[i] = Icon{kLayout[i].name, kLayout[i].x, 0, kLayout[i].w, 11};
        init = true;
    }
    for (int i = 0; i < kIcons; ++i)
        if (int(strlen(icons[i].name)) == len && strncmp(icons[i].name, token, size_t(len)) == 0) return &icons[i];
    return nullptr;
}

bool ButtonIcons::init() {
    mem_ = memalign(64, kW * kH * 4);
    if (!mem_) return false;
    memset(mem_, 0, kW * kH * 4);
    Canvas c{static_cast<uint8_t*>(mem_)};
    c.disc(0, 0, 11);
    c.bitmap(2, 2, kCross, 7, 124, 170, 235);
    c.disc(12, 0, 11);
    c.bitmap(14, 2, kCircle, 7, 235, 100, 100);
    c.disc(24, 0, 11);
    c.bitmap(26, 2, kSquare, 7, 225, 135, 205);
    c.disc(36, 0, 11);
    c.bitmap(38, 2, kTri, 7, 95, 205, 165);
    c.pill(48, 1, 11, 9);
    c.text(52, 3, "L");
    c.pill(60, 1, 11, 9);
    c.text(64, 3, "R");
    c.pill(72, 1, 23, 9);
    c.text(74, 3, "START");
    c.pill(96, 1, 27, 9);
    c.text(98, 3, "SELECT");
    c.dpad(124, 0, 15);
    c.dpad(136, 0, 1);
    c.dpad(148, 0, 4);
    c.dpad(160, 0, 8);
    c.dpad(172, 0, 2);
    c.dpad(184, 0, 5);
    c.dpad(196, 0, 10);
    c.disc(208, 0, 11);
    for (int y = 3; y < 8; ++y)
        for (int x = 3; x < 8; ++x)
            if ((x - 5) * (x - 5) + (y - 5) * (y - 5) <= 5) c.set(208 + x, y, 200, 200, 210);

    plat::TexDesc d{};
    d.psm = plat::PSM_8888;
    d.swizzled = false;
    d.w = kW;
    d.h = kH;
    d.tw = kW;
    d.th = kH;
    d.bufW = kW;
    d.bufH = kH;
    d.pixels = mem_;
    tex_ = plat::createTexture(d);
    return tex_ != 0;
}

void ButtonIcons::shutdown() {
    if (tex_) plat::destroyTexture(tex_);
    free(mem_);
    tex_ = 0;
    mem_ = nullptr;
}

int ButtonIcons::width(const char* token, int len) const {
    const Icon* i = find(token, len);
    return i ? i->w : 0;
}

int ButtonIcons::draw(const char* token, int len, float x, float y) const {
    const Icon* i = find(token, len);
    if (!i || !tex_) return 0;
    plat::Sprite s{x, y, float(i->w), float(i->h), float(i->x), float(i->y), float(i->x + i->w), float(i->y + i->h),
                   0xFFFFFFFF};
    plat::drawSprites(tex_, &s, 1, false);
    return i->w;
}

int ButtonIcons::measureRich(const Font& f, const char* s) const {
    s = Font::translated(s);
    int w = 0;
    char seg[256];
    while (*s && *s != '\n') {
        if (*s == '{') {
            const char* e = strchr(s, '}');
            if (e) {
                w += width(s + 1, int(e - s - 1)) + 1;
                s = e + 1;
                continue;
            }
        }
        int n = 0;
        while (s[n] && s[n] != '{' && s[n] != '\n' && n < 255) ++n;
        memcpy(seg, s, size_t(n));
        seg[n] = 0;
        w += f.measure(seg);
        s += n;
    }
    return w;
}

int ButtonIcons::drawRich(const Font& f, float x, float y, const char* s, uint32_t abgr) const {
    s = Font::translated(s);
    char seg[256];
    const float iconY = y + (f.baseline() - height()) / 2.0f + 1.0f;
    while (*s && *s != '\n') {
        if (*s == '{') {
            const char* e = strchr(s, '}');
            if (e) {
                x += draw(s + 1, int(e - s - 1), x, float(int(iconY))) + 1;
                s = e + 1;
                continue;
            }
        }
        int n = 0;
        while (s[n] && s[n] != '{' && s[n] != '\n' && n < 255) ++n;
        memcpy(seg, s, size_t(n));
        seg[n] = 0;
        x = float(f.draw(x, y, seg, abgr));
        s += n;
    }
    return int(x);
}

}  // namespace gfx
