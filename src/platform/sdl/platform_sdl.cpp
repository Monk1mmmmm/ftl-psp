// Desktop backend. Same 480x272 logical screen, integer-scaled window.
// Env vars (dev/test only):
//   FTLPSP_FRAMES=N        quit after N frames
//   FTLPSP_SCREENSHOT=p    save last frame to BMP at p on quit
//   FTLPSP_SCALE=N         window scale (default 2)
#include <SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "platform/platform.h"

#if defined(__SANITIZE_ADDRESS__)
// GPU drivers leak at exit; not our bugs.
extern "C" const char* __lsan_default_suppressions() {
    return "leak:libGLX_mesa\nleak:libGL\nleak:libEGL\nleak:dri\nleak:libdbus\nleak:libX11\n";
}
#endif

namespace plat {
namespace {

SDL_Window* g_win = nullptr;
SDL_Renderer* g_ren = nullptr;
SDL_GameController* g_pad = nullptr;
bool g_quit = false;
uint32_t g_prevHeld = 0;
long g_frameLimit = -1;
long g_frames = 0;
const char* g_shotPath = nullptr;

void setColor(uint32_t abgr) {
    SDL_SetRenderDrawColor(g_ren, abgr & 0xFF, (abgr >> 8) & 0xFF, (abgr >> 16) & 0xFF, abgr >> 24);
}

int8_t clampAxis(int v) {
    v /= 256;
    if (v > -24 && v < 24) return 0;
    if (v > 127) v = 127;
    if (v < -127) v = -127;
    return int8_t(v);
}

void saveScreenshot() {
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, kScreenW, kScreenH, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return;
    // Logical size scales; read full output then downsample by nearest.
    int ow, oh;
    SDL_GetRendererOutputSize(g_ren, &ow, &oh);
    SDL_Surface* full = SDL_CreateRGBSurfaceWithFormat(0, ow, oh, 32, SDL_PIXELFORMAT_ARGB8888);
    if (full && SDL_RenderReadPixels(g_ren, nullptr, SDL_PIXELFORMAT_ARGB8888, full->pixels, full->pitch) == 0) {
        SDL_BlitScaled(full, nullptr, s, nullptr);
        SDL_SaveBMP(s, g_shotPath);
        log("screenshot saved: %s", g_shotPath);
    }
    if (full) SDL_FreeSurface(full);
    SDL_FreeSurface(s);
}

}  // namespace

bool init() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return false;
    }
    if (const char* f = getenv("FTLPSP_FRAMES")) g_frameLimit = atol(f);
    g_shotPath = getenv("FTLPSP_SCREENSHOT");
    int scale = 2;
    if (const char* s = getenv("FTLPSP_SCALE")) scale = atoi(s) > 0 ? atoi(s) : 2;

    g_win = SDL_CreateWindow("FTL-PSP (desktop)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                             kScreenW * scale, kScreenH * scale, SDL_WINDOW_RESIZABLE);
    if (!g_win) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return false;
    }
    g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_PRESENTVSYNC);
    if (!g_ren) g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_SOFTWARE);
    if (!g_ren) {
        fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
        return false;
    }
    SDL_RenderSetLogicalSize(g_ren, kScreenW, kScreenH);
    SDL_RenderSetIntegerScale(g_ren, SDL_TRUE);
    SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_BLEND);
    log("FTLPSP desktop init ok (video driver: %s)", SDL_GetCurrentVideoDriver());
    return true;
}

void shutdown() {
    if (g_pad) SDL_GameControllerClose(g_pad);
    if (g_ren) SDL_DestroyRenderer(g_ren);
    if (g_win) SDL_DestroyWindow(g_win);
    SDL_Quit();
}

bool shouldQuit() { return g_quit; }

