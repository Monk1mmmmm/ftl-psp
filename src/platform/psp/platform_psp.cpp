#include "platform/platform.h"

#include <pspaudio.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <pspsysmem.h>
#include <psprtc.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("FTLPSP", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
// Negative values all mean the same to libcglue: largest free block minus 512 KB, which is
// left to the kernel for thread stacks and file handles.
PSP_HEAP_SIZE_KB(-1024);

namespace plat {
namespace {

constexpr int kBufW = 512;
alignas(16) unsigned int g_list[256 * 1024 / 4];
volatile bool g_quit = false;
FILE* g_log = nullptr;
uint32_t g_prevHeld = 0;
uint32_t g_tickRes = 1000000;
uint32_t g_heapCap = 0;  // probed newlib heap capacity in bytes

// PSP_HEAP_SIZE_KB(-1024) hands almost all user RAM to newlib up front, so the kernel's
// free counter is useless for us. Probe the largest malloc once instead.
// The probe result goes through a volatile so GCC cannot drop the malloc/free pair (it may,
// and then assumes malloc succeeded: the probe used to report its 64 MB cap).
void* volatile g_probe = nullptr;

void probeHeap() {
    size_t lo = 0, hi = 64u << 20;
    while (hi - lo > (64u << 10)) {
        size_t mid = (lo + hi) / 2;
        g_probe = malloc(mid);
        void* p = g_probe;
        if (p) {
            free(p);
            lo = mid;
        } else {
            hi = mid;
        }
    }
    g_heapCap = uint32_t(lo + mallinfo().uordblks);
}

int exitCallback(int, int, void*) {
    g_quit = true;
    return 0;
}

int callbackThread(SceSize, void*) {
    int cb = sceKernelCreateCallback("exit_cb", exitCallback, nullptr);
    sceKernelRegisterExitCallback(cb);
    sceKernelSleepThreadCB();
    return 0;
}

struct Vtx {
    uint32_t color;
    int16_t x, y, z, pad;
};

struct TVtx {
    float u, v;
    uint32_t color;
    float x, y, z;
};

constexpr int kMaxTex = 2048;
TexDesc g_tex[kMaxTex];
bool g_texUsed[kMaxTex];
bool g_texturing = false;

int bytesPerPixel(uint8_t psm) { return psm == PSM_T8 ? 1 : psm == PSM_8888 ? 4 : 2; }

int8_t axis(unsigned char v) {
    int c = int(v) - 128;
    if (c > -24 && c < 24) return 0;  // dead zone (nubs drift on worn units)
    if (c > 127) c = 127;
    if (c < -127) c = -127;
    return int8_t(c);
}

}  // namespace

bool init() {
    int th = sceKernelCreateThread("cb_thread", callbackThread, 0x11, 0xFA0, 0, nullptr);
    if (th >= 0) sceKernelStartThread(th, 0, nullptr);

    g_log = fopen("log.txt", "w");
    g_tickRes = sceRtcGetTickResolution();

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    void* fbp0 = guGetStaticVramBuffer(kBufW, kScreenH, GU_PSM_8888);
    void* fbp1 = guGetStaticVramBuffer(kBufW, kScreenH, GU_PSM_8888);

    sceGuInit();
    sceGuStart(GU_DIRECT, g_list);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, kBufW);
    sceGuDispBuffer(kScreenW, kScreenH, fbp1, kBufW);
    sceGuOffset(2048 - kScreenW / 2, 2048 - kScreenH / 2);
    sceGuViewport(2048, 2048, kScreenW, kScreenH);
    sceGuScissor(0, 0, kScreenW, kScreenH);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_FLAT);
    sceGuEnable(GU_BLEND);
    // Premultiplied alpha: GU has no ONE source factor, use FIX with white.
    sceGuBlendFunc(GU_ADD, GU_FIX, GU_ONE_MINUS_SRC_ALPHA, 0xFFFFFFFF, 0);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    probeHeap();
    log("FTLPSP init ok: heap %u KB, kernel free %u KB", unsigned(g_heapCap / 1024),
        unsigned(sceKernelTotalFreeMemSize() / 1024));
    return true;
}

