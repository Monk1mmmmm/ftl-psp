#include "ui/hangar.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "data/achievements.h"
#include "data/blueprints.h"
#include "data/text_db.h"
#include "game/profile.h"
#include "game/ship_state.h"
#include "game/ship_view.h"
#include "gfx/texture_cache.h"
#include "ui/power_hud.h"
#include "ui/settings.h"

namespace ui {

using namespace col;

namespace {

// Rename keyboard (desktop; the PSP uses the system keyboard): 5 rows x 13 keys.
const char* const kKeys[5] = {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789-' "};
constexpr int kKeyCols = 13, kKeyRows = 5, kCrewNameMax = 14, kShipNameMax = 20;
// The hangar's own texture cache: preview ship + art. Trimmed when the ship changes.
constexpr uint32_t kTexBudget = 3u << 20;

// Layout (screen px). Left column, right column, ship preview, bottom panels.
constexpr int kLX = 4, kLW = 110;
constexpr int kRX = 342, kRW = 134;  // right column (wide enough for the ship descriptions)
constexpr int kPX0 = 118, kPX1 = 338, kPY0 = 22, kPY1 = 160;  // ship preview area
constexpr int kSysY = 186;                                     // system icons (top), bars above
constexpr int kBY = 201, kBH = 57;                             // bottom panels
// Crew is a compact 2x2 grid (names in the tooltip), the rest of the row goes to the item panels.
constexpr int kCrewX = 4, kCrewW = 56, kWeapX = 64, kWeapW = 180, kDroneX = 248, kDroneW = 100, kAugX = 352,
              kAugW = 124;

void outline(gfx::QuadBatch& q, int x, int y, int w, int h, uint32_t c) {
    q.rect(x, y, w, 1, c);
    q.rect(x, y + h - 1, w, 1, c);
    q.rect(x, y + 1, 1, h - 2, c);
    q.rect(x + w - 1, y + 1, 1, h - 2, c);
}

uint64_t xorshift(uint64_t& s) {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return s;
}

}  // namespace

std::string shipClassName(const data::TextDb& text, const data::Blueprints& bps, const std::string& bp) {
    const data::ShipBlueprint* sb = bps.ship(bp.c_str());
    if (!sb) return bp;
    return !sb->classId.empty() ? text.get(sb->classId.c_str()) : sb->classText;
}

std::string shipUnlockHint(const data::TextDb& text, const data::Blueprints& bps, const game::Profile& profile,
                           const data::AchievementDb* achievements, int fam, int layout) {
    const game::ShipFamily& f = game::Profile::family(fam);
    char id[96];
    if (layout == 0) snprintf(id, sizeof id, "ship_%s_unlock", f.base);
    else snprintf(id, sizeof id, "ship_PLAYER_SHIP_%s_%d_unlock", f.alias, layout + 1);
    std::string h = text.has(id) ? text.get(id) : "";
    if (layout == 0 && f.quest >= 0 && h.empty()) h = tl("Complete this ship's quest.");
    // Flagship win with the previous ship of the chain (alt unlock, the game's "Alt Unlock: \1" line).
    for (int i = 0; i < game::Profile::familyCount() && layout == 0; ++i)
        if (game::Profile::family(i).winUnlocks == fam) {
            char altBuf[192];
            snprintf(altBuf, sizeof altBuf, tl("Defeat the Flagship with any layout of the %s."),
                     shipClassName(text, bps, game::Profile::family(i).base).c_str());
            std::string alt = altBuf;
            std::string pre = text.has("alt_unlock") ? text.get("alt_unlock") : "Alt Unlock: \\1";
            const size_t k = pre.find("\\1");
            if (k != std::string::npos) pre.replace(k, 2, alt);
            else pre += " " + alt;
            h += (h.empty() ? "" : " ") + pre;
        }
    // Progress, so the player sees how far along the unlock is.
    if (layout == 1 && achievements) {  // Type B: 2 of the ship's 3 achievements
        int got = 0, total = 0;
        std::string missing;
        for (const data::AchievementDef& d : achievements->all()) {
            if (d.ship.empty() || game::Profile::familyOf(d.ship) != fam) continue;
            ++total;
            if (profile.hasAchievement(d.id)) ++got;
            else missing += (missing.empty() ? "" : ", ") + d.name;
        }
        if (total > 0) {
            char p[192];
            snprintf(p, sizeof p, tl(" (%d/%d done)"), got, total);
            h += p;
            if (!missing.empty()) h += tl(" To do: ") + missing + ".";
        }
    } else if (layout == 2) {  // Type C needs Type B first
        if (!profile.unlocked(game::Profile::blueprint(fam, 1))) h += tl(" (Type B is still locked.)");
    } else if (layout == 0 && std::string(f.base) == "PLAYER_SHIP_ANAEROBIC") {  // Lanius: 4 other ships
        int n = 0;
        for (int i = 1; i < game::Profile::familyCount(); ++i)
            if (std::string(game::Profile::family(i).base) != "PLAYER_SHIP_ANAEROBIC" &&
                profile.unlocked(game::Profile::blueprint(i, 0)))
                ++n;
        char p[192];
        snprintf(p, sizeof p, tl(" (%d/4 unlocked)"), n > 4 ? 4 : n);
        h += p;
    }
    return h;
}

// ---------------------------------------------------------------------------

void Hangar::open(const std::string& bp) {
    if (!pak || !bps || !anims || !text || !profile || !skin.ok()) return;
    close();
    tc_ = new gfx::TextureCache(*pak);
    view_ = new game::ShipView();
    sim_ = new game::Ship();
    skin.tc = tc_;
    open_ = true;
    grid_ = false;
    renameTarget_ = -2;
    osk_ = false;
    hideRooms_ = false;
    focus_ = wStart;
    rng_ = plat::timeUs() * 2654435761u + 7;
    if (rng_ == 0) rng_ = 7;
    nameSeed_ = xorshift(rng_);
    int f = game::Profile::familyOf(bp), l = f >= 0 ? game::Profile::layoutOf(bp) : 0;
    if (f < 0 || !exists(f, l)) f = l = 0;
    select(f, l);
    plat::log("hangar: open %s, free %u KB", bp_.c_str(), unsigned(plat::freeMemBytes() / 1024));
}

void Hangar::close() {
    delete sim_;
    delete view_;
    if (tc_) tc_->clear();
    delete tc_;
    sim_ = nullptr;
    view_ = nullptr;
    tc_ = nullptr;
    open_ = false;
    previewOk_ = false;
}

bool Hangar::exists(int fam, int layout) const {
    if (fam < 0 || fam >= game::Profile::familyCount() || layout < 0 || layout >= game::Profile::family(fam).layouts)
        return false;
    return bps->ship(game::Profile::blueprint(fam, layout).c_str()) != nullptr;
}

bool Hangar::unlocked(int fam, int layout) const {
    return exists(fam, layout) && profile->unlocked(game::Profile::blueprint(fam, layout));
}

bool Hangar::aeBlocked(int fam, int layout) const {
    return settings && !settings->advanced && exists(fam, layout) &&
           bps->isAdvancedOnly(game::Profile::blueprint(fam, layout).c_str());
}

void Hangar::select(int fam, int layout) {
    if (!exists(fam, layout)) return;
    fam_ = fam;
    layout_ = layout;
    bp_ = game::Profile::blueprint(fam, layout);
    loadPreview();
}

void Hangar::loadPreview() {
    const data::ShipBlueprint* bp = bps->ship(bp_.c_str());
    previewOk_ = false;
    crewNames_.clear();
    if (!bp || !tc_) return;
    tc_->trim(kTexBudget);  // the old ship's art goes first (least recently used)
    sim_->setSide(0);
    sim_->seedNames(nameSeed_);
    previewOk_ = view_->load(*pak, *anims, *bps, *bp, *tc_) && sim_->init(*bp, view_->layout(), bps);
    if (previewOk_) view_->syncWeapons(*sim_);
    for (int i = 0; previewOk_ && i < sim_->crewCount(); ++i) crewNames_.push_back(sim_->crew(i).name);
    defaultName_ = !bp->nameId.empty() ? text->get(bp->nameId.c_str()) : bp->nameText;
    if (defaultName_.empty()) defaultName_ = shipClassName(*text, *bps, bp_);
    shipName_ = defaultName_;
    // Fit the ship into the preview area (world scale 0.375 = the combat size, smaller if needed).
    viewScale_ = 0.375f;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (previewOk_) view_->bounds(x0, y0, x1, y1);
    const float bw = x1 - x0, bh = y1 - y0;
    if (bw > 1 && bh > 1) {
        const float fx = float(kPX1 - kPX0) / bw, fy = float(kPY1 - kPY0) / bh;
        if (fx < viewScale_) viewScale_ = fx;
        if (fy < viewScale_) viewScale_ = fy;
    }
    viewOx_ = floorf(float(kPX0 + kPX1) / 2 - (x0 + x1) / 2 * viewScale_);
    viewOy_ = floorf(float(kPY0 + kPY1) / 2 - (y0 + y1) / 2 * viewScale_);
    plat::log("hangar: %s (%s), cache %u KB, free %u KB", bp_.c_str(), previewOk_ ? "ok" : "FAILED",
              unsigned(tc_->bytes() / 1024), unsigned(plat::freeMemBytes() / 1024));
}

std::string Hangar::tx(const char* id, const char* fallback) const {
    return text && text->has(id) ? std::string(text->get(id)) : std::string(fallback);
}

std::string Hangar::fit(const gfx::Font& f, const std::string& s, int w) const {
    if (f.measure(s.c_str()) <= w) return s;
    std::string t = s;
    while (!t.empty() && f.measure((t + "..").c_str()) > w) gfx::utf8PopBack(t);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t + "..";
}

// ---------------------------------------------------------------------------
// Input

void Hangar::layoutWidgets() {
    for (Rect& r : r_) r.on = false;
    auto set = [&](int w, int x, int y, int ww, int hh) { r_[w] = Rect{x, y, ww, hh, true}; };
    set(wRename, kLX, 3, 50, 16);
    set(wPrev, kLX + 4, 39, 18, 16);
    set(wList, kLX + 24, 39, 62, 16);
    set(wNext, kLX + 88, 39, 18, 16);
    set(wRandom, kLX + 4, 59, kLW - 8, 16);
    for (int l = 0; l < 3; ++l) set(wLayA + l, kLX + 4 + l * 34, 101, 32, 18);
    set(wHide, kLX, 127, kLW, 16);
    const std::vector<const data::AchievementDef*> ach =
        achievements ? achievements->forShip(game::Profile::family(fam_).base) : std::vector<const data::AchievementDef*>();
    for (int i = 0; i < 3 && i < int(ach.size()); ++i) set(wAch0 + i, kLX + 7 + i * 25, 171, 22, 22);
    set(wTrophy, kLX + 86, 174, 16, 16);
    // EASY / NORMAL / HARD: widths by label, together the column width.
    {
        static const char* const kFb[3] = {"EASY", "NORMAL", "HARD"};
        int lw[3], sum = 0;
        for (int d = 0; d < 3; ++d) sum += lw[d] = skin.head->measure(kFb[d]) + 10;
        int x = kRX;
        for (int d = 0; d < 3; ++d) {
            const int w = d == 2 ? kRX + kRW - x : lw[d] * (kRW - 4) / (sum > 0 ? sum : 1);
            set(wEasy + d, x, 3, w, 16);
            x += w + 2;
        }
    }
    set(wStart, kRX, 23, kRW, 30);
    set(wAeOff, kRX + 4, 69, kRW / 2 - 5, 15);
    set(wAeOn, kRX + kRW / 2 + 1, 69, kRW / 2 - 5, 15);
    if (!previewOk_) return;
    const int cy = kBY + 13, ch = kBH - 16;
    const int nc = sim_->crewCount() < 8 ? sim_->crewCount() : 8;
    if (nc > 0) {
        const int cols = nc > 4 ? (nc + 1) / 2 : 2, cw = (kCrewW - 8 + 2) / cols, rh = (ch + 1) / 2;
        for (int i = 0; i < nc; ++i) set(wCrew0 + i, kCrewX + 4 + (i % cols) * cw, cy + (i / cols) * rh, cw - 2, rh - 1);
    }
    const data::ShipBlueprint* bp = bps->ship(bp_.c_str());
    if (sim_->system(data::SYS_WEAPONS)) {  // 2 x 2 cells (3 slots: the last row has one)
        int slots = bp ? bp->weaponSlots : 4;
        if (slots > 4) slots = 4;
        if (slots < 1) slots = 1;
        const int sw = (kWeapW - 10) / 2, sh = (ch - 1) / 2;
        for (int i = 0; i < slots; ++i) set(wWeap0 + i, kWeapX + 4 + (i % 2) * (sw + 2), cy + (i / 2) * (sh + 1), sw, sh);
    }
    if (sim_->system(data::SYS_DRONES)) {  // one row each
        int slots = bp ? bp->droneSlots : 2;
        if (slots > 3) slots = 3;
        if (slots < 1) slots = 1;
        for (int i = 0; i < slots; ++i) set(wDrone0 + i, kDroneX + 4, cy + i * 14, kDroneW - 8, 13);
    }
    for (int i = 0; i < 3; ++i) set(wAug0 + i, kAugX + 4, cy + i * 14, kAugW - 8, 13);
}

void Hangar::move(int dx, int dy) {
    const Rect& a = r_[focus_];
    const int ax = a.x + a.w / 2, ay = a.y + a.h / 2;
    int best = -1, bestScore = 1 << 30;
    for (int i = 0; i < kWidgets; ++i) {
        const Rect& b = r_[i];
        if (!b.on || i == focus_) continue;
        const int bx = b.x + b.w / 2, by = b.y + b.h / 2;
        const int primary = dx ? (bx - ax) * dx : (by - ay) * dy;
        // The target's centre must lie past the focused widget's edge in that direction: a wide
        // widget below (START under NORMAL) is not "to the right" just because its centre is.
        const int past = dx > 0 ? bx - (a.x + a.w) : dx < 0 ? a.x - bx : dy > 0 ? by - (a.y + a.h) : a.y - by;
        if (primary <= 0 || past < 0) continue;
        // Perpendicular gap between the two rects (0 when they overlap on that axis).
        int gap = 0;
        if (dx) gap = b.y > a.y + a.h ? b.y - (a.y + a.h) : a.y > b.y + b.h ? a.y - (b.y + b.h) : 0;
        else gap = b.x > a.x + a.w ? b.x - (a.x + a.w) : a.x > b.x + b.w ? a.x - (b.x + b.w) : 0;
        const int score = primary + gap * 4;
        if (score < bestScore) {
            bestScore = score;
            best = i;
        }
    }
    if (best >= 0) {
        focus_ = best;
        sound = "hoverBeep";
    }
}

void Hangar::cycle(int dir) {
    // Next / previous ship with a playable layout (locked ships, and AE ships with AE content off, are
    // only reachable from the LIST); lands on its first playable layout.
    const int n = game::Profile::familyCount();
    int f = fam_;
    for (int k = 0; k < n - 1; ++k) {
        f = (f + dir + n) % n;
        for (int l = 0; l < 3; ++l)
            if (playable(f, l)) {
                select(f, l);
                sound = "hoverBeep";
                return;
            }
    }
    sound = "powerUpFail";  // no other unlocked ship
}

void Hangar::randomShip() {
    int opts[32], n = 0;
    for (int f = 0; f < game::Profile::familyCount(); ++f)
        for (int l = 0; l < 3 && n < 32; ++l)
            if (playable(f, l)) opts[n++] = f * 4 + l;
    if (n == 0) return;
    int pick = opts[xorshift(rng_) % uint64_t(n)];
    if (n > 1 && pick == fam_ * 4 + layout_) pick = opts[(xorshift(rng_) % uint64_t(n - 1) + 1 + 0) % uint64_t(n)];
    select(pick / 4, pick % 4);
}

void Hangar::activate(int w) {
    switch (w) {
        case wRename: startRename(-1); break;
        case wPrev: cycle(-1); break;
        case wNext: cycle(1); break;
        case wList:
            grid_ = true;
            gridType_ = layout_;
            gridSel_ = fam_;
            sound = "hoverBeep";
            break;
        case wRandom: randomShip(); sound = "hoverBeep"; break;
        case wLayA:
        case wLayB:
        case wLayC:
            if (exists(fam_, w - wLayA)) {
                select(fam_, w - wLayA);
                sound = "hoverBeep";
            }
            break;
        case wHide: hideRooms_ = !hideRooms_; sound = "hoverBeep"; break;
        case wEasy:
        case wNormal:
        case wHard:
            if (settings) {
                settings->difficulty = w - wEasy;
                settings->save();
            }
            sound = "hoverBeep";
            break;
        case wAeOff:
        case wAeOn:
            if (settings) {
                settings->advanced = w == wAeOn;
                settings->save();
            }
            sound = "hoverBeep";
            break;
        default:
            if (w >= wCrew0 && w < wCrew0 + 8) startRename(w - wCrew0);
            break;
    }
}

void Hangar::startRename(int target) {
    if (target >= int(crewNames_.size())) return;
    renameTarget_ = target;
    nameBuf_ = target < 0 ? shipName_ : crewNames_[size_t(target)];
    keyX_ = keyY_ = 0;
    const int maxChars = target < 0 ? kShipNameMax : kCrewNameMax;
    osk_ = plat::textInputStart(target < 0 ? "Ship name" : "Crew name", nameBuf_.c_str(), maxChars);
    sound = "hoverBeep";
}

void Hangar::finishRename(const std::string& s) {
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    if (a != std::string::npos) {  // an empty name keeps the old one
        const std::string t = s.substr(a, b - a + 1);
        if (renameTarget_ < 0) shipName_ = t.substr(0, kShipNameMax);
        else if (renameTarget_ < int(crewNames_.size())) crewNames_[size_t(renameTarget_)] = t.substr(0, kCrewNameMax);
    }
    renameTarget_ = -2;
}

void Hangar::updateKeyboard(const plat::InputState& in) {
    using namespace plat;
    if (osk_) {
        const SaveStatus st = textInputStatus();
        if (st == SaveStatus::Busy) return;
        osk_ = false;
        if (st == SaveStatus::Done) finishRename(textInputResult() ? textInputResult() : "");
        else renameTarget_ = -2;
        return;
    }
    const int maxChars = renameTarget_ < 0 ? kShipNameMax : kCrewNameMax;
    if (in.pressed & BTN_LEFT) keyX_ = (keyX_ + kKeyCols - 1) % kKeyCols;
    if (in.pressed & BTN_RIGHT) keyX_ = (keyX_ + 1) % kKeyCols;
    if (in.pressed & BTN_UP) keyY_ = (keyY_ + kKeyRows - 1) % kKeyRows;
    if (in.pressed & BTN_DOWN) keyY_ = (keyY_ + 1) % kKeyRows;
    if ((in.pressed & BTN_CROSS) && int(nameBuf_.size()) < maxChars) nameBuf_ += kKeys[keyY_][keyX_];
    if ((in.pressed & BTN_SQUARE) && !nameBuf_.empty()) nameBuf_.pop_back();
    if (in.pressed & BTN_CIRCLE) renameTarget_ = -2;  // cancel
    else if (in.pressed & (BTN_START | BTN_TRIANGLE)) finishRename(nameBuf_);
}

void Hangar::updateGrid(const plat::InputState& in) {
    using namespace plat;
    const int n = game::Profile::familyCount(), cols = 5;
    int s = gridSel_;
    if (in.pressed & BTN_LEFT) s = s % cols == 0 ? s + cols - 1 : s - 1;
    if (in.pressed & BTN_RIGHT) s = s % cols == cols - 1 ? s - cols + 1 : s + 1;
    if (in.pressed & (BTN_UP | BTN_DOWN)) s = (s + cols) % (2 * cols);
    if (s >= n) s = gridSel_;
    if (s != gridSel_) sound = "hoverBeep";
    gridSel_ = s;
    if (in.pressed & BTN_L) gridType_ = (gridType_ + 2) % 3;
    if (in.pressed & BTN_R) gridType_ = (gridType_ + 1) % 3;
    if (in.pressed & (BTN_L | BTN_R)) sound = "hoverBeep";
    if (in.pressed & BTN_CIRCLE) {
        grid_ = false;
        return;
    }
    if (in.pressed & (BTN_CROSS | BTN_START)) {
        if (!exists(gridSel_, gridType_)) {
            sound = "powerUpFail";
            return;
        }
        select(gridSel_, gridType_);
        grid_ = false;
        sound = "hoverBeep";
    }
}

Hangar::Result Hangar::update(const plat::InputState& in) {
    using namespace plat;
    if (!open_) return Result::None;
    blink_ += 1.0f / 60.0f;
    if (blink_ > 1000) blink_ = 0;
    if (renameTarget_ != -2) {
        updateKeyboard(in);
        return Result::None;
    }
    if (grid_) {
        updateGrid(in);
        return Result::None;
    }
    layoutWidgets();
    if (!r_[focus_].on) focus_ = wStart;
    if (in.pressed & BTN_CIRCLE) return Result::Back;
    if (in.pressed & BTN_UP) move(0, -1);
    else if (in.pressed & BTN_DOWN) move(0, 1);
    else if (in.pressed & BTN_LEFT) move(-1, 0);
    else if (in.pressed & BTN_RIGHT) move(1, 0);
    if (in.pressed & BTN_L) cycle(-1);
    if (in.pressed & BTN_R) cycle(1);
    if (in.pressed & BTN_TRIANGLE) activate(wList);
    if (in.pressed & BTN_SQUARE) activate(wHide);
    const bool start = (in.pressed & BTN_START) || ((in.pressed & BTN_CROSS) && focus_ == wStart);
    if (start) {
        if (playable(fam_, layout_) && previewOk_) {
            sound = "hoverBeep";
            return Result::Start;
        }
        sound = "powerUpFail";
        return Result::None;
    }
    if (in.pressed & BTN_CROSS) activate(focus_);
    return Result::None;
}

// ---------------------------------------------------------------------------
// Drawing

// Wrapped text with our own line spacing (the fonts' line boxes are 19 px, too loose here):
// line i has its ink centred at y + i * lh + lh / 2. Returns the lines drawn.
int Hangar::lines(const gfx::Font& f, int x, int y, int w, const std::string& s, uint32_t c, int maxLines, int lh) const {
    if (s.empty() || maxLines <= 0) return 0;
    const int n = f.drawWrapped(0, 0, w, s.c_str(), 0, 0, 1 << 20, true);
    const int shown = n < maxLines ? n : maxLines;
    const int skip = autoPageSkip(s, n, shown);  // text that does not fit pages through
    for (int i = 0; i < shown && skip + i < n; ++i)
        f.drawWrapped(float(x), f.inkCenterY("Ax", float(y + i * lh) + float(lh) / 2), w, s.c_str(), c, skip + i, 1);
    return shown;
}

// Pale frame with its title on the top strip and a dark panel inside (the customizeUI boxes).
void Hangar::drawFrame(int x, int y, int w, int h, const char* title) const {
    skin.window(x, y, w, h);
    if (title && *title) {
        const gfx::Font& f = skin.head->measure(title) > w - 8 && skin.small ? *skin.small : *skin.head;
        const std::string t = fit(f, title, w - 8);
        f.draw(float(x + 4), f.inkCenterY(t.c_str(), float(y) + 7.0f), t.c_str(), kHeadText);
    }
    skin.panel(x + 3, y + 13, w - 6, h - 16);
}

// Button: state from enabled / chosen; the focus is a yellow outline around it (chosen = yellow plate).
// The label uses the HL2 font, or a smaller one / shortened when it does not fit.
void Hangar::choice(const Rect& r, const char* label, bool chosen, bool enabled, bool focus, const gfx::Font* f) const {
    gfx::QuadBatch& q = *skin.qb;
    const int state = !enabled ? 2 : chosen ? 1 : 0;
    skin.button(r.x, r.y, r.w, r.h, "", state);
    if (!f) f = skin.head;
    if (f->measure(label) > r.w - 6 && skin.small) f = skin.small;  // long translations: more of the word shows
    const std::string l = fit(*f, label, r.w - 6);
    const uint32_t c = state == 2 ? rgba(150, 155, 155) : state == 1 ? rgba(70, 50, 10) : kHeadText;
    f->draw(float(r.x + (r.w - f->measure(l.c_str())) / 2), f->inkCenterY(l.c_str(), float(r.y) + float(r.h) / 2), l.c_str(), c);
    if (focus) {
        const bool on = fmodf(blink_, 0.8f) < 0.55f;
        outline(q, r.x - 2, r.y - 2, r.w + 4, r.h + 4, on ? kSel : rgba(160, 130, 40));
        q.flush();
    }
}

void Hangar::icon(const ItemCard& c, int x, int y, int w, int h) const {
    // Upright as in the original hangar's weapon slots; cropped to the visible art and centred.
    skin.itemIcon(c.icon.c_str(), c.srcX, c.srcY, c.srcW, c.srcH, float(x), float(y), float(w), float(h), false, 1.0f);
}

void Hangar::drawPreview() {
    if (!previewOk_) return;
    gfx::QuadBatch& q = *skin.qb;
    game::View v;
    v.scale = viewScale_;
    v.ox = viewOx_;
    v.oy = viewOy_;
    const bool open = playable(fam_, layout_);
    const data::ShipBlueprint* bp = bps->ship(bp_.c_str());
    if (hideRooms_ || !open) {  // the hull alone (locked ships, AE ships with AE off: a dark silhouette)
        char p[192];
        snprintf(p, sizeof p, "img/ship/%s_base.png", bp ? bp->img.c_str() : "");
        if (const gfx::Texture* t = tc_->get(p)) {
            float x0, y0, x1, y1;
            view_->bounds(x0, y0, x1, y1);
            q.flush();
            plat::Sprite sp{floorf(v.sx(x0)), floorf(v.sy(y0)), floorf((x1 - x0) * v.scale), floorf((y1 - y0) * v.scale), 0, 0,
                            float(t->w), float(t->h), open ? 0xFFFFFFFFu : rgba(40, 40, 46)};
            plat::drawSprites(t->handle, &sp, 1, true);
        }
    } else {
        view_->draw(v, q, *sim_);
        q.flush();
    }
    if (!open) {  // unlock hint over the ship (AE ships with AE content off: the game's AE warning)
        const bool ae = unlocked(fam_, layout_);
        std::string h = ae ? tx("hangar_advanced_warning", "ENABLE ADVANCED EDITION CONTENT TO ACCESS")
                           : shipUnlockHint(*text, *bps, *profile, achievements, fam_, layout_);
        for (size_t k; (k = h.find("\\n")) != std::string::npos;) h.replace(k, 2, " ");
        for (char& c : h) if (c == '\n') c = ' ';
        const gfx::Font& f = *skin.small;
        const int w = kPX1 - kPX0 - 16, lh = 10;
        int n = f.drawWrapped(0, 0, w - 10, h.c_str(), 0, 0, 1 << 20, true);
        if (n > 6) n = 6;
        const int bh = 18 + n * lh + 4;
        const int by = (kPY0 + kPY1) / 2 - bh / 2;
        q.rect(kPX0 + 8, by, w, bh, rgba(0, 0, 0, 215));
        outline(q, kPX0 + 8, by, w, bh, rgba(150, 150, 150));
        q.flush();
        const char* l = ae ? "ADVANCED EDITION" : "LOCKED";
        skin.head->draw(float(kPX0 + 8 + (w - skin.head->measure(l)) / 2), skin.head->inkCenterY(l, float(by + 9)), l, kRed);
        lines(f, kPX0 + 13, by + 17, w - 10, h, kText, n, lh);
    }
}

void Hangar::drawSystems() const {
    if (!previewOk_) return;
    gfx::QuadBatch& q = *skin.qb;
    data::SystemId ids[data::SYS_COUNT];
    const int nIds = hudSystemOrder(*sim_, ids);  // same order as the battle HUD
    int n = 0;
    for (int k = 0; k < nIds; ++k) n += sim_->system(ids[k])->capacity > 0;
    if (n == 0) return;
    const int cw = 19, x0 = kPX0;  // tightly packed (rings ~18 px), left-aligned under the preview; battle-HUD size icons
    int i = 0;
    for (int k = 0; k < nIds; ++k) {
        const game::SystemState& s = *sim_->system(ids[k]);
        if (s.capacity <= 0) continue;
        const int x = x0 + i * cw;
        char p[64];
        snprintf(p, sizeof p, "img/icons/s_%s_green1.png", data::systemName(s.id));
        if (const gfx::Texture* t = skin.tex(p)) {
            q.flush();
            plat::Sprite sp{float(x + cw / 2) - float(t->w) / 2, float(kSysY + 7) - float(t->h) / 2, float(t->w), float(t->h), 0, 0,
                            float(t->w), float(t->h), 0xFFFFFFFF};
            plat::drawSprites(t->handle, &sp, 1, false);
        }
        const int bars = s.capacity > 8 ? 8 : s.capacity;
        for (int b = 0; b < bars; ++b) q.rect(x + cw / 2 - 6, kSysY - 7 - b * 4, 12, 3, rgba(120, 255, 110));
        ++i;
    }
    q.flush();
}

void Hangar::drawLeft() const {
    gfx::QuadBatch& q = *skin.qb;
    // RENAME + the ship's name.
    choice(r_[wRename], tx("ship_rename_button", "RENAME").c_str(), false, true, focus_ == wRename);
    {
        const int x = kLX + 54, w = kPX1 - x;
        q.rect(x, 3, w, 16, rgba(10, 12, 14, 225));
        outline(q, x, 3, w, 16, rgba(150, 215, 222));
        q.flush();
        const std::string s = fit(*skin.body, shipName_, w - 10);
        skin.body->draw(float(x + 5), skin.body->inkCenterY(s.c_str(), 11.0f), s.c_str(), kText);
    }
    // SHIP: < LIST >, RANDOM SHIP
    skin.window(kLX, 23, kLW, 58);
    skin.head->draw(float(kLX + 5), skin.head->inkCenterY("SHIP", 30.0f), tx("hangar_frame_ship", "SHIP").c_str(), kHeadText);
    choice(r_[wPrev], "", false, true, focus_ == wPrev);
    choice(r_[wNext], "", false, true, focus_ == wNext);
    // Arrows: solid triangles (5 px wide, 9 tall) in the buttons' label colour, centred in the button.
    for (int k = 0; k < 2; ++k) {
        const Rect& r = r_[k ? wNext : wPrev];
        const int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        const uint32_t ac = rgba(40, 46, 52);
        for (int i = 0; i < 5; ++i) {  // column i: height 9 - 2i, from the base to the tip
            const int x = k ? cx - 2 + i : cx + 2 - i;
            q.rect(x, cy - 4 + i, 1, 9 - 2 * i, ac);
        }
    }
    q.flush();
    choice(r_[wList], tx("ship_list_button", "LIST").c_str(), false, true, focus_ == wList);
    choice(r_[wRandom], tx("ship_random_button", "RANDOM SHIP").c_str(), false, true, focus_ == wRandom);
    // LAYOUT A / B / C
    skin.window(kLX, 85, kLW, 38);
    skin.head->draw(float(kLX + 5), skin.head->inkCenterY("LAYOUT", 92.0f), tx("hangar_frame_layout", "LAYOUT").c_str(), kHeadText);
    for (int l = 0; l < 3; ++l) {
        char id[16];
        snprintf(id, sizeof id, "typebutton_%c", char('a' + l));
        const char fb[2] = {char('A' + l), 0};
        choice(r_[wLayA + l], tx(id, fb).c_str(), l == layout_, exists(fam_, l), focus_ == wLayA + l, skin.title);
        if (exists(fam_, l) && !unlocked(fam_, l)) {  // padlock
            const Rect& r = r_[wLayA + l];
            if (!skin.art("img/customizeUI/box_lock_on.png", float(r.x + r.w - 10), float(r.y + 3), 1.0f, rgba(60, 60, 60))) {
                q.rect(r.x + r.w - 9, r.y + 6, 5, 4, kDim);
                q.flush();
            }
        }
    }
    // HIDE ROOMS / SHOW ROOMS
    choice(r_[wHide], hideRooms_ ? tx("ship_showrooms_button", "SHOW ROOMS").c_str() : tx("ship_hiderooms_button", "HIDE ROOMS").c_str(),
           false, true, focus_ == wHide);
    // Achievements: "Complete 2 for Layout B", the 3 icons (colour when earned) and the victory trophy.
    skin.window(kLX, 147, kLW, 51);
    lines(*skin.small, kLX + 5, 149, kLW - 10, tx("hangar_achievements_title", "Complete 2 for Layout B"), kHeadText, 2, 9);
    skin.panel(kLX + 3, 167, kLW - 6, 29);
    const std::vector<const data::AchievementDef*> ach =
        achievements ? achievements->forShip(game::Profile::family(fam_).base) : std::vector<const data::AchievementDef*>();
    for (int i = 0; i < 3 && i < int(ach.size()); ++i) {
        const Rect& r = r_[wAch0 + i];
        const gfx::Texture* t = skin.tex(ach[size_t(i)]->img.c_str());
        const bool got = profile->hasAchievement(ach[size_t(i)]->id);
        if (t) {
            q.flush();
            plat::Sprite sp{float(r.x), float(r.y), float(r.w), float(r.h), 0, 0, float(t->w), float(t->h),
                            got ? 0xFFFFFFFFu : rgba(70, 70, 70)};
            plat::drawSprites(t->handle, &sp, 1, true);
        }
        if (focus_ == wAch0 + i) {
            outline(q, r.x - 2, r.y - 2, r.w + 4, r.h + 4, kSel);
            q.flush();
        }
    }
    {
        const Rect& r = r_[wTrophy];
        const bool won = profile->won(bp_);
        if (!skin.art(won ? "img/achievements/S_V_on.png" : "img/achievements/S_V_off.png", float(r.x), float(r.y))) {
            q.rect(r.x + 3, r.y + 2, 10, 8, won ? kSel : kDim);
            q.flush();
        }
        if (focus_ == wTrophy) {
            outline(q, r.x - 2, r.y - 2, r.w + 4, r.h + 4, kSel);
            q.flush();
        }
    }
}

void Hangar::drawRight() const {
    // EASY / NORMAL / HARD
    static const char* const kId[3] = {"easy_button", "normal_button", "hard_button"};
    static const char* const kFb[3] = {"EASY", "NORMAL", "HARD"};
    const int diff = settings ? settings->difficulty : 1;
    for (int d = 0; d < 3; ++d) choice(r_[wEasy + d], tx(kId[d], kFb[d]).c_str(), d == diff, true, focus_ == wEasy + d);
    // START (disabled for a locked ship, or an AE ship with AE content off)
    {
        const bool ok = playable(fam_, layout_) && previewOk_;
        choice(r_[wStart], tx("start_button", "START").c_str(), focus_ == wStart && ok, ok, focus_ == wStart, skin.title);
    }
    // Advanced Edition Content: DISABLED / ENABLED for the next run.
    // Compact (one title line) so the ship description below gets the room.
    skin.window(kRX, 56, kRW, 31);
    lines(*skin.small, kRX + 5, 57, kRW - 10, "Advanced Edition", kHeadText, 1, 9);
    {
        const bool ae = !settings || settings->advanced;
        choice(r_[wAeOff], tx("advanced_off_button", "DISABLED").c_str(), !ae, true, focus_ == wAeOff);
        choice(r_[wAeOn], tx("advanced_on_button", "ENABLED").c_str(), ae, true, focus_ == wAeOn);
    }
    // Ship class, layout and description.
    skin.panel(kRX, 90, kRW, kBY - 2 - 90);
    if (const data::ShipBlueprint* bp = bps->ship(bp_.c_str())) {
        int y = 93;
        {  // class name on one line (small font when the body font doesn't fit) to leave the description room
            const std::string cn = shipClassName(*text, *bps, bp_);
            const bool fits = skin.body->measure(cn.c_str()) <= kRW - 10;
            y += lines(fits ? *skin.body : *skin.small, kRX + 5, y, kRW - 8, cn, kSel, 1, 12) * (fits ? 12 : 10);
        }
        y += 1;  // no "Type A" line: the LAYOUT buttons show it, the description gets the room
        const std::string d = !bp->descId.empty() ? std::string(text->get(bp->descId.c_str())) : std::string();
        lines(*skin.small, kRX + 5, y, kRW - 10, d, kText, (kBY - 2 - 3 - y) / 9, 9);
    }
}

void Hangar::drawBottom() const {
    gfx::QuadBatch& q = *skin.qb;
    const gfx::Font& sf = *skin.small;
    const ItemInfoSources src{bps, text, anims, pak};
    // CREW: sprite + name cards (CUSTOMIZE = X: rename).
    drawFrame(kCrewX, kBY, kCrewW, kBH, tx("hangar_frame_crew", "CREW").c_str());
    if (previewOk_)
        for (int i = 0; i < 8 && i < sim_->crewCount(); ++i) {
            const Rect& r = r_[wCrew0 + i];
            if (!r.on) continue;
            const bool foc = focus_ == wCrew0 + i;
            skin.box(r.x, r.y, r.w, r.h, foc);
            const game::Crew& c = sim_->crew(i);
            skin.crewIn(c.race.c_str(), c.female, float(r.x + 1), float(r.y + 1), float(r.w - 2), float(r.h - 2), 1.0f);
        }
    // WEAPONS: icon + short name per slot.
    drawFrame(kWeapX, kBY, kWeapW, kBH, tx("equipment_frame_weapons", "WEAPONS").c_str());
    if (!r_[wWeap0].on) lines(sf, kWeapX + 8, kBY + 20, kWeapW - 16, "NO SYSTEM", kDim, 2, 10);
    for (int i = 0; i < 4; ++i) {
        const Rect& r = r_[wWeap0 + i];
        if (!r.on) continue;
        const bool foc = focus_ == wWeap0 + i;
        const bool has = previewOk_ && i < int(sim_->weapons().size()) && sim_->weapons()[size_t(i)].bp;
        skin.box(r.x, r.y, r.w, r.h, foc, !has);
        if (!has) continue;
        const data::WeaponBlueprint& w = *sim_->weapons()[size_t(i)].bp;
        icon(weaponCard(src, w), r.x + 2, r.y + 1, 14, r.h - 2);
        const std::string full = !w.shortId.empty() ? std::string(text->get(w.shortId.c_str())) : !w.shortText.empty() ? w.shortText : w.title;
        const std::string nm = fit(sf, full, r.w - 20);
        sf.draw(float(r.x + 17), sf.inkCenterY(nm.c_str(), float(r.y) + float(r.h) / 2), nm.c_str(), foc ? kSel : kText);
    }
    // DRONES: a row per slot, or "SYSTEM NOT INSTALLED".
    drawFrame(kDroneX, kBY, kDroneW, kBH, tx("equipment_frame_drones", "DRONES").c_str());
    if (!r_[wDrone0].on) lines(sf, kDroneX + 6, kBY + 15, kDroneW - 10, "NO SYSTEM", kDim, 4, 10);
    for (int i = 0; i < 3; ++i) {
        const Rect& r = r_[wDrone0 + i];
        if (!r.on) continue;
        const bool foc = focus_ == wDrone0 + i;
        const bool has = previewOk_ && i < int(sim_->drones().size()) && sim_->drones()[size_t(i)].bp;
        q.rect(r.x, r.y, r.w, r.h, has ? kBrown : rgba(40, 36, 38, 245));
        outline(q, r.x, r.y, r.w, r.h, foc ? kSel : rgba(150, 140, 140));
        q.flush();
        if (!has) continue;
        const data::DroneBlueprint& d = *sim_->drones()[size_t(i)].bp;
        const std::string full = !d.shortId.empty() ? std::string(text->get(d.shortId.c_str())) : d.shortText;
        const std::string nm = fit(sf, full, r.w - 4);
        sf.draw(float(r.x + 2), sf.inkCenterY(nm.c_str(), float(r.y) + float(r.h) / 2), nm.c_str(), foc ? kSel : kText);
    }
    // AUGMENTATIONS: three bars, names shortened (full name and description on focus).
    drawFrame(kAugX, kBY, kAugW, kBH, tx("equipment_frame_augments", "AUGMENTATIONS").c_str());
    const std::vector<std::string> augs = previewOk_ ? sim_->augments() : std::vector<std::string>();
    for (int i = 0; i < 3; ++i) {
        const Rect& r = r_[wAug0 + i];
        const bool foc = focus_ == wAug0 + i;
        const bool has = i < int(augs.size());
        q.rect(r.x, r.y, r.w, r.h, has ? kBrown : rgba(40, 36, 38, 245));
        outline(q, r.x, r.y, r.w, r.h, foc ? kSel : rgba(150, 140, 140));
        q.flush();
        if (!has) continue;
        const ItemCard c = augmentCard(src, augs[size_t(i)]);
        const std::string nm = fit(sf, c.valid() ? c.title : augs[size_t(i)], r.w - 4);
        sf.draw(float(r.x + 2), sf.inkCenterY(nm.c_str(), float(r.y) + float(r.h) / 2), nm.c_str(), foc ? kSel : kText);
    }
}

// Black box with a white rim: title (body font) and wrapped text, placed above the focus (below
// when there is no room).
void Hangar::drawTooltip() const {
    const Rect& r = r_[focus_];
    if (!r.on) return;
    std::string title, body;
    const ItemInfoSources src{bps, text, anims, pak};
    if (focus_ >= wAch0 && focus_ <= wAch2 && achievements) {
        const std::vector<const data::AchievementDef*> ach = achievements->forShip(game::Profile::family(fam_).base);
        const int i = focus_ - wAch0;
        if (i < int(ach.size())) {
            title = ach[size_t(i)]->name;
            body = ach[size_t(i)]->desc + (profile->hasAchievement(ach[size_t(i)]->id) ? tl(" (Earned)") : tl(" (Not earned yet)"));
        }
    } else if (focus_ == wTrophy) {
        title = profile->won(bp_) ? "Victory" : "No victory yet";
        body = "Defeat the Rebel Flagship with this ship layout.";
    } else if (focus_ >= wLayA && focus_ <= wLayC && exists(fam_, focus_ - wLayA) && !unlocked(fam_, focus_ - wLayA)) {
        title = "Locked";
        body = shipUnlockHint(*text, *bps, *profile, achievements, fam_, focus_ - wLayA);
    } else if (focus_ >= wCrew0 && focus_ < wCrew0 + 8 && previewOk_ && focus_ - wCrew0 < sim_->crewCount()) {
        const int i = focus_ - wCrew0;
        const ItemCard card = crewCard(src, sim_->crew(i).race);
        title = i < int(crewNames_.size()) ? crewNames_[size_t(i)] : sim_->crew(i).name;
        body = (card.valid() ? card.title + ". " : std::string()) + tx("crewbox_customize", "CUSTOMIZE") + tl(": press X to rename.");
    } else if (focus_ >= wWeap0 && focus_ < wWeap0 + 4 && previewOk_ && focus_ - wWeap0 < int(sim_->weapons().size())) {
        const ItemCard c = weaponCard(src, *sim_->weapons()[size_t(focus_ - wWeap0)].bp);
        title = c.title;
        body = c.desc;
    } else if (focus_ >= wDrone0 && focus_ < wDrone0 + 4 && previewOk_ && focus_ - wDrone0 < int(sim_->drones().size())) {
        const ItemCard c = droneCard(src, *sim_->drones()[size_t(focus_ - wDrone0)].bp);
        title = c.title;
        body = c.desc;
    } else if (focus_ >= wAug0 && focus_ < wAug0 + 3 && previewOk_ && focus_ - wAug0 < int(sim_->augments().size())) {
        const ItemCard c = augmentCard(src, sim_->augments()[size_t(focus_ - wAug0)]);
        title = c.title;
        body = c.desc;
    } else if (focus_ == wAeOn) {
        title = tx("advanced_on_title", "Advanced Content");
        body = tx("advanced_on_text", "New systems, weapons, alien race, and more! Recommended for experienced players.");
    } else if (focus_ == wAeOff) {
        title = tx("advanced_off_title", "Default Content");
        body = tx("advanced_off_text", "The default Faster Than Light experience.") +
               tl(" No Lanius, no Type C ships, no AE systems, weapons, drones, augments or events.");
    }
    if (title.empty()) return;
    gfx::QuadBatch& q = *skin.qb;
    const int w = 190, lh = 10, maxLines = 8;
    int n = body.empty() ? 0 : skin.small->drawWrapped(0, 0, w - 10, body.c_str(), 0, 0, 1 << 20, true);
    if (n > maxLines) n = maxLines;
    const int h = 4 + 13 + n * lh + 4;
    int y = r.y - h - 4;
    if (y < 2) y = r.y + r.h + 4;
    if (y + h > plat::kScreenH - 14) y = plat::kScreenH - 14 - h;
    int x = r.x + r.w / 2 - w / 2;
    if (x < 2) x = 2;
    if (x + w > plat::kScreenW - 2) x = plat::kScreenW - 2 - w;
    q.rect(x, y, w, h, kText);
    q.rect(x + 1, y + 1, w - 2, h - 2, rgba(0, 0, 0, 245));
    q.flush();
    const std::string t = fit(*skin.body, title, w - 10);
    skin.body->draw(float(x + 5), skin.body->inkCenterY(t.c_str(), float(y + 10)), t.c_str(), kSel);
    lines(*skin.small, x + 5, y + 17, w - 10, body, kText, n, lh);
}

void Hangar::drawGrid() const {
    gfx::QuadBatch& q = *skin.qb;
    q.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, 170));
    q.flush();
    const int wx = 8, wy = 4, ww = 464, wh = 252;
    skin.window(wx, wy, ww, wh);
    skin.head->draw(float(wx + 8), skin.head->inkCenterY("C", float(wy + 10)), tx("shiplist_title", "CHOOSE YOUR SHIP").c_str(),
                    kHeadText);
    // TYPE A / B / C tabs (L / R)
    for (int t = 0; t < 3; ++t) {
        char id[24];
        snprintf(id, sizeof id, "typebutton_type_%c", char('a' + t));
        const char fb[7] = {'T', 'Y', 'P', 'E', ' ', char('A' + t), 0};
        const Rect r{wx + 200 + t * 72, wy + 3, 66, 15, true};
        choice(r, tx(id, fb).c_str(), t == gridType_, true, false);
    }
    if (skin.icons) {
        skin.icons->draw("L", 1, float(wx + 184), float(wy + 5));
        skin.icons->draw("R", 1, float(wx + 200 + 3 * 72), float(wy + 5));
    }
    skin.panel(wx + 4, wy + 21, ww - 8, wh - 25);
    const int cw = 82, ch = 52, gx = 8, x0 = wx + (ww - (5 * cw + 4 * gx)) / 2, y0 = wy + 28;
    const int rowH = ch + 20;
    for (int f = 0; f < game::Profile::familyCount() && f < 10; ++f) {
        const int cx = x0 + (f % 5) * (cw + gx), cy = y0 + (f / 5) * rowH;
        const bool ex = exists(f, gridType_), un = unlocked(f, gridType_), sel = f == gridSel_;
        const char* btn = sel ? "img/customizeUI/ship_list_button_select2.png"
                          : !ex ? "img/customizeUI/ship_list_button_off.png"
                                : "img/customizeUI/ship_list_button_on.png";
        const gfx::Texture* bt = skin.tex(btn);
        if (bt) {
            q.flush();
            plat::Sprite sp{float(cx), float(cy), float(cw), float(ch), 0, 0, float(bt->w), float(bt->h), 0xFFFFFFFF};
            plat::drawSprites(bt->handle, &sp, 1, true);
        } else {
            skin.box(cx, cy, cw, ch, sel, true);
        }
        if (ex) {
            const data::ShipBlueprint* bp = bps->ship(game::Profile::blueprint(f, gridType_).c_str());
            char p[192];
            snprintf(p, sizeof p, "img/customizeUI/miniship_%s.png", bp ? bp->img.c_str() : "");
            const gfx::Texture* mt = skin.tex(p);
            if (!mt) {
                snprintf(p, sizeof p, "img/ship/%s_base.png", bp ? bp->img.c_str() : "");
                mt = skin.tex(p);
            }
            if (mt) {  // into the button, aspect kept; locked = a dark silhouette
                float sc = fminf(float(cw - 6) / float(mt->w), float(ch - 6) / float(mt->h));
                if (sc > 1.0f) sc = 1.0f;
                const float dw = floorf(float(mt->w) * sc), dh = floorf(float(mt->h) * sc);
                q.flush();
                plat::Sprite sp{float(cx) + floorf((float(cw) - dw) / 2), float(cy) + floorf((float(ch) - dh) / 2), dw, dh, 0, 0,
                                float(mt->w), float(mt->h), un ? 0xFFFFFFFFu : rgba(10, 10, 14)};
                plat::drawSprites(mt->handle, &sp, 1, true);
            }
        }
        // Markers under the button: the 3 achievements (1 / 2 / 3), the trophy, "!" (quest / unlock hint).
        int mx = cx + 1;
        const int my = cy + ch + 2;
        const std::vector<const data::AchievementDef*> ach =
            achievements ? achievements->forShip(game::Profile::family(f).base) : std::vector<const data::AchievementDef*>();
        for (int i = 0; i < 3 && i < int(ach.size()); ++i, mx += 15) {
            const bool got = profile->hasAchievement(ach[size_t(i)]->id);
            char p[192];
            snprintf(p, sizeof p, "img/achievements/S_%d_%s.png", i + 1, got ? "on" : "off");
            if (!skin.art(p, float(mx), float(my), 0.875f)) {
                q.rect(mx, my, 12, 12, got ? kSel : kDim);
                q.flush();
            }
        }
        const bool won = ex && profile->won(game::Profile::blueprint(f, gridType_));
        skin.art(won ? "img/achievements/S_V_on.png" : "img/achievements/S_V_off.png", float(mx + 4), float(my), 0.875f);
        if (ex && !un) skin.art("img/achievements/S_Q_on.png", float(cx + cw - 15), float(my), 0.875f);
    }
    // The selected cell: class name and its status / unlock hint.
    {
        const int iy = y0 + 2 * rowH + 2, iw = ww - 2 * (x0 - wx);
        const bool ex = exists(gridSel_, gridType_);
        std::string name = shipClassName(*text, *bps, game::Profile::blueprint(gridSel_, 0));
        name += tl("  -  Type ") + std::string(1, char('A' + gridType_));
        lines(*skin.body, x0, iy, iw, name, kSel, 1, 12);
        std::string info;
        if (!ex) {
            char b[128];
            snprintf(b, sizeof b, tl("This ship has no Type %c layout."), char('A' + gridType_));
            info = b;
        } else if (!unlocked(gridSel_, gridType_)) info = tl("LOCKED: ") + shipUnlockHint(*text, *bps, *profile, achievements, gridSel_, gridType_);
        else if (aeBlocked(gridSel_, gridType_)) info = tl("Unlocked. Advanced Edition ship: set Advanced Edition content to ENABLED to play it.");
        else info = "Unlocked.";
        lines(*skin.small, x0, iy + 13, iw, info, kText, 4, 10);
    }
    q.rect(0, plat::kScreenH - 14, plat::kScreenW, 14, rgba(0, 0, 0, 220));
    q.flush();
    if (skin.icons)
        skin.icons->drawRich(*skin.small, 4.0f, float(plat::kScreenH - 16), "{DPAD} Ship  {L}{R} Type A/B/C  {X} Choose  {O} Close",
                             rgba(220, 225, 230));
}

