// Ship screen (R + START): the original's three tabs adapted to the pad (docs/controls.md).
//  UPGRADES  systems / subsystems / reactor; levels bought here stay pending until ACCEPT (or closing).
//  CREW      up to 8 crew cards: rename, dismiss.
//  EQUIPMENT weapon / drone slots, cargo, augments; X picks an item up, X on another slot drops it.
// Art: img/upgradeUI (converted at 0.5, drawn 1:1). Window 300x239 at the left, info card on the right.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "data/text_db.h"
#include "ui/run_ui.h"

namespace ui {

namespace {

using namespace col;

enum ShipCellKind : int { kCSys, kCSub, kCReactor, kCUndo, kCAccept, kCCrew, kCWeapon, kCDrone, kCCargo, kCAug };

// Layout (screen px). The window art is 601x478 at 0.5; the info column sits right of it.
constexpr int kWX = 4, kWY = 30;
constexpr int kRX = 308, kRW = 168;
constexpr int kCardY = 30;
constexpr int kBtnY = 219;               // UNDO / ACCEPT (upgrades tab)
constexpr int kHintY = 245;              // two hint lines (icon rows 11 px + 3 px gap) up to 270
constexpr int kRenameMax = 14;           // same as the built-in rename keyboard

// Upgrades tab panels (dark areas of upgrades_main at 0.5).
constexpr int kSysX = kWX + 5, kSysY = kWY + 48, kSysW = 290, kSysH = 99;
constexpr int kSubX = kWX + 5, kSubY = kWY + 159;
constexpr int kReaX = kWX + 144, kReaY = kWY + 159;
constexpr int kBarW = 33;
constexpr int kSysBarH = 60, kSubBarH = 46;

// Equipment tab panels (equipment_main at 0.5).
constexpr int kWepX = kWX + 5, kWepY = kWY + 36, kRowW = 290, kRowH = 43;
constexpr int kDroY = kWY + 91;
constexpr int kCarX = kWX + 5, kCarY = kWY + 146;
constexpr int kAugX = kWX + 150, kAugY = kWY + 146;
constexpr int kBoxW = 58, kBoxH = 38;  // slot boxes (store sell-tab look)

// Crew tab.
constexpr int kCrewX = kWX + 5, kCrewY = kWY + 27;
constexpr int kCardW = 90, kCardH = 58;  // crew cards (no DISMISS button: SQUARE dismisses)

bool isSubsystem(int id) {
    return id == data::SYS_PILOT || id == data::SYS_SENSORS || id == data::SYS_DOORS || id == data::SYS_BATTERY;
}
const data::SystemId kSubOrder[4] = {data::SYS_PILOT, data::SYS_SENSORS, data::SYS_DOORS, data::SYS_BATTERY};

// Main systems of the player ship in id order (shields, engines, oxygen, weapons, drones, medbay, ...).
int mainSystems(const game::Ship& s, data::SystemId* out) {
    int n = 0;
    for (int id = 0; id < data::SYS_COUNT; ++id)
        if (!isSubsystem(id) && s.system(data::SystemId(id))) out[n++] = data::SystemId(id);
    return n;
}

// Crew shown on the crew tab: the player's own living crew (no drones), by crew index.
int crewList(const game::Ship& s, int* out) {
    int n = 0;
    for (int i = 0; i < s.crewCount() && n < 8; ++i) {
        const game::Crew& c = s.crew(i);
        if (c.alive && !s.hostile(c) && !c.traits.drone) out[n++] = i;
    }
    return n;
}

std::string replaceArg(std::string s, const char* tok, const std::string& v) {
    const size_t k = s.find(tok);
    if (k != std::string::npos) s.replace(k, strlen(tok), v);
    return s;
}

std::string fmtInt(int v) {
    char b[16];
    snprintf(b, sizeof b, "%d", v);
    return b;
}

// Word-wrapped text with an explicit line pitch (the fonts' own line height is roomy); at most
// maxLines lines. Returns the lines drawn (measureOnly: the lines it would take, capped).
constexpr int kPitch = 10;  // JustinFont8 lines on the ship screen
int wrap(const gfx::Font& f, float x, float y, int maxW, const std::string& s, uint32_t c, int maxLines,
         bool measureOnly = false, int pitch = kPitch) {
    if (s.empty() || maxLines <= 0) return 0;
    const int total = f.drawWrapped(0, 0, maxW, s.c_str(), 0, 0, 1 << 20, true);
    const int n = total > maxLines ? maxLines : total;
    if (!measureOnly) {  // text that does not fit pages through (autoPageSkip)
        const int skip = autoPageSkip(s, total, n);
        for (int k = 0; k < n && skip + k < total; ++k) f.drawWrapped(x, y + float(k * pitch), maxW, s.c_str(), c, skip + k, 1);
    }
    return n;
}

// Truncates s so that it fits maxW in font f.
std::string fit(const gfx::Font& f, std::string s, int maxW) {
    if (f.measure(s.c_str()) <= maxW) return s;
    while (s.size() > 1 && f.measure((s + ".").c_str()) > maxW) gfx::utf8PopBack(s);
    return s + ".";
}

// "<prefix><n><suffix>" (a game text with its \1 filled in) shortened to maxW without losing the number:
// the suffix is cut first (dropped once only its last letter would be left), then the prefix's words
// before its separator ("PASKÓW ENERGII: 8" -> "PASKÓW EN.: 8"), each cut ending in a period.
std::string fitAround(const gfx::Font& f, const std::string& prefix, const std::string& num, const std::string& suffix,
                      int maxW) {
    auto w = [&](const std::string& s) { return f.measure(s.c_str()); };
    if (w(prefix + num + suffix) <= maxW) return prefix + num + suffix;
    std::string suf = suffix;
    while (!suf.empty() && w(prefix + num + suf) > maxW) {
        gfx::utf8PopBack(suf);
        while (!suf.empty() && (suf.back() == ' ' || suf.back() == '.')) suf.pop_back();
        if (suf.size() <= 2) suf.clear();  // nothing but a space and one letter left
        else if (w(prefix + num + suf + ".") <= maxW) return prefix + num + suf + ".";
    }
    if (w(prefix + num) <= maxW || prefix.empty()) return prefix + num;
    size_t cut = prefix.size();  // keep the separator (": ") in front of the number
    while (cut > 0 && (prefix[cut - 1] == ' ' || prefix[cut - 1] == ':')) --cut;
    const std::string sep = prefix.substr(cut);
    std::string head = prefix.substr(0, cut);
    while (!head.empty() && w(head + "." + sep + num) > maxW) gfx::utf8PopBack(head);
    return head.empty() ? num : head + "." + sep + num;
}

}  // namespace

void RunUi::resetShipScreen() {
    shipTab_ = 0;
    for (int& s : shipSel_) s = 0;
    for (int& p : pendSys_) p = 0;
    pendReactor_ = 0;
    pickKind_ = pickId_ = -1;
    dismissAsk_ = -1;
}

int RunUi::shipCells(const game::Run& run, ShipCell* out) const {
    const game::Ship& s = *run.player();
    int n = 0;
    auto add = [&](int k, int id, int x, int y, int w, int h) {
        if (n < kMaxShipCells) out[n++] = ShipCell{k, id, x, y, w, h};
    };
    if (shipTab_ == 0) {
        data::SystemId ids[data::SYS_COUNT];
        const int m = mainSystems(s, ids);
        const int cols = m > 8 ? m : 8, pitch = (kSysW - 4) / cols < 36 ? (kSysW - 4) / cols : 36;
        for (int i = 0; i < m; ++i) add(kCSys, ids[i], kSysX + 2 + i * pitch, kSysY + 14, kBarW, kSysBarH + 20);
        for (int i = 0; i < 4; ++i)
            if (s.system(kSubOrder[i])) add(kCSub, kSubOrder[i], kSubX + 2 + i * 34, kSubY + 2, kBarW, kSubBarH + 20);
        add(kCReactor, 0, kReaX + 8, kReaY + 4, 136, 56);
        // No UNDO / ACCEPT buttons: SQUARE takes back one level, TRIANGLE all, O closes and accepts.
    } else if (shipTab_ == 1) {
        int idx[8];
        const int m = crewList(s, idx);
        for (int i = 0; i < m; ++i)
            add(kCCrew, idx[i], kCrewX + 6 + (i % 3) * 95, kCrewY + 19 + (i / 3) * 62, kCardW, kCardH);
    } else {
        if (s.system(data::SYS_WEAPONS))
            for (int i = 0; i < s.weaponSlots() && i < 4; ++i) add(kCWeapon, i, kWepX + 8 + i * 62, kWepY + 3, kBoxW, kBoxH);
        if (s.system(data::SYS_DRONES))
            for (int i = 0; i < s.droneSlots() && i < 4; ++i) add(kCDrone, i, kWepX + 8 + i * 62, kDroY + 3, kBoxW, kBoxH);
        for (int i = 0; i < game::Run::kCargoMax; ++i)
            add(kCCargo, i, kCarX + 12 + (i % 2) * 64, kCarY + 5 + (i / 2) * 42, kBoxW, kBoxH);
        for (int i = 0; i < int(run.augments().size()) && i < 3; ++i) add(kCAug, i, kAugX + 14, kAugY + 12 + i * 25, 117, 20);
    }
    return n;
}

void RunUi::acceptUpgrades(game::Run& run) {
    bool any = pendReactor_ > 0;
    for (int p : pendSys_) any |= p > 0;
    if (!any) return;
    const bool ok = run.applyUpgrades(pendSys_, pendReactor_);
    if (audio) audio->play(ok ? "acceptUpgrades" : "powerUpFail");
    for (int& p : pendSys_) p = 0;
    pendReactor_ = 0;
}

void RunUi::updateShip(game::Run& run, const plat::InputState& in) {
    using namespace plat;
    if (renameCrew_ >= 0 && oskOpen_) {  // system keyboard running; input is blocked meanwhile
        const plat::SaveStatus st = plat::textInputStatus();
        if (st == plat::SaveStatus::Busy) return;
        if (st == plat::SaveStatus::Done) {
            const std::string r = plat::textInputResult();
            const size_t a = r.find_first_not_of(' '), b = r.find_last_not_of(' ');
            if (a != std::string::npos) run.renameCrew(renameCrew_, r.substr(a, b - a + 1));
        }
        oskOpen_ = false;
        renameCrew_ = -1;
        return;
    }
    if (renameCrew_ >= 0) {
        updateRename(run, in);
        return;
    }
    if (in.pressed) run.toast.clear();  // it may cover the hints
    if (dismissAsk_ >= 0) {  // "The crew will be gone forever. Are you sure?"
        if (in.pressed & BTN_CROSS) {
            const bool ok = run.dismissCrew(dismissAsk_);
            if (audio) audio->play(ok ? "downgradeSystem" : "powerUpFail");
            dismissAsk_ = -1;
        } else if (in.pressed & (BTN_CIRCLE | BTN_SQUARE)) {
            dismissAsk_ = -1;
        }
        return;
    }
    // Tabs: L / R (a carried item is put back).
    if (in.pressed & (BTN_L | BTN_R)) {
        shipTab_ = (shipTab_ + ((in.pressed & BTN_R) ? 1 : 2)) % 3;
        pickKind_ = pickId_ = -1;
        return;
    }
    ShipCell cells[kMaxShipCells];
    const int n = shipCells(run, cells);
    int& sel = shipSel_[shipTab_];
    if (sel >= n) sel = n > 0 ? n - 1 : 0;
    if (in.pressed & BTN_CIRCLE) {
        if (pickKind_ >= 0) {  // cancel the pick-up
            pickKind_ = pickId_ = -1;
            return;
        }
        acceptUpgrades(run);  // closing keeps what was bought (like pressing ACCEPT)
        shipOpen = false;
        return;
    }
    if (n == 0) return;
    // D-pad: the nearest cell in that direction (centre distance, off-axis distance counts double).
    const uint32_t dirs[4] = {BTN_LEFT, BTN_RIGHT, BTN_UP, BTN_DOWN};
    for (int d = 0; d < 4; ++d) {
        if (!(in.pressed & dirs[d])) continue;
        const ShipCell& c = cells[sel];
        const int cx = c.x + c.w / 2, cy = c.y + c.h / 2;
        int best = -1, bestD = 1 << 30;
        for (int i = 0; i < n; ++i) {
            if (i == sel) continue;
            const int dx = cells[i].x + cells[i].w / 2 - cx, dy = cells[i].y + cells[i].h / 2 - cy;
            const int along = d == 0 ? -dx : d == 1 ? dx : d == 2 ? -dy : dy;
            const int across = d < 2 ? abs(dy) : abs(dx);
            if (along <= 0) continue;
            const int dist = along + 2 * across;
            if (dist < bestD) bestD = dist, best = i;
        }
        if (best >= 0) sel = best;
    }
    const ShipCell& c = cells[sel];
    const game::Ship& ship = *run.player();
    auto fail = [&](const char* why) {
        if (why && run.toast.empty()) run.toast = why;
        if (audio) audio->play("powerUpFail");
    };
    if (shipTab_ == 0) {
        const int pendCost = run.pendingUpgradeCost(pendSys_, pendReactor_);
        const int left = run.scrap - (pendCost > 0 ? pendCost : 0);
        if (in.pressed & BTN_CROSS) {
            if (c.kind == kCUndo || c.kind == kCAccept) {
                bool any = pendReactor_ > 0;
                for (int p : pendSys_) any |= p > 0;
                if (!any) return fail("No upgrades to undo or accept.");
                if (c.kind == kCAccept) {
                    acceptUpgrades(run);
                } else {
                    for (int& p : pendSys_) p = 0;
                    pendReactor_ = 0;
                    if (audio) audio->play("undoUpgrades");
                }
                return;
            }
            if (run.upgradesLocked()) return fail("Upgrades are locked during battle.");
            int cost;
            if (c.kind == kCReactor) {
                cost = game::Run::reactorCostAt(ship.reactorBase() + pendReactor_);
            } else {
                const game::SystemState* st = ship.system(data::SystemId(c.id));
                cost = st ? run.upgradeCostAt(data::SystemId(c.id), st->capacity + pendSys_[c.id]) : -1;
            }
            if (cost < 0) return fail("Fully upgraded.");
            if (cost > left) return fail("Not enough scrap.");
            if (c.kind == kCReactor) ++pendReactor_;
            else ++pendSys_[c.id];
            if (audio) audio->play("upgradeSystem");
        }
        if (in.pressed & BTN_TRIANGLE) {  // undo all pending upgrades
            bool any = pendReactor_ > 0;
            for (int p : pendSys_) any |= p > 0;
            if (!any) return fail("No upgrades to undo.");
            for (int& p : pendSys_) p = 0;
            pendReactor_ = 0;
            if (audio) audio->play("undoUpgrades");
            return;
        }
        if (in.pressed & BTN_SQUARE) {  // take back one pending level of this column
            int* p = c.kind == kCReactor ? &pendReactor_ : (c.kind == kCSys || c.kind == kCSub) ? &pendSys_[c.id] : nullptr;
            if (p && *p > 0) {
                --*p;
                if (audio) audio->play("downgradeSystem");
            }
        }
        return;
    }
    if (shipTab_ == 1) {
        if (in.pressed & BTN_CROSS) {
            renameCrew_ = c.id;
            nameBuf_ = ship.crew(c.id).name;
            keyX_ = keyY_ = 0;
            oskOpen_ = plat::textInputStart("Rename crew", nameBuf_.c_str(), kRenameMax);  // else the built-in keyboard
        } else if (in.pressed & BTN_SQUARE) {
            if (run.fighting()) return fail("Can't dismiss crew during battle.");
            if (ship.nativeCount() <= 1) return fail("You can't dismiss your last crew member.");
            dismissAsk_ = c.id;
        }
        return;
    }
    // Equipment: pick up / drop.
    if (!(in.pressed & BTN_CROSS)) return;
    auto slotKind = [](int k) {
        return k == kCWeapon ? game::Run::Slot::Weapon : k == kCDrone ? game::Run::Slot::Drone : game::Run::Slot::Cargo;
    };
    auto occupied = [&](int k, int id) {
        return k == kCWeapon ? id < int(ship.weapons().size())
               : k == kCDrone ? id < int(ship.drones().size())
               : k == kCCargo ? id < int(run.cargo.size()) : false;
    };
    if (c.kind == kCAug) return fail("Augmentations can only be sold at a store.");
    if (pickKind_ < 0) {
        if (!occupied(c.kind, c.id)) return fail(nullptr);
        pickKind_ = c.kind;
        pickId_ = c.id;
        return;
    }
    const bool ok = run.moveItem(slotKind(pickKind_), pickId_, slotKind(c.kind), c.id);
    if (!ok) return fail("Can't put that there.");
    pickKind_ = pickId_ = -1;
}

// ---------------------------------------------------------------------------
// Drawing

namespace {

// Vertical 3-slice of a bar art (original px): top `t` and bottom `b` rows kept, middle stretched.
void bar3(const Skin& sk, const char* name, float ow, float oh, float t, float b, int x, int y, int h) {
    const float ht = floorf(t / 2), hb = floorf(b / 2);
    sk.artPart(name, 0, 0, ow, t, float(x), float(y), ow / 2, ht);
    sk.artPart(name, 0, t, ow, oh - b, float(x), float(y) + ht, ow / 2, float(h) - ht - hb);
    sk.artPart(name, 0, oh - b, ow, oh, float(x), float(y + h) - hb, ow / 2, hb);
}

// Level pips stacked bottom-up in the box x,y,w,h: current (green), pending (yellow), possible (outline).
void pips(gfx::QuadBatch& qb, int x, int y, int w, int h, int levels, int have, int pend, int maxPitch) {
    if (levels <= 0) return;
    int pitch = h / levels;
    if (pitch > maxPitch) pitch = maxPitch;
    if (pitch < 2) pitch = 2;
    const int ph = pitch - 1;
    for (int k = 0; k < levels; ++k) {
        const int py = y + h - (k + 1) * pitch + 1;
        if (k < have) {
            qb.rect(x, py, w, ph, rgba(120, 230, 90));
        } else if (k < have + pend) {
            qb.rect(x, py, w, ph, rgba(255, 216, 70));
        } else {
            const uint32_t o = rgba(140, 150, 120);
            qb.rect(x, py, w, 1, o);
            qb.rect(x, py + ph - 1, w, 1, o);
            qb.rect(x, py, 1, ph, o);
            qb.rect(x + w - 1, py, 1, ph, o);
        }
    }
    qb.flush();
}

// Level text of the systems' upgrade table: short, digits instead of words (the card column is
// ~110 px of the 8 px font). Meanings from the game's level texts ("System level info").
std::string levelText(const data::TextDb*, data::SystemId id, int L) {
    const int l3 = L > 3 ? 3 : L, l4 = L > 4 ? 4 : L;
    char b[48];
    switch (id) {
        case data::SYS_SHIELDS:
            if (L < 2) return "1/2 barrier";
            snprintf(b, sizeof b, L / 2 > 1 ? tl("%d barriers") : tl("%d barrier"), L / 2);
            return b;
        case data::SYS_ENGINES: {
            static const int kEv[9] = {0, 5, 10, 15, 20, 25, 28, 31, 35};
            snprintf(b, sizeof b, tl("Dodge %d%%"), kEv[L > 8 ? 8 : L]);
            return b;
        }
        case data::SYS_OXYGEN: snprintf(b, sizeof b, tl("Refill x%d"), L); return b;
        case data::SYS_WEAPONS:
        case data::SYS_DRONES: snprintf(b, sizeof b, tl("%d power"), L); return b;
        case data::SYS_MEDBAY: {
            static const char* kM[4] = {"0", "1", "1.5", "3"};
            snprintf(b, sizeof b, tl("Heal x%s"), kM[l3]);
            return b;
        }
        case data::SYS_CLONEBAY: {
            static const int kC[4] = {0, 12, 9, 7};
            snprintf(b, sizeof b, tl("Clone %ds"), kC[l3]);
            return b;
        }
        case data::SYS_PILOT: {
            static const char* kP[4] = {"", "Needs pilot", "Auto 50% dodge", "Auto 80% dodge"};
            return kP[l3];
        }
        case data::SYS_SENSORS: {
            static const char* kS[5] = {"", "Own interior", "Enemy interior", "Enemy charge", "Enemy power"};
            return kS[l4];
        }
        case data::SYS_DOORS: {
            static const char* kD[5] = {"", "Normal", "Blast", "Improved blast", "Super blast"};
            return kD[l4];
        }
        case data::SYS_TELEPORTER: {
            static const int kT[4] = {0, 20, 15, 10};
            snprintf(b, sizeof b, tl("Cooldown %ds"), kT[l3]);
            return b;
        }
        case data::SYS_CLOAKING: snprintf(b, sizeof b, tl("Cloak %ds"), 5 * L); return b;
        case data::SYS_BATTERY: snprintf(b, sizeof b, tl("+%d power"), 2 * L); return b;
        case data::SYS_MIND: {
            static const char* kMi[4] = {"", "Control 1 crew", "+HP, +damage", "More boost"};
            return kMi[l3];
        }
        case data::SYS_HACKING: {
            static const int kH[4] = {0, 4, 7, 10};
            snprintf(b, sizeof b, tl("Disrupt %ds"), kH[l3]);
            return b;
        }
        case data::SYS_ARTILLERY: {
            static const int kA[5] = {0, 50, 40, 30, 20};
            snprintf(b, sizeof b, tl("Cooldown %ds"), kA[l4]);
            return b;
        }
        default: snprintf(b, sizeof b, tl("Level %d"), L); return b;
    }
}

}  // namespace

void RunUi::drawShipHints(const char* hint, const std::string& toast) const {
    const int maxW = kRW - 4;
    const int lineW = plat::kScreenW - 1 - (kRX + 2);  // hint lines may use the margin right of the panel
    if (!toast.empty()) {
        wrap(*small, float(kRX + 2), float(kHintY + 1), maxW, toast, rgba(255, 220, 120), 2);
        return;
    }
    // Two lines, split at the double space that gives the narrower of the two widest lines when one
    // line is too long. Translations that still don't fit leave out the tab hint (the tab bar shows
    // L / R already), then lose their double spaces.
    auto w = [&](const std::string& s) { return icons->measureRich(*small, s.c_str()); };
    std::string a = tl(hint), b;  // translated before the split (the halves are no keys)
    auto split = [&](std::string s) {  // a copy: it assigns a
        a = s;
        b.clear();
        if (w(s) <= lineW) return w(s);
        size_t best = std::string::npos;
        int bestW = w(s);
        for (size_t k = s.find("  "); k != std::string::npos; k = s.find("  ", k + 1)) {
            const int lw = std::max(w(s.substr(0, k)), w(s.substr(k + 2)));
            if (lw < bestW) best = k, bestW = lw;
        }
        if (best != std::string::npos) {
            a = s.substr(0, best);
            b = s.substr(best + 2);
        }
        return bestW;
    };
    if (split(a) > lineW) {
        std::string s = tl(hint);
        const size_t k = s.find("{L}{R} ");
        const size_t e = k == std::string::npos ? k : s.find("  ", k);
        if (e != std::string::npos) split(s.erase(k, e + 2 - k));
        auto squeeze = [&](std::string& l) {
            if (w(l) <= lineW) return;
            for (size_t q; (q = l.find("  ")) != std::string::npos;) l.erase(q, 1);
        };
        squeeze(a);
        squeeze(b);
    }
    icons->drawRich(*small, float(kRX + 2), float(kHintY), a.c_str(), rgba(200, 205, 215));
    // Line pitch: icon row height + a gap, so the icons of the two lines don't touch.
    if (!b.empty()) icons->drawRich(*small, float(kRX + 2), float(kHintY + icons->height() + 3), b.c_str(), rgba(200, 205, 215));
}

void RunUi::drawShipCard(const ItemCard& c, int x, int y, int w, int h) const {
    gfx::QuadBatch& qb = *skin.qb;
    hexPanel(qb, x, y, w, h);
    if (!c.valid()) return;
    const int pad = 6, iw = w - 2 * pad, iconBox = 30;
    int tx = x + pad;
    if (const gfx::Texture* t = !c.icon.empty() && tc ? tc->get(c.icon.c_str()) : nullptr) {
        float u0 = 0, v0 = 0, u1 = float(t->w), v1 = float(t->h);
        if (c.srcW > 0 && c.srcH > 0) {
            u0 = float(c.srcX) * t->sx();
            v0 = float(c.srcY) * t->sy();
            u1 = fminf(float(t->w), u0 + float(c.srcW) * t->sx());
            v1 = fminf(float(t->h), v0 + float(c.srcH) * t->sy());
        }
        const float fw = u1 - u0, fh = v1 - v0;
        if (fw > 0 && fh > 0) {
            float sc = fminf(float(iconBox) / fw, float(iconBox) / fh);
            sc = sc >= 1.0f ? 1.0f : sc;
            const float dw = floorf(fw * sc), dh = floorf(fh * sc);
            plat::Sprite sp{float(x + pad) + floorf((float(iconBox) - dw) / 2), float(y + pad) + floorf((float(iconBox) - dh) / 2),
                            dw, dh, u0, v0, u1, v1, 0xFFFFFFFF};
            qb.flush();
            plat::drawSprites(t->handle, &sp, 1, sc < 1.0f);
            tx += iconBox + 5;
        }
    }
    const int tw = x + w - pad - tx;
    const int tl = wrap(*body, 0, 0, tw, c.title, 0, 2, true, 11);
    const int titleH = tl * 11;
    const bool icon = tx > x + pad;
    const int ty = y + pad + (icon && titleH < iconBox ? (iconBox - titleH) / 2 : 0);
    wrap(*body, float(tx), float(ty), tw, c.title, rgba(255, 210, 60), 2, false, 11);
    int cy = y + pad + (icon && titleH < iconBox ? iconBox : titleH) + 4;
    // Stats: consecutive ones share a line while they fit.
    std::vector<std::string> lines;
    for (const std::string& st0 : c.stats) {
        const std::string st = ::tl(st0.c_str());  // before joining: a joined line is no translation key
        if (!lines.empty() && small->measure((lines.back() + "   " + st).c_str()) <= iw) lines.back() += "   " + st;
        else lines.push_back(st);
    }
    int statLines = 0;
    for (const std::string& l : lines) statLines += wrap(*small, 0, 0, iw, l, 0, 4, true);
    const int bottom = y + h - pad;
    const int descMax = (bottom - cy - statLines * kPitch - 4) / kPitch;
    if (descMax > 0) {
        const int d = wrap(*small, float(x + pad), float(cy), iw, c.desc, rgba(190, 200, 215), descMax);
        if (d) cy += d * kPitch + 4;
    }
    for (const std::string& l : lines) {
        const int room = (bottom - cy) / kPitch;
        if (room <= 0) break;
        cy += wrap(*small, float(x + pad), float(cy), iw, l, rgba(235, 238, 245), room) * kPitch;
    }
}

void RunUi::drawShip(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const {
    Skin& sk = const_cast<Skin&>(skin);
    sk.qb = &qb;
    // Window: the tab's own art, then the other two tab buttons beside its tab (icons aligned).
    static const char* const kMain[3] = {"img/upgradeUI/Equipment/upgrades_main.png", "img/upgradeUI/Equipment/crew_main.png",
                                         "img/upgradeUI/Equipment/equipment_main.png"};
    static const char* const kPage[3] = {"upgrades", "crew", "equipment"};
    static const int kTabX[3] = {0, 41, 91};  // tab button x per target tab (0.5 px)
    // Dim the view like the store; main redraws the hull + resource row on top (dimsHud).
    qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, 200));
    qb.flush();
    if (!sk.art(kMain[shipTab_], float(kWX), float(kWY))) sk.window(kWX, kWY + 24, 300, 215);
    for (int t = 0; t < 3; ++t) {
        if (t == shipTab_) continue;
        char n[96];
        snprintf(n, sizeof n, "img/upgradeUI/Equipment/tabButtons/%s_%s_on.png", kPage[shipTab_], kPage[t]);
        if (!sk.art(n, float(kWX + kTabX[t]), float(kWY)))
            sk.tab(kWX + kTabX[t] + 4, kWY + 3, 60, 20, kPage[t], false);
    }
    {  // L / R badges beside the tabs (which button goes where)
        const int lx = kWX + 154, ty = kWY + 8;
        icons->drawRich(*small, float(lx), float(ty), "{L}", 0xFFFFFFFF);
        icons->drawRich(*small, float(lx + 18), float(ty), "{R}", 0xFFFFFFFF);
        static const char* const kTitle[3] = {"UPGRADES", "CREW", "EQUIPMENT"};
        small->draw(float(lx + 36), float(ty + 1), kTitle[shipTab_], rgba(230, 240, 228));
    }
    ShipCell cells[kMaxShipCells];
    const int n = shipCells(run, cells);
    if (shipTab_ == 0) drawShipUpgrades(run, ship, cells, n);
    else if (shipTab_ == 1) drawShipCrew(run, ship, cells, n);
    else drawShipEquipment(run, ship, cells, n);
    if (renameCrew_ >= 0 && !oskOpen_) drawRename(qb);
    if (dismissAsk_ >= 0 && dismissAsk_ < ship.crewCount()) {
        const int w = 230, h = 74, x = (plat::kScreenW - w) / 2, y = (plat::kScreenH - h) / 2;
        qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, 120));
        sk.window(x, y, w, h);
        sk.panel(x + 4, y + 4, w - 8, h - 8);
        std::string q = info.text && info.text->has("confirm_dismiss") ? info.text->get("confirm_dismiss")
                                                                        : "The crew will be gone forever. Are you sure?";
        for (size_t k; (k = q.find("\\n")) != std::string::npos;) q.replace(k, 2, " ");  // text file line breaks
        for (char& ch : q)
            if (ch == '\n') ch = ' ';
        const game::Crew& c = ship.crew(dismissAsk_);
        const std::string t = tl("DISMISS ") + (c.name.empty() ? run.itemTitle(c.race) : c.name);
        body->draw(float(x + 10), float(y + 8), fit(*body, t, w - 20).c_str(), rgba(255, 210, 60));
        wrap(*small, float(x + 10), float(y + 24), w - 20, q, kText, 3);
        icons->drawRich(*small, float(x + 10), float(y + h - 18), "{X} Dismiss  {O} Keep", rgba(200, 205, 215));
    }
}