void shutdown() {
    log("FTLPSP shutdown");
    if (g_log) fclose(g_log);
    g_log = nullptr;
    sceGuTerm();
    sceKernelExitGame();
}

bool shouldQuit() { return g_quit; }

void pollInput(InputState& in) {
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    uint32_t b = 0;
    auto map = [&](unsigned psp, uint32_t mine) { if (pad.Buttons & psp) b |= mine; };
    map(PSP_CTRL_UP, BTN_UP);
    map(PSP_CTRL_DOWN, BTN_DOWN);
    map(PSP_CTRL_LEFT, BTN_LEFT);
    map(PSP_CTRL_RIGHT, BTN_RIGHT);
    map(PSP_CTRL_CROSS, BTN_CROSS);
    map(PSP_CTRL_CIRCLE, BTN_CIRCLE);
    map(PSP_CTRL_SQUARE, BTN_SQUARE);
    map(PSP_CTRL_TRIANGLE, BTN_TRIANGLE);
    map(PSP_CTRL_LTRIGGER, BTN_L);
    map(PSP_CTRL_RTRIGGER, BTN_R);
    map(PSP_CTRL_START, BTN_START);
    map(PSP_CTRL_SELECT, BTN_SELECT);
    in.held = b;
    in.pressed = b & ~g_prevHeld;
    in.released = ~b & g_prevHeld;
    g_prevHeld = b;
    in.ax = axis(pad.Lx);
    in.ay = axis(pad.Ly);
}

uint64_t timeUs() {
    u64 t;
    sceRtcGetCurrentTick(&t);
    return t * 1000000ull / g_tickRes;
}

void log(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    printf("%s\n", buf);
    if (g_log) {
        fprintf(g_log, "%s\n", buf);
        fflush(g_log);
    }
}

void beginFrame(uint32_t clearAbgr) {
    sceGuStart(GU_DIRECT, g_list);
    sceGuDisable(GU_TEXTURE_2D);
    g_texturing = false;
    sceGuClearColor(clearAbgr);
    sceGuClear(GU_COLOR_BUFFER_BIT);
}

void drawQuads(const Quad* q, int n) {
    if (n <= 0) return;
    if (g_texturing) {
        sceGuDisable(GU_TEXTURE_2D);
        g_texturing = false;
    }
    Vtx* v = static_cast<Vtx*>(sceGuGetMemory(n * 2 * sizeof(Vtx)));
    for (int i = 0; i < n; ++i) {
        v[i * 2 + 0] = {q[i].abgr, q[i].x, q[i].y, 0, 0};
        v[i * 2 + 1] = {q[i].abgr, int16_t(q[i].x + q[i].w), int16_t(q[i].y + q[i].h), 0, 0};
    }
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, n * 2, nullptr, v);
}

