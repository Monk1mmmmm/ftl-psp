#include "platform/platform.h"

#include <pspaudio.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <psppower.h>
#include <pspsdk.h>
#include <pspsysmem.h>
#include <psprtc.h>
#include <psputility.h>
#include <psputility_osk.h>
#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("FTLPSP", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
// Negative values all mean the same to libcglue: largest free block minus the threshold below
// (default 512 KB), which is left outside the heap for thread stacks, file handles and the
// system savedata dialog (its working memory is not documented; 3 MB is a generous guess).
PSP_HEAP_SIZE_KB(-1024);
PSP_HEAP_THRESHOLD_SIZE_KB(3072);

namespace plat {
namespace {

constexpr int kBufW = 512;
// One frame's GE display list. The hangar with its ship list overlay needs > 256 KB (PSP crash
// 2026-12-08: sceGuGetMemory returned null); endFrame logs new peaks above 64 KB.
alignas(16) unsigned int g_list[512 * 1024 / 4];
// sceGuGetMemory that never hands out null: out of list space the batch is dropped (logged once).
void* guMem(int bytes) {
    if (sceGuCheckList() + bytes + 1024 > int(sizeof g_list)) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            plat::log("gu list full: dropping draws (%d KB used)", sceGuCheckList() / 1024);
        }
        return nullptr;
    }
    return sceGuGetMemory(bytes);
}
volatile bool g_quit = false;
FILE* g_log = nullptr;
uint32_t g_prevHeld = 0;
uint32_t g_tickRes = 1000000;
uint32_t g_heapCap = 0;  // probed newlib heap capacity in bytes
uint32_t g_ballast = 0;  // bytes held by the FTLPSP_HEAP_LIMIT_KB ballast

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

extern "C" int setenv(const char*, const char*, int);  // newlib; hidden by -std=c++17
long g_frameLimit = 0, g_frames = 0;  // FTLPSP_FRAMES: quit after N frames (test runs)

// Test runs: env.txt next to the EBOOT (KEY=VALUE per line, # comments) sets the same FTLPSP_*
// variables the desktop build reads. Absent in normal installs.
void loadEnvFile() {
    FILE* f = fopen("env.txt", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char* e = line + strcspn(line, "\r\n");
        *e = 0;
        char* eq = strchr(line, '=');
        if (line[0] == '#' || !eq) continue;
        *eq = 0;
        setenv(line, eq + 1, 1);
        log("env: %s=%s", line, eq + 1);
    }
    fclose(f);
}

// FPU traps (CMake FTLPSP_FPU_TRAPS): on, divide-by-zero / invalid ops crash the thread with no
// log, which finds bugs in test builds; release builds clear the trap-enable bits instead (IEEE
// results: inf / NaN). The FPU control register is per thread, so every thread we create calls this.
void fpuSetup() {
#if !FTLPSP_FPU_TRAPS
    pspSdkDisableFPUExceptions();
#endif
}

