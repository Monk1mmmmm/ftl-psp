#include "ui/power_hud.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace ui {

namespace {
uint32_t rgba(int r, int g, int b, int a = 255) {
    return uint32_t(r * a / 255) | (uint32_t(g * a / 255) << 8) | (uint32_t(b * a / 255) << 16) | (uint32_t(a) << 24);
}
constexpr int kBaseY = 254;   // bottom of icons (hint bar starts at 256)
// System icons drawn 1:1 from the stored 32 px art (crisp). Their visible content is ~20 px
// with ~6 px transparent margin, so columns are spaced by content, margins overlap.
constexpr int kIconTex = 32, kIconPad = 6, kIcon = 20;
constexpr int kColW = 21;
constexpr int kBarW = 16, kBarH = 3, kBarGap = 1;
constexpr int kReactorX = 4;
constexpr int kWeaponX = 268;    // the weapon bar starts here
constexpr int kRightEdge = 266;  // last column's right edge when the FTL button moves elsewhere
constexpr int kMinColW = 16;     // squeeze limit for making room for the FTL button (icons overlap 4 px)
}  // namespace

void drawIonBadge(gfx::TextureCache& tc, gfx::QuadBatch& qb, int cx, int cy, float frac, bool lock) {
    const uint32_t back = rgba(0, 0, 0, 190);
    if (lock) {  // dark disc behind the ring
        qb.rect(cx - 4, cy - 7, 8, 14, back);
        qb.rect(cx - 6, cy - 6, 12, 12, back);
        qb.rect(cx - 7, cy - 4, 14, 8, back);
    }
    qb.flush();
    if (const gfx::Texture* ring = tc.get("img/icons/locking/s_ring_timer.png")) {
        // 32 px art, ring in the middle 16 px. Dim full ring, then the remaining sector texel by
        // texel (runs per row), as sprites have no radial wipe.
        constexpr int kN = 16;
        const int x0 = cx - kN / 2, y0 = cy - kN / 2;
        const float u0 = float(int(ring->w) / 2 - kN / 2), v0 = float(int(ring->h) / 2 - kN / 2);
        plat::Sprite sp[4 + kN * 4];
        int n = 0;
        if (lock) {
            sp[n++] = plat::Sprite{float(x0), float(y0), kN, kN, u0, v0, u0 + kN, v0 + kN, 0x50505050u};
        } else {  // no disc behind it: black outline so the ring reads on the light room floor
            for (int k = 0; k < 4; ++k) {
                const int dx = k == 0 ? -1 : k == 1 ? 1 : 0, dy = k == 2 ? -1 : k == 3 ? 1 : 0;
                sp[n++] = plat::Sprite{float(x0 + dx), float(y0 + dy), kN, kN, u0, v0, u0 + kN, v0 + kN, 0xFF000000u};
            }
        }
        const float gone = (1.0f - frac) * 6.2831853f;
        for (int row = 0; row < kN; ++row) {
            int start = -1;
            for (int col = 0; col <= kN; ++col) {
                bool lit = false;
                if (col < kN) {
                    float a = atan2f(col + 0.5f - kN / 2, kN / 2 - row - 0.5f);  // clockwise from up
                    if (a < 0) a += 6.2831853f;
                    lit = a >= gone;
                }
                if (lit && start < 0) start = col;
                if (!lit && start >= 0 && n < int(sizeof sp / sizeof sp[0])) {
                    sp[n++] = plat::Sprite{float(x0 + start), float(y0 + row), float(col - start), 1,
                                           u0 + start, v0 + row, u0 + col, v0 + row + 1, 0xFFFFFFFFu};
                    start = -1;
                }
            }
        }
        plat::drawSprites(ring->handle, sp, n, false);
    }
    const gfx::Texture* art = lock ? tc.get("img/icons/locking/s_lock.png") : nullptr;
    if (art) {
        plat::Sprite sp{float(cx - int(art->w) / 2), float(cy - int(art->h) / 2), float(art->w), float(art->h),
                        0, 0, float(art->w), float(art->h), 0xFFFFFFFFu};
        plat::drawSprites(art->handle, &sp, 1, false);
    }
}