void RunUi::drawShipUpgrades(const game::Run& run, const game::Ship& ship, const ShipCell* cells, int n) const {
    gfx::QuadBatch& qb = *skin.qb;
    const Skin& sk = skin;
    const int sel = shipSel_[0] < n ? shipSel_[0] : 0;
    const int pendCost = run.pendingUpgradeCost(pendSys_, pendReactor_);
    const int spent = pendCost > 0 ? pendCost : 0, left = run.scrap - spent;
    const data::TextDb* tx = info.text;
    auto T = [&](const char* k, const char* fb) -> std::string { return tx && tx->has(k) ? tx->get(k) : fb; };
    {  // ship name bar + pending scrap
        const data::ShipBlueprint* bp = ship.blueprint();
        std::string nm = bp ? (!bp->nameId.empty() && tx && tx->has(bp->nameId.c_str()) ? tx->get(bp->nameId.c_str()) : bp->nameText) : "";
        if (nm.empty()) nm = run.shipName;
        nm = fit(*body, nm, 156);
        sk.centred(*body, kWX + 73, int(body->inkCenterY(nm.c_str(), float(kWY + 36))), 162, nm.c_str(), kText);
        if (spent > 0) {
            sk.box(kWX + 238, kWY + 27, 56, 17, false, true);  // scrap the pending upgrades cost
            sk.price(kWX + 242, kWY + 30, -spent, rgba(255, 216, 70));
        }
    }
    // Headings
    {
        const std::string h = T("upgrade_frame_systems", "SYSTEMS");  // 2 px clear of the bars below
        small->draw(float(kSysX + 5), small->inkCenterY(h.c_str(), float(kSysY + 6)), h.c_str(), rgba(170, 180, 175));
    }
    sk.heading(kSubX + 3, kSubY - 12, T("upgrade_frame_subsystems", "SUBSYSTEMS").c_str());
    sk.heading(kReaX + 3, kReaY - 12, T("upgrade_frame_reactor", "REACTOR").c_str());
    // Empty system columns (art "none") up to 8.
    {
        int m = 0;
        for (int i = 0; i < n; ++i) m += cells[i].kind == kCSys;
        for (int i = m; i < 8; ++i)
            bar3(sk, "img/upgradeUI/upgrade_system_bar_none.png", 66, 150, 10, 34, kSysX + 2 + i * 36, kSysY + 14, kSysBarH);
        for (int i = 0; i < 4; ++i)
            if (!ship.system(kSubOrder[i]))
                bar3(sk, "img/upgradeUI/upgrade_subsystem_bar_none.png", 66, 113, 10, 34, kSubX + 2 + i * 34, kSubY + 2, kSubBarH);
    }
    for (int i = 0; i < n; ++i) {
        const ShipCell& c = cells[i];
        const bool on = i == sel;
        if (c.kind == kCSys || c.kind == kCSub) {
            const data::SystemId id = data::SystemId(c.id);
            const game::SystemState* st = ship.system(id);
            const int have = st ? st->capacity : 0, pend = pendSys_[c.id], mx = run.upgradeMax(id);
            const int cost = run.upgradeCostAt(id, have + pend);
            const bool sub = c.kind == kCSub;
            const int bh = sub ? kSubBarH : kSysBarH;
            char name[80];
            const char* state = cost < 0 ? (on ? "max_select2" : "max_on") : on ? "select2" : cost <= left ? "on" : "off";
            snprintf(name, sizeof name, "img/upgradeUI/upgrade_%s_bar_%s.png", sub ? "subsystem" : "system", state);
            bar3(sk, name, 66, sub ? 113.0f : 150.0f, 10, 34, c.x, c.y, bh);
            pips(qb, c.x + 5, c.y + 4, kBarW - 10, bh - 4 - 19, mx, have, pend, sub ? 8 : 6);
            // Price in the bottom section (the "on" art has the scrap gear at its left).
            char p[16];
            if (cost < 0) snprintf(p, sizeof p, "%s", T("upgrade_max", "MAX").c_str());
            else snprintf(p, sizeof p, "%d", cost);
            const float py = small->inkCenterY(p, float(c.y + bh - 8));
            const uint32_t pc = on ? rgba(60, 40, 0) : cost >= 0 && cost > left ? rgba(255, 140, 120) : kText;
            if (cost >= 0 && !on && cost > left)  // the "off" art has no gear: draw it in the price colour
                if (const gfx::Texture* g = sk.tex("img/upgradeUI/details_scrap.png")) {
                    qb.flush();
                    plat::Sprite sp{float(c.x + 2), float(c.y + bh - 8) - float(g->h) / 2, float(g->w), float(g->h), 0, 0, float(g->w), float(g->h), pc};
                    plat::drawSprites(g->handle, &sp, 1, false);
                }
            if (cost < 0) small->draw(float(c.x + (kBarW - small->measure(p)) / 2), py, p, pc);
            else small->draw(float(c.x + kBarW - 3 - small->measure(p)), py, p, pc);
            // System icon below the bar (32 px art with ~7 px of transparent margin).
            char ic[80];
            snprintf(ic, sizeof ic, "img/icons/s_%s_green1.png", data::systemName(id));
            sk.art(ic, float(c.x + (kBarW - 32) / 2), float(c.y + bh - 6));
        } else if (c.kind == kCReactor) {
            const int base = ship.reactorBase(), cost = game::Run::reactorCostAt(base + pendReactor_);
            const char* art = on ? "img/upgradeUI/Equipment/equipment_reactor_select2.png"
                                 : cost >= 0 && cost <= left ? "img/upgradeUI/Equipment/equipment_reactor_on.png"
                                                             : "img/upgradeUI/Equipment/equipment_reactor_off.png";
            sk.art(art, float(c.x), float(c.y));
            // 25 bars: 5 columns of 5, filled bottom-up.
            for (int b = 0; b < 25; ++b) {
                const int col = b / 5, row = b % 5;
                const int bx = c.x + 5 + col * 26, by = c.y + 36 - row * 7;
                if (b < base) qb.rect(bx, by, 22, 5, rgba(120, 230, 90));
                else if (b < base + pendReactor_) qb.rect(bx, by, 22, 5, rgba(255, 216, 70));
                else {
                    const uint32_t o = rgba(140, 150, 120);
                    qb.rect(bx, by, 22, 1, o);
                    qb.rect(bx, by + 4, 22, 1, o);
                    qb.rect(bx, by, 1, 5, o);
                    qb.rect(bx + 21, by, 1, 5, o);
                }
            }
            qb.flush();
            // Game text with \\1 (de "\\1 ENERGIEBALKEN", pl "PASKÓW ENERGII: \\1"): cut to end before the
            // scrap gear (art x 104).
            const std::string fmt = T("upgrade_reactor_power", "\\1 POWER BARS");
            const size_t at = fmt.find("\\1");
            const std::string bars = at == std::string::npos
                                         ? fit(*small, fmt, 96)
                                         : fitAround(*small, fmt.substr(0, at), fmtInt(base + pendReactor_), fmt.substr(at + 2), 96);
            const uint32_t tc2 = on ? rgba(60, 40, 0) : kText;
            small->draw(float(c.x + 6), small->inkCenterY(bars.c_str(), float(c.y + 49)), bars.c_str(), tc2);
            char p[16];
            if (cost < 0) snprintf(p, sizeof p, "%s", T("upgrade_max", "MAX").c_str());
            else snprintf(p, sizeof p, "%d", cost);
            const uint32_t rc = cost >= 0 && cost > left && !on ? rgba(255, 140, 120) : tc2;
            const float ry = small->inkCenterY(p, float(c.y + 49));
            small->draw(float(c.x + 133 - small->measure(p)), ry, p, rc);
            // The on / select2 art has the scrap gear (art 209..227 x 90..108, the same pixels as
            // details_scrap 4..22 x 3..21); the off art has none: draw that gear there, in the price colour.
            if (cost >= 0 && !on && cost > left)
                sk.artPart("img/upgradeUI/details_scrap.png", 4, 3, 22, 21, float(c.x) + 104.5f, float(c.y) + 45, 9, 9, rc);
        } else if (c.kind == kCUndo || c.kind == kCAccept) {
            const bool acc = c.kind == kCAccept;
            const char* art = acc ? "img/upgradeUI/buttons_accept_base.png" : "img/upgradeUI/buttons_undo_base.png";
            const uint32_t tint = on ? rgba(255, 216, 70) : 0xFFFFFFFF;
            if (!sk.art(art, float(c.x), float(c.y), 1.0f, tint)) sk.button(c.x, c.y, c.w, c.h, "", on ? 1 : 0);
            const std::string l = acc ? T("button_accept", "ACCEPT") : T("button_undo", "UNDO");
            const gfx::Font& f = *skin.head;
            f.draw(float(c.x + (c.w - f.measure(l.c_str())) / 2), f.inkCenterY(l.c_str(), float(c.y) + float(c.h) / 2),
                   l.c_str(), on ? rgba(255, 216, 70) : kText);
        }
    }
    // Info card: selected column.
    const int cardH = kHintY - 3 - kCardY;
    hexPanel(qb, kRX, kCardY, kRW, cardH);
    const ShipCell& c = cells[sel];
    const int pad = 6, iw = kRW - 2 * pad;
    int y = kCardY + pad;
    const int lh = kPitch;
    auto titleLine = [&](const std::string& t) {
        body->draw(float(kRX + pad), float(y), fit(*body, t, iw).c_str(), rgba(255, 210, 60));
        y += body->lineHeight() + 3;
    };
    auto para = [&](const std::string& s, int maxLines, uint32_t col) {
        if (s.empty() || maxLines <= 0) return;
        y += wrap(*small, float(kRX + pad), float(y), iw, s, col, maxLines) * kPitch + 3;
    };
    if (c.kind == kCSys || c.kind == kCSub) {
        const data::SystemId id = data::SystemId(c.id);
        const game::SystemState* st = ship.system(id);
        const int have = st ? st->capacity : 0, pend = pendSys_[c.id], mx = run.upgradeMax(id);
        const ItemCard card = systemCard(info, id, have, mx, -1);
        titleLine(card.title);
        // Level table at the bottom: one row per level, level 1 at the bottom.
        const int rowH = 10, rows = mx > 0 ? mx : 1, tableH = rows * rowH + 2;
        const int ty = kCardY + cardH - pad - tableH;
        para(card.desc, (ty - y - 4) / lh, rgba(190, 200, 215));
        const int tx = kRX + pad, costW = 26;
        qb.rect(tx, ty, 7, tableH, rgba(60, 70, 72));
        for (int k = 0; k < rows; ++k) {
            const int L = k + 1, ry = ty + 1 + (rows - 1 - k) * rowH;
            const uint32_t fillc = L <= have ? rgba(120, 230, 90) : L <= have + pend ? rgba(255, 216, 70) : 0;
            if (fillc) qb.rect(tx + 1, ry, 5, rowH - 1, fillc);
            qb.rect(tx + 9, ry + rowH - 1, iw - 9, 1, rgba(90, 110, 112));
            qb.rect(tx + 9 + costW, ry, 1, rowH - 1, rgba(90, 110, 112));
        }
        qb.flush();
        for (int k = 0; k < rows; ++k) {
            const int L = k + 1, ry = ty + 1 + (rows - 1 - k) * rowH;
            const uint32_t col = L <= have ? rgba(150, 240, 130) : L <= have + pend ? rgba(255, 216, 70) : rgba(200, 205, 210);
            const int cost = L <= have ? -1 : run.upgradeCostAt(id, L - 1);  // owned levels: no price
            const std::string cs = cost < 0 ? "-" : fmtInt(cost);
            const float cy = small->inkCenterY("0", float(ry) + float(rowH - 1) / 2);
            small->draw(float(tx + 11), cy, cs.c_str(), col);
            const std::string lt = fit(*small, levelText(info.text, id, L), iw - 9 - costW - 4);
            small->draw(float(tx + 9 + costW + 3), cy, lt.c_str(), col);
        }
    } else if (c.kind == kCReactor) {
        titleLine(T("upgrade_reactor", "Reactor"));
        para(T("reactor_desc", "Provides power to all ship systems."), 7, rgba(190, 200, 215));
        char b[64];
        snprintf(b, sizeof b, tl("Power bars: %d / 25"), ship.reactorBase());
        para(b, 1, kText);
        if (pendReactor_ > 0) {
            snprintf(b, sizeof b, tl("Pending: +%d"), pendReactor_);
            para(b, 1, rgba(255, 216, 70));
        }
        const int cost = game::Run::reactorCostAt(ship.reactorBase() + pendReactor_);
        if (cost >= 0) {
            snprintf(b, sizeof b, tl("Next bar: %d scrap"), cost);
            para(b, 1, kText);
        }
    } else {
        const bool acc = c.kind == kCAccept;
        titleLine(acc ? T("button_accept", "ACCEPT") : T("button_undo", "UNDO"));
        char b[192];
        if (spent > 0) {
            snprintf(b, sizeof b, acc ? tl("Buy the pending upgrades for %d scrap (%d left).") : tl("Cancel the pending upgrades (%d scrap)."),
                     spent, left);
        } else {
            snprintf(b, sizeof b, "%s", tl("No pending upgrades. Press {X} on a system to add a level."));
        }
        para(b, 4, kText);
        para("Closing the screen accepts too.", 2, rgba(190, 200, 215));
    }
    const char* hint = c.kind == kCUndo ? "{LEFTRIGHT}{UPDOWN} Move  {X} Undo all  {L}{R} Tab  {O} Close"
                       : c.kind == kCAccept ? "{LEFTRIGHT}{UPDOWN} Move  {X} Accept  {L}{R} Tab  {O} Close"
                                            : "{X} Buy  {SQ} Undo  {TRI} Undo all  {L}{R} Tab  {O} Done";
    drawShipHints(hint, run.toast);
}