// CPU / bus clock (docs/performance.md), before the audio thread starts. Default: raise to
// 333/333/166 MHz (the PSP maximum; firmware default 222/222/111) only if the clock is lower, so a
// clock that a CFW / plugin set higher stays. env.txt `clock=keep` leaves it alone;
// `clock=222|266|300|333` sets that value (bus = CPU / 2). Logged before and after, so a log from
// real hardware shows whether ARK's own clock setting wins.
void setClock() {
    const int cpu0 = scePowerGetCpuClockFrequencyInt(), bus0 = scePowerGetBusClockFrequencyInt();
    const char* opt = getenv("clock");
    int want = 333;
    bool force = false;
    if (opt && strcmp(opt, "keep") == 0) {
        want = 0;
    } else if (opt) {
        const int v = atoi(opt);
        if (v == 222 || v == 266 || v == 300 || v == 333) {
            want = v;
            force = true;
        } else {
            log("clock: ignoring clock=%s (keep, 222, 266, 300 or 333)", opt);
        }
    }
    int r = 0;
    if (want && (force || cpu0 < want)) r = scePowerSetClockFrequency(want, want, want / 2);
    else want = 0;
    char what[24];
    if (want) snprintf(what, sizeof what, "set %d/%d/%d", want, want, want / 2);
    else snprintf(what, sizeof what, "unchanged%s", opt && !strcmp(opt, "keep") ? " (keep)" : "");
    log("clock: before cpu %d / bus %d MHz, %s, after cpu %d / bus %d MHz", cpu0, bus0, what,
        scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
    if (r < 0) log("clock: scePowerSetClockFrequency failed (%08x)", unsigned(r));
}

int exitCallback(int, int, void*) {
    g_quit = true;
    return 0;
}

int callbackThread(SceSize, void*) {
    fpuSetup();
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
    fpuSetup();  // main thread
    int th = sceKernelCreateThread("cb_thread", callbackThread, 0x11, 0xFA0, 0, nullptr);
    if (th >= 0) sceKernelStartThread(th, 0, nullptr);

    g_log = fopen("log.txt", "w");
    loadEnvFile();
    if (const char* fl = getenv("FTLPSP_FRAMES")) g_frameLimit = atol(fl);
    g_tickRes = sceRtcGetTickResolution();
    setClock();
    log("fpu traps %s", FTLPSP_FPU_TRAPS ? "on" : "off");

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
#if FTLPSP_HEAP_LIMIT_KB > 0
    // RAM test build: a ballast block leaves only FTLPSP_HEAP_LIMIT_KB of heap (PSP-1000 simulation).
    if (g_heapCap > uint32_t(FTLPSP_HEAP_LIMIT_KB) * 1024u) {
        g_ballast = g_heapCap - uint32_t(FTLPSP_HEAP_LIMIT_KB) * 1024u;
        g_probe = malloc(g_ballast);
        if (g_probe) memset(g_probe, 0, 64);  // keep it
        else g_ballast = 0;
        log("heap limit %u KB (ballast %u KB)", unsigned(FTLPSP_HEAP_LIMIT_KB), unsigned(g_ballast / 1024));
    }
#endif
    log("FTLPSP init ok: heap %u KB, kernel free %u KB", unsigned(g_heapCap / 1024),
        unsigned(sceKernelTotalFreeMemSize() / 1024));
    return true;
}

void shutdown() {
    // Let a save in progress finish (up to 10 s) so the memory stick is not left mid-write.
    for (int i = 0; i < 600 && saveStatus() == SaveStatus::Busy; ++i) {
        beginFrame(0xFF000000);
        endFrame();
    }
    log("FTLPSP shutdown");
    if (g_log) fclose(g_log);
    g_log = nullptr;
    sceGuTerm();
    sceKernelExitGame();
}

bool shouldQuit() { return g_quit || (g_frameLimit > 0 && g_frames >= g_frameLimit); }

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
    if (saveDialogActive() || textInputActive()) {  // the system dialog owns the pad; nothing reaches the game
        g_prevHeld = b;        // buttons held when it closes are not new presses
        in = InputState{};
        return;
    }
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
    Vtx* v = static_cast<Vtx*>(guMem(int(n * 2 * sizeof(Vtx))));
    if (!v) return;
    for (int i = 0; i < n; ++i) {
        v[i * 2 + 0] = {q[i].abgr, q[i].x, q[i].y, 0, 0};
        v[i * 2 + 1] = {q[i].abgr, int16_t(q[i].x + q[i].w), int16_t(q[i].y + q[i].h), 0, 0};
    }
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, n * 2, nullptr, v);
}

namespace {
void savePump();
void oskPump();
}

