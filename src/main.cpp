// Dev apps: ship viewer (default) and PAK texture viewer. SELECT switches.
//
// Ship viewer:
//   Hybrid controls (docs/controls.md). Dev: Select+L/R prev/next ship, Select tap = next screen.
//
// Texture viewer:
//   L/R        prev/next texture (hold to scroll)
//   Up/Down    prev/next folder
//   Triangle   zoom 1x / 2x / original size (x 1/0.375 = 1280x720 space)
//   Square     background: checker / black / white
//   Circle     filter linear/nearest
//   Nub        pan    Cross: reset pan
//   Start+Select quit
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#include "core/pak.h"
#include "data/anims.h"
#include "data/blueprints.h"
#include "data/text_db.h"
#include "game/ship_view.h"
#include "gfx/debug_text.h"
#include "gfx/font.h"
#include "gfx/texture.h"
#include "gfx/texture_cache.h"
#include "ui/hybrid_input.h"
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
    core::Pak& pak;
    explicit Viewer(core::Pak& p) : pak(p) {}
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

struct ShipViewer {
    core::Pak& pak;
    data::Blueprints& bps;
    data::AnimDb& anims;
    data::TextDb& text;
    gfx::TextureCache cache;
    game::ShipView ship;
    gfx::QuadBatch batch;
    plat::InputState in;
    int cur = 0, loaded = -1;
    bool ok = false, zoom = false, shieldsOn = true, paused = false, wantNextMode = false;
    float panX = 0, panY = 0;
    uint64_t loadUs = 0;
    uint32_t fps = 0;
    float t = 0;
    ui::HybridInput input;
    ui::TargetSet targets;
    ui::CommandQueue cmds;
    game::View view;
    gfx::Font* font = nullptr;
    char lastCmd[64] = "";

    ShipViewer(core::Pak& p, data::Blueprints& b, data::AnimDb& a, data::TextDb& tx)
        : pak(p), bps(b), anims(a), text(tx), cache(p) {}

    void computeView() {
        view.scale = zoom ? 0.75f : 0.375f;
        float x0, y0, x1, y1;
        ship.bounds(x0, y0, x1, y1);
        view.ox = floorf(plat::kScreenW / 2 - (x0 + x1) / 2 * view.scale + panX);
        view.oy = floorf(plat::kScreenH / 2 + 8 - (y0 + y1) / 2 * view.scale + panY);
    }

    void apply(const ui::Command& c) {
        snprintf(lastCmd, sizeof lastCmd, "%s %d", ui::cmdName(c.type), c.a);
        plat::log("cmd %s", lastCmd);
        switch (c.type) {
            case ui::Cmd::TogglePause: paused = !paused; break;
            case ui::Cmd::OpenMenu: wantNextMode = true; break;  // dev: no menu yet
            case ui::Cmd::ToggleZoom: zoom = !zoom; break;
            case ui::Cmd::SelectCrew:
                if (!c.b)
                    for (int i = 0; i < ship.crewCount(); ++i) ship.setSelected(i, false);
                ship.setSelected(c.a, true);
                break;
            case ui::Cmd::SelectAllCrew:
                for (int i = 0; i < ship.crewCount(); ++i) ship.setSelected(i, true);
                break;
            case ui::Cmd::Deselect:
                for (int i = 0; i < ship.crewCount(); ++i) ship.setSelected(i, false);
                break;
            case ui::Cmd::MoveCrew:
                for (int i = 0; i < ship.crewCount(); ++i)
                    if (ship.selected(i)) ship.moveCrew(i, c.a);
                break;
            case ui::Cmd::ToggleDoor: ship.toggleDoor(c.a); break;
            case ui::Cmd::OpenAllDoors: ship.setAllDoors(true); break;
            case ui::Cmd::CloseAllDoors: ship.setAllDoors(false); break;
            case ui::Cmd::PowerUp:
                if (c.a == 0) shieldsOn = true;
                break;
            case ui::Cmd::PowerDown:
                if (c.a == 0) shieldsOn = false;
                break;
            default: break;  // other commands need the sim (M4+)
        }
    }

