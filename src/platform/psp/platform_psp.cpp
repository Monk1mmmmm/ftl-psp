#include "platform/platform.h"

#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <psprtc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("FTLPSP", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);  // all user RAM minus 1 MB for kernel/threads

namespace plat {
namespace {

constexpr int kBufW = 512;
alignas(16) unsigned int g_list[256 * 1024 / 4];
volatile bool g_quit = false;
FILE* g_log = nullptr;
uint32_t g_prevHeld = 0;
uint32_t g_tickRes = 1000000;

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
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    log("FTLPSP init ok");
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
    sceGuClearColor(clearAbgr);
    sceGuClear(GU_COLOR_BUFFER_BIT);
}

void drawQuads(const Quad* q, int n) {
    if (n <= 0) return;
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

const char* dataDir() { return ""; }  // cwd = EBOOT directory

}  // namespace plat
