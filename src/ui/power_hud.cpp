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
// Name keyword of each activated system in its img/systemUI art.
const char* artKeyword(data::SystemId id) {
    switch (id) {
        case data::SYS_CLOAKING: return "cloak";
        case data::SYS_TELEPORTER: return "telep";
        case data::SYS_HACKING: return "hack";
        case data::SYS_MIND: return "mind";
        case data::SYS_BATTERY: return "battery";
        default: return nullptr;
    }
}
bool has(const char* s, const char* sub) { return strstr(s, sub) != nullptr; }
// Lower-cased copy of a PAK name (art names mix cases).
std::string lower(const char* s) {
    std::string r(s);
    for (char& c : r) c = char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return r;
}
}  // namespace

void PowerHud::scanArt(const core::Pak& pak) {
    // Score every img/systemUI name containing the system keyword for each role; best score wins,
    // ties go to the shorter (plainer) name, then alphabetical (deterministic).
    enum { kOn, kOff, kCharging, kBar, kRoles };
    for (int id = 0; id < data::SYS_COUNT; ++id) {
        art_[id] = ButtonArt{};
        const char* kw = artKeyword(data::SystemId(id));
        if (!kw) continue;
        std::string best[kRoles];
        int bestScore[kRoles] = {0, 0, 0, 0};
        for (int i = 0; i < pak.count(); ++i) {
            const char* raw = pak.name(pak.entry(i));
            const std::string n = lower(raw);
            if (n.compare(0, 13, "img/systemui/") != 0 || !has(n.c_str(), kw) || !has(n.c_str(), ".png")) continue;
            const char* c = n.c_str();
            const bool charging = has(c, "charg"), bar = has(c, "bar"), select = has(c, "select") || has(c, "hover"),
                       on = has(c, "_on"), off = has(c, "_off"), button = has(c, "button");
            // the teleporter's "return" / "recall" button is not the send button
            const bool alt = has(c, "return") || has(c, "recall") || has(c, "back");
            int sc[kRoles] = {0, 0, 0, 0};
            if (!charging && !bar && !select && !alt) {
                if (on) sc[kOn] = 10 + button * 2 + has(c, "send");
                if (off) sc[kOff] = 10 + button * 2 + has(c, "send");
            }
            if (charging && !bar && !select && !alt) sc[kCharging] = 10 + on * 2 + button;
            if (bar && !select) sc[kBar] = 10 + charging * 2 + on;
            for (int r = 0; r < kRoles; ++r) {
                if (sc[r] <= 0) continue;
                if (sc[r] > bestScore[r] || (sc[r] == bestScore[r] && (n.size() < best[r].size() ||
                                                                        (n.size() == best[r].size() && raw < best[r])))) {
                    bestScore[r] = sc[r];
                    best[r] = raw;
                }
            }
        }
        art_[id] = ButtonArt{best[kOn], best[kOff], best[kCharging], best[kBar]};
        plat::log("sysart: %s on=%s off=%s charging=%s bar=%s", data::systemName(data::SystemId(id)),
                  best[kOn].empty() ? "-" : best[kOn].c_str(), best[kOff].empty() ? "-" : best[kOff].c_str(),
                  best[kCharging].empty() ? "-" : best[kCharging].c_str(), best[kBar].empty() ? "-" : best[kBar].c_str());
    }
}

// TODO(local, needs the game data): activation buttons are disabled until they are redone like the
// original. There the button works like the FTL jump button: the button art itself is the progress
// bar (fills with the charge, then shows ready), not a separate bar. Until then every activated
// system keeps the text readout beside the evade box (CLOAK / TELE / HACK / MIND / BATT).
bool PowerHud::hasButtonArt(data::SystemId id) const {
    (void)id;
    return false;
    // return id >= 0 && id < data::SYS_COUNT && !art_[id].on.empty();
}