namespace {
// Activation button art (img/systemUI, 40 px source canvases, stored halved in the PAK). All parts of one button
// share a canvas origin: frame (speech bubble, tip at the system column), icon off / on, and the
// charging stripes (dim / lit) laid over the frame interior. Battery and mind control have no art of
// their own and use the generic button_default / button_charging set, hacking the generic stripes.
struct ArtSpec {
    data::SystemId id;
    const char *frame, *iconOff, *iconOn, *stripesOff, *stripesOn;
    int stripeTop, stripeBot, stripeDy;  // stripe rows in the canvas (before dy) / shift to the frame interior
    const char* iconOff2 = nullptr;      // second (lower) icon: the teleporter's return button
    const char* iconOn2 = nullptr;
};
const ArtSpec kArt[] = {
    {data::SYS_CLOAKING, "button_cloaking1_base", "button_cloaking1_off", "button_cloaking1_on",
     "button_cloaking1_charging_off", "button_cloaking1_charging_on", 47, 66, 0},
    {data::SYS_TELEPORTER, "button_teleport_base", "button_teleport_top_off", "button_teleport_top_on",
     "button_teleport_charging_off", "button_teleport_charging_on", 10, 53, 0,
     "button_teleport_bottom_off", "button_teleport_bottom_on"},
    {data::SYS_HACKING, "button_hack_base", "button_hack_grid_off", "button_hack_grid_on",
     "button_charging_off", "button_charging_on", 27, 47, 9},  // middle 20 rows of the stripes: the frame is small
    {data::SYS_MIND, "button_default_base", "button_default_off", "button_default_on",
     "button_charging_off", "button_charging_on", 22, 53, 0},
    {data::SYS_BATTERY, "button_default_base", "button_default_off", "button_default_on",
     "button_charging_off", "button_charging_on", 22, 53, 0},
};
constexpr float kBtnTipX = 13.5f;  // frame tip, source px from the left
std::string artName(const char* n) { return std::string("img/systemUI/") + n + ".png"; }
}  // namespace

void PowerHud::scanArt(const core::Pak& pak) {
    for (int id = 0; id < data::SYS_COUNT; ++id) art_[id] = ButtonArt{};
    for (const ArtSpec& sp : kArt) {
        ButtonArt& a = art_[sp.id];
        a.frame = artName(sp.frame);
        a.iconOff = artName(sp.iconOff);
        a.iconOn = artName(sp.iconOn);
        a.stripesOff = artName(sp.stripesOff);
        a.stripesOn = artName(sp.stripesOn);
        if (sp.iconOn2) {
            a.iconOff2 = artName(sp.iconOff2);
            a.iconOn2 = artName(sp.iconOn2);
        }
        a.stripeTop = sp.stripeTop;
        a.stripeBot = sp.stripeBot;
        a.stripeDy = sp.stripeDy;
        // all five parts must exist, else the system keeps the text readout
        const std::string* parts[] = {&a.frame, &a.iconOff, &a.iconOn, &a.stripesOff, &a.stripesOn};
        bool ok = true;
        for (const std::string* n : parts) ok = ok && pak.find(n->c_str());
        if (sp.iconOn2) ok = ok && pak.find(a.iconOff2.c_str()) && pak.find(a.iconOn2.c_str());
        if (!ok) a = ButtonArt{};
        plat::log("sysart: %s %s", data::systemName(sp.id), ok ? sp.frame : "MISSING (text readout)");
    }
}

bool PowerHud::hasButtonArt(data::SystemId id) const {
    return id >= 0 && id < data::SYS_COUNT && !art_[id].frame.empty();
}

