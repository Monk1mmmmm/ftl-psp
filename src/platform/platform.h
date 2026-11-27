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

// Solid colored rectangle. Color is 0xAABBGGRR (PSP native order).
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

// Directory holding EBOOT/PAK/saves, with trailing slash.
const char* dataDir();

}  // namespace plat