void Hangar::drawKeyboard() const {
    gfx::QuadBatch& q = *skin.qb;
    const int kw = 24, kh = 18;
    const int w = kKeyCols * kw + 20, h = kKeyRows * kh + 76;
    const int x = (plat::kScreenW - w) / 2, y = (plat::kScreenH - h) / 2;
    q.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, 150));
    q.flush();
    skin.window(x, y, w, h);
    const std::string head = renameTarget_ < 0 ? tx("ship_rename_button", "RENAME") : tx("crewbox_rename", "RENAME");
    skin.head->draw(float(x + 8), skin.head->inkCenterY(head.c_str(), float(y + 9)), head.c_str(), kHeadText);
    skin.panel(x + 4, y + 18, w - 8, h - 22);
    q.rect(x + 10, y + 26, w - 20, 18, rgba(0, 0, 0, 255));
    for (int r = 0; r < kKeyRows; ++r)
        for (int c = 0; c < kKeyCols; ++c) {
            const int kx = x + 10 + c * kw, ky = y + 50 + r * kh;
            const bool on = r == keyY_ && c == keyX_;
            q.rect(kx + 1, ky + 1, kw - 2, kh - 2, on ? kSel : rgba(70, 64, 66));
        }
    q.flush();
    const std::string shown = nameBuf_ + (fmodf(blink_, 0.8f) < 0.4f ? "_" : " ");
    skin.body->draw(float(x + 14), skin.body->inkCenterY("Ax", float(y + 35)), shown.c_str(), kText);
    for (int r = 0; r < kKeyRows; ++r)
        for (int c = 0; c < kKeyCols; ++c) {
            const char k[2] = {kKeys[r][c], 0};
            const char* lbl = k[0] == ' ' ? "_" : k;
            const bool on = r == keyY_ && c == keyX_;
            const int kx = x + 10 + c * kw, ky = y + 50 + r * kh;
            skin.body->draw(float(kx + (kw - skin.body->measure(lbl)) / 2), skin.body->inkCenterY("A", float(ky) + float(kh) / 2), lbl,
                            on ? rgba(20, 20, 20) : kText);
        }
    if (skin.icons)
        skin.icons->drawRich(*skin.small, float(x + 10), float(y + h - 18), "{DPAD} Key  {X} Type  {SQ} Delete  {START} Done  {O} Cancel",
                             rgba(220, 225, 230));
}