void endFrame() {
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

TexHandle createTexture(const TexDesc& d) {
    for (int i = 1; i < kMaxTex; ++i) {
        if (g_texUsed[i]) continue;
        g_texUsed[i] = true;
        g_tex[i] = d;
        // Data was written by the CPU; GE reads RAM directly.
        sceKernelDcacheWritebackRange(d.pixels, unsigned(d.bufW) * d.bufH * bytesPerPixel(d.psm));
        if (d.clut) sceKernelDcacheWritebackRange(d.clut, d.clutCount * 4u);
        return TexHandle(i);
    }
    log("createTexture: out of handles");
    return 0;
}

void destroyTexture(TexHandle t) {
    if (t > 0 && t < kMaxTex) g_texUsed[t] = false;
}

void drawSprites(TexHandle t, const Sprite* s, int n, bool linear) {
    if (n <= 0 || t == 0 || t >= kMaxTex || !g_texUsed[t]) return;
    const TexDesc& d = g_tex[t];
    if (!g_texturing) {
        sceGuEnable(GU_TEXTURE_2D);
        g_texturing = true;
    }
    sceGuTexMode(d.psm, 0, 0, d.swizzled ? 1 : 0);
    if (d.psm == PSM_T8) {
        sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
        sceGuClutLoad(d.clutCount / 8, d.clut);
    }
    sceGuTexImage(0, d.tw, d.th, d.bufW, d.pixels);
    sceGuTexFilter(linear ? GU_LINEAR : GU_NEAREST, linear ? GU_LINEAR : GU_NEAREST);
    sceGuTexFlush();

    // Rotated/flipped sprites go through triangles; plain ones through GU_SPRITES split into
    // <=64 texel wide strips (the GE texture cache thrashes on wide sprites).
    int plain = 0, fancy = 0;
    for (int i = 0; i < n; ++i) {
        if (s[i].rot || s[i].flipX || s[i].angle != 0.0f) ++fancy;
        else plain += 2 * (int((s[i].u1 - s[i].u0) / 64.0f) + 3);
    }
    const int fmt = GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D;
    if (plain) {
        TVtx* v = static_cast<TVtx*>(sceGuGetMemory(plain * sizeof(TVtx)));
        int k = 0;
        for (int i = 0; i < n; ++i) {
            const Sprite& sp = s[i];
            if (sp.rot || sp.flipX || sp.angle != 0.0f) continue;
            float du = sp.u1 - sp.u0;
            if (du <= 0.0f) continue;
            float uPerX = du / sp.w;
            // Strip edges snapped to whole screen pixels: shared edges are bit-identical, so
            // translucent sprites never get a double-blended (or missing) column at a seam.
            float xs = sp.x, xEnd = sp.x + sp.w;
            float stepX = 64.0f / uPerX;
            while (xs < xEnd && k + 2 <= plain) {
                float xe = floorf(xs + stepX);
                if (xe <= xs) xe = xs + 1.0f;
                if (xe > xEnd || xEnd - xe < 1.0f) xe = xEnd;
                float us = sp.u0 + (xs - sp.x) * uPerX, ue = sp.u0 + (xe - sp.x) * uPerX;
                v[k++] = {us, sp.v0, sp.abgr, xs, sp.y, 0.0f};
                v[k++] = {ue, sp.v1, sp.abgr, xe, sp.y + sp.h, 0.0f};
                xs = xe;
            }
        }
        if (k) sceGuDrawArray(GU_SPRITES, fmt, k, nullptr, v);
    }
    if (fancy) {
        TVtx* v = static_cast<TVtx*>(sceGuGetMemory(fancy * 6 * sizeof(TVtx)));
        int k = 0;
        for (int i = 0; i < n; ++i) {
            const Sprite& sp = s[i];
            if (!(sp.rot || sp.flipX || sp.angle != 0.0f)) continue;
            // texture corners in order TL, TR, BR, BL
            float tu[4] = {sp.u0, sp.u1, sp.u1, sp.u0}, tv[4] = {sp.v0, sp.v0, sp.v1, sp.v1};
            if (sp.flipX) {
                float a = tu[0]; tu[0] = tu[1]; tu[1] = a;
                a = tu[2]; tu[2] = tu[3]; tu[3] = a;
            }
            // screen corners TL, TR, BR, BL get texture corner (c - rot) mod 4
            float sx[4] = {sp.x, sp.x + sp.w, sp.x + sp.w, sp.x}, sy[4] = {sp.y, sp.y, sp.y + sp.h, sp.y + sp.h};
            if (sp.angle != 0.0f) {  // free rotation around the rect centre
                const float cx = sp.x + sp.w * 0.5f, cy = sp.y + sp.h * 0.5f;
                const float cs = cosf(sp.angle), sn = sinf(sp.angle);
                for (int j = 0; j < 4; ++j) {
                    const float dx = sx[j] - cx, dy = sy[j] - cy;
                    sx[j] = cx + dx * cs - dy * sn;
                    sy[j] = cy + dx * sn + dy * cs;
                }
            }
            TVtx c[4];
            for (int j = 0; j < 4; ++j) {
                int t = (j - sp.rot + 8) & 3;
                c[j] = {tu[t], tv[t], sp.abgr, sx[j], sy[j], 0.0f};
            }
            v[k++] = c[0]; v[k++] = c[1]; v[k++] = c[2];
            v[k++] = c[0]; v[k++] = c[2]; v[k++] = c[3];
        }
        sceGuDrawArray(GU_TRIANGLES, fmt, k, nullptr, v);
    }
}

// ---- Audio: one hardware channel fed by a high-priority thread (double buffered). ----
namespace {
constexpr int kAudioFrames = 1024;
AudioMixFn g_mix = nullptr;
void* g_mixUser = nullptr;
volatile bool g_audioRun = false;
SceUID g_audioThread = -1;
int g_audioCh = -1;
alignas(64) int16_t g_abuf[2][kAudioFrames * 2];

int audioThread(SceSize, void*) {
    int cur = 0;
    while (g_audioRun) {
        g_mix(g_abuf[cur], kAudioFrames, g_mixUser);
        sceAudioOutputBlocking(g_audioCh, PSP_AUDIO_VOLUME_MAX, g_abuf[cur]);
        cur ^= 1;
    }
    return 0;
}
}  // namespace

bool audioStart(AudioMixFn mix, void* user) {
    if (g_audioRun || !mix) return false;
    g_audioCh = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, kAudioFrames, PSP_AUDIO_FORMAT_STEREO);
    if (g_audioCh < 0) {
        log("audio: no channel (%d)", g_audioCh);
        return false;
    }
    g_mix = mix;
    g_mixUser = user;
    g_audioRun = true;
    // Priority above the main thread (0x20) so output never starves; 96 KB stack for the
    // Vorbis decoder's temporary buffers (alloca).
    g_audioThread = sceKernelCreateThread("audio", audioThread, 0x12, 96 * 1024, THREAD_ATTR_USER, nullptr);
    if (g_audioThread < 0 || sceKernelStartThread(g_audioThread, 0, nullptr) < 0) {
        log("audio: thread failed (%d)", int(g_audioThread));
        g_audioRun = false;
        sceAudioChRelease(g_audioCh);
        g_audioCh = -1;
        return false;
    }
    return true;
}