    void update() {
        const int n = int(bps.playerShips().size());
        if (n == 0) return;
        // Dev: Select + L/R = previous/next ship.
        if (in.held & plat::BTN_SELECT) {
            if (in.pressed & plat::BTN_R) cur = (cur + 1) % n;
            if (in.pressed & plat::BTN_L) cur = (cur + n - 1) % n;
        }
        if (loaded != cur) {
            // Keep shared art (icons, interiors, crew, doors) across ships; evict LRU above budget.
            cache.trim(8u << 20);
            uint64_t t0 = plat::timeUs();
            const data::ShipBlueprint* bp = bps.ship(bps.playerShips()[cur].c_str());
            ok = bp && ship.load(pak, anims, bps, *bp, cache);
            loadUs = plat::timeUs() - t0;
            loaded = cur;
        }
        computeView();
        targets.clear();
        if (ok) ship.addTargets(view, targets);
        cmds.clear();
        input.update(in, targets, cmds);
        for (int i = 0; i < cmds.count; ++i) apply(cmds.items[i]);
        computeView();
        int h = input.hovered();
        ship.setHoverRoom(h >= 0 && targets.items[h].kind == ui::TargetKind::Room ? targets.items[h].id : -1);
        if (!paused) {
            t += 1.0f / 60.0f;
            ship.tick(1.0f / 60.0f);
        }
        ship.setShieldAlpha(shieldsOn ? 0.55f + 0.1f * sinf(t * 3) : 0);
    }

    void draw() {
        plat::beginFrame(rgba(8, 10, 20));
        batch.clear();
        if (ok) ship.draw(view, batch, t);
        batch.flush();
        const uint32_t white = rgba(240, 240, 240), hi = rgba(255, 200, 60);
        batch.rect(0, 0, plat::kScreenW, 22, rgba(0, 0, 0, 180));
        const int n = int(bps.playerShips().size());
        const data::ShipBlueprint* bp = n ? bps.ship(bps.playerShips()[cur].c_str()) : nullptr;
        if (bp) {
            const char* nm = !bp->nameId.empty() ? text.get(bp->nameId.c_str()) : bp->nameText.c_str();
            const char* cl = !bp->classId.empty() ? text.get(bp->classId.c_str()) : bp->classText.c_str();
            gfx::debugTextf(batch, 4, 3, hi, 1, "%d/%d %s  -  %s (%s)", cur + 1, n, bp->name.c_str(), nm, cl);
            gfx::debugTextf(batch, 4, 12, white, 1, "ROOMS %d DOORS %d CREW %d  TEX %uKB LOAD %uMS FREE %uKB FPS %u %s",
                            ship.layout().roomCount, ship.layout().doorCount, bp->crewCount,
                            unsigned(cache.bytes() / 1024), unsigned(loadUs / 1000),
                            unsigned(plat::freeMemBytes() / 1024), unsigned(fps), ok ? "" : "LOAD FAILED");
        }
        gfx::debugTextf(batch, 4, 262, rgba(150, 150, 160), 1, "SEL+L/R SHIP  SEL TAP NEXT SCREEN  LAST: %s", lastCmd);
        batch.flush();
        if (font && font->valid()) {
            if (paused) {
                const char* p = "PAUSED";
                int w = font->measure(p);
                batch.rect(plat::kScreenW / 2 - w / 2 - 6, 28, w + 12, font->lineHeight() + 4, rgba(0, 0, 0, 200));
                batch.flush();
                font->draw(float(plat::kScreenW / 2 - w / 2), 30, p, rgba(255, 255, 255));
            }
        }
        if (const gfx::Texture* cur = cache.get("img/mouse/pointerValid.png")) {
            plat::Sprite sp{floorf(input.cursorX()), floorf(input.cursorY()), float(cur->w), float(cur->h), 0, 0,
                            float(cur->w), float(cur->h), 0xFFFFFFFF};
            plat::drawSprites(cur->handle, &sp, 1, false);
        }
        plat::endFrame();
    }
};

// Font check screen: every converted font at 1:1 with sample strings (written here, not game text).
struct FontViewer {
    static constexpr int kN = 8;
    const char* names[kN] = {"fonts/JustinFont8.font",  "fonts/JustinFont10.font", "fonts/JustinFont11Bold.font",
                             "fonts/JustinFont12Bold.font", "fonts/HL1.font", "fonts/HL2.font",
                             "fonts/c&cnew.font", "fonts/num_font.font"};
    gfx::Font fonts[kN];
    gfx::QuadBatch batch;
    plat::InputState in;
    int scroll = 0;
    bool loaded = false;

