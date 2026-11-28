// Platform abstraction. Game code talks only to this header.
#pragma once
#include <stdint.h>

namespace plat {

constexpr int kScreenW = 480;
constexpr int kScreenH = 272;

enum Button : uint32_t {
    BTN_UP = 1u << 0, BTN_DOWN = 1u << 1, BTN_LEFT = 1u << 2, BTN_RIGHT = 1u << 3,
    BTN_CROSS = 1u << 4, BTN_CIRCLE = 1u << 5, BTN_SQUARE = 1u << 6, BTN_TRIANGLE = 1u << 7,
    BTN_L = 1u << 8, BTN_R = 1u << 9, BTN_START = 1u << 10, BTN_SELECT = 1u << 11,
};

struct InputState {
    uint32_t held = 0, pressed = 0, released = 0;
    int8_t ax = 0, ay = 0;  // analog nub, -127..127, dead zone applied
};

// All colors are 0xAABBGGRR (PSP native order) and PREMULTIPLIED alpha
// (r,g,b <= a). Blending is out = src + dst * (1 - srcA).

// Solid colored rectangle.
struct Quad {
    int16_t x, y, w, h;
    uint32_t abgr;
};

bool init();
void shutdown();
bool shouldQuit();

void pollInput(InputState& in);
uint64_t timeUs();  // monotonic, wall clock — never feed into sim

void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

void beginFrame(uint32_t clearAbgr);
void drawQuads(const Quad* q, int n);
void endFrame();  // present, waits for vsync

// ---- Textures ----
// Pixel formats (values match sceGu GU_PSM_*).
enum Psm : uint8_t { PSM_5650 = 0, PSM_5551 = 1, PSM_4444 = 2, PSM_8888 = 3, PSM_T8 = 5 };

struct TexDesc {
    uint8_t psm;
    bool swizzled;
    uint16_t w, h;         // content size
    uint16_t tw, th;       // power-of-two size declared to the GPU
    uint16_t bufW, bufH;   // stored buffer (stride in pixels, rows)
    uint16_t clutCount;    // T8 only, 8888 entries
    const void* pixels;    // 16-byte aligned; must outlive the texture (PSP reads it in place)
    const void* clut;      // 16-byte aligned
};

using TexHandle = uint32_t;  // 0 = invalid

TexHandle createTexture(const TexDesc& d);
void destroyTexture(TexHandle t);

// Textured rectangle. u/v in texels of the content area.
struct Sprite {
    float x, y, w, h;
    float u0, v0, u1, v1;
    uint32_t abgr;  // premultiplied tint, 0xFFFFFFFF = none
    uint8_t rot = 0;     // quarter turns clockwise applied to the texture inside dst rect
    bool flipX = false;  // mirror horizontally (before rotation)
    float angle = 0;     // extra free rotation, radians clockwise on screen, around the dst centre
};
void drawSprites(TexHandle t, const Sprite* s, int n, bool linear);

// ---- Audio ----
// Output is 44100 Hz interleaved stereo int16. `mix` is called on the audio thread and must
// fill `frames` frames (it must not allocate, lock or do I/O on the game's behalf). False if
// there is no audio device (the game runs silent).
constexpr int kAudioRate = 44100;
using AudioMixFn = void (*)(int16_t* out, int frames, void* user);
bool audioStart(AudioMixFn mix, void* user);
void audioStop();

// ---- Threads (background loading) ----
// Low priority: on the PSP it only runs while the main thread waits (vsync). Returns 0 on failure.
using ThreadFn = void (*)(void* user);
uintptr_t threadStart(ThreadFn fn, void* user, int stackKB, const char* name);
void threadJoin(uintptr_t t);
void sleepMs(int ms);
bool makeDir(const char* path);  // true if it exists afterwards

// Free user memory in bytes (0 if unknown).
uint32_t freeMemBytes();

// Directory holding EBOOT/PAK/saves, with trailing slash.
const char* dataDir();

}  // namespace plat