// UNUSED for now (see the TODO at hasButtonArt). Activation button above an activated system's bars (centred on the column, scaled down to the
// column width, never up): the "off" art dimmed while charging with the "on" art revealed left to
// right by the charge; the full "on" art when ready (pulsing while the system runs). Beside the
// bars, like the artillery charge, a vertical charge bar fills bottom-up (the charging / bar art
// cropped, or plain quads): yellow charging, green ready, the active time draining in blue.
void PowerHud::drawButton(const game::SystemState& s, int x, int top, gfx::TextureCache& tc, gfx::QuadBatch& qb) const {
    const ButtonArt& a = art_[s.id];
    const gfx::Texture* on = a.on.empty() ? nullptr : tc.get(a.on.c_str());
    const bool powered = s.power > 0 || s.subsystem;
    const bool ready = powered && s.charge >= 1.0f && s.hacked <= 0 && s.active <= 0;
    const float frac = s.active > 0 ? 1.0f : s.charge < 0 ? 0.0f : s.charge > 1.0f ? 1.0f : s.charge;
    // Charge bar right of the power bars.
    {
        const int h = s.capacity * (kBarH + kBarGap);
        const int bx = x + (kIcon + kBarW) / 2 + 2, by = kBaseY - kIcon + 2 - h;
        qb.rect(bx - 1, by - 1, 4, h + 2, rgba(0, 0, 0, 200));
        const int fh = int(float(h) * frac + 0.5f);
        const uint32_t col = s.active > 0 ? rgba(90, 170, 255) : ready ? rgba(110, 230, 90)
                           : powered ? rgba(240, 200, 60) : rgba(90, 95, 100);
        const gfx::Texture* bt = !a.bar.empty() ? tc.get(a.bar.c_str()) : nullptr;
        if (bt && fh > 0) {  // bar art squeezed into the 2 px slot, cropped from the bottom
            qb.flush();
            const float v0 = float(bt->h) * (1.0f - float(fh) / float(h));
            plat::Sprite sp{float(bx), float(by + h - fh), 2, float(fh), 0, v0, float(bt->w), float(bt->h), 0xFFFFFFFFu};
            plat::drawSprites(bt->handle, &sp, 1, true);
        } else {
            qb.rect(bx, by + h - fh, 2, fh, col);
        }
    }
    if (!on) return;
    const gfx::Texture* off = a.off.empty() ? nullptr : tc.get(a.off.c_str());
    const gfx::Texture* chg = a.charging.empty() ? nullptr : tc.get(a.charging.c_str());
    const float maxW = float(colW_ + 2);
    const float sc = float(on->w) > maxW ? maxW / float(on->w) : 1.0f;
    const float w = floorf(float(on->w) * sc), h = floorf(float(on->h) * sc);
    const float dx = floorf(float(x + kIcon / 2) - w / 2), dy = float(top) - h - 1;
    qb.flush();
    if (ready || s.active > 0) {
        uint32_t tint = 0xFFFFFFFFu;
        if (s.active > 0) {  // running: gentle pulse (premultiplied grey)
            const int v = 170 + int(85.0f * (0.5f + 0.5f * sinf(s.active * 6.0f)));
            tint = rgba(v, v, v);
        }
        plat::Sprite sp{dx, dy, w, h, 0, 0, float(on->w), float(on->h), tint};
        plat::drawSprites(on->handle, &sp, 1, sc < 1.0f);
        return;
    }
    const gfx::Texture* base = chg ? chg : off;
    if (base) {
        plat::Sprite sp{dx, dy, w, h, 0, 0, float(base->w), float(base->h), base == off ? 0xFFB0B0B0u : 0xFFFFFFFFu};
        plat::drawSprites(base->handle, &sp, 1, sc < 1.0f);
    } else {  // only the "on" art: a dark copy as the empty state
        plat::Sprite sp{dx, dy, w, h, 0, 0, float(on->w), float(on->h), rgba(70, 70, 70)};
        plat::drawSprites(on->handle, &sp, 1, sc < 1.0f);
    }
    if (powered && frac > 0) {  // the ready art revealed left to right by the charge
        const float fw = floorf(w * frac);
        plat::Sprite sp{dx, dy, fw, h, 0, 0, float(on->w) * frac, float(on->h), rgba(150, 150, 150)};
        plat::drawSprites(on->handle, &sp, 1, sc < 1.0f);
    }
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
    // TODO(local, needs the game data): activation buttons, disabled (see hasButtonArt). The
    // original button is like the jump button, its art itself filling as the progress bar; drawButton
    // below is a first guess (button above the bars + a separate charge bar) and needs redoing with
    // the real img/systemUI art (names: "sysart:" log lines from scanArt).
    // for (int c = 0; c < count_; ++c) {
    //     const game::SystemState* s = ship.system(cols_[c].id);
    //     if (!s || !artKeyword(s->id) || s->capacity <= 0) continue;
    //     drawButton(*s, cols_[c].x, kBaseY - kIcon + 2 - s->capacity * (kBarH + kBarGap), tc, qb);
    // }
    // qb.flush();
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
