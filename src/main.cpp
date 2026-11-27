// M1: PAK texture viewer.
//   L/R        prev/next texture (hold to scroll)
//   Up/Down    prev/next folder
//   Triangle   zoom 1x / 2x / original size (x 1/0.375 = 1280x720 space)
//   Square     background: checker / black / white
//   Circle     filter linear/nearest
//   Nub        pan    Cross: reset pan
//   Start+Select quit
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/pak.h"
#include "gfx/debug_text.h"
#include "gfx/texture.h"
#include "platform/platform.h"

namespace {

// Premultiplied color helper.
uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    r = uint8_t(r * a / 255);
    g = uint8_t(g * a / 255);
    b = uint8_t(b * a / 255);
    return uint32_t(r) | (uint32_t(g) << 8) | (uint32_t(b) << 16) | (uint32_t(a) << 24);
}

const core::Pak* g_sortPak;
int cmpByName(const void* a, const void* b) {
    const core::Pak& p = *g_sortPak;
    return strcmp(p.name(p.entry(*static_cast<const int*>(a))), p.name(p.entry(*static_cast<const int*>(b))));
}

size_t dirLen(const char* s) {
    const char* slash = strrchr(s, '/');
    return slash ? size_t(slash - s) : 0;
}

struct Viewer {
    core::Pak pak;
    int* list = nullptr;
    int n = 0, cur = -1, loaded = -1;
    gfx::Texture tex;
    uint64_t loadUs = 0;
    int zoom = 0;  // 0=1x 1=2x 2=orig
    int bg = 0;
    bool linear = true;
    float panX = 0, panY = 0;
    int repeat = 0;
    gfx::QuadBatch batch;
    plat::InputState in;
    uint32_t fps = 0;

    bool init() {
        char path[256];
        snprintf(path, sizeof path, "%sFTLPSP.PAK", plat::dataDir());
        if (!pak.open(path)) return false;
        list = static_cast<int*>(malloc(sizeof(int) * pak.count()));
        for (int i = 0; i < pak.count(); ++i)
            if (pak.entry(i).type == core::PAK_TEX) list[n++] = i;
        g_sortPak = &pak;
        qsort(list, n, sizeof(int), cmpByName);
        cur = 0;
        return n > 0;
    }

    const char* curName() const { return pak.name(pak.entry(list[cur])); }

    void jumpDir(int dir) {
        const char* s = curName();
        size_t dl = dirLen(s);
        int i = cur;
        if (dir > 0) {
            while (i < n - 1) {
                ++i;
                const char* t = pak.name(pak.entry(list[i]));
                if (dirLen(t) != dl || strncmp(s, t, dl) != 0) break;
            }
        } else {
            // go to start of previous folder
            while (i > 0) {
                const char* t = pak.name(pak.entry(list[i - 1]));
                if (dirLen(t) != dl || strncmp(s, t, dl) != 0) break;
                --i;
            }
            if (i > 0) {
                --i;
                const char* p = pak.name(pak.entry(list[i]));
                size_t pl = dirLen(p);
                while (i > 0) {
                    const char* t = pak.name(pak.entry(list[i - 1]));
                    if (dirLen(t) != pl || strncmp(p, t, pl) != 0) break;
                    --i;
                }
            }
        }
        cur = i;
    }

    void update() {
        int step = 0;
        if (in.pressed & plat::BTN_R) step = 1, repeat = 0;
        if (in.pressed & plat::BTN_L) step = -1, repeat = 0;
        if (in.held & (plat::BTN_L | plat::BTN_R)) {
            if (++repeat > 20 && (repeat % 3) == 0) step = (in.held & plat::BTN_R) ? 1 : -1;
        }
        cur = (cur + step + n) % n;
        if (in.pressed & plat::BTN_DOWN) jumpDir(1);
        if (in.pressed & plat::BTN_UP) jumpDir(-1);
        if (in.pressed & plat::BTN_TRIANGLE) zoom = (zoom + 1) % 3;
        if (in.pressed & plat::BTN_SQUARE) bg = (bg + 1) % 3;
        if (in.pressed & plat::BTN_CIRCLE) linear = !linear;
        if (in.pressed & plat::BTN_CROSS) panX = panY = 0;
        panX -= in.ax / 32.0f;
        panY -= in.ay / 32.0f;

        if (loaded != cur) {
            gfx::freeTexture(tex);
            uint64_t t0 = plat::timeUs();
            gfx::loadTexture(pak, curName(), tex);
            loadUs = plat::timeUs() - t0;
            loaded = cur;
        }
    }