// Activation button above an activated system's bars, like the FTL jump button: the art itself is
// the progress bar. Frame + dim charging stripes, the lit stripes rising bottom-up with the charge;
// ready: the lit icon (pulsing while the system runs). Unpowered: dim stripes only.
// lit: icons lit once ready, bit 0 = main (top) icon, bit 1 = second (bottom) icon; unlit ones show
// their off art.
void PowerHud::drawButton(const game::SystemState& s, int x, int top, gfx::TextureCache& tc, gfx::QuadBatch& qb,
                          int lit) const {
    const ButtonArt& a = art_[s.id];
    const gfx::Texture* frame = tc.get(a.frame.c_str());
    if (!frame) return;
    const bool powered = s.power > 0 || s.subsystem;
    const bool ready = powered && s.charge >= 1.0f && s.hacked <= 0;
    const float frac = s.charge < 0 ? 0.0f : s.charge > 1.0f ? 1.0f : s.charge;
    // The PAK holds the art already halved (20 px wide for the 40 px source); k = texture px per source px.
    const float k = float(frame->w) / 40.0f, H = float(frame->h);
    // tip (source x 13.5, ~6 source px of glow below it) on the column centre, just above the bars
    const float dx = floorf(float(x + kIcon / 2) - kBtnTipX * k), dy = float(top) - H + 3.0f * k;
    qb.flush();
    // rows [r0, r1) of a part, drawn shifted down by `shift` texture rows
    auto part = [&](const gfx::Texture* t, float r0, float r1, float shift, uint32_t tint) {
        if (!t || r1 > float(t->h)) r1 = t ? float(t->h) : 0;
        if (!t || r0 >= r1) return;
        plat::Sprite sp{dx, dy + r0 + shift, float(t->w), r1 - r0, 0, r0, float(t->w), r1, tint};
        plat::drawSprites(t->handle, &sp, 1, false);
    };
    part(frame, 0, H, 0, 0xFFFFFFFFu);
    if (ready || s.active > 0) {
        uint32_t tint = 0xFFFFFFFFu;
        if (s.active > 0) {  // running: gentle pulse (premultiplied grey)
            const int v = 170 + int(85.0f * (0.5f + 0.5f * sinf(s.active * 6.0f)));
            tint = rgba(v, v, v);
        }
        const gfx::Texture* ic = tc.get(((lit & 1) ? a.iconOn : a.iconOff).c_str());
        part(ic, 0, ic ? float(ic->h) : 0, 0, (lit & 1) ? tint : 0xFFFFFFFFu);
        if (!a.iconOn2.empty()) {  // return button
            const gfx::Texture* ic2 = tc.get(((lit & 2) ? a.iconOn2 : a.iconOff2).c_str());
            part(ic2, 0, ic2 ? float(ic2->h) : 0, 0, (lit & 2) ? tint : 0xFFFFFFFFu);
        }
        return;
    }
    const float r0 = floorf(float(a.stripeTop) * k), r1 = floorf(float(a.stripeBot) * k), shift = floorf(float(a.stripeDy) * k);
    part(tc.get(a.stripesOff.c_str()), r0, r1, shift, 0xFFFFFFFFu);
    if (powered && frac > 0) part(tc.get(a.stripesOn.c_str()), floorf(r1 - (r1 - r0) * frac), r1, shift, 0xFFFFFFFFu);
}

int hudSystemOrder(const game::Ship& ship, data::SystemId* out, int* nMain) {
    static const data::SystemId kMain[] = {
        data::SYS_SHIELDS,  data::SYS_ENGINES,   data::SYS_MEDBAY, data::SYS_CLONEBAY, data::SYS_OXYGEN,
        data::SYS_TELEPORTER, data::SYS_CLOAKING, data::SYS_ARTILLERY, data::SYS_MIND, data::SYS_HACKING,
        data::SYS_DRONES,   data::SYS_WEAPONS};
    static const data::SystemId kSub[] = {data::SYS_PILOT, data::SYS_SENSORS, data::SYS_DOORS, data::SYS_BATTERY};
    int n = 0;
    for (data::SystemId id : kMain)
        if (const game::SystemState* s = ship.system(id); s && !s->subsystem) out[n++] = id;
    if (nMain) *nMain = n;
    for (data::SystemId id : kSub)
        if (const game::SystemState* s = ship.system(id); s && s->subsystem) out[n++] = id;
    return n;
}