void pollInput(InputState& in) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) g_quit = true;
        if (e.type == SDL_CONTROLLERDEVICEADDED && !g_pad) g_pad = SDL_GameControllerOpen(e.cdevice.which);
    }
    const Uint8* k = SDL_GetKeyboardState(nullptr);
    uint32_t b = 0;
    auto key = [&](SDL_Scancode sc, uint32_t mine) { if (k[sc]) b |= mine; };
    key(SDL_SCANCODE_UP, BTN_UP);
    key(SDL_SCANCODE_DOWN, BTN_DOWN);
    key(SDL_SCANCODE_LEFT, BTN_LEFT);
    key(SDL_SCANCODE_RIGHT, BTN_RIGHT);
    key(SDL_SCANCODE_Z, BTN_CROSS);
    key(SDL_SCANCODE_X, BTN_CIRCLE);
    key(SDL_SCANCODE_A, BTN_SQUARE);
    key(SDL_SCANCODE_S, BTN_TRIANGLE);
    key(SDL_SCANCODE_Q, BTN_L);
    key(SDL_SCANCODE_W, BTN_R);
    key(SDL_SCANCODE_RETURN, BTN_START);
    key(SDL_SCANCODE_BACKSPACE, BTN_SELECT);
    int ax = 0, ay = 0;
    if (k[SDL_SCANCODE_J]) ax -= 32767;
    if (k[SDL_SCANCODE_L]) ax += 32767;
    if (k[SDL_SCANCODE_I]) ay -= 32767;
    if (k[SDL_SCANCODE_K]) ay += 32767;
    if (g_pad) {
        auto btn = [&](SDL_GameControllerButton gb, uint32_t mine) {
            if (SDL_GameControllerGetButton(g_pad, gb)) b |= mine;
        };
        btn(SDL_CONTROLLER_BUTTON_DPAD_UP, BTN_UP);
        btn(SDL_CONTROLLER_BUTTON_DPAD_DOWN, BTN_DOWN);
        btn(SDL_CONTROLLER_BUTTON_DPAD_LEFT, BTN_LEFT);
        btn(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, BTN_RIGHT);
        btn(SDL_CONTROLLER_BUTTON_A, BTN_CROSS);
        btn(SDL_CONTROLLER_BUTTON_B, BTN_CIRCLE);
        btn(SDL_CONTROLLER_BUTTON_X, BTN_SQUARE);
        btn(SDL_CONTROLLER_BUTTON_Y, BTN_TRIANGLE);
        btn(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, BTN_L);
        btn(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, BTN_R);
        btn(SDL_CONTROLLER_BUTTON_START, BTN_START);
        btn(SDL_CONTROLLER_BUTTON_BACK, BTN_SELECT);
        int px = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX);
        int py = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY);
        if (px * px + py * py > ax * ax + ay * ay) { ax = px; ay = py; }
    }
    in.held = b;
    in.pressed = b & ~g_prevHeld;
    in.released = ~b & g_prevHeld;
    g_prevHeld = b;
    in.ax = clampAxis(ax);
    in.ay = clampAxis(ay);
}

uint64_t timeUs() { return SDL_GetPerformanceCounter() * 1000000ull / SDL_GetPerformanceFrequency(); }

void log(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    va_end(ap);
    fputc('\n', stdout);
    fflush(stdout);
}

void beginFrame(uint32_t clearAbgr) {
    setColor(clearAbgr);
    SDL_RenderClear(g_ren);
}

void drawQuads(const Quad* q, int n) {
    for (int i = 0; i < n; ++i) {
        setColor(q[i].abgr);
        SDL_Rect r{q[i].x, q[i].y, q[i].w, q[i].h};
        SDL_RenderFillRect(g_ren, &r);
    }
}

void endFrame() {
    ++g_frames;
    bool last = g_frameLimit >= 0 && g_frames >= g_frameLimit;
    if (last && g_shotPath) saveScreenshot();
    SDL_RenderPresent(g_ren);
    if (last) g_quit = true;
}

const char* dataDir() { return "./"; }

}  // namespace plat
