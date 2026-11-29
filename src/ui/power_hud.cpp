#include "ui/power_hud.h"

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
constexpr int kRightEdge = 266;  // the weapon bar starts at 268
}  // namespace

void PowerHud::layout(const game::Ship& ship) {
    count_ = 0;
    int x = kReactorX + 16;
    // Many systems: columns move closer (icons stay 1:1) so the last one clears the weapon bar.
    const int n = int(ship.systems().size());
    int colW = kColW;
    if (n > 1 && x + (n - 1) * colW + 6 + kIcon > kRightEdge) colW = (kRightEdge - x - 6 - kIcon) / (n - 1);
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

void PowerHud::draw(const game::Ship& ship, gfx::TextureCache& tc, gfx::QuadBatch& qb, int hoverSys) const {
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
            qb.rect(x - 2, kBaseY - h - 2, kIcon + 4, h + 4, rgba(200, 80, 255, s->hacked > 0 ? 110 : 45));
        }
        for (int b = 0; b < s->capacity; ++b) {
            int y = kBaseY - kIcon - 2 - (b + 1) * (kBarH + kBarGap);
            // top bars: damaged (red), then ionized (blue outline); below: powered / unpowered.
            uint32_t col = b >= s->capacity - s->damage ? dmg
                         : b >= s->capacity - s->damage - s->ion ? rgba(70, 120, 255)
                         : b < s->power ? (s->subsystem ? sub : on) : off;
            int bx = x + (kIcon - kBarW) / 2;
            qb.rect(bx - 1, y - 1, kBarW + 2, kBarH + 2, rim);
            qb.rect(bx, y, kBarW, kBarH, col);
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
        // red = destroyed (no working bar), orange = damaged, blue = ionized, green = powered, grey = off
        const char* state = s->damage > 0 && s->damage >= s->capacity ? "red1"
                          : s->damage > 0 ? "orange1"
                          : s->ion > 0 ? "blue1"
                          : s->power > 0 ? "green1" : "grey1";
        snprintf(name, sizeof name, "img/icons/s_%s_%s.png", data::systemName(s->id), state);
        const gfx::Texture* t = tc.get(name);
        if (!t) continue;
        plat::Sprite sp{float(cols_[c].x - kIconPad), float(kBaseY - kIcon - kIconPad), float(kIconTex), float(kIconTex),
                        0, 0, float(t->w), float(t->h), 0xFFFFFFFF};
        plat::drawSprites(t->handle, &sp, 1, false);
    }
}

}  // namespace ui
