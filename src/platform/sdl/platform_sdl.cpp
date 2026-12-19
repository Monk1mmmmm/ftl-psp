// Desktop backend. Same 480x272 logical screen, integer-scaled window.
// Env vars (dev/test only):
//   FTLPSP_FRAMES=N        quit after N frames
//   FTLPSP_SCREENSHOT=p    save last frame to BMP at p on quit
//   FTLPSP_SCALE=N         window scale (default 2)
//   FTLPSP_DATA=dir/       where FTLPSP.PAK lives (default ./out/)
//   FTLPSP_PRESS=f:mask,.. synthesize button presses: hold `mask` (plat::Button bits) during frame f
//   FTLPSP_NUB=f:x:y,..    synthesize the nub: from frame f on, hold it at (x, y) (-127..127) until the next entry
//   FTLPSP_SAVEDIR=dir/    savedata folder (default <data>/SAVEDATA/)
//   FTLPSP_PICKSLOT=slot   what the save / load list "dialog" picks (or `cancel`)
//   SDL_VIDEODRIVER=dummy  headless (software renderer, straight-alpha fallback)
#include <SDL.h>
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define FTLPSP_HAVE_ASAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define FTLPSP_HAVE_ASAN 1
#endif
#ifndef FTLPSP_HAVE_ASAN
#define FTLPSP_HAVE_ASAN 0
#endif
#if FTLPSP_HAVE_ASAN
extern "C" size_t __sanitizer_get_current_allocated_bytes(void);
#endif
#include <malloc.h>
#include <fenv.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <string>
#include <vector>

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
SDL_BlendMode g_premul;
// Software renderer (e.g. SDL_VIDEODRIVER=dummy for headless screenshots) lacks custom blend
// modes: fall back to straight alpha by un-premultiplying textures and colors.
bool g_straight = false;

uint8_t unpremul(uint8_t c, uint8_t a) { return a ? uint8_t(c * 255 / a > 255 ? 255 : c * 255 / a) : 0; }

constexpr int kMaxTex = 2048;
SDL_Texture* g_tex[kMaxTex];

uint32_t expand(uint32_t v, int bits) {
    uint32_t m = (1u << bits) - 1;
    return (v * 255 + m / 2) / m;
}

// Decode PSP texture (optionally swizzled) to linear premultiplied RGBA bytes.
void decodeTexture(const TexDesc& d, std::vector<uint8_t>& out) {
    const int bpp = d.psm == PSM_T8 ? 1 : d.psm == PSM_8888 ? 4 : 2;
    const int wb = d.bufW * bpp;
    const uint8_t* src = static_cast<const uint8_t*>(d.pixels);
    std::vector<uint8_t> lin(size_t(wb) * d.bufH);
    if (d.swizzled) {
        const int blocksPerRow = wb / 16;
        for (int y = 0; y < d.bufH; ++y)
            for (int xb = 0; xb < wb; ++xb) {
                int blk = (y / 8) * blocksPerRow + xb / 16;
                lin[size_t(y) * wb + xb] = src[blk * 128 + (y % 8) * 16 + xb % 16];
            }
    } else {
        memcpy(lin.data(), src, lin.size());
    }
    out.assign(size_t(d.w) * d.h * 4, 0);
    const uint8_t* clut = static_cast<const uint8_t*>(d.clut);
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            uint8_t* o = &out[(size_t(y) * d.w + x) * 4];
            const uint8_t* p = &lin[size_t(y) * wb + x * bpp];
            if (d.psm == PSM_T8) {
                memcpy(o, clut + p[0] * 4, 4);
            } else if (d.psm == PSM_8888) {
                memcpy(o, p, 4);
            } else {
                uint32_t v = p[0] | (p[1] << 8);
                if (d.psm == PSM_5650) {
                    o[0] = expand(v & 31, 5); o[1] = expand((v >> 5) & 63, 6); o[2] = expand((v >> 11) & 31, 5); o[3] = 255;
                } else if (d.psm == PSM_5551) {
                    o[0] = expand(v & 31, 5); o[1] = expand((v >> 5) & 31, 5); o[2] = expand((v >> 10) & 31, 5);
                    o[3] = (v >> 15) ? 255 : 0;
                } else {
                    o[0] = expand(v & 15, 4); o[1] = expand((v >> 4) & 15, 4); o[2] = expand((v >> 8) & 15, 4);
                    o[3] = expand((v >> 12) & 15, 4);
                }
            }
            if (g_straight)
                for (int k = 0; k < 3; ++k) o[k] = unpremul(o[k], o[3]);
        }
}

