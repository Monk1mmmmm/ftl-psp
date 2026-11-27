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
#include "gfx/button_icons.h"
#include "ui/hybrid_input.h"
#include "ui/power_hud.h"
#include "ui/settings.h"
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
    game::ShipView ship;  // rendering
    game::Ship sim;       // simulation
    game::ShipView enemyView;
    game::Ship enemy;
    game::View eview;
    int enemyCur = 0, enemyLoaded = -1;
    bool enemyOk = false;
    ui::PowerHud power;
    gfx::QuadBatch batch;
    plat::InputState in;
    int cur = 0, loaded = -1;
    bool ok = false, zoom = false, paused = false;
    float panX = 0, panY = 0;
    uint64_t loadUs = 0;
    uint32_t fps = 0;
    float t = 0;
    ui::HybridInput input;
    ui::TargetSet targets;
    ui::CommandQueue cmds;
    game::View view;
    gfx::Font* font = nullptr;       // UI (12 bold)
    gfx::Font* small = nullptr;      // hints (8)
    gfx::ButtonIcons* icons = nullptr;
    ui::Settings* settings = nullptr;
    char lastCmd[64] = "";
    // Menu overlay
    // Menu: page stack. Main -> Settings -> Controls settings; Controls help page.
    enum class Page : uint8_t { Main, Settings, SettingsControls, Help, Dev };
    bool menuOpen = false, controlsOpen = false;
    Page pageStack[6] = {};
    int pageSel[6] = {};
    int pageDepth = 0;
    int controlsScroll = 0;
    int wantMode = 0;  // dev: 1 textures, 2 fonts
    // D-pad mode cue: flash all targets of the new mode + toast for a moment after switching.
    int lastDpadMode = 0;
    int lastRoom = 0;  // last hovered room (dev hazard actions)
    float modeFlash = 0;

    ShipViewer(core::Pak& p, data::Blueprints& b, data::AnimDb& a, data::TextDb& tx)
        : pak(p), bps(b), anims(a), text(tx), cache(p) {}

    // Combat layout (PSP): player ship centered in the left ~62% of the screen, enemy ship in a
    // panel on the right. Both at world scale 0.375 (PC layout scaled), zoom doubles the player view.
    static constexpr int kEnemyPanelX = 300, kEnemyPanelY = 24, kEnemyPanelW = 176, kEnemyPanelH = 196;
    void computeView() {
        view.scale = zoom ? 0.75f : 0.375f;
        float x0, y0, x1, y1;
        ship.bounds(x0, y0, x1, y1);
        float cx = enemyOk && !zoom ? 150.0f : plat::kScreenW / 2.0f;
        view.ox = floorf(cx - (x0 + x1) / 2 * view.scale + panX);
        view.oy = floorf(plat::kScreenH / 2 - 8 - (y0 + y1) / 2 * view.scale + panY);
        if (enemyOk) {
            eview.scale = 0.375f;
            enemyView.bounds(x0, y0, x1, y1);
            float fit = fminf(kEnemyPanelW / ((x1 - x0) * 0.375f), kEnemyPanelH / ((y1 - y0) * 0.375f));
            if (fit < 1.0f) eview.scale *= fit;  // big enemies (bosses) shrink to fit the panel
            eview.ox = floorf(kEnemyPanelX + kEnemyPanelW / 2 - (x0 + x1) / 2 * eview.scale);
            eview.oy = floorf(kEnemyPanelY + kEnemyPanelH / 2 - (y0 + y1) / 2 * eview.scale);
        }
    }

    void apply(const ui::Command& c) {
        snprintf(lastCmd, sizeof lastCmd, "%s %d", ui::cmdName(c.type), c.a);
        plat::log("cmd %s", lastCmd);
        switch (c.type) {
            case ui::Cmd::TogglePause: paused = !paused; break;
            case ui::Cmd::OpenMenu:
                menuOpen = true;
                controlsOpen = false;
                pageDepth = 1;
                pageStack[0] = Page::Main;
                pageSel[0] = 0;
                break;
            case ui::Cmd::ToggleZoom: zoom = !zoom; break;
            case ui::Cmd::SelectCrew:
                if (c.a >= sim.crewCount() || !sim.crew(c.a).alive) break;
                if (!c.b) ship.clearSelection();
                ship.setSelected(c.a, true);
                break;
            case ui::Cmd::SelectAllCrew:
                for (int i = 0; i < sim.crewCount(); ++i) ship.setSelected(i, sim.crew(i).alive);
                break;
            case ui::Cmd::Deselect: ship.clearSelection(); break;
            case ui::Cmd::MoveCrew:
            case ui::Cmd::RoomAction: {
                bool any = false;
                for (int i = 0; i < sim.crewCount(); ++i) any |= ship.selected(i);
                if (any) {
                    for (int i = 0; i < sim.crewCount(); ++i)
                        if (ship.selected(i)) sim.moveCrew(i, c.a);
                    ship.clearSelection();
                } else if (c.type == ui::Cmd::RoomAction) {
                    // select next crew member in this room (cycles on repeated presses)
                    static int lastPick = -1;
                    int n = sim.crewCount(), pick = -1;
                    for (int k = 1; k <= n && pick < 0; ++k) {
                        int i = (lastPick + k + n) % n;
                        if (sim.crew(i).alive && sim.crew(i).room == c.a) pick = i;
                    }
                    if (pick >= 0) {
                        ship.setSelected(pick, true);
                        lastPick = pick;
                    }
                }
                break;
            }
            case ui::Cmd::ToggleDoor: sim.toggleDoor(c.a); break;
            case ui::Cmd::OpenAllDoors: sim.setAllDoors(true); break;
            case ui::Cmd::CloseAllDoors: sim.setAllDoors(false); break;
            case ui::Cmd::PowerUp: sim.powerUp(data::SystemId(c.a)); break;
            case ui::Cmd::PowerDown: sim.powerDown(data::SystemId(c.a)); break;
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
            ok = bp && ship.load(pak, anims, bps, *bp, cache) && sim.init(*bp, ship.layout());
            if (ok) power.layout(sim);
            loadUs = plat::timeUs() - t0;
            loaded = cur;
        }
        if (menuOpen) {
            updateMenu();
            return;
        }
        input.setCursorSpeed(settings ? settings->cursorPxPerFrame() : 2.5f);
        input.setSystemsMode(settings && settings->selectPowerBars);
        const int ne = int(bps.enemyShips().size());
        if (ne && enemyLoaded != enemyCur) {
            enemyCur %= ne;
            const data::ShipBlueprint* eb = bps.ship(bps.enemyShips()[enemyCur].c_str());
            enemyOk = eb && enemyView.load(pak, anims, bps, *eb, cache) && enemy.init(*eb, enemyView.layout());
            enemyLoaded = enemyCur;
        }
        computeView();
        targets.clear();
        if (ok) {
            ship.addTargets(view, sim, targets);
            if (settings && settings->selectPowerBars) power.addTargets(targets);
        }
        cmds.clear();
        input.update(in, targets, cmds);
        for (int i = 0; i < cmds.count; ++i) apply(cmds.items[i]);
        computeView();
        if (int(input.dpadMode()) != lastDpadMode) {
            lastDpadMode = int(input.dpadMode());
            modeFlash = 1.2f;
        }
        if (modeFlash > 0) modeFlash -= 1.0f / 60.0f;
        int h = input.hovered();
        ship.setHoverRoom(h >= 0 && targets.items[h].kind == ui::TargetKind::Room ? targets.items[h].id : -1);
        if (h >= 0 && targets.items[h].kind == ui::TargetKind::Room) lastRoom = targets.items[h].id;
        ship.setHoverDoor(h >= 0 && targets.items[h].kind == ui::TargetKind::Door ? targets.items[h].id : -1);
        if (!paused && ok) {
            t += 1.0f / 60.0f;
            sim.tick(1.0f / 60.0f);
            ship.tick(1.0f / 60.0f, sim);
            if (enemyOk) {
                enemy.tick(1.0f / 60.0f);
                enemyView.tick(1.0f / 60.0f, enemy);
            }
        }
        const game::SystemState* sh = ok ? sim.system(data::SYS_SHIELDS) : nullptr;
        ship.setShieldAlpha(sh && sh->power >= 2 ? 0.55f + 0.1f * sinf(t * 3) : 0);
    }

    // One menu row; values are formatted into `label` by menuItems().
    struct Item {
        char label[48];
        enum Kind : uint8_t { Action, Toggle, Choice, Sub } kind;
        int id;
    };
    enum : int {
        kResume, kOpenSettings, kOpenHelp, kOpenDev, kOpenSettingsControls,
        kCursorSpeed, kHintBar, kPowerBars, kControlsHelp, kDevTextures, kDevFonts,
        kDevFire, kDevBreach, kDevDamage, kDevReset, kDevNextEnemy, kDevPrevEnemy,
    };

    int menuItems(Page p, Item* out) const {
        static const char* kSpeed[3] = {"Slow", "Normal", "Fast"};
        int n = 0;
        auto add = [&](Item::Kind k, int id, const char* fmt, const char* v = nullptr) {
            Item& it = out[n++];
            it.kind = k;
            it.id = id;
            snprintf(it.label, sizeof it.label, fmt, v);
        };
        switch (p) {
            case Page::Main:
                add(Item::Action, kResume, "Resume");
                add(Item::Sub, kOpenSettings, "Settings");
                add(Item::Sub, kOpenHelp, "Controls help");
                add(Item::Sub, kOpenDev, "Developer");
                break;
            case Page::Settings:
                add(Item::Sub, kOpenSettingsControls, "Controls");
                break;
            case Page::SettingsControls:
                add(Item::Choice, kCursorSpeed, "Cursor speed: %s", kSpeed[settings->cursorSpeed]);
                add(Item::Toggle, kHintBar, "Hint bar: %s", settings->showHints ? "On" : "Off");
                add(Item::Toggle, kPowerBars, "Select power bars: %s", settings->selectPowerBars ? "On" : "Off");
                add(Item::Sub, kControlsHelp, "Button layout");
                break;
            case Page::Dev:
                add(Item::Action, kDevFire, "Start fire in last room");
                add(Item::Action, kDevBreach, "Breach last room");
                add(Item::Action, kDevDamage, "Damage system in last room");
                add(Item::Action, kDevReset, "Reset ship");
                add(Item::Action, kDevNextEnemy, "Next enemy ship");
                add(Item::Action, kDevPrevEnemy, "Previous enemy ship");
                add(Item::Action, kDevTextures, "Texture viewer");
                add(Item::Action, kDevFonts, "Font viewer");
                break;
            case Page::Help: break;
        }
        return n;
    }

    static const char* pageTitle(Page p) {
        switch (p) {
            case Page::Main: return "MENU";
            case Page::Settings: return "SETTINGS";
            case Page::SettingsControls: return "SETTINGS > CONTROLS";
            case Page::Dev: return "DEVELOPER";
            case Page::Help: return "CONTROLS";
        }
        return "";
    }

    void pushPage(Page p) {
        if (p == Page::Help) {
            controlsOpen = true;
            controlsScroll = 0;
            return;
        }
        if (pageDepth < 6) {
            pageStack[pageDepth] = p;
            pageSel[pageDepth] = 0;
            ++pageDepth;
        }
    }

    void popPage() {
        if (--pageDepth <= 0) menuOpen = false;
    }

    void updateMenu() {
        using namespace plat;
        if (controlsOpen) {
            if (in.held & BTN_DOWN) controlsScroll += 2;
            if (in.held & BTN_UP) controlsScroll -= 2;
            if (controlsScroll < 0) controlsScroll = 0;
            if (in.pressed & (BTN_CIRCLE | BTN_SELECT)) controlsOpen = false;
            return;
        }
        if (in.pressed & BTN_START) {
            menuOpen = false;
            return;
        }
        if (in.pressed & (BTN_CIRCLE | BTN_SELECT)) {
            popPage();
            return;
        }
        Page page = pageStack[pageDepth - 1];
        int& sel = pageSel[pageDepth - 1];
        Item items[12];
        int n = menuItems(page, items);
        if (n == 0) return;
        if (in.pressed & BTN_DOWN) sel = (sel + 1) % n;
        if (in.pressed & BTN_UP) sel = (sel + n - 1) % n;
        int dir = (in.pressed & BTN_RIGHT) ? 1 : (in.pressed & BTN_LEFT) ? -1 : 0;
        bool act = in.pressed & BTN_CROSS;
        const Item& it = items[sel];
        bool valueKey = dir && (it.kind == Item::Toggle || it.kind == Item::Choice);
        bool enterKey = dir > 0 && it.kind == Item::Sub;
        if (!act && !valueKey && !enterKey) return;
        switch (it.id) {
            case kResume: menuOpen = false; break;
            case kOpenSettings: pushPage(Page::Settings); break;
            case kOpenHelp: pushPage(Page::Help); break;
            case kOpenDev: pushPage(Page::Dev); break;
            case kOpenSettingsControls: pushPage(Page::SettingsControls); break;
            case kControlsHelp: pushPage(Page::Help); break;
            case kCursorSpeed:
                settings->cursorSpeed = (settings->cursorSpeed + (dir ? dir : 1) + 3) % 3;
                settings->save();
                break;
            case kHintBar:
                settings->showHints = !settings->showHints;
                settings->save();
                break;
            case kPowerBars:
                settings->selectPowerBars = !settings->selectPowerBars;
                settings->save();
                break;
            case kDevFire: sim.startFire(lastRoom); menuOpen = false; break;
            case kDevBreach: sim.breachRoom(lastRoom); menuOpen = false; break;
            case kDevDamage: sim.damageSystemInRoom(lastRoom, 1); menuOpen = false; break;
            case kDevReset: loaded = -1; enemyLoaded = -1; menuOpen = false; break;
            case kDevNextEnemy: ++enemyCur; break;
            case kDevPrevEnemy: enemyCur = (enemyCur + int(bps.enemyShips().size()) - 1) % int(bps.enemyShips().size()); break;
            case kDevTextures: wantMode = 1; menuOpen = false; break;
            case kDevFonts: wantMode = 2; menuOpen = false; break;
        }
    }

    // Context-sensitive hint line (rich text with button icons).
    void hintText(char* out, size_t n) const {
        using namespace plat;
        const bool L = in.held & BTN_L, R = in.held & BTN_R, S = in.held & BTN_SELECT;
        if (S) { snprintf(out, n, "{TRI}{X} Shields  {SQ}{O} Engines  {UPDOWN} Oxygen  {LEFTRIGHT} Medbay"); return; }
        if (L && R) { snprintf(out, n, "{X} Jump  {SQ}{O} Open/close doors  {TRI} Stations  {UP}Cloak {DOWN}Teleport {LEFT}Hack {RIGHT}Mind"); return; }
        if (R) { snprintf(out, n, "{X}{O}{SQ}{TRI} Weapons 1-4  {UP}{RIGHT}{DOWN} Drones  {LEFT} Autofire  {START} Zoom"); return; }
        if (L) { snprintf(out, n, "{X}{O}{SQ}{TRI} Crew 1-4  {DPAD} Crew 5-8  {START} All  Tap {L}: D-pad mode"); return; }
        int h = input.hovered();
        bool anySel = false;
        for (int i = 0; i < sim.crewCount(); ++i) anySel |= ship.selected(i);
        const char* tail = "  {L}{R} More  {SELECT} Menu";
        const char* mode = ui::HybridInput::dpadModeName(input.dpadMode());
        if (h < 0) { snprintf(out, n, "{NUB} Cursor  {DPAD} %s ({L} tap: switch)  {START} Pause%s", mode, tail); return; }
        const ui::Target& t = targets.items[h];
        switch (t.kind) {
            case ui::TargetKind::Crew: snprintf(out, n, "{X} Select crew  {O} Deselect  {DPAD} %s%s", mode, tail); return;
            case ui::TargetKind::Door: snprintf(out, n, "{X} Open/close door  {DPAD} %s%s", mode, tail); return;
            case ui::TargetKind::System: snprintf(out, n, "{TRI} Power +  {SQ} Power -  {DPAD} %s%s", mode, tail); return;
            case ui::TargetKind::Room:
                if (anySel) snprintf(out, n, "{X} Move crew here  {O} Deselect%s", tail);
                else if (t.sysId >= 0) snprintf(out, n, "{X} Select crew in room  {TRI}{SQ} Power +/-%s", tail);
                else snprintf(out, n, "{X} Select crew in room  {DPAD} %s%s", mode, tail);
                return;
            default: snprintf(out, n, "%s", tail + 2); return;
        }
    }

    void drawMenu() {
        const uint32_t white = rgba(240, 240, 240), dim = rgba(150, 155, 170), hi = rgba(255, 200, 60);
        batch.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, controlsOpen ? 235 : 205));
        batch.flush();
        if (controlsOpen) {
            drawControls();
            return;
        }
        Page page = pageStack[pageDepth - 1];
        int sel = pageSel[pageDepth - 1];
        Item items[12];
        int n = menuItems(page, items);
        font->draw(120, 30, pageTitle(page), hi);
        int y = 60;
        for (int i = 0; i < n; ++i) {
            font->draw(140, float(y), items[i].label, i == sel ? hi : white);
            if (items[i].kind == Item::Sub)
                font->draw(float(140 + font->measure(items[i].label) + 6), float(y), ">", dim);
            if (i == sel) icons->draw("RIGHT", 5, 124, float(y + 3));
            y += font->lineHeight() + 2;
        }
        icons->drawRich(*small, 70, 240, "{UPDOWN} Choose  {X} Open/change  {LEFTRIGHT} Change  {O} Back  {START} Close", dim);
    }

    void drawControls() {
        static const char* kLines[] = {
            "#BASIC",
            "{NUB} Move cursor",
            "{DPAD} Jump cursor between rooms / doors / crew",
            "{L} (tap) Switch D-pad between rooms, doors, crew",
            "    (+ power bars if Menu > Select power bars is on)",
            "{X} Select crew / move crew to room / open-close door",
            "{O} Cancel, deselect",
            "{TRI} {SQ} Power +/- on hovered system",
            "{START} Pause     {SELECT} Menu (tap)",
            "#CREW (HOLD {L})",
            "{L}+{X}{O}{SQ}{TRI} Select crew 1-4",
            "{L}+{DPAD} Select crew 5-8     {L}+{START} Select all",
            "#WEAPONS (HOLD {R})",
            "{R}+{X}{O}{SQ}{TRI} Weapon 1-4",
            "{R}+{UP}{RIGHT}{DOWN} Drone 1-3     {R}+{LEFT} Autofire",
            "{R}+{START} Zoom",
            "#SHIP (HOLD {L}+{R})",
            "{X} FTL jump     {TRI} Return to stations",
            "{SQ} Open all doors     {O} Close all doors",
            "{UP} Cloak  {DOWN} Teleport  {LEFT} Hack  {RIGHT} Mind control",
            "{START} Battery",
            "#POWER (HOLD {SELECT})",
            "{TRI} {X} Shields +/-     {SQ} {O} Engines +/-",
            "{UPDOWN} Oxygen +/-     {LEFTRIGHT} Medbay +/-",
        };
        const uint32_t white = rgba(240, 240, 240), hi = rgba(255, 200, 60), dim = rgba(150, 155, 170);
        float y = 8 - controlsScroll;
        for (const char* l : kLines) {
            if (l[0] == '#') {
                y += 4;
                icons->drawRich(*font, 12, y, l + 1, hi);
                y += font->lineHeight();
            } else {
                icons->drawRich(*small, 20, y, l, white);
                y += small->lineHeight() - 3;
            }
        }
        batch.rect(0, 256, plat::kScreenW, 16, rgba(0, 0, 0, 220));
        batch.flush();
        icons->drawRich(*small, 160, 256, "{UPDOWN} Scroll   {O} Back", dim);
    }

    // Always-visible badge showing what the D-pad jumps between, plus a flash of every
    // target of that kind and a short toast right after the mode changes (L tap).
    void drawDpadCue() {
        const ui::TargetKind kinds[] = {ui::TargetKind::Room, ui::TargetKind::Door, ui::TargetKind::Crew,
                                        ui::TargetKind::System};
        const ui::TargetKind want = kinds[int(input.dpadMode())];
        const char* name = ui::HybridInput::dpadModeName(input.dpadMode());
        if (modeFlash > 0) {
            int a = int(255 * (modeFlash > 0.6f ? 1.0f : modeFlash / 0.6f));
            uint32_t c = rgba(120, 220, 255, a);
            for (int i = 0; i < targets.count; ++i) {
                const ui::Target& t = targets.items[i];
                if (t.kind != want) continue;
                int x = int(t.x), y = int(t.y), w = int(t.w + 0.5f), hh = int(t.h + 0.5f);
                batch.rect(x - 1, y - 1, w + 2, 1, c);
                batch.rect(x - 1, y + hh, w + 2, 1, c);
                batch.rect(x - 1, y, 1, hh, c);
                batch.rect(x + w, y, 1, hh, c);
            }
            batch.flush();
            char toast[64];
            snprintf(toast, sizeof toast, "{DPAD} %s", name);
            int tw = icons->measureRich(*font, toast);
            batch.rect(plat::kScreenW / 2 - tw / 2 - 8, 56, tw + 16, font->lineHeight() + 4, rgba(0, 0, 0, a * 200 / 255));
            batch.flush();
            icons->drawRich(*font, float(plat::kScreenW / 2 - tw / 2), 58, toast, rgba(120, 220, 255, a));
        }
        // Badge (top-right, under the header).
        char badge[64];
        snprintf(badge, sizeof badge, "{L} {DPAD} %s", name);
        int bw = icons->measureRich(*small, badge);
        int bx = plat::kScreenW - bw - 8;
        batch.rect(bx - 4, 225, bw + 8, 14, rgba(0, 0, 0, 170));
        batch.flush();
        icons->drawRich(*small, float(bx), 224, badge, rgba(120, 220, 255));
    }

    void draw() {
        plat::beginFrame(rgba(8, 10, 20));
        batch.clear();
        if (enemyOk && !zoom) {
            batch.rect(kEnemyPanelX, kEnemyPanelY, kEnemyPanelW, kEnemyPanelH, rgba(20, 30, 50, 200));
            batch.rect(kEnemyPanelX, kEnemyPanelY, kEnemyPanelW, 1, rgba(90, 110, 140));
            batch.rect(kEnemyPanelX, kEnemyPanelY + kEnemyPanelH - 1, kEnemyPanelW, 1, rgba(90, 110, 140));
            batch.rect(kEnemyPanelX, kEnemyPanelY, 1, kEnemyPanelH, rgba(90, 110, 140));
            batch.rect(kEnemyPanelX + kEnemyPanelW - 1, kEnemyPanelY, 1, kEnemyPanelH, rgba(90, 110, 140));
            batch.flush();
            enemyView.draw(eview, batch, enemy);
            const data::ShipBlueprint* eb = bps.ship(bps.enemyShips()[enemyCur].c_str());
            if (eb) gfx::debugTextf(batch, kEnemyPanelX + 3, kEnemyPanelY + 3, rgba(200, 210, 230), 1, "%s", eb->name.c_str());
            batch.flush();
        }
        if (ok) {
            ship.draw(view, batch, sim);
            int h = input.hovered();
            int hs = h >= 0 && (targets.items[h].kind == ui::TargetKind::Room ||
                                targets.items[h].kind == ui::TargetKind::System)
                         ? targets.items[h].sysId
                         : -1;
            power.draw(sim, cache, batch, hs);
        }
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
        gfx::debugTextf(batch, 300, 12, rgba(120, 125, 140), 1, "SEL+L/R SHIP  %s", lastCmd);
        batch.flush();
        if (!menuOpen && small && icons) drawDpadCue();
        if (settings && settings->showHints && !menuOpen && small && icons) {
            char hint[256];
            hintText(hint, sizeof hint);
            batch.rect(0, plat::kScreenH - 16, plat::kScreenW, 16, rgba(0, 0, 0, 190));
            batch.flush();
            icons->drawRich(*small, 4, plat::kScreenH - 17, hint, rgba(225, 225, 230));
        }
        if (font && font->valid()) {
            if (paused) {
                const char* p = "PAUSED";
                int w = font->measure(p);
                batch.rect(plat::kScreenW / 2 - w / 2 - 6, 28, w + 12, font->lineHeight() + 4, rgba(0, 0, 0, 200));
                batch.flush();
                font->draw(float(plat::kScreenW / 2 - w / 2), 30, p, rgba(255, 255, 255));
            }
        }
        if (menuOpen) {
            drawMenu();
        } else if (const gfx::Texture* cur = cache.get("img/mouse/pointerValid.png")) {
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
    static gfx::Font uiFont, smallFont;
    static gfx::ButtonIcons icons;
    static ui::Settings settings;
    uiFont.load(pak, "fonts/JustinFont12Bold.font");
    smallFont.load(pak, "fonts/JustinFont8.font");
    icons.init();
    settings.load();
    sv.font = &uiFont;
    sv.small = &smallFont;
    sv.icons = &icons;
    sv.settings = &settings;
    static FontViewer fv;
    int mode = 0;  // 0 ship, 1 textures, 2 fonts
    if (!tv.init()) plat::log("texture viewer: no textures");

    uint64_t fpsT0 = plat::timeUs();
    uint32_t frames = 0, fps = 0;
    plat::InputState in;
    while (!plat::shouldQuit()) {
        plat::pollInput(in);
        if ((in.held & plat::BTN_START) && (in.held & plat::BTN_SELECT)) break;
        if (mode != 0 && (in.pressed & plat::BTN_SELECT)) mode = 0;  // dev screens: Select returns
        if (mode == 0 && sv.wantMode) {
            mode = sv.wantMode;
            sv.wantMode = 0;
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
