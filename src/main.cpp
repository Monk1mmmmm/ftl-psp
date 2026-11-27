// M0 skeleton: input test + fixed-step loop + debug overlay.
#include "core/rng.h"
#include "gfx/debug_text.h"
#include "platform/platform.h"

namespace {

constexpr uint64_t kTickUs = 1000000 / 60;  // sim step

uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return uint32_t(r) | (uint32_t(g) << 8) | (uint32_t(b) << 16) | (uint32_t(a) << 24);
}

struct App {
    gfx::QuadBatch batch;
    plat::InputState in;
    int cx = plat::kScreenW / 2 * 16, cy = plat::kScreenH / 2 * 16;  // cursor, 1/16 px
    uint64_t ticks = 0;
    uint32_t frames = 0, fps = 0, fpsFrames = 0;
    uint64_t fpsT0 = 0, frameUs = 0;

    void tick() {
        int dx = in.ax / 4, dy = in.ay / 4;
        if (in.held & plat::BTN_LEFT) dx -= 32;
        if (in.held & plat::BTN_RIGHT) dx += 32;
        if (in.held & plat::BTN_UP) dy -= 32;
        if (in.held & plat::BTN_DOWN) dy += 32;
        cx += dx;
        cy += dy;
        if (cx < 0) cx = 0;
        if (cy < 0) cy = 0;
        if (cx > (plat::kScreenW - 1) * 16) cx = (plat::kScreenW - 1) * 16;
        if (cy > (plat::kScreenH - 1) * 16) cy = (plat::kScreenH - 1) * 16;
        ++ticks;
    }

    void draw() {
        plat::beginFrame(rgba(10, 12, 24));
        batch.clear();
        const uint32_t white = rgba(235, 235, 235), dim = rgba(120, 130, 150), hi = rgba(255, 200, 60);

        gfx::debugText(batch, 8, 8, "FTL-PSP  M0 SKELETON", hi, 2);
        gfx::debugTextf(batch, 8, 24, white, 1, "FPS %u   FRAME %llu US   TICKS %llu", (unsigned)fps,
                        (unsigned long long)frameUs, (unsigned long long)ticks);
        gfx::debugTextf(batch, 8, 32, white, 1, "NUB %d %d", in.ax, in.ay);

        static const char* names[] = {"UP", "DOWN", "LEFT", "RIGHT", "X", "O", "SQ", "TRI", "L", "R", "START", "SEL"};
        int x = 8;
        for (int i = 0; i < 12; ++i) {
            bool on = in.held & (1u << i);
            x += gfx::debugText(batch, x, 44, names[i], on ? hi : dim, 1) + 6;
        }
        gfx::debugText(batch, 8, 256, "START+SELECT: QUIT", dim, 1);

        int px = cx / 16, py = cy / 16;
        batch.rect(px - 5, py, 11, 1, hi);
        batch.rect(px, py - 5, 1, 11, hi);
        batch.rect(px - 1, py - 1, 3, 3, rgba(255, 80, 60, 200));
        batch.flush();
        plat::endFrame();
    }
};

App g_app;

}  // namespace

int main(int, char**) {
    if (!plat::init()) return 1;
    core::Rng rng(42, 54);
    plat::log("rng self-check: %08x", (unsigned)rng.next());

    App& a = g_app;
    uint64_t prev = plat::timeUs(), acc = 0;
    a.fpsT0 = prev;
    while (!plat::shouldQuit()) {
        uint64_t now = plat::timeUs();
        uint64_t dt = now - prev;
        prev = now;
        if (dt > 250000) dt = 250000;  // avoid spiral after stalls
        acc += dt;

        plat::pollInput(a.in);
        if ((a.in.held & plat::BTN_START) && (a.in.held & plat::BTN_SELECT)) break;
        while (acc >= kTickUs) {
            a.tick();
            acc -= kTickUs;
        }
        uint64_t t0 = plat::timeUs();
        a.draw();
        a.frameUs = plat::timeUs() - t0;

        ++a.fpsFrames;
        if (now - a.fpsT0 >= 1000000) {
            a.fps = a.fpsFrames;
            a.fpsFrames = 0;
            a.fpsT0 = now;
        }
    }
    plat::shutdown();
    return 0;
}