void setColor(uint32_t abgr) {
    uint8_t r = abgr & 0xFF, g = (abgr >> 8) & 0xFF, b = (abgr >> 16) & 0xFF, a = abgr >> 24;
    if (g_straight) {
        r = unpremul(r, a);
        g = unpremul(g, a);
        b = unpremul(b, a);
    }
    SDL_SetRenderDrawColor(g_ren, r, g, b, a);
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
    g_premul = SDL_ComposeCustomBlendMode(SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
                                          SDL_BLENDFACTOR_ONE, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
    if (SDL_SetRenderDrawBlendMode(g_ren, g_premul) != 0) {
        log("premultiplied blend unsupported by renderer (%s): straight-alpha fallback", SDL_GetError());
        SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_BLEND);
        g_premul = SDL_BLENDMODE_BLEND;
        g_straight = true;
    }
    // Mirror the PSP: its FPU traps on invalid ops / divide-by-zero. Enable after SDL init so
    // driver code is unaffected at startup. FTLPSP_FPE=0 disables.
    const char* fpe = getenv("FTLPSP_FPE");
    if (!fpe || atoi(fpe) != 0) feenableexcept(FE_DIVBYZERO | FE_INVALID);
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
    // Scripted presses for automated runs.
    static const char* script = getenv("FTLPSP_PRESS");
    for (const char* p = script; p && *p;) {
        char* end;
        long f = strtol(p, &end, 10);
        if (*end != ':') break;
        unsigned long m = strtoul(end + 1, &end, 0);
        if (f == g_frames) b |= uint32_t(m);
        p = (*end == ',') ? end + 1 : end;
        if (*end != ',') break;
    }
    static const char* nub = getenv("FTLPSP_NUB");
    for (const char* p = nub; p && *p;) {
        char* end;
        const long f = strtol(p, &end, 10);
        if (*end != ':' || f > long(g_frames)) break;
        const long x = strtol(end + 1, &end, 10);
        if (*end != ':') break;
        const long y = strtol(end + 1, &end, 10);
        ax = int(x * 258);  // -127..127 -> SDL axis range
        ay = int(y * 258);
        p = (*end == ',') ? end + 1 : end;
        if (*end != ',') break;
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

namespace {
void savePump();
}

void endFrame() {
    savePump();
    ++g_frames;
    bool last = g_frameLimit >= 0 && g_frames >= g_frameLimit;
    if (last && g_shotPath) saveScreenshot();
    SDL_RenderPresent(g_ren);
    if (last) g_quit = true;
}

TexHandle createTexture(const TexDesc& d) {
    for (int i = 1; i < kMaxTex; ++i) {
        if (g_tex[i]) continue;
        std::vector<uint8_t> rgba;
        decodeTexture(d, rgba);
        SDL_Texture* t = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, d.w, d.h);
        if (!t) {
            log("SDL_CreateTexture: %s", SDL_GetError());
            return 0;
        }
        SDL_UpdateTexture(t, nullptr, rgba.data(), d.w * 4);
        SDL_SetTextureBlendMode(t, g_premul);
        g_tex[i] = t;
        return TexHandle(i);
    }
    return 0;
}

void destroyTexture(TexHandle t) {
    if (t > 0 && t < kMaxTex && g_tex[t]) {
        SDL_DestroyTexture(g_tex[t]);
        g_tex[t] = nullptr;
    }
}

void drawSprites(TexHandle t, const Sprite* s, int n, bool linear) {
    if (t == 0 || t >= kMaxTex || !g_tex[t]) return;
    SDL_Texture* tex = g_tex[t];
    SDL_SetTextureScaleMode(tex, linear ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    for (int i = 0; i < n; ++i) {
        const Sprite& sp = s[i];
        uint8_t r = sp.abgr & 0xFF, g = (sp.abgr >> 8) & 0xFF, b = (sp.abgr >> 16) & 0xFF, a = sp.abgr >> 24;
        if (g_straight) {
            r = unpremul(r, a);
            g = unpremul(g, a);
            b = unpremul(b, a);
        }
        SDL_SetTextureColorMod(tex, r, g, b);
        SDL_SetTextureAlphaMod(tex, a);
        SDL_Rect src{int(sp.u0), int(sp.v0), int(sp.u1 - sp.u0), int(sp.v1 - sp.v0)};
        if (!sp.rot && !sp.flipX && sp.angle == 0.0f) {
            SDL_FRect dst{sp.x, sp.y, sp.w, sp.h};
            SDL_RenderCopyF(g_ren, tex, &src, &dst);
            continue;
        }
        // SDL rotates around the dst center; for 90/270 the unrotated rect has swapped extents.
        bool odd = sp.rot & 1;
        float w = odd ? sp.h : sp.w, h = odd ? sp.w : sp.h;
        SDL_FRect dst{sp.x + (sp.w - w) / 2, sp.y + (sp.h - h) / 2, w, h};
        SDL_RenderCopyExF(g_ren, tex, &src, &dst, 90.0 * sp.rot + double(sp.angle) * 57.29577951, nullptr, sp.flipX ? SDL_FLIP_HORIZONTAL : SDL_FLIP_NONE);
    }
}

// ---- Audio (SDL callback thread). FTLPSP_AUDIO=0 disables it. ----
namespace {
SDL_AudioDeviceID g_adev = 0;
AudioMixFn g_mix = nullptr;
void* g_mixUser = nullptr;
void sdlAudio(void*, Uint8* stream, int len) { g_mix(reinterpret_cast<int16_t*>(stream), len / 4, g_mixUser); }
}  // namespace

bool audioStart(AudioMixFn mix, void* user) {
    if (g_adev || !mix) return false;
    if (const char* e = getenv("FTLPSP_AUDIO"))
        if (atoi(e) == 0) return false;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        log("audio: %s", SDL_GetError());
        return false;
    }
    g_mix = mix;
    g_mixUser = user;
    SDL_AudioSpec want{}, have{};
    want.freq = kAudioRate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = sdlAudio;
    g_adev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!g_adev) {
        log("audio: %s", SDL_GetError());
        return false;
    }
    SDL_PauseAudioDevice(g_adev, 0);
    return true;
}