void RunUi::drawShipCrew(const game::Run& run, const game::Ship& ship, const ShipCell* cells, int n) const {
    gfx::QuadBatch& qb = *skin.qb;
    const Skin& sk = skin;
    const data::TextDb* tx = info.text;
    auto T = [&](const char* k, const char* fb) -> std::string { return tx && tx->has(k) ? tx->get(k) : fb; };
    {  // one line over the cards: translations too long for it lose their "Note:" word
        std::string note = tl("Note: press {X} on a crew member to rename.");
        const int room = 3 * 95 - 4;
        if (icons->measureRich(*small, note.c_str()) > room) {
            size_t k = note.find(": ");
            size_t skip = 2;
            if (k == std::string::npos) k = note.find("\xEF\xBC\x9A"), skip = 3;  // full-width colon
            if (k != std::string::npos && k < 20) note = note.substr(k + skip);
            if (icons->measureRich(*small, note.c_str()) > room) {
                while (note.size() > 1 && icons->measureRich(*small, (note + ".").c_str()) > room) gfx::utf8PopBack(note);
                note += ".";
            }
        }
        icons->drawRich(*small, float(kCrewX + 6), float(kCrewY + 4), note.c_str(), rgba(190, 200, 215));
    }
    const int sel = shipSel_[1] < n ? shipSel_[1] : 0;
    for (int i = 0; i < n; ++i) {
        const ShipCell& c = cells[i];
        const bool on = i == sel;
        const game::Crew& cr = ship.crew(c.id);
        sk.box(c.x, c.y, kCardW, kCardH, on);
        qb.rect(c.x + 2, c.y + kCardH - 13, kCardW - 4, 11, rgba(36, 30, 32));
        qb.flush();
        // 2x original size from the full-res menu copy: crisp (3x of the 0.5 copy was blocky).
        sk.crewIn(cr.race.c_str(), cr.female, float(c.x + 2), float(c.y + 2), float(kCardW - 4), float(kCardH - 17), 4.0f);
        const std::string nm = cr.name.empty() ? run.itemTitle(cr.race) : cr.name;
        const gfx::Font& f = body->measure(nm.c_str()) <= kCardW - 6 ? *body : *small;
        const std::string s = fit(f, nm, kCardW - 6);
        sk.centred(f, c.x, int(f.inkCenterY(s.c_str(), float(c.y + kCardH - 8))), kCardW, s.c_str(),
                   on ? rgba(255, 230, 120) : kText);
    }
    // Info: name (race), description, abilities; crew skills below.
    const int skillsH = 6 * 16 + 21, cardH = kHintY - 3 - kCardY - skillsH - 2;
    if (n == 0) {
        hexPanel(qb, kRX, kCardY, kRW, cardH);
        drawShipHints("{L}{R} Tab  {O} Close", run.toast);
        return;
    }
    const game::Crew& cr = ship.crew(cells[sel].id);
    ItemCard card = crewCard(info, cr.race);
    card.title = (cr.name.empty() ? std::string("-") : cr.name) + " (" + card.title + ")";
    char hp[48];
    snprintf(hp, sizeof hp, tl("Health %d / %d"), int(cr.hp + 0.5f), int(cr.traits.maxHp + 0.5f));
    card.stats.insert(card.stats.begin(), hp);
    card.stats.erase(std::remove_if(card.stats.begin(), card.stats.end(),
                                    [](const std::string& s) { return s.find("cost") != std::string::npos || s.find("Cost") != std::string::npos; }),
                     card.stats.end());
    card.icon.clear();
    card.skills.clear();
    drawShipCard(card, kRX, kCardY, kRW, cardH);
    const int sy = kCardY + cardH + 2;
    hexPanel(qb, kRX, sy, kRW, skillsH);
    {
        const std::string h = T("crew_skills", "Crew Skills");  // es "Habilidades de tripulación": small font
        const gfx::Font& hf = body->measure(h.c_str()) <= kRW - 12 ? *body : *small;
        hf.draw(float(kRX + 6), hf.inkCenterY(h.c_str(), float(sy + 9)), h.c_str(), rgba(255, 210, 60));
    }
    static const int kEv[3] = {5, 7, 10}, kSh[3] = {10, 20, 30}, kWp[3] = {10, 15, 20};
    for (int k = 0; k < game::SK_COUNT; ++k) {
        const int lv = cr.skillLevel(k), ry = sy + 17 + k * 16;
        sk.skillIcon(k, lv, float(kRX + 6), float(ry + 1));
        std::string t;
        switch (k) {
            case game::SK_PILOT: t = replaceArg(T("pilot_skill", "Evasion +\\1"), "\\1", fmtInt(kEv[lv])); break;
            case game::SK_ENGINES: t = replaceArg(T("engine_skill", "Evasion +\\1"), "\\1", fmtInt(kEv[lv])); break;
            case game::SK_SHIELDS: t = replaceArg(T("shield_skill", "\\1% faster recharge"), "\\1", fmtInt(kSh[lv])); break;
            case game::SK_WEAPONS: t = replaceArg(T("weapon_skill", "\\1% faster charge"), "\\1", fmtInt(kWp[lv])); break;
            case game::SK_REPAIR:
                t = lv ? replaceArg(T("repair_skilled", "\\1% faster repair"), "\\1", fmtInt(10 * lv)) : T("repair_0", "Increases repair speed");
                break;
            default:
                t = lv ? replaceArg(T("combat_skilled", "\\1% more crew damage"), "\\1", fmtInt(10 * lv)) : T("combat_0", "Increases crew damage");
                break;
        }
        // Text right after the 13 px icon, to 3 px from the rim: "Increases repair speed" (143 px) fits.
        const int tx = kRX + 21, tw = kRW - 21 - 3;
        small->draw(float(tx), float(ry - 2), fit(*small, t, tw).c_str(), lv >= 2 ? rgba(255, 220, 60) : lv ? rgba(150, 240, 130) : kText);
        // XP bar: green toward level 1, then yellow toward mastery.
        const int step = game::skillStep(cr.race, k) > 0 ? game::skillStep(cr.race, k) : 1;
        const int xp = cr.skillXp[k] < 2 * step ? cr.skillXp[k] : 2 * step;
        qb.rect(tx, ry + 11, tw, 3, rgba(40, 46, 58));
        if (xp <= step) qb.rect(tx, ry + 11, tw * xp / step, 3, rgba(110, 230, 90));
        else {
            qb.rect(tx, ry + 11, tw, 3, rgba(110, 230, 90));
            qb.rect(tx, ry + 11, tw * (xp - step) / step, 3, rgba(255, 200, 60));
        }
        qb.flush();
    }
    drawShipHints("{X} Rename  {SQ} Dismiss  {L}{R} Tab  {O} Close", run.toast);
}