void Hangar::draw() {
    if (!open_) return;
    gfx::QuadBatch& q = *skin.qb;
    q.clear();
    // Hangar bay art (stored at 0.4 of 1280x720: stretched to the screen).
    if (const gfx::Texture* bg = skin.tex("img/customizeUI/custom_background.png")) {
        plat::Sprite sp{0, 0, float(plat::kScreenW), float(plat::kScreenH), 0, 0, float(bg->w), float(bg->h), 0xFFFFFFFF};
        plat::drawSprites(bg->handle, &sp, 1, true);
    } else {
        q.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(46, 46, 44));
        q.flush();
    }
    layoutWidgets();
    if (!r_[focus_].on) focus_ = wStart;
    drawPreview();
    drawSystems();
    drawLeft();
    drawRight();
    drawBottom();
    // Hint line (a shorter one if the full one does not fit).
    q.rect(0, plat::kScreenH - 14, plat::kScreenW, 14, rgba(0, 0, 0, 200));
    q.flush();
    if (skin.icons && !grid_) {
        const char* h = "{DPAD} Move  {X} Select  {L}{R} Ship  {TRI} List  {SQ} Rooms  {START} Start  {O} Back";
        if (skin.icons->measureRich(*skin.small, h) > plat::kScreenW - 8)
            h = "{DPAD}{X} Select  {L}{R} Ship  {TRI} List  {SQ} Rooms  {START} Start  {O} Back";
        skin.icons->drawRich(*skin.small, 4.0f, float(plat::kScreenH - 16), h, rgba(220, 225, 230));
    }
    if (grid_) drawGrid();
    else if (renameTarget_ != -2 && !osk_) drawKeyboard();
    else if (renameTarget_ == -2) drawTooltip();
    q.flush();
}

}  // namespace ui