void audioStop() {
    if (!g_audioRun) return;
    g_audioRun = false;
    sceKernelWaitThreadEnd(g_audioThread, nullptr);
    sceKernelDeleteThread(g_audioThread);
    sceAudioChRelease(g_audioCh);
    g_audioThread = -1;
    g_audioCh = -1;
}

namespace {
struct ThreadArgs {
    ThreadFn fn;
    void* user;
};
int threadTrampoline(SceSize, void* argp) {
    ThreadArgs a = *static_cast<ThreadArgs*>(argp);
    a.fn(a.user);
    return 0;
}
}  // namespace

uintptr_t threadStart(ThreadFn fn, void* user, int stackKB, const char* name) {
    // Priority 0x30: below the main thread (0x20) and audio (0x12).
    SceUID t = sceKernelCreateThread(name, threadTrampoline, 0x30, stackKB * 1024, THREAD_ATTR_USER, nullptr);
    if (t < 0) {
        log("thread %s: create failed (%d)", name, int(t));
        return 0;
    }
    ThreadArgs a{fn, user};  // copied onto the new thread's stack by StartThread
    if (sceKernelStartThread(t, sizeof a, &a) < 0) {
        sceKernelDeleteThread(t);
        return 0;
    }
    return uintptr_t(t);
}

void threadJoin(uintptr_t t) {
    if (!t) return;
    sceKernelWaitThreadEnd(SceUID(t), nullptr);
    sceKernelDeleteThread(SceUID(t));
}

void sleepMs(int ms) { sceKernelDelayThread(SceUInt(ms) * 1000u); }

bool makeDir(const char* path) {
    SceIoStat st;
    if (sceIoGetstat(path, &st) >= 0) return true;
    return sceIoMkdir(path, 0777) >= 0;
}

uint32_t freeMemBytes() {
    uint32_t used = uint32_t(mallinfo().uordblks);
    return used < g_heapCap ? g_heapCap - used : 0;
}

const char* dataDir() { return ""; }  // cwd = EBOOT directory

}  // namespace plat