void RunUi::drawShipEquipment(const game::Run& run, const game::Ship& ship, const ShipCell* cells, int n) const {
    gfx::QuadBatch& qb = *skin.qb;
    const Skin& sk = skin;
    const data::TextDb* tx = info.text;
    auto T = [&](const char* k, const char* fb) -> std::string { return tx && tx->has(k) ? tx->get(k) : fb; };
    sk.heading(kWepX + 3, kWepY - 12, T("equipment_frame_weapons", "WEAPONS").c_str());
    sk.heading(kWepX + 3, kDroY - 12, T("equipment_frame_drones", "DRONES").c_str());
    sk.heading(kCarX + 3, kCarY - 12, T("equipment_frame_cargo", "CARGO").c_str());
    sk.heading(kAugX + 3, kAugY - 12, T("equipment_frame_augments", "AUGMENTATIONS").c_str());
    const std::string none = T("equipment_no_system", "SYSTEM NOT INSTALLED");
    if (!ship.system(data::SYS_WEAPONS))
        sk.centred(*skin.head, kWepX, int(skin.head->inkCenterY(none.c_str(), float(kWepY + kRowH / 2))), kRowW, none.c_str(), rgba(150, 150, 150));
    if (!ship.system(data::SYS_DRONES))
        sk.centred(*skin.head, kWepX, int(skin.head->inkCenterY(none.c_str(), float(kDroY + kRowH / 2))), kRowW, none.c_str(), rgba(150, 150, 150));
    const int sel = shipSel_[2] < n ? shipSel_[2] : 0;
    // The blueprint name in a cell ("" = empty).
    auto itemOf = [&](const ShipCell& c) -> std::string {
        if (c.kind == kCWeapon) return c.id < int(ship.weapons().size()) ? ship.weapons()[size_t(c.id)].bp->name : "";
        if (c.kind == kCDrone) return c.id < int(ship.drones().size()) ? ship.drones()[size_t(c.id)].bp->name : "";
        if (c.kind == kCCargo) return c.id < int(run.cargo.size()) ? run.cargo[size_t(c.id)] : "";
        if (c.kind == kCAug) return c.id < int(run.augments().size()) ? run.augments()[size_t(c.id)] : "";
        return "";
    };
    auto shortName = [&](const std::string& nm) -> std::string {
        if (!info.bps) return nm;
        if (const data::WeaponBlueprint* w = info.bps->weapon(nm.c_str())) {
            if (!w->shortId.empty() && tx && tx->has(w->shortId.c_str())) return tx->get(w->shortId.c_str());
            if (!w->shortText.empty()) return w->shortText;
        }
        if (const data::DroneBlueprint* d = info.bps->drone(nm.c_str())) {
            if (!d->shortId.empty() && tx && tx->has(d->shortId.c_str())) return tx->get(d->shortId.c_str());
            if (!d->shortText.empty()) return d->shortText;
        }
        return run.itemTitle(nm);
    };
    // Augment slots: 3 bars, the empty ones too.
    for (int i = int(run.augments().size()); i < 3; ++i) sk.art("img/upgradeUI/Equipment/box_augment_off.png", float(kAugX + 14), float(kAugY + 12 + i * 25));
    for (int i = 0; i < n; ++i) {
        const ShipCell& c = cells[i];
        const bool on = i == sel, picked = c.kind == pickKind_ && c.id == pickId_;
        const std::string item = itemOf(c);
        if (c.kind == kCAug) {
            sk.art(on ? "img/upgradeUI/Equipment/box_augment_selected.png" : "img/upgradeUI/Equipment/box_augment_on.png", float(c.x), float(c.y));
            const std::string t = fit(*small, run.itemTitle(item), c.w - 12);
            small->draw(float(c.x + 8), small->inkCenterY(t.c_str(), float(c.y) + 10), t.c_str(), on ? rgba(255, 230, 120) : kText);
            continue;
        }
        const bool isDrone = info.bps && info.bps->drone(item.c_str());
        // Same look as the store's sell tab: plain box, art in the top part, name at the bottom.
        sk.box(c.x, c.y, c.w, c.h, on || picked, item.empty());
        if (item.empty()) continue;
        const ItemCard card = cardByName(info, item);
        const uint32_t tint = picked ? rgba(150, 150, 150) : 0xFFFFFFFF;
        const float ix = float(c.x + 3), iy = float(c.y + 2), iw = float(c.w - 6), ih = float(c.h - 18);  // 4 px above the name
        if (!card.crewRace.empty()) sk.crewIn(card.crewRace.c_str(), false, ix, iy, iw, ih, 2.0f);
        else if (!card.icon.empty())  // drones 2x (small art), weapons 1x, as in the store
            sk.itemIcon(card.icon.c_str(), card.srcX, card.srcY, card.srcW, card.srcH, ix, iy, iw, ih, !isDrone, isDrone ? 2.0f : 1.0f, tint);
        std::string s = shortName(item);
        if (small->measure(s.c_str()) > c.w - 6) {  // cut with a dot (full name on the info card)
            while (s.size() > 2 && small->measure((s + ".").c_str()) > c.w - 6) gfx::utf8PopBack(s);
            while (s.size() > 1 && s.back() == ' ') s.pop_back();
            s += ".";
        }
        sk.centred(*small, c.x, int(float(c.y + c.h) - small->lineHeight() - 2), c.w, s.c_str(),
                   picked || on ? rgba(255, 216, 70) : kText);
        if (picked) {  // lifted: a yellow frame around the box
            const uint32_t y = rgba(255, 216, 70);
            qb.rect(c.x - 2, c.y - 2, c.w + 4, 1, y);
            qb.rect(c.x - 2, c.y + c.h + 1, c.w + 4, 1, y);
            qb.rect(c.x - 2, c.y - 2, 1, c.h + 4, y);
            qb.rect(c.x + c.w + 1, c.y - 2, 1, c.h + 4, y);
            qb.flush();
        }
    }
    // Info card (+ the game's tip for the item, if any).
    const int full = kHintY - 3 - kCardY;
    std::string nm, tip;
    ItemCard card;
    if (n > 0) {
        const ShipCell& c = cells[sel];
        nm = itemOf(c);
        if (!nm.empty()) {
            card = cardByName(info, nm);
            if (info.bps) {
                const data::WeaponBlueprint* w = info.bps->weapon(nm.c_str());
                const data::DroneBlueprint* d = info.bps->drone(nm.c_str());
                const std::string& id = w ? w->tipId : d ? d->tipId : std::string();
                if (!id.empty() && tx && tx->has(id.c_str())) tip = tx->get(id.c_str());
            }
        } else {
            card.title = c.kind == kCWeapon ? "Empty weapon slot" : c.kind == kCDrone ? "Empty drone slot" : "Empty cargo slot";
            card.desc = c.kind == kCCargo ? "Weapons and drones that don't fit a slot wait here."
                                           : "Move a weapon or drone here from cargo or another slot.";
        }
    }
    int tipH = 0;
    int tipLines = 0;
    if (!tip.empty()) {
        tipLines = wrap(*small, 0, 0, kRW - 12, tip, 0, 1 << 20, true);
        if (tipLines > 6) tipLines = 6;  // the item card keeps most of the column
        tipH = tipLines * kPitch + 12;
    }
    drawShipCard(card, kRX, kCardY, kRW, full - (tipH ? tipH + 2 : 0));
    if (tipH) {
        const int ty = kCardY + full - tipH;
        hexPanel(qb, kRX, ty, kRW, tipH);
        wrap(*small, float(kRX + 6), float(ty + 5), kRW - 12, tip, rgba(190, 200, 215), tipLines);
    }
    const char* hint = pickKind_ >= 0 ? "{DPAD} Move  {X} Drop here  {O} Cancel"
                       : n > 0 && cells[sel].kind == kCAug ? "{DPAD} Move  {L}{R} Tab  {O} Close"
                                                          : "{DPAD} Move  {X} Pick up  {L}{R} Tab  {O} Close";
    drawShipHints(hint, run.toast);
}

}  // namespace ui
