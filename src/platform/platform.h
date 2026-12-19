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

// ---- Save data (docs/formats/save.md) ----
// PSP: the system savedata utility. Saves live in ms0:/PSP/SAVEDATA/<kSaveGame><slot>/ and show
// in the XMB under Saved Data with the EBOOT's icon. Desktop: <dataDir>/SAVEDATA/<kSaveGame><slot>/.
// One operation at a time. It runs across frames (endFrame drives it) while the game keeps
// drawing; during a list dialog pollInput reports no buttons. Desktop list dialogs pick by
// themselves: FTLPSP_PICKSLOT=<slot>, else the newest save (load) / the first free slot (save).
constexpr const char* kSaveGame = "FTLP00001";
enum class SaveOp : uint8_t { Read, Write, Delete, ListLoad, ListSave };
enum class SaveStatus : uint8_t { Idle, Busy, Done, NoData, Cancelled, Failed };
constexpr uint32_t kSaveMaxBytes = 128 * 1024;
struct SaveRequest {
    SaveOp op = SaveOp::Read;
    const char* slot = nullptr;          // Read / Write / Delete
    const char* const* slots = nullptr;  // ListLoad / ListSave candidates, nullptr-terminated
    const void* data = nullptr;          // Write / ListSave (copied)
    uint32_t size = 0;
    const char* title = "";   // shown in the dialog and the XMB (Write / ListSave)
    const char* detail = "";
};
bool saveStart(const SaveRequest& r);  // false: busy, bad request or the utility refused
// Busy until the operation ends; then its result stays until the next saveStart.
SaveStatus saveStatus();
// Read / ListLoad that ended Done: the data and the slot it came from (valid until saveStart).
const uint8_t* saveData(uint32_t* size);
const char* saveSlot();
bool saveDialogActive();  // a list dialog is on screen (the game should ignore input)

// ---- Text input ----
// PSP: the system on-screen keyboard (runs across frames, endFrame drives it; pollInput reports no
// buttons meanwhile). Desktop: unsupported, textInputStart returns false (the game shows its own keyboard).
bool textInputStart(const char* title, const char* initial, int maxChars);  // ASCII only
// Busy until the keyboard closes; Done = confirmed (textInputResult), Cancelled = backed out.
SaveStatus textInputStatus();
const char* textInputResult();
bool textInputActive();

// Free user memory in bytes (0 if unknown).
uint32_t freeMemBytes();
// Heap bytes the game has allocated now (0 if unknown). PSP: newlib, minus the FTLPSP_HEAP_LIMIT_KB
// ballast; desktop: the allocator's count (64-bit, so larger than on the PSP).
uint32_t heapUsedBytes();

// Directory holding EBOOT/PAK/saves, with trailing slash.
const char* dataDir();

// The system's language as a game language code (en, de, es, fr, it, pl, pt, ru, ja, zh-Hans); "en" for
// languages the game has no translation for. PSP: System Settings > Language; desktop: LANGUAGE / LC_ALL /
// LC_MESSAGES / LANG.
const char* systemLanguage();

}  // namespace plat