void endFrame() {
    {  // display-list use: log new peaks above 64 KB (the list is sizeof g_list)
        static int peak = 0;
        const int used = sceGuCheckList();
        if (used > peak && used > 64 * 1024) {
            peak = used;
            log("gu list peak %d KB of %d KB", used / 1024, int(sizeof g_list / 1024));
        }
    }
    // Frame timing (docs/performance.md): main-thread work since the last swap, and the wait
    // for the GE to finish drawing, both in us; logged every 600 frames (~10 s).
    static uint64_t t0 = 0, sumCpu = 0, sumGe = 0, maxCpu = 0, maxAll = 0;
    static int n = 0, slow = 0;
    const uint64_t t1 = timeUs();
    sceGuFinish();
    sceGuSync(0, 0);
    const uint64_t t2 = timeUs();
    if (t0) {
        const uint64_t cpu = t1 - t0, all = t2 - t0;
        sumCpu += cpu;
        sumGe += t2 - t1;
        if (cpu > maxCpu) maxCpu = cpu;
        if (all > maxAll) maxAll = all;
        if (all > 16667) ++slow;  // missed the next vblank: this frame showed for 2+ refreshes
        if (++n == 600) {
            log("frame: cpu avg %.2f ms max %.2f, ge wait avg %.2f, cpu+ge max %.2f, over 16.7 ms %d/600",
                double(sumCpu) / n / 1000.0, double(maxCpu) / 1000.0, double(sumGe) / n / 1000.0,
                double(maxAll) / 1000.0, slow);
            sumCpu = sumGe = maxCpu = maxAll = 0;
            n = slow = 0;
        }
    }
    savePump();  // the system utilities draw their dialogs over the finished frame
    oskPump();
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
    t0 = timeUs();
    ++g_frames;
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
        TVtx* v = static_cast<TVtx*>(guMem(int(plain * sizeof(TVtx))));
        if (!v) return;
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
        TVtx* v = static_cast<TVtx*>(guMem(int(fancy * 6 * sizeof(TVtx))));
        if (!v) return;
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
    fpuSetup();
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
    fpuSetup();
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

// ---- Save data: the system savedata utility, driven once per frame from endFrame ----
namespace {
constexpr int kMaxSlots = 16;
SceUtilitySavedataParam g_sp;  // read by the utility until it shuts down
uint8_t* g_sbuf = nullptr;     // kSaveMaxBytes, data in and out
char g_slist[kMaxSlots + 1][20];
char g_sslot[20];
uint32_t g_sdataSize = 0;
SaveOp g_sop = SaveOp::Read;
SaveStatus g_sstatus = SaveStatus::Idle;
bool g_sactive = false, g_sshutdown = false;
int g_sframes = 0;
// The EBOOT's own ICON0 / PIC1 for the save's icon and background (read once).
uint8_t *g_icon0 = nullptr, *g_pic1 = nullptr;
uint32_t g_icon0Size = 0, g_pic1Size = 0;
bool g_artRead = false;

void readPbpArt() {
    if (g_artRead) return;
    g_artRead = true;
    FILE* f = fopen("EBOOT.PBP", "rb");
    if (!f) return;
    // Header: "\0PBP", version, then the offsets of PARAM.SFO ICON0 ICON1 PIC0 PIC1 SND0 PSP PSAR.
    uint32_t h[10];
    if (fread(h, 4, 10, f) == 10 && h[0] == 0x50425000u) {
        auto grab = [&](int i, uint8_t*& out, uint32_t& size, uint32_t cap) {
            const uint32_t a = h[2 + i], b = h[3 + i];
            if (b <= a || b - a > cap) return;
            out = static_cast<uint8_t*>(memalign(64, b - a));
            if (out && fseek(f, long(a), SEEK_SET) == 0 && fread(out, 1, b - a, f) == b - a) {
                size = b - a;
            } else {
                free(out);
                out = nullptr;
            }
        };
        grab(1, g_icon0, g_icon0Size, 64 * 1024);
        grab(4, g_pic1, g_pic1Size, 512 * 1024);
    }
    fclose(f);
    log("savedata: icon %u bytes, background %u bytes", unsigned(g_icon0Size), unsigned(g_pic1Size));
}

void copyName(char (&dst)[20], const char* s) {
    snprintf(dst, sizeof dst, "%s", s ? s : "");
}

void saveFinish() {
    const int res = g_sp.base.result;
    const bool noData = res == int(0x80110307) || res == int(0x80110327) || res == int(0x80110347);
    SaveStatus st;
    if (res == 0) st = SaveStatus::Done;
    else if (res == 1) st = SaveStatus::Cancelled;  // the player backed out of a list dialog
    else if (noData) st = SaveStatus::NoData;
    else st = SaveStatus::Failed;
    if (st == SaveStatus::Done && (g_sop == SaveOp::Read || g_sop == SaveOp::ListLoad))
        g_sdataSize = g_sp.dataSize <= kSaveMaxBytes ? g_sp.dataSize : 0;
    copyName(g_sslot, g_sp.saveName);
    log("savedata: op %d slot %s: result %08x, %u bytes, %d frames", int(g_sop), g_sslot, unsigned(res),
        unsigned(st == SaveStatus::Done ? g_sp.dataSize : 0), g_sframes);
    g_sstatus = st;
    g_sactive = false;
}

void savePump() {
    if (!g_sactive) return;
    ++g_sframes;
    switch (sceUtilitySavedataGetStatus()) {
        case PSP_UTILITY_DIALOG_VISIBLE: sceUtilitySavedataUpdate(1); break;
        case PSP_UTILITY_DIALOG_QUIT:
            sceUtilitySavedataShutdownStart();
            g_sshutdown = true;
            break;
        case PSP_UTILITY_DIALOG_NONE:
            if (g_sshutdown) {
                saveFinish();
            } else if (g_sframes > 600) {  // never started (10 s)
                log("savedata: op %d never started", int(g_sop));
                g_sstatus = SaveStatus::Failed;
                g_sactive = false;
            }
            break;
        default: break;  // INIT / FINISHED: wait
    }
}
}  // namespace

bool saveStart(const SaveRequest& r) {
    if (g_sactive) return false;
    const bool list = r.op == SaveOp::ListLoad || r.op == SaveOp::ListSave;
    const bool writes = r.op == SaveOp::Write || r.op == SaveOp::ListSave;
    if ((list ? !r.slots || !r.slots[0] : !r.slot) || (writes && (!r.data || r.size > kSaveMaxBytes))) return false;
    if (!g_sbuf) g_sbuf = static_cast<uint8_t*>(memalign(64, kSaveMaxBytes));
    if (!g_sbuf) return false;
    readPbpArt();

    memset(&g_sp, 0, sizeof g_sp);
    g_sp.base.size = sizeof g_sp;
    int lang = PSP_SYSTEMPARAM_LANGUAGE_ENGLISH, swap = PSP_UTILITY_ACCEPT_CROSS;
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &lang);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &swap);
    g_sp.base.language = lang;
    g_sp.base.buttonSwap = swap;
    g_sp.base.graphicsThread = 0x11;
    g_sp.base.accessThread = 0x13;
    g_sp.base.fontThread = 0x12;
    g_sp.base.soundThread = 0x10;

    switch (r.op) {
        case SaveOp::Read: g_sp.mode = PSP_UTILITY_SAVEDATA_AUTOLOAD; break;
        case SaveOp::Write: g_sp.mode = PSP_UTILITY_SAVEDATA_AUTOSAVE; break;
        case SaveOp::Delete: g_sp.mode = SCE_UTILITY_SAVEDATA_AUTODELETE; break;
        case SaveOp::ListLoad: g_sp.mode = PSP_UTILITY_SAVEDATA_LISTLOAD; break;
        case SaveOp::ListSave: g_sp.mode = PSP_UTILITY_SAVEDATA_LISTSAVE; break;
    }
    snprintf(g_sp.gameName, sizeof g_sp.gameName, "%s", kSaveGame);
    snprintf(g_sp.fileName, sizeof g_sp.fileName, "DATA.BIN");
    if (list) {
        int n = 0;
        for (; n < kMaxSlots && r.slots[n]; ++n) copyName(g_slist[n], r.slots[n]);
        g_slist[n][0] = 0;  // the list ends with an empty name
        g_sp.saveNameList = g_slist;
        snprintf(g_sp.saveName, sizeof g_sp.saveName, "%s", g_slist[0]);
        g_sp.focus = PSP_UTILITY_SAVEDATA_FOCUS_LATEST;
    } else {
        snprintf(g_sp.saveName, sizeof g_sp.saveName, "%s", r.slot);
    }
    g_sp.dataBuf = g_sbuf;
    g_sp.dataBufSize = kSaveMaxBytes;
    if (writes) {
        memcpy(g_sbuf, r.data, r.size);
        g_sp.dataSize = r.size;
    }
    g_sp.overwrite = 1;
    // With the FW 2.00+ parameter block, secureVersion 0 asks for a game key; 1 = no key (the
    // firmware's basic encryption), so saves need nothing but the game name.
    g_sp.secureVersion = 1;
    snprintf(g_sp.sfoParam.title, sizeof g_sp.sfoParam.title, "FTL: Faster Than Light");
    snprintf(g_sp.sfoParam.savedataTitle, sizeof g_sp.sfoParam.savedataTitle, "%s", r.title ? r.title : "");
    snprintf(g_sp.sfoParam.detail, sizeof g_sp.sfoParam.detail, "%s", r.detail ? r.detail : "");
    g_sp.sfoParam.parentalLevel = 1;
    if (g_icon0) g_sp.icon0FileData = {g_icon0, g_icon0Size, g_icon0Size, 0};
    if (g_pic1) g_sp.pic1FileData = {g_pic1, g_pic1Size, g_pic1Size, 0};
    sceKernelDcacheWritebackInvalidateRange(g_sbuf, kSaveMaxBytes);

    g_sop = r.op;
    g_sdataSize = 0;
    g_sslot[0] = 0;
    const int rc = sceUtilitySavedataInitStart(&g_sp);
    if (rc < 0) {
        log("savedata: op %d slot %s: InitStart failed %08x", int(r.op), g_sp.saveName, unsigned(rc));
        g_sstatus = SaveStatus::Failed;
        return false;
    }
    g_sstatus = SaveStatus::Busy;
    g_sactive = true;
    g_sshutdown = false;
    g_sframes = 0;
    return true;
}