    void draw() {
        plat::beginFrame(bg == 2 ? rgba(255, 255, 255) : rgba(0, 0, 0));
        batch.clear();
        if (bg == 0) {
            for (int y = 0; y < plat::kScreenH; y += 8)
                for (int x = ((y / 8) & 1) * 8; x < plat::kScreenW; x += 16) batch.rect(x, y, 8, 8, rgba(48, 48, 56));
            batch.flush();
        }
        if (tex.valid()) {
            float z = zoom == 0 ? 1.0f : zoom == 1 ? 2.0f : 1.0f / tex.sx();
            float w = tex.w * z, h = tex.h * z;
            plat::Sprite sp{(plat::kScreenW - w) / 2 + panX, (plat::kScreenH - h) / 2 + panY, w, h, 0, 0,
                            float(tex.w), float(tex.h), 0xFFFFFFFF};
            plat::drawSprites(tex.handle, &sp, 1, linear);
        }
        const uint32_t white = rgba(240, 240, 240), hi = rgba(255, 200, 60);
        batch.rect(0, 0, plat::kScreenW, 22, rgba(0, 0, 0, 180));
        gfx::debugTextf(batch, 4, 3, hi, 1, "%d/%d %s", cur + 1, n, curName());
        if (tex.valid())
            gfx::debugTextf(batch, 4, 12, white, 1, "%ux%u (ORIG %ux%u) %s %uKB  LOAD %uMS  FREE %uKB  FPS %u  Z%s %s",
                            tex.w, tex.h, tex.origW, tex.origH, gfx::psmName(tex.psm), unsigned(tex.bytes / 1024),
                            unsigned(loadUs / 1000), unsigned(plat::freeMemBytes() / 1024), unsigned(fps),
                            zoom == 0 ? "1" : zoom == 1 ? "2" : "ORIG", linear ? "LIN" : "NEAR");
        else
            gfx::debugText(batch, 4, 12, "LOAD FAILED", rgba(255, 80, 80), 1);
        batch.flush();
        plat::endFrame();
    }
};

Viewer g_v;

void fatalScreen(const char* msg) {
    gfx::QuadBatch& b = g_v.batch;
    while (!plat::shouldQuit()) {
        plat::pollInput(g_v.in);
        if (g_v.in.pressed & plat::BTN_START) break;
        plat::beginFrame(rgba(40, 0, 0));
        b.clear();
        gfx::debugText(b, 16, 16, msg, rgba(255, 255, 255), 2);
        gfx::debugText(b, 16, 250, "PRESS START TO EXIT", rgba(200, 200, 200), 1);
        b.flush();
        plat::endFrame();
    }
}

}  // namespace

int main(int, char**) {
    if (!plat::init()) return 1;
    Viewer& v = g_v;
    if (!v.init()) {
        fatalScreen("FTLPSP.PAK NOT FOUND OR INVALID.\nRUN THE CONVERTER AND COPY IT\nNEXT TO EBOOT.PBP.");
        plat::shutdown();
        return 0;
    }
    uint64_t fpsT0 = plat::timeUs();
    uint32_t frames = 0;
    while (!plat::shouldQuit()) {
        plat::pollInput(v.in);
        if ((v.in.held & plat::BTN_START) && (v.in.held & plat::BTN_SELECT)) break;
        v.update();
        v.draw();
        ++frames;
        uint64_t now = plat::timeUs();
        if (now - fpsT0 >= 1000000) {
            v.fps = frames;
            frames = 0;
            fpsT0 = now;
        }
    }
    gfx::freeTexture(v.tex);
    plat::shutdown();
    return 0;
}