void PowerHud::layout(const game::Ship& ship) {
    count_ = 0;
    int x = kReactorX + 16;
    // The FTL button sits between the last column and the weapon bar. Many systems: columns move
    // closer (icons stay 1:1) to make room for it; past kMinColW the button goes above the weapon
    // bar instead and the columns only have to clear the weapon bar.
    const int n = int(ship.systems().size());
    const int ftlEdge = kWeaponX - 4 - kFtlW - 2;  // last column's right edge with the button beside it
    int colW = kColW;
    ftlBeside_ = true;
    if (n > 1 && x + (n - 1) * colW + 6 + kIcon > ftlEdge) {
        colW = (ftlEdge - x - 6 - kIcon) / (n - 1);
        if (colW < kMinColW) {
            ftlBeside_ = false;
            colW = kColW;
            if (x + (n - 1) * colW + 6 + kIcon > kRightEdge) colW = (kRightEdge - x - 6 - kIcon) / (n - 1);
        }
    }
    colW_ = colW;
    const int end = n > 0 ? x + (n - 1) * colW + 6 + kIcon : x;
    if (ftlBeside_) {  // centred in the gap, bottom on the icons' baseline
        ftlX_ = end + (kWeaponX - end - kFtlW) / 2;
        ftlY_ = kBaseY - kFtlH;  // the pilot / engines pull-out and CHARGING sit above the button
    } else {  // above the weapon bar's labels, left of the enemy panel (x 300); the R-held drone
              // bar covers it while shown
        ftlX_ = 300 - 4 - kFtlW;
        ftlY_ = 222 - 12 - kFtlH;
    }
    // Main systems first, then subsystems after a gap (like PC), in a fixed order.
    data::SystemId ids[data::SYS_COUNT];
    int nMain = 0;
    const int nIds = hudSystemOrder(ship, ids, &nMain);
    for (int k = 0; k < nIds; ++k) {
        if (k == nMain) x += 6;
        cols_[count_++] = Col{ids[k], x};
        x += colW;
    }
    top_ = kBaseY - kIcon - 12 * (kBarH + kBarGap);
}