    void update(const core::Pak& pak) {
        if (!loaded) {
            for (int i = 0; i < kN; ++i) fonts[i].load(pak, names[i]);
            loaded = true;
        }
        if (in.held & plat::BTN_DOWN) scroll += 2;
        if (in.held & plat::BTN_UP) scroll -= 2;
        if (scroll < 0) scroll = 0;
    }

    void draw() {
        plat::beginFrame(rgba(16, 20, 28));
        float y = 4 - scroll;
        const uint32_t white = rgba(235, 235, 235), dim = rgba(140, 150, 165), hi = rgba(255, 200, 60);
        for (int i = 0; i < kN; ++i) {
            const gfx::Font& f = fonts[i];
            if (!f.valid()) continue;
            batch.clear();
            gfx::debugTextf(batch, 4, int(y), dim, 1, "%s  LH %d", names[i] + 6, f.lineHeight());
            batch.flush();
            y += 8;
            f.draw(4, y, "JUMP READY  SHIELDS 2/4  SCRAP 1234  FUEL 16", hi);
            y += f.lineHeight();
            y += f.drawWrapped(4, y, 470, "The quick brown fox jumps over the lazy dog. Pack my box with five dozen liquor jugs! 0123456789 (%) [?]", white) *
                 f.lineHeight();
            y += 4;
        }
        plat::endFrame();
    }
};

gfx::QuadBatch g_fatalBatch;

void fatalScreen(const char* msg) {
    gfx::QuadBatch& b = g_fatalBatch;
    plat::InputState in;
    while (!plat::shouldQuit()) {
        plat::pollInput(in);
        if (in.pressed & plat::BTN_START) break;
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
    static core::Pak pak;
    char path[256];
    snprintf(path, sizeof path, "%sFTLPSP.PAK", plat::dataDir());
    if (!pak.open(path)) {
        fatalScreen("FTLPSP.PAK NOT FOUND OR INVALID.\nRUN THE CONVERTER AND COPY IT\nNEXT TO EBOOT.PBP.");
        plat::shutdown();
        return 0;
    }
    uint64_t t0 = plat::timeUs();
    static data::Blueprints bps;
    static data::AnimDb anims;
    static data::TextDb text;
    bps.load(pak);
    anims.load(pak);
    text.load(pak);
    plat::log("data load %u ms, free %u KB", unsigned((plat::timeUs() - t0) / 1000), unsigned(plat::freeMemBytes() / 1024));

    static Viewer tv(pak);
    static ShipViewer sv(pak, bps, anims, text);
    static gfx::Font uiFont;
    uiFont.load(pak, "fonts/JustinFont12Bold.font");
    sv.font = &uiFont;
    static FontViewer fv;
    int mode = 0;  // 0 ship, 1 textures, 2 fonts
    if (!tv.init()) plat::log("texture viewer: no textures");

    uint64_t fpsT0 = plat::timeUs();
    uint32_t frames = 0, fps = 0;
    plat::InputState in;
    while (!plat::shouldQuit()) {
        plat::pollInput(in);
        if ((in.held & plat::BTN_START) && (in.held & plat::BTN_SELECT)) break;
        if (mode != 0 && (in.pressed & plat::BTN_SELECT)) mode = (mode + 1) % 3;
        if (mode == 0 && sv.wantNextMode) {
            sv.wantNextMode = false;
            mode = 1;
        }
        if (mode == 1) {
            tv.in = in;
            tv.fps = fps;
            tv.update();
            tv.draw();
        } else if (mode == 2) {
            fv.in = in;
            fv.update(pak);
            fv.draw();
        } else {
            sv.in = in;
            sv.fps = fps;
            sv.update();
            sv.draw();
        }
        ++frames;
        uint64_t now = plat::timeUs();
        if (now - fpsT0 >= 1000000) {
            fps = frames;
            frames = 0;
            fpsT0 = now;
        }
    }
    gfx::freeTexture(tv.tex);
    sv.cache.clear();
    plat::shutdown();
    return 0;
}
