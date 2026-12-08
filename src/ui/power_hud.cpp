#include "ui/power_hud.h"

#include <math.h>
#include <stdio.h>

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
    const int end = n > 0 ? x + (n - 1) * colW + 6 + kIcon : x;
    if (ftlBeside_) {  // centred in the gap, bottom on the icons' baseline
        ftlX_ = end + (kWeaponX - end - kFtlW) / 2;
        ftlY_ = kBaseY - kFtlH;  // the pilot / engines pull-out and CHARGING sit above the button
    } else {  // above the weapon bar's labels, left of the enemy panel (x 300); the R-held drone
              // bar covers it while shown
        ftlX_ = 300 - 4 - kFtlW;
        ftlY_ = 222 - 12 - kFtlH;
    }
    // Main systems first, then subsystems after a gap (like PC).
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1) x += 6;
        for (const game::SystemState& s : ship.systems()) {
            if (s.subsystem != (pass == 1)) continue;
            cols_[count_++] = Col{s.id, x};
            x += colW;
        }
    }
    top_ = kBaseY - kIcon - 12 * (kBarH + kBarGap);
}

void PowerHud::addTargets(TargetSet& ts) const {
    for (int i = 0; i < count_; ++i) {
        Target t;
        t.kind = TargetKind::System;
        t.id = cols_[i].id;
        t.sysId = cols_[i].id;
        t.x = float(cols_[i].x - 1);
        t.y = float(top_);
        t.w = float(kColW - 1);
        t.h = float(kBaseY - top_);
        t.priority = 3;
        ts.add(t);
    }
}

void PowerHud::draw(const game::Ship& ship, gfx::TextureCache& tc, gfx::QuadBatch& qb, const gfx::Font* font,
                    int hoverSys) const {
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
            int h = kIcon + 4 + s->capacity * (kBarH + kBarGap);
            qb.rect(x - 2, kBaseY - h - 2, kIcon + 4, h + 4, rgba(120, 200, 255, 70));
        }
        if (s->hacked > 0 || s->hackAttached) {
            int h = kIcon + 4 + s->capacity * (kBarH + kBarGap);
            qb.rect(x - 2, kBaseY - h - 2, kIcon + 4, h + 4, rgba(200, 80, 255, s->hacked > 0 ? 80 : 45));
        }
        for (int b = 0; b < s->capacity; ++b) {
            int y = kBaseY - kIcon - 2 - (b + 1) * (kBarH + kBarGap);
            // top bars: damaged (red), then ionized (blue outline); below: powered / unpowered.
            // Top bars: damaged (red), then ionized and event-limited (cyan, crossed out). A hacked
            // system's powered bars turn the hacking purple during a pulse (UNVERIFIED shade,
            // docs/mechanics/hacking.md). Zoltan bars (yellow) sit on top of the reactor bars.
            const int lost = s->capacity - s->damage - s->ion - s->usable();  // event limit
            const bool disabled = b >= s->capacity - s->damage - s->ion - lost && b < s->capacity - s->damage;
            const bool hackedOn = s->hacked > 0 && b < s->power && !disabled;
            const bool zol = !s->subsystem && b < s->power && b >= s->power - s->zoltan;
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
        }
        if (s->id == data::SYS_ARTILLERY && !ship.artillery().empty()) {  // gun charge, right of the bars
            const float f = ship.artillery()[0].chargeFrac();
            const int h = kIcon + 4 + s->capacity * (kBarH + kBarGap) - kIcon - 4;
            const int bx = x + (kIcon + kBarW) / 2 + 2, by = kBaseY - kIcon - 2 - h;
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
        const int top = kBaseY - kIcon - 2 - s->capacity * (kBarH + kBarGap);
        plat::Sprite sp{float(cols_[c].x + (kIcon - int(t->w)) / 2), float(top - int(t->h) - 1), float(t->w), float(t->h),
                        0, 0, float(t->w), float(t->h), 0xFFFFFFFFu};
        plat::drawSprites(t->handle, &sp, 1, false);
    }
    // Ion lock above each ionized column, with the seconds until the system is clear.
    for (int c = 0; c < count_; ++c) {
        const game::SystemState* s = ship.system(cols_[c].id);
        if (!s || s->ion <= 0) continue;
        const int cx = cols_[c].x + kIcon / 2;
        const int cy = kBaseY - kIcon - 2 - s->capacity * (kBarH + kBarGap) - 10;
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