void audioStop() {
    if (!g_adev) return;
    SDL_CloseAudioDevice(g_adev);
    g_adev = 0;
}

namespace {
struct ThreadArgs {
    ThreadFn fn;
    void* user;
};
int sdlThread(void* p) {
    ThreadArgs* a = static_cast<ThreadArgs*>(p);
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);  // applies to the calling (new) thread
    a->fn(a->user);
    delete a;
    return 0;
}
}  // namespace

uintptr_t threadStart(ThreadFn fn, void* user, int, const char* name) {
    ThreadArgs* a = new ThreadArgs{fn, user};
    SDL_Thread* t = SDL_CreateThread(sdlThread, name, a);
    if (!t) {
        delete a;
        return 0;
    }
    return reinterpret_cast<uintptr_t>(t);
}

void threadJoin(uintptr_t t) {
    if (t) SDL_WaitThread(reinterpret_cast<SDL_Thread*>(t), nullptr);
}

void sleepMs(int ms) { SDL_Delay(Uint32(ms)); }

bool makeDir(const char* path) {
    struct stat st;
    if (stat(path, &st) == 0) return true;
    return mkdir(path, 0777) == 0;
}

// ---- Save data: files standing in for the PSP savedata utility. The operation completes at the
// next endFrame, like the PSP's (which takes a few frames). FTLPSP_SAVEDIR overrides the folder.
namespace {
constexpr int kMaxSlots = 16;
struct DesktopSave {
    bool pending = false;
    SaveOp op = SaveOp::Read;
    std::string slot;
    std::vector<std::string> slots;
    std::string data, title, detail;
    SaveStatus status = SaveStatus::Idle;
    std::string out, outSlot;
} g_save;

std::string saveDir(const std::string& slot) {
    const char* d = getenv("FTLPSP_SAVEDIR");
    std::string root = d ? d : std::string(dataDir()) + "SAVEDATA/";
    return root + kSaveGame + slot + "/";
}

bool readAll(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

bool writeAll(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    if (fclose(f) != 0 || !ok) return false;
    return rename(tmp.c_str(), path.c_str()) == 0;
}

long long mtimeOf(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 ? (long long)st.st_mtime : -1;
}

SaveStatus doRead(const std::string& slot) {
    if (!readAll(saveDir(slot) + "DATA.BIN", g_save.out)) return SaveStatus::NoData;
    g_save.outSlot = slot;
    return SaveStatus::Done;
}

SaveStatus doWrite(const std::string& slot) {
    const std::string dir = saveDir(slot);
    const char* d = getenv("FTLPSP_SAVEDIR");
    makeDir(d ? d : (std::string(dataDir()) + "SAVEDATA").c_str());
    makeDir(dir.c_str());
    if (!writeAll(dir + "DATA.BIN", g_save.data) || !writeAll(dir + "PARAM.TXT", g_save.title + "\n" + g_save.detail + "\n"))
        return SaveStatus::Failed;
    g_save.outSlot = slot;
    return SaveStatus::Done;
}

void savePump() {
    if (!g_save.pending) return;
    g_save.pending = false;
    DesktopSave& s = g_save;
    const char* pick = getenv("FTLPSP_PICKSLOT");
    SaveStatus st = SaveStatus::Failed;
    switch (s.op) {
        case SaveOp::Read: st = doRead(s.slot); break;
        case SaveOp::Write: st = doWrite(s.slot); break;
        case SaveOp::Delete: {
            const std::string dir = saveDir(s.slot);
            const bool had = remove((dir + "DATA.BIN").c_str()) == 0;
            remove((dir + "PARAM.TXT").c_str());
            rmdir(dir.c_str());
            st = had ? SaveStatus::Done : SaveStatus::NoData;
            break;
        }
        case SaveOp::ListLoad: {
            if (pick && !strcmp(pick, "cancel")) { st = SaveStatus::Cancelled; break; }
            std::string best;
            long long bestT = -1;
            for (const std::string& n : s.slots) {
                const long long t = mtimeOf(saveDir(n) + "DATA.BIN");
                if (pick ? n == pick && t >= 0 : t > bestT) best = n, bestT = t;
            }
            st = best.empty() ? SaveStatus::NoData : doRead(best);
            break;
        }
        case SaveOp::ListSave: {
            if (pick && !strcmp(pick, "cancel")) { st = SaveStatus::Cancelled; break; }
            std::string to = pick ? pick : "";
            for (const std::string& n : s.slots)
                if (to.empty() && mtimeOf(saveDir(n) + "DATA.BIN") < 0) to = n;
            st = doWrite(to.empty() ? s.slots[0] : to);
            break;
        }
    }
    log("savedata: op %d slot %s: %d, %u bytes", int(s.op), s.outSlot.empty() ? s.slot.c_str() : s.outSlot.c_str(),
        int(st), unsigned(st == SaveStatus::Done ? (s.op == SaveOp::Read || s.op == SaveOp::ListLoad ? s.out.size() : s.data.size()) : 0));
    s.status = st;
}
}  // namespace

bool saveStart(const SaveRequest& r) {
    if (g_save.pending) return false;
    const bool list = r.op == SaveOp::ListLoad || r.op == SaveOp::ListSave;
    const bool writes = r.op == SaveOp::Write || r.op == SaveOp::ListSave;
    if ((list ? !r.slots || !r.slots[0] : !r.slot) || (writes && (!r.data || r.size > kSaveMaxBytes))) return false;
    DesktopSave& s = g_save;
    s.op = r.op;
    s.slot = r.slot ? r.slot : "";
    s.slots.clear();
    for (int i = 0; list && i < kMaxSlots && r.slots[i]; ++i) s.slots.push_back(r.slots[i]);
    s.data.assign(writes ? static_cast<const char*>(r.data) : "", writes ? r.size : 0);
    s.title = r.title ? r.title : "";
    s.detail = r.detail ? r.detail : "";
    s.out.clear();
    s.outSlot.clear();
    s.status = SaveStatus::Busy;
    s.pending = true;
    return true;
}

SaveStatus saveStatus() { return g_save.status; }

const uint8_t* saveData(uint32_t* size) {
    const bool has = g_save.status == SaveStatus::Done && !g_save.out.empty();
    if (size) *size = has ? uint32_t(g_save.out.size()) : 0;
    return has ? reinterpret_cast<const uint8_t*>(g_save.out.data()) : nullptr;
}

const char* saveSlot() { return g_save.outSlot.c_str(); }

bool saveDialogActive() { return g_save.pending && (g_save.op == SaveOp::ListLoad || g_save.op == SaveOp::ListSave); }

bool textInputStart(const char*, const char*, int) { return false; }
SaveStatus textInputStatus() { return SaveStatus::Idle; }
const char* textInputResult() { return ""; }
bool textInputActive() { return false; }

uint32_t freeMemBytes() { return 0; }

uint32_t heapUsedBytes() {
#if FTLPSP_HAVE_ASAN
    return uint32_t(__sanitizer_get_current_allocated_bytes());
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 33)
    return uint32_t(mallinfo2().uordblks);
#else
    return 0;
#endif
}

const char* systemLanguage() {
    // POSIX locale variables ("ru_RU.UTF-8", "pt_BR", "zh_CN"); LANGUAGE may list several ("de:en").
    for (const char* var : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* v = getenv(var);
        if (!v || !*v || !strcmp(v, "C") || !strcmp(v, "POSIX")) continue;
        static const char* const kCodes[] = {"de", "es", "fr", "it", "pl", "pt", "ru", "ja", "en"};
        for (const char* c : kCodes)
            if (!strncmp(v, c, 2)) return c;
        if (!strncmp(v, "zh", 2))  // Simplified only: zh_CN, zh_SG, zh_Hans
            return strstr(v, "TW") || strstr(v, "HK") || strstr(v, "Hant") ? "en" : "zh-Hans";
        return "en";
    }
    return "en";
}

const char* dataDir() {
    // FTLPSP_DATA=<dir/> overrides (default: ./out/ where the converter writes).
    const char* d = getenv("FTLPSP_DATA");
    return d ? d : "./out/";
}

}  // namespace plat