SaveStatus saveStatus() { return g_sstatus; }

const uint8_t* saveData(uint32_t* size) {
    if (size) *size = g_sdataSize;
    return g_sdataSize ? g_sbuf : nullptr;
}

const char* saveSlot() { return g_sslot; }

bool saveDialogActive() { return g_sactive && (g_sop == SaveOp::ListLoad || g_sop == SaveOp::ListSave); }

uint32_t heapUsedBytes() {
    uint32_t used = uint32_t(mallinfo().uordblks);
    return used > g_ballast ? used - g_ballast : 0;
}

uint32_t freeMemBytes() {
    uint32_t used = uint32_t(mallinfo().uordblks);
    return used < g_heapCap ? g_heapCap - used : 0;
}

const char* dataDir() { return ""; }  // cwd = EBOOT directory

const char* systemLanguage() {
    int lang = PSP_SYSTEMPARAM_LANGUAGE_ENGLISH;
    if (sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &lang) < 0) return "en";
    switch (lang) {  // the PSP has no Polish; Dutch, Korean and Traditional Chinese have no game translation
        case PSP_SYSTEMPARAM_LANGUAGE_JAPANESE: return "ja";
        case PSP_SYSTEMPARAM_LANGUAGE_FRENCH: return "fr";
        case PSP_SYSTEMPARAM_LANGUAGE_SPANISH: return "es";
        case PSP_SYSTEMPARAM_LANGUAGE_GERMAN: return "de";
        case PSP_SYSTEMPARAM_LANGUAGE_ITALIAN: return "it";
        case PSP_SYSTEMPARAM_LANGUAGE_PORTUGUESE: return "pt";
        case PSP_SYSTEMPARAM_LANGUAGE_RUSSIAN: return "ru";
        case PSP_SYSTEMPARAM_LANGUAGE_CHINESE_SIMPLIFIED: return "zh-Hans";
        default: return "en";
    }
}

}  // namespace plat