void PowerHud::draw(const game::Ship& ship, gfx::TextureCache& tc, gfx::QuadBatch& qb, const gfx::Font* font,
                    int hoverSys, int teleLit) const {
    const uint32_t on = rgba(110, 230, 90), off = rgba(40, 46, 52), dmg = rgba(230, 70, 60), rim = rgba(0, 0, 0, 200),
                   sub = rgba(120, 190, 255), react = rgba(110, 230, 90), reactUsed = rgba(40, 46, 52);
    // Reactor column: free power (lit) stacked above used (dark).
    int free = ship.reactorFree(), maxP = ship.reactorMax();
    for (int i = 0; i < maxP; ++i) {
        int y = kBaseY - (i + 1) * (kBarH + kBarGap);
        if (y < 30) break;
        qb.rect(kReactorX - 1, y - 1, 12 + 2, kBarH + 2, rim);
        qb.rect(kReactorX, y, 12, kBarH, i < free ? react : reactUsed);
    }
    // System columns.
    for (int c = 0; c < count_; ++c) {
        const game::SystemState* s = ship.system(cols_[c].id);
        if (!s) continue;
        int x = cols_[c].x;
        if (s->id == hoverSys) {
            int h = kIcon + s->capacity * (kBarH + kBarGap);
            qb.rect(x - 2, kBaseY - h - 2, kIcon + 4, h + 4, rgba(120, 200, 255, 70));
        }
        if (s->hacked > 0 || s->hackAttached) {
            int h = kIcon + s->capacity * (kBarH + kBarGap);
            qb.rect(x - 2, kBaseY - h - 2, kIcon + 4, h + 4, rgba(200, 80, 255, s->hacked > 0 ? 80 : 45));
        }
        for (int b = 0; b < s->capacity; ++b) {
            int y = kBaseY - kIcon + 2 - (b + 1) * (kBarH + kBarGap);
            // top bars: damaged (red), then ionized (blue outline); below: powered / unpowered.
            // Top bars: damaged (red), then ionized and event-limited (cyan, crossed out). A hacked
            // system's powered bars turn the hacking purple during a pulse (UNVERIFIED shade,
            // docs/mechanics/hacking.md). Zoltan bars (yellow) sit on top of the reactor bars.
            const int ion = s->ionLost();  // Zoltan bars hold against ion
            const int lost = s->capacity - s->damage - ion - s->usable();  // event limit
            const bool disabled = b >= s->capacity - s->damage - ion - lost && b < s->capacity - s->damage;
            const bool hackedOn = s->hacked > 0 && b < s->power && !disabled;
            // Weapons / drones: a Zoltan bar no weapon uses yet still shows, lit, above the used bars.
            const int lit = s->power > s->zoltan ? s->power : s->zoltan;
            const bool zol = !s->subsystem && b < lit && b >= lit - s->zoltan;
            uint32_t col = b >= s->capacity - s->damage ? dmg
                         : disabled ? rgba(60, 200, 215)
                         : hackedOn ? rgba(207, 70, 253)
                         : zol ? rgba(255, 215, 60)
                         : b < s->power ? (s->subsystem ? sub : on) : off;
            int bx = x + (kIcon - kBarW) / 2;
            qb.rect(bx - 1, y - 1, kBarW + 2, kBarH + 2, rim);
            qb.rect(bx, y, kBarW, kBarH, col);
            if (disabled) {
                // The original's crossed-out bar (img/systemUI/manning_bar_ion.png: end caps plus a
                // slash) redrawn pixel for pixel at bar size: its 8 px art is unreadable squeezed to 3 px.
                const uint32_t ink = rgba(24, 70, 80), cy = rgba(60, 200, 215);
                qb.rect(bx, y, kBarW, kBarH, ink);
                qb.rect(bx, y, 2, kBarH, cy);
                qb.rect(bx + kBarW - 2, y, 2, kBarH, cy);
                qb.rect(bx + 2, y + 2, 4, 1, cy);
                qb.rect(bx + 5, y + 1, 6, 1, cy);
                qb.rect(bx + 10, y, 4, 1, cy);
            }
            // Repair progress: the lowest damaged bar fills back to the working colour.
            if (s->damage > 0 && b == s->capacity - s->damage && s->repairProgress > 0)
                qb.rect(bx, y, int(kBarW * (s->repairProgress < 1.0f ? s->repairProgress : 1.0f)), kBarH,
                        s->subsystem ? sub : on);
            // Sabotage progress (boarders in the room): the highest working bar turns red from its
            // right end leftwards, the repair bar mirrored.
            if (s->sabotaged && s->damage < s->capacity && b == s->capacity - s->damage - 1 && s->damageAcc > 0) {
                const int w = int(kBarW * (s->damageAcc < 1.0f ? s->damageAcc : 1.0f) + 0.5f);
                qb.rect(bx + kBarW - w, y, w, kBarH, dmg);
            }
        }
        if (s->id == data::SYS_ARTILLERY && !ship.artillery().empty()) {  // gun charge, right of the bars
            const float f = ship.artillery()[0].chargeFrac();
            const int h = s->capacity * (kBarH + kBarGap);
            const int bx = x + (kIcon + kBarW) / 2 + 2, by = kBaseY - kIcon + 2 - h;
            qb.rect(bx - 1, by - 1, 4, h + 2, rim);
            const int fh = int(float(h) * f);
            qb.rect(bx, by + h - fh, 2, fh, f >= 1.0f ? rgba(255, 220, 90) : rgba(230, 160, 60));
        }
    }
    qb.flush();
    for (int c = 0; c < count_; ++c) {
        const game::SystemState* s = ship.system(cols_[c].id);
        if (!s) continue;
        char name[64];
        // red = destroyed (no working bar), orange = damaged, blue = ionized, green = powered, grey = off;
        // hack pulse: the grey art tinted the hacking purple (no purple icon variant exists, UNVERIFIED)
        const bool hacked = s->hacked > 0 && s->damage == 0 && s->ion <= 0;
        const char* state = s->damage > 0 && s->damage >= s->capacity ? "red1"
                          : s->damage > 0 ? "orange1"
                          : s->ion > 0 ? "blue1"
                          : hacked ? "grey1"
                          : s->power > 0 ? "green1" : "grey1";
        snprintf(name, sizeof name, "img/icons/s_%s_%s.png", data::systemName(s->id), state);
        const gfx::Texture* t = tc.get(name);
        if (!t) continue;
        plat::Sprite sp{float(cols_[c].x - kIconPad), float(kBaseY - kIcon - kIconPad), float(kIconTex), float(kIconTex),
                        0, 0, float(t->w), float(t->h), hacked ? rgba(207, 70, 253) : 0xFFFFFFFF};
        plat::drawSprites(t->handle, &sp, 1, false);
    }
    // Manning marker above each mannable system (img/systemUI/manning_*, art 13x24 at 0.5): an outline
    // while nobody sits at the console, a white head when someone does, a green head + star at skill
    // level 1 and a gold head + two stars at mastery (Piloting / Engines / Shields / Weapons skills).
    for (int c = 0; c < count_; ++c) {
        const game::SystemState* s = ship.system(cols_[c].id);
        if (!s || s->stationSlot < 0 || s->ion > 0) continue;
        int skill = -1;
        switch (s->id) {
            case data::SYS_PILOT: skill = game::SK_PILOT; break;
            case data::SYS_ENGINES: skill = game::SK_ENGINES; break;
            case data::SYS_SHIELDS: skill = game::SK_SHIELDS; break;
            case data::SYS_WEAPONS: skill = game::SK_WEAPONS; break;
            default: break;
        }
        const game::Crew* m = s->manned ? ship.manner(s->id) : nullptr;
        const int lvl = m && skill >= 0 ? m->skillLevel(skill) : 0;
        const char* art = !s->manned ? "img/systemUI/manning_outline.png"
                        : lvl >= 2 ? "img/systemUI/manning_yellow.png"
                        : lvl == 1 ? "img/systemUI/manning_green.png" : "img/systemUI/manning_white.png";
        const gfx::Texture* t = tc.get(art);
        if (!t) continue;
        const int top = kBaseY - kIcon + 2 - s->capacity * (kBarH + kBarGap);
        plat::Sprite sp{float(cols_[c].x + (kIcon - int(t->w)) / 2), float(top - int(t->h) - 1), float(t->w), float(t->h),
                        0, 0, float(t->w), float(t->h), 0xFFFFFFFFu};
        plat::drawSprites(t->handle, &sp, 1, false);
    }
    for (int c = 0; c < count_; ++c) {
        const game::SystemState* s = ship.system(cols_[c].id);
        if (!s || !hasButtonArt(s->id) || s->capacity <= 0) continue;
        drawButton(*s, cols_[c].x, kBaseY - kIcon + 2 - s->capacity * (kBarH + kBarGap), tc, qb,
                   s->id == data::SYS_TELEPORTER ? teleLit : 3);
    }
    qb.flush();
    // Ion lock above each ionized column, with the seconds until the system is clear.
    for (int c = 0; c < count_; ++c) {
        const game::SystemState* s = ship.system(cols_[c].id);
        if (!s || s->ion <= 0) continue;
        const int cx = cols_[c].x + kIcon / 2;
        const int cy = kBaseY - kIcon + 2 - s->capacity * (kBarH + kBarGap) - 10;
        drawIonBadge(tc, qb, cx, cy, s->ionTimer / kIonBarTime, true);
        if (!font) continue;
        char secs[8];
        snprintf(secs, sizeof secs, "%d", int(ceilf((s->ion - 1) * kIonBarTime + s->ionTimer)));
        const int w = font->measure(secs);
        qb.rect(cx - w / 2 - 2, cy - 19, w + 3, 10, rgba(0, 0, 0, 190));
        qb.flush();
        font->draw(float(cx - w / 2), font->inkCenterY(secs, float(cy - 14)), secs, rgba(140, 235, 240));
    }
}

}  // namespace ui