// ---- On-screen keyboard (system utility) ----
namespace plat {
namespace {
constexpr int kOskMax = 32;
SceUtilityOskData g_oskData;
SceUtilityOskParams g_oskParams;
unsigned short g_oskIn[kOskMax + 1], g_oskDesc[48], g_oskOut[kOskMax + 1];
char g_oskResult[kOskMax + 1];
SaveStatus g_oskStatus = SaveStatus::Idle;
bool g_oskActive = false, g_oskShutdown = false;
int g_oskFrames = 0;

void toU16(unsigned short* dst, const char* s, int cap) {
    int i = 0;
    for (; s && s[i] && i < cap; ++i) dst[i] = (unsigned char)s[i];
    dst[i] = 0;
}

void oskFinish() {
    g_oskActive = false;
    if (g_oskData.result == PSP_UTILITY_OSK_RESULT_CHANGED) {
        int n = 0;
        for (; n < kOskMax && g_oskOut[n]; ++n) g_oskResult[n] = (g_oskOut[n] >= 32 && g_oskOut[n] < 127) ? char(g_oskOut[n]) : '?';
        g_oskResult[n] = 0;
        g_oskStatus = SaveStatus::Done;
    } else {
        g_oskStatus = SaveStatus::Cancelled;
    }
    log("osk: result %d", g_oskData.result);
}

void oskPump() {
    if (!g_oskActive) return;
    ++g_oskFrames;
    switch (sceUtilityOskGetStatus()) {
        case PSP_UTILITY_DIALOG_VISIBLE: sceUtilityOskUpdate(1); break;
        case PSP_UTILITY_DIALOG_QUIT:
            sceUtilityOskShutdownStart();
            g_oskShutdown = true;
            break;
        case PSP_UTILITY_DIALOG_NONE:
            if (g_oskShutdown) {
                oskFinish();
            } else if (g_oskFrames > 600) {
                g_oskStatus = SaveStatus::Failed;
                g_oskActive = false;
            }
            break;
        default: break;
    }
}
}  // namespace

bool textInputStart(const char* title, const char* initial, int maxChars) {
    if (g_oskActive || g_sactive) return false;
    if (maxChars > kOskMax) maxChars = kOskMax;
    toU16(g_oskIn, initial, kOskMax);
    toU16(g_oskDesc, title, 47);
    memset(g_oskOut, 0, sizeof g_oskOut);
    memset(&g_oskData, 0, sizeof g_oskData);
    g_oskData.language = PSP_UTILITY_OSK_LANGUAGE_ENGLISH;
    g_oskData.lines = 1;
    g_oskData.desc = g_oskDesc;
    g_oskData.intext = g_oskIn;
    g_oskData.outtextlength = kOskMax;
    g_oskData.outtextlimit = maxChars;
    g_oskData.outtext = g_oskOut;
    memset(&g_oskParams, 0, sizeof g_oskParams);
    g_oskParams.base.size = sizeof g_oskParams;
    int lang = PSP_SYSTEMPARAM_LANGUAGE_ENGLISH, swap = PSP_UTILITY_ACCEPT_CROSS;
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &lang);
    sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &swap);
    g_oskParams.base.language = lang;
    g_oskParams.base.buttonSwap = swap;
    g_oskParams.base.graphicsThread = 0x11;
    g_oskParams.base.accessThread = 0x13;
    g_oskParams.base.fontThread = 0x12;
    g_oskParams.base.soundThread = 0x10;
    g_oskParams.datacount = 1;
    g_oskParams.data = &g_oskData;
    const int rc = sceUtilityOskInitStart(&g_oskParams);
    if (rc < 0) {
        log("osk: InitStart failed %08x", unsigned(rc));
        return false;
    }
    g_oskStatus = SaveStatus::Busy;
    g_oskActive = true;
    g_oskShutdown = false;
    g_oskFrames = 0;
    return true;
}
SaveStatus textInputStatus() { return g_oskStatus; }
const char* textInputResult() { return g_oskResult; }
bool textInputActive() { return g_oskActive; }
}  // namespace plat
