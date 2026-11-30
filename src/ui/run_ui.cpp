#include "ui/run_ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

namespace ui {

namespace {
uint32_t rgba(int r, int g, int b, int a = 255) {
    return uint32_t(r * a / 255) | (uint32_t(g * a / 255) << 8) | (uint32_t(b * a / 255) << 16) | (uint32_t(a) << 24);
}
// Star map area on screen.
constexpr float kMapX = 34, kMapY = 44, kMapW = 412, kMapH = 178;
float mx(float x) { return kMapX + x * kMapW; }
float my(float y) { return kMapY + y * kMapH; }

void frame(gfx::QuadBatch& qb, int x, int y, int w, int h, uint32_t fill, uint32_t edge) {
    qb.rect(x, y, w, h, fill);
    qb.rect(x, y, w, 1, edge);
    qb.rect(x, y + h - 1, w, 1, edge);
    qb.rect(x, y, 1, h, edge);
    qb.rect(x + w - 1, y, 1, h, edge);
}

void line(gfx::QuadBatch& qb, float x0, float y0, float x1, float y1, uint32_t c) {
    float dx = x1 - x0, dy = y1 - y0;
    int n = int(fmaxf(fabsf(dx), fabsf(dy)));
    for (int i = 0; i <= n; i += 2) {
        float f = n ? float(i) / float(n) : 0;
        qb.rect(int(x0 + dx * f), int(y0 + dy * f), 1, 1, c);
    }
}
// w px wide; dash > 0: `dash` px on, `dash` px off.
void thickLine(gfx::QuadBatch& qb, float x0, float y0, float x1, float y1, uint32_t c, int w, int dash) {
    float dx = x1 - x0, dy = y1 - y0;
    int n = int(fmaxf(fabsf(dx), fabsf(dy)));
    for (int i = 0; i <= n; ++i) {
        if (dash > 0 && (i / dash) % 2) continue;
        float f = n ? float(i) / float(n) : 0;
        qb.rect(int(x0 + dx * f) - w / 2, int(y0 + dy * f) - w / 2, w, w, c);
    }
}
}  // namespace

namespace {
const char* const kResTex[4][2] = {
    {"img/statusUI/top_scrap.png", "img/statusUI/top_scrap_red.png"},
    {"img/statusUI/top_fuel_on.png", "img/statusUI/top_fuel_on_red.png"},
    {"img/statusUI/top_missiles_on.png", "img/statusUI/top_missiles_on_red.png"},
    {"img/statusUI/top_drones_on.png", "img/statusUI/top_drones_on_red.png"},
};
int tokenKind(const char* s, int len) {
    if (len == 7 && !strncmp(s, "{SCRAP}", 7)) return 0;
    if (len == 6 && !strncmp(s, "{FUEL}", 6)) return 1;
    if (len == 10 && !strncmp(s, "{MISSILES}", 10)) return 2;
    if (len == 8 && !strncmp(s, "{DRONES}", 8)) return 3;
    return -1;
}
}  // namespace

const char* const kUiIcon[4] = {"img/ui_icons/icon_scrap.png", "img/ui_icons/icon_fuel.png",
                                 "img/ui_icons/icon_missiles.png", "img/ui_icons/icon_drones.png"};

int RunUi::resBox(int kind, float x, float y, int value, bool low) const {
    const gfx::Texture* t = tc ? tc->get(kResTex[kind][low ? 1 : 0]) : nullptr;
    char b[16];
    snprintf(b, sizeof b, "%d", value);
    const gfx::Font& f = *body;
    if (!t) {
        f.draw(x, y, b, rgba(230, 230, 235));
        return f.measure(b) + 6;
    }
    plat::Sprite sp{floorf(x), floorf(y), float(t->w), float(t->h), 0, 0, float(t->w), float(t->h), 0xFFFFFFFF};
    plat::drawSprites(t->handle, &sp, 1, false);
    // Number centred in the box's dark window (measured on the art: counters x 38-68 of 80,
    // y 8-31 of 40; scrap x 39-125 of 135, y 13-43 of 55).
    const float cx = kind == 0 ? 0.607f : 0.665f, cy = kind == 0 ? 0.51f : 0.49f;
    float tx = x + float(t->w) * cx - float(f.measure(b)) / 2;
    float ty = f.inkCenterY(b, y + float(t->h) * cy);
    f.draw(floorf(tx + 0.5f), ty, b, low ? rgba(255, 110, 90) : rgba(235, 240, 245));
    // Advance = visible box only: the art has ~4 px (left) + ~5 px (right) of transparent glow.
    return t->w - 8;
}

int RunUi::richPitch(const gfx::Font& f, const char* s) const {
    return strchr(s, '{') && f.lineHeight() < kIconPx ? kIconPx : f.lineHeight();
}

int RunUi::drawRich(const gfx::Font& f, float x, float y, int maxW, const char* s, uint32_t color, bool measureOnly) const {
    // Words separated by spaces; a word may be (or start with) an icon token. Icons are the
    // game's white ui_icons drawn 1:1 (crisp), tinted green before "+n", red before "-n".
    const int lh = richPitch(f, s), icon = kIconPx;
    // Icon rows: digits' ink centred on the icon (one baseline for the whole row).
    const float textDy = lh > f.lineHeight() ? f.inkCenterY("0", float(lh) / 2) : 0.0f;
    float cx = x;
    int lines = 1;
    const float space = float(f.measure(" "));
    char word[128];
    while (*s) {
        while (*s == ' ') ++s;
        if (!*s) break;
        int n = 0;
        while (s[n] && s[n] != ' ' && n < int(sizeof word) - 1) ++n;
        memcpy(word, s, size_t(n));
        word[n] = 0;
        s += n;
        // split leading token
        int tk = -1, tl = 0;
        if (word[0] == '{') {
            const char* e = strchr(word, '}');
            if (e) {
                tl = int(e - word) + 1;
                tk = tokenKind(word, tl);
                if (tk < 0) tl = 0;
            }
        }
        const char* rest = word + tl;
        float w = float(f.measure(rest)) + (tk >= 0 ? float(icon) + 1 : 0);
        if (maxW > 0 && cx > x && cx + w > x + float(maxW)) {
            cx = x;
            y += float(lh);
            ++lines;
        }
        if (!measureOnly) {
            if (tk >= 0) {
                const gfx::Texture* t = tc ? tc->get(kUiIcon[tk]) : nullptr;
                if (t) {
                    uint32_t tint = rest[0] == '-' ? rgba(255, 95, 80) : rest[0] == '+' ? rgba(120, 255, 120) : 0xFFFFFFFF;
                    plat::Sprite sp{floorf(cx), floorf(y + float(lh - icon) / 2), float(icon), float(icon), 0, 0,
                                    float(t->w), float(t->h), tint};
                    plat::drawSprites(t->handle, &sp, 1, false);
                }
            }
            f.draw(floorf(cx + (tk >= 0 ? float(icon) + 1 : 0)), floorf(y + textDy), rest, color);
        }
        cx += w + space;
    }
    return lines;
}

bool RunUi::active(const game::Run& run) const {
    if (!run.active()) return false;
    using P = game::Run::Phase;
    return mapOpen || shipOpen || run.phase() == P::Event || run.phase() == P::Store || run.phase() == P::SectorSelect ||
           run.phase() == P::GameOver;
}

int RunUi::shipRows(const game::Run& run, ShipRow* out, int max) const {
    const game::Ship& s = *run.player();
    int n = 0;
    auto add = [&](int k, int id) {
        if (n < max) out[n++] = ShipRow{k, id};
    };
    add(0, 0);
    for (int id = 0; id < data::SYS_COUNT; ++id)
        if (s.system(data::SystemId(id))) add(1, id);
    for (int i = 0; i < int(s.weapons().size()); ++i) add(2, i);
    for (int i = 0; i < int(s.drones().size()); ++i) add(3, i);
    for (int i = 0; i < int(run.augments().size()); ++i) add(6, i);
    for (int i = 0; i < int(run.cargo.size()); ++i) add(4, i);
    for (int i = 0; i < s.crewCount(); ++i)
        if (s.crew(i).alive && !s.hostile(s.crew(i)) && !s.crew(i).traits.drone) add(5, i);
    return n;
}

namespace {
// Rename keyboard: 5 rows x 13 keys; last row ends with space.
const char* const kKeys[5] = {"ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "abcdefghijklm", "nopqrstuvwxyz", "0123456789-' "};
constexpr int kKeyCols = 13, kKeyRows = 5, kNameMax = 14;
}  // namespace

void RunUi::updateRename(game::Run& run, const plat::InputState& in) {
    using namespace plat;
    if (in.pressed & BTN_LEFT) keyX_ = (keyX_ + kKeyCols - 1) % kKeyCols;
    if (in.pressed & BTN_RIGHT) keyX_ = (keyX_ + 1) % kKeyCols;
    if (in.pressed & BTN_UP) keyY_ = (keyY_ + kKeyRows - 1) % kKeyRows;
    if (in.pressed & BTN_DOWN) keyY_ = (keyY_ + 1) % kKeyRows;
    if ((in.pressed & BTN_CROSS) && int(nameBuf_.size()) < kNameMax) nameBuf_ += kKeys[keyY_][keyX_];
    if ((in.pressed & BTN_SQUARE) && !nameBuf_.empty()) nameBuf_.pop_back();
    if (in.pressed & BTN_CIRCLE) renameCrew_ = -1;  // cancel
    if (in.pressed & (BTN_START | BTN_TRIANGLE)) {
        // Trim spaces; an empty name keeps the old one.
        size_t a = nameBuf_.find_first_not_of(' '), b = nameBuf_.find_last_not_of(' ');
        if (a != std::string::npos) run.renameCrew(renameCrew_, nameBuf_.substr(a, b - a + 1));
        renameCrew_ = -1;
    }
}

void RunUi::drawRename(gfx::QuadBatch& qb) const {
    const int kw = 24, kh = 18;
    const int w = kKeyCols * kw + 20, h = kKeyRows * kh + 70;
    const int x = (plat::kScreenW - w) / 2, y = (plat::kScreenH - h) / 2;
    frame(qb, x, y, w, h, rgba(8, 14, 28, 250), rgba(150, 200, 255));
    qb.rect(x + 10, y + 26, w - 20, 18, rgba(0, 0, 0, 255));
    for (int r = 0; r < kKeyRows; ++r)
        for (int c = 0; c < kKeyCols; ++c) {
            int kx = x + 10 + c * kw, ky = y + 52 + r * kh;
            bool on = r == keyY_ && c == keyX_;
            qb.rect(kx + 1, ky + 1, kw - 2, kh - 2, on ? rgba(255, 200, 60) : rgba(40, 55, 85));
        }
    qb.flush();
    title->draw(float(x + 10), float(y + 6), "RENAME CREW", rgba(150, 200, 255));
    std::string shown = nameBuf_ + "_";
    body->draw(float(x + 14), float(y + 28), shown.c_str(), rgba(255, 255, 255));
    for (int r = 0; r < kKeyRows; ++r)
        for (int c = 0; c < kKeyCols; ++c) {
            char k[2] = {kKeys[r][c], 0};
            const char* lbl = k[0] == ' ' ? "_" : k;
            bool on = r == keyY_ && c == keyX_;
            int kx = x + 10 + c * kw, ky = y + 52 + r * kh;
            body->draw(float(kx + (kw - body->measure(lbl)) / 2), float(ky + 2), lbl, on ? rgba(20, 20, 20) : rgba(230, 235, 245));
        }
    icons->drawRich(*small, float(x + 10), float(y + h - 14), "{DPAD} Key  {X} Type  {SQ} Delete  {START} Done  {O} Cancel",
                    rgba(200, 205, 215));
}

// Window footer: key hints left, the toast right-aligned; a toast too long to fit beside the
// hints replaces them until it is cleared.
void RunUi::drawFooter(int x, int y, int w, const char* hint, const std::string& toast) const {
    const int tw = toast.empty() ? 0 : small->measure(toast.c_str());
    if (!tw || icons->measureRich(*small, hint) + tw + 30 <= w)
        icons->drawRich(*small, float(x + 10), float(y), hint, rgba(200, 205, 215));
    if (tw) small->draw(float(x + w - 10 - tw), float(y), toast.c_str(), rgba(255, 220, 120));
}

void RunUi::updateShip(game::Run& run, const plat::InputState& in) {
    using namespace plat;
    if (renameCrew_ >= 0) {
        updateRename(run, in);
        return;
    }
    ShipRow rows[64];
    int n = shipRows(run, rows, 64);
    if (in.pressed & BTN_DOWN) sel_ = (sel_ + 1) % n;
    if (in.pressed & BTN_UP) sel_ = (sel_ + n - 1) % n;
    if (in.pressed & BTN_CIRCLE) {
        shipOpen = false;
        return;
    }
    if (in.pressed & (BTN_UP | BTN_DOWN | BTN_CROSS)) run.toast.clear();  // it may cover the hints
    if (!(in.pressed & BTN_CROSS)) return;
    const ShipRow& r = rows[sel_ < n ? sel_ : 0];
    bool ok = false;
    switch (r.kind) {
        case 0: ok = run.upgradeReactor(); break;
        case 1: ok = run.upgrade(data::SystemId(r.id)); break;
        case 2: ok = run.unequipWeapon(r.id); break;
        case 3: ok = run.unequipDrone(r.id); break;
        case 4: ok = run.equipCargo(r.id); break;
        case 6: return;  // augments: info only
        case 5:
            renameCrew_ = r.id;
            nameBuf_ = run.player()->crew(r.id).name;
            keyX_ = keyY_ = 0;
            return;
    }
    if (!ok && run.toast.empty()) run.toast = "Can't do that (scrap, max level or no space).";
    if (audio) audio->play(ok ? (r.kind <= 1 ? "upgradeSystem" : "acceptUpgrades") : "powerUpFail");
    int n2 = shipRows(run, rows, 64);
    if (sel_ >= n2) sel_ = n2 - 1;
}

// Item card: icon + title on top, the game's description, then the computed stats.
void RunUi::drawCard(gfx::QuadBatch& qb, const ItemCard& c, int x, int y, int w, int h) const {
    frame(qb, x, y, w, h, rgba(6, 10, 20, 235), rgba(70, 90, 130));
    qb.flush();
    if (!c.valid()) return;
    const int pad = 6, lh = small->lineHeight() + 1;
    int tx = x + pad;
    const int iconBox = 36;
    if (!c.icon.empty() && tc) {
        if (const gfx::Texture* t = tc->get(c.icon.c_str())) {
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
                sc = sc >= 2.0f ? 2.0f : sc >= 1.0f ? 1.0f : sc;
                const float dw = floorf(fw * sc), dh = floorf(fh * sc);
                plat::Sprite sp{float(x + pad) + floorf((float(iconBox) - dw) / 2), float(y + pad) + floorf((float(iconBox) - dh) / 2),
                                dw, dh, u0, v0, u1, v1, 0xFFFFFFFF};
                plat::drawSprites(t->handle, &sp, 1, false);
            }
            tx = x + pad + iconBox + 6;
        }
    }
    const int tw = x + w - pad - tx;
    const gfx::Font& tf = *body;
    const int tl = tf.drawWrapped(0, 0, tw, c.title.c_str(), 0, 0, 3, true);
    const int shown = tl > 3 ? 3 : tl;
    const int titleH = shown * tf.lineHeight();
    float ty = float(y + pad) + (tx > x + pad ? floorf((float(iconBox) - float(titleH)) / 2) : 0.0f);
    if (ty < float(y + pad)) ty = float(y + pad);
    tf.drawWrapped(float(tx), ty, tw, c.title.c_str(), rgba(255, 210, 60), 0, 3);
    int cy = y + pad + (tx > x + pad ? iconBox : titleH) + 4;
    const int iw = w - 2 * pad;
    // Stats: consecutive ones share a line while they fit.
    std::vector<std::string> lines;
    for (const std::string& st : c.stats) {
        if (!lines.empty() && small->measure((lines.back() + "   " + st).c_str()) <= iw) lines.back() += "   " + st;
        else lines.push_back(st);
    }
    const int statsH = int(lines.size()) * lh;
    const int bottom = y + h - pad;
    int descLines = (bottom - cy - statsH - 4) / lh;
    if (descLines < 0) descLines = 0;
    const int full = c.desc.empty() ? 0 : small->drawWrapped(0, 0, iw, c.desc.c_str(), 0, 0, 1 << 20, true);
    if (full > 0 && descLines > 0) {
        const int n = full < descLines ? full : descLines;
        small->drawWrapped(float(x + pad), float(cy), iw, c.desc.c_str(), rgba(190, 200, 215), 0, n);
        cy += n * lh + 4;
    }
    for (const std::string& st : lines) {
        if (cy + lh > bottom + 1) break;
        small->draw(float(x + pad), float(cy), st.c_str(), rgba(235, 238, 245));
        cy += lh;
    }
}

namespace {
constexpr int kListW = 200;  // list column of the ship screen and store; the item card takes the rest
}

void RunUi::drawShip(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const {
    const int x = 20, y = 14, w = 440, h = 236;
    frame(qb, x, y, w, h, rgba(10, 16, 30, 240), rgba(150, 170, 220));
    qb.flush();
    title->draw(float(x + 10), float(y + 10), "SHIP", rgba(150, 200, 255));
    drawResources(run, ship, float(x + 60), float(y + 8));
    ShipRow rows[64];
    int n = shipRows(run, rows, 64);
    const int lh = small->lineHeight() + 1;
    const int visible = (h - 58) / lh;
    int first = sel_ - visible / 2;
    if (first > n - visible) first = n - visible;
    if (first < 0) first = 0;
    int ry = y + 38;
    const char* action = nullptr;
    ItemCard card;
    const ItemInfoSources& is = info;
    for (int i = first; i < n && i < first + visible; ++i) {
        const ShipRow& r = rows[i];
        char label[96], right[32] = "";
        int level = 0, cap = 0;
        switch (r.kind) {
            case 0:
                snprintf(label, sizeof label, "Reactor");
                level = ship.reactorBase();
                cap = 25;
                if (run.reactorCost() >= 0) snprintf(right, sizeof right, "%d", run.reactorCost());
                break;
            case 1: {
                const game::SystemState* s = ship.system(data::SystemId(r.id));
                snprintf(label, sizeof label, "%s", systemTitle(info, data::SystemId(r.id)).c_str());
                level = s ? s->capacity : 0;
                cap = ship.systemMax(data::SystemId(r.id));
                int c = run.upgradeCost(data::SystemId(r.id));
                snprintf(right, sizeof right, c >= 0 ? "%d" : "MAX", c);
                break;
            }
            case 2: snprintf(label, sizeof label, "W%d %s", r.id + 1, run.itemTitle(ship.weapons()[size_t(r.id)].bp->name).c_str()); break;
            case 3: snprintf(label, sizeof label, "D%d %s", r.id + 1, run.itemTitle(ship.drones()[size_t(r.id)].bp->name).c_str()); break;
            case 4: snprintf(label, sizeof label, "Cargo: %s", run.itemTitle(run.cargo[size_t(r.id)]).c_str()); break;
            case 6: snprintf(label, sizeof label, "Augment: %s", run.itemTitle(run.augments()[size_t(r.id)]).c_str()); break;
            case 5: {
                const game::Crew& c = ship.crew(r.id);
                snprintf(label, sizeof label, "%s (%s)", c.name.empty() ? "-" : c.name.c_str(), run.itemTitle(c.race).c_str());
                snprintf(right, sizeof right, "%d HP", int(c.hp + 0.5f));
                break;
            }
        }
        if (i == sel_) {
            qb.rect(x + 6, ry, kListW - 6, lh, rgba(60, 90, 140, 160));
            qb.flush();
        }
        uint32_t col = i == sel_ ? rgba(255, 210, 60) : rgba(230, 230, 235);
        {  // keep the label inside the list column
            const int maxW = cap > 0 ? 106 - 16 : kListW - 22 - (right[0] ? small->measure(right) + 8 : 0);
            for (size_t L = strlen(label); L > 2 && small->measure(label) > maxW; --L) label[L - 1] = 0;
        }
        small->draw(float(x + 12), float(ry), label, col);
        if (cap > 0) {  // level pips
            const int step = cap > 12 ? 3 : 5, pw = step - (cap > 12 ? 1 : 1);
            for (int b = 0; b < cap && b < 25; ++b)
                qb.rect(x + 106 + b * step, ry + 3, pw, lh - 6, b < level ? rgba(110, 230, 90) : rgba(50, 55, 65));
            qb.flush();
        }
        if (right[0]) small->draw(float(x + kListW - 8 - small->measure(right)), float(ry), right, col);
        ry += lh;
    }
    {  // the selected row's card
        const ShipRow& r = rows[sel_ < n ? sel_ : 0];
        switch (r.kind) {
            case 0: card = reactorCard(ship.reactorBase(), run.reactorCost()); action = run.reactorCost() >= 0 ? "Upgrade" : nullptr; break;
            case 1: {
                const game::SystemState* s = ship.system(data::SystemId(r.id));
                const int c = run.upgradeCost(data::SystemId(r.id));
                card = systemCard(is, data::SystemId(r.id), s ? s->capacity : 0, ship.systemMax(data::SystemId(r.id)), c);
                action = c >= 0 ? "Upgrade" : nullptr;
                break;
            }
            case 2: card = weaponCard(is, *ship.weapons()[size_t(r.id)].bp); action = "To cargo"; break;
            case 3: card = droneCard(is, *ship.drones()[size_t(r.id)].bp); action = "To cargo"; break;
            case 4: card = cardByName(is, run.cargo[size_t(r.id)]); action = "Equip"; break;
            case 6: card = cardByName(is, run.augments()[size_t(r.id)]); break;
            case 5: {
                const game::Crew& c = ship.crew(r.id);
                card = crewCard(is, c.race);
                card.title = (c.name.empty() ? std::string("-") : c.name) + " (" + card.title + ")";
                char hp[40];
                snprintf(hp, sizeof hp, "HP %d / %d", int(c.hp + 0.5f), int(c.traits.maxHp + 0.5f));
                card.stats.insert(card.stats.begin(), hp);
                action = "Rename";
                break;
            }
        }
    }
    drawCard(qb, card, x + kListW + 4, y + 34, w - kListW - 10, h - 54);
    char hint[96];
    snprintf(hint, sizeof hint, "{UPDOWN} Choose  %s%s%s  {O} Close", action ? "{X} " : "", action ? action : "", "");
    drawFooter(x, y + h - 16, w, hint, run.toast);
    if (renameCrew_ >= 0) drawRename(qb);
}

namespace {

// Store list: the stock, then what can be sold (weapons, drones, augments, cargo).
enum class StoreRow { Stock, Weapon, Drone, Augment, Cargo };

// List row -> section and the index within it.
StoreRow storeRow(const game::Run& run, const game::Ship& ship, int row, int& index) {
    const int sizes[] = {int(run.store().size()), int(ship.weapons().size()), int(ship.drones().size()),
                         int(run.augments().size())};
    int s = 0;
    for (; s < 4 && row >= sizes[s]; ++s) row -= sizes[s];
    index = row;
    return StoreRow(s);
}

}  // namespace

int RunUi::storeRows(const game::Run& run, const game::Ship& ship) const {
    return int(run.store().size() + ship.weapons().size() + ship.drones().size() + run.augments().size() +
               run.cargo.size());
}

void RunUi::update(game::Run& run, const plat::InputState& in) {
    using namespace plat;
    using P = game::Run::Phase;
    if (int(run.phase()) != lastPhase_) {
        lastPhase_ = int(run.phase());
        sel_ = 0;
        scroll_ = 0;
    }
    if (run.phase() == P::Event && lastDialog_ != run.dialogId) {  // new dialog text
        lastDialog_ = run.dialogId;
        sel_ = 0;
        scroll_ = 0;
    }
    if (!mapOpen) sectorView = false;
    if (mapOpen && sectorView) {  // the sector map, viewed from the star map
        if (in.pressed & (BTN_CIRCLE | BTN_R)) sectorView = false;
        return;
    }
    if (mapOpen) {
        updateMap(run, in);
        return;
    }
    if (shipOpen) {
        updateShip(run, in);
        return;
    }
    switch (run.phase()) {
        case P::Event: {
            int n = int(run.choices().size());
            if (n == 0) return;
            if (in.pressed & BTN_DOWN) sel_ = (sel_ + 1) % n;
            if (in.pressed & BTN_UP) sel_ = (sel_ + n - 1) % n;
            if (in.pressed & BTN_R) scroll_ += 2;
            if (in.pressed & BTN_L) scroll_ = scroll_ > 2 ? scroll_ - 2 : 0;
            if (in.pressed & BTN_CROSS) run.choose(sel_);
            break;
        }
        case P::Store: {
            const game::Ship& ship = *run.player();
            int n = storeRows(run, ship);
            if (n == 0) return;
            if (in.pressed & BTN_DOWN) sel_ = (sel_ + 1) % n;
            if (in.pressed & BTN_UP) sel_ = (sel_ + n - 1) % n;
            if (in.pressed & (BTN_UP | BTN_DOWN | BTN_CROSS)) run.toast.clear();
            if (in.pressed & BTN_CROSS) {
                int i;
                const StoreRow kind = storeRow(run, ship, sel_, i);
                bool ok = false;
                const char* sound = "sell";
                switch (kind) {
                    case StoreRow::Stock: {
                        const bool repair = run.store()[size_t(i)].kind == game::StoreItem::Repair;
                        sound = repair ? "repairShip" : "buy";
                        ok = run.buy(i);
                        break;
                    }
                    case StoreRow::Weapon: ok = run.sellWeapon(i); break;
                    case StoreRow::Drone: ok = run.sellDrone(i); break;
                    case StoreRow::Augment: ok = run.sellAugment(i); break;
                    case StoreRow::Cargo: ok = run.sellCargo(i); break;
                }
                if (audio) audio->play(ok ? sound : "powerUpFail");
                if (sel_ >= storeRows(run, ship)) sel_ = storeRows(run, ship) - 1;
                if (sel_ < 0) sel_ = 0;
            }
            if (in.pressed & BTN_CIRCLE) run.leaveStore();
            break;
        }
        case P::SectorSelect: {  // choices are listed top to bottom
            int n = int(run.nextSectors().size());
            if (in.pressed & (BTN_DOWN | BTN_RIGHT)) sel_ = (sel_ + 1) % n;
            if (in.pressed & (BTN_UP | BTN_LEFT)) sel_ = (sel_ + n - 1) % n;
            if (in.pressed & BTN_CROSS) run.pickSector(sel_);
            break;
        }
        case P::GameOver:
            if (in.pressed & BTN_CROSS) wantNewRun = true;
            break;
        default: break;
    }
}

void RunUi::updateMap(game::Run& run, const plat::InputState& in) {
    using namespace plat;
    using P = game::Run::Phase;
    const auto& bs = run.beacons();
    const game::Beacon& cur = bs[size_t(run.current())];
    if (mapSel_ < 0 || mapSel_ >= int(bs.size())) mapSel_ = cur.links.empty() ? run.current() : cur.links[0];
    // Selectable: linked beacons, plus visited ones with FTL_JUMPER.
    if (!run.reachable(mapSel_) && !cur.links.empty()) mapSel_ = cur.links[0];
    // D-pad: nearest reachable beacon in that direction from the selection.
    int dx = (in.pressed & BTN_RIGHT ? 1 : 0) - (in.pressed & BTN_LEFT ? 1 : 0);
    int dy = (in.pressed & BTN_DOWN ? 1 : 0) - (in.pressed & BTN_UP ? 1 : 0);
    if (dx || dy) {
        const game::Beacon& s = bs[size_t(mapSel_)];
        int best = -1;
        float bestScore = 1e9f;
        for (int l = 0; l < int(bs.size()); ++l) {
            if (l == mapSel_ || !run.reachable(l)) continue;
            float vx = (bs[size_t(l)].x - s.x) * kMapW, vy = (bs[size_t(l)].y - s.y) * kMapH;
            float along = vx * float(dx) + vy * float(dy), perp = fabsf(vx * float(dy) - vy * float(dx));
            if (along <= 0) continue;
            float score = along + 2 * perp;
            if (score < bestScore) {
                bestScore = score;
                best = l;
            }
        }
        if (best >= 0) mapSel_ = best;
    }
    if (in.pressed & BTN_CIRCLE) {
        mapOpen = false;
        return;
    }
    if (in.pressed & BTN_R) {
        sectorView = true;
        return;
    }
    if (in.pressed & BTN_TRIANGLE && run.atExit() && run.phase() == P::Map) {
        mapOpen = false;
        run.openSectorSelect();
        return;
    }
    if (in.pressed & BTN_TRIANGLE && run.atExit() && run.phase() == P::Combat && run.fleeNextSector()) {
        fleeTarget = run.current();  // main stops the fight
        mapOpen = false;
        mapSel_ = -1;
        return;
    }
    // At a store SQUARE opens it, so the distress call / wait moves to TRIANGLE there (without it
    // a ship with no fuel and no scrap could never leave).
    const bool altWait = run.canOpenStore() && !run.atExit();
    if (altWait && in.pressed & BTN_TRIANGLE && run.fuel <= 0) run.waitForRescue();
    else if (altWait && in.pressed & BTN_TRIANGLE && run.canWait()) {
        run.waitTurn();
        if (run.phase() != P::Map) mapOpen = false;
        return;
    }
    if (in.pressed & BTN_SQUARE && run.canOpenStore()) {
        mapOpen = false;
        sel_ = 0;
        run.openStore();
        return;
    }
    if (in.pressed & BTN_SQUARE && run.fuel <= 0 && run.phase() == P::Map) run.waitForRescue();
    else if (in.pressed & BTN_SQUARE && run.canWait()) {
        run.waitTurn();
        if (run.phase() != P::Map) mapOpen = false;
    }
    if (in.pressed & BTN_CROSS) {
        int target = mapSel_;
        if (run.phase() == P::Combat) {
            if (run.fleeTo(target)) {
                fleeTarget = target;
                mapOpen = false;
                mapSel_ = -1;
            }
        } else if (run.jump(target)) {
            mapOpen = false;
            mapSel_ = -1;
        }
    }
}

void RunUi::drawResources(const game::Run& run, const game::Ship& ship, float x, float y, bool fuelOnly) const {
    float cx = x;
    if (fuelOnly) {  // jump map: the header leaves no room for more
        resBox(1, cx, y, run.fuel, run.fuel <= 3);
        return;
    }
    cx += float(resBox(0, cx, y - 4, run.scrap)) + 5;  // scrap art has less right margin
    cx += float(resBox(1, cx, y, run.fuel, run.fuel <= 3)) + 2;
    cx += float(resBox(2, cx, y, ship.missiles(), ship.missiles() == 0)) + 2;
    cx += float(resBox(3, cx, y, ship.droneParts(), ship.droneParts() == 0)) + 10;
    char buf[32];
    snprintf(buf, sizeof buf, "HULL %d/%d", ship.hull(), ship.hullMax());
    if (cx + float(small->measure(buf)) < float(plat::kScreenW - 4))
        small->draw(cx, small->inkCenterY(buf, y + 10), buf, rgba(220, 225, 235));
}

void RunUi::draw(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const {
    if (!run.active() || !title || !body || !small || !icons) return;
    using P = game::Run::Phase;
    if (mapOpen && sectorView) {
        drawSectorMap(run, qb, false);
        return;
    }
    if (mapOpen) {
        drawMap(run, qb, ship);
        return;
    }
    if (shipOpen) {
        drawShip(run, qb, ship);
        return;
    }
    switch (run.phase()) {
        case P::Event: drawEvent(run, qb); break;
        case P::Store: drawStore(run, qb, ship); break;
        case P::SectorSelect: drawSectorSelect(run, qb); break;
        case P::GameOver: {
            qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, 210));
            qb.flush();
            const char* t = run.won() ? "VICTORY" : "GAME OVER";
            title->draw(float(plat::kScreenW / 2 - title->measure(t) / 2), 90, t, run.won() ? rgba(120, 230, 140) : rgba(255, 90, 70));
            body->drawWrapped(90, 115, 300, run.eventText().c_str(), rgba(230, 230, 235));
            char buf[96];
            snprintf(buf, sizeof buf, "Sector %d, %d jumps, %d scrap", run.sector, run.jumps, run.scrap);
            small->draw(float(plat::kScreenW / 2 - small->measure(buf) / 2), 150, buf, rgba(180, 185, 200));
            icons->drawRich(*small, 180, 175, "{X} New run", rgba(255, 200, 60));
            break;
        }
        default: break;
    }
}

void RunUi::drawMap(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const {
    qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(4, 8, 20, 240));
    frame(qb, int(kMapX) - 6, int(kMapY) - 6, int(kMapW) + 12, int(kMapH) + 12, rgba(10, 18, 40, 255), rgba(70, 90, 130));
    // Rebel fleet: red area from the left edge to the fleet line.
    float fx = run.fleetX();
    if (fx > 0) qb.rect(int(kMapX) - 6, int(kMapY) - 6, int(fminf(fx, 1.0f) * kMapW) + 6, int(kMapH) + 12, rgba(200, 30, 30, 90));
    // Next jump: where the fleet will be (fainter band up to a dashed "WARNING" line). Follows the
    // selected beacon, since jumping into a nebula slows the fleet.
    const int to = run.reachable(mapSel_) ? mapSel_ : -1;
    const float nx = run.fleetNextX(to);
    int warnX = -1;
    if (nx > 0 && fx < 1.0f) {
        const int x0 = fx > 0 ? int(kMapX + fx * kMapW) : int(kMapX) - 6;
        const int x1 = int(kMapX + fminf(nx, 1.0f) * kMapW);
        if (x1 > x0) qb.rect(x0, int(kMapY) - 6, x1 - x0, int(kMapH) + 12, rgba(200, 30, 30, 40));
        if (nx < 1.0f) {
            warnX = x1;
            for (int y = int(kMapY) - 6; y < int(kMapY + kMapH) + 6; y += 6)
                qb.rect(x1, y, 1, 3, rgba(255, 90, 70, 200));
            for (int y = int(kMapY) + 20; y < int(kMapY + kMapH) - 10; y += 40)  // arrows: the way it moves
                for (int k = 0; k < 4; ++k) {
                    qb.rect(x1 - 6 + k, y - 3 + k, 1, 1, rgba(255, 90, 70, 220));
                    qb.rect(x1 - 6 + k, y + 3 - k, 1, 1, rgba(255, 90, 70, 220));
                }
        }
    }
    const auto& bs = run.beacons();
    const game::Beacon& cur = bs[size_t(run.current())];
    for (int i = 0; i < int(bs.size()); ++i)
        for (int l : bs[size_t(i)].links)
            if (l > i) line(qb, mx(bs[size_t(i)].x), my(bs[size_t(i)].y), mx(bs[size_t(l)].x), my(bs[size_t(l)].y), rgba(80, 90, 120));
    for (int l : cur.links)  // reachable routes brighter
        line(qb, mx(cur.x), my(cur.y), mx(bs[size_t(l)].x), my(bs[size_t(l)].y), rgba(150, 200, 255));
    // Last Stand: the flagship's next jump, solid when it jumps at the end of the next turn.
    const int fs = run.flagship(), fn = run.flagshipNext();
    if (fs >= 0 && fn >= 0 && fn != fs) {
        const float x0 = mx(bs[size_t(fs)].x), y0 = my(bs[size_t(fs)].y), x1 = mx(bs[size_t(fn)].x), y1 = my(bs[size_t(fn)].y);
        if (run.flagshipJumpsNext()) thickLine(qb, x0, y0, x1, y1, rgba(255, 60, 50), 2, 0);
        else thickLine(qb, x0, y0, x1, y1, rgba(255, 90, 70, 220), 2, 4);
    }
    qb.flush();
    for (int i = 0; i < int(bs.size()); ++i) {
        const game::Beacon& b = bs[size_t(i)];
        int x = int(mx(b.x)), y = int(my(b.y));
        uint32_t c = run.overtaken(i) ? rgba(230, 70, 60) : b.visited ? rgba(120, 125, 140) : rgba(235, 235, 240);
        if (b.nebula) qb.rect(x - 7, y - 7, 15, 15, rgba(120, 70, 160, 90));
        if (!run.overtaken(i) && b.x < nx) frame(qb, x - 4, y - 4, 9, 9, 0, rgba(255, 90, 70));  // lost next jump
        if (b.warn && (plat::timeUs() / 400000) % 2 == 0) frame(qb, x - 4, y - 4, 9, 9, 0, rgba(255, 90, 70));  // flashing
        if (b.base) frame(qb, x - 7, y - 7, 15, 15, 0, rgba(120, 230, 140));
        if (i == fs) {  // the flagship: red diamond around the beacon
            for (int k = 0; k < 9; ++k) {
                qb.rect(x - 9 + k, y - k, 1, 1, rgba(255, 60, 50));
                qb.rect(x - 9 + k, y + k, 1, 1, rgba(255, 60, 50));
                qb.rect(x + 9 - k, y - k, 1, 1, rgba(255, 60, 50));
                qb.rect(x + 9 - k, y + k, 1, 1, rgba(255, 60, 50));
            }
        }
        bool linked = false;
        for (int l : cur.links) linked |= l == i;
        if (!linked && run.reachable(i)) frame(qb, x - 4, y - 4, 9, 9, 0, rgba(150, 200, 255));  // FTL_JUMPER
        qb.rect(x - 3, y - 3, 7, 7, rgba(0, 0, 0));
        qb.rect(x - 2, y - 2, 5, 5, c);
        if (i == run.current()) frame(qb, x - 6, y - 6, 13, 13, 0, rgba(255, 210, 60));
        if (i == mapSel_) frame(qb, x - 5, y - 5, 11, 11, 0, rgba(90, 220, 255));
    }
    qb.flush();
    // Labels placed so far: the tags under the beacons go first, the scan labels avoid them.
    struct Box {
        float x, y, w, h;
    };
    std::vector<Box> used;
    const float lh = float(small->lineHeight());
    for (int i = 0; i < int(bs.size()); ++i) {
        const game::Beacon& b = bs[size_t(i)];
        float x = mx(b.x), y = my(b.y);
        const bool k = run.known(i);  // contents hidden until scouted / revealed
        const char* tag = i == fs ? "FLAGSHIP" : b.base ? "FED BASE" : b.exit ? "EXIT" : b.quest ? "QUEST"
                          : !k ? nullptr : b.store ? "STORE" : b.distress ? "DISTRESS" : nullptr;
        const uint32_t tc = i == fs ? rgba(255, 90, 70) : b.exit ? rgba(255, 210, 60) : rgba(120, 230, 140);
        if (tag) {
            const float tw = float(small->measure(tag));
            small->draw(x - tw / 2, y + 4, tag, tc);
            used.push_back(Box{x - tw / 2, y + 4, tw, lh});
        }
    }
    for (int i = 0; i < int(bs.size()); ++i) {
        const float x = mx(bs[size_t(i)].x), y = my(bs[size_t(i)].y);
        // Long-Ranged Scanners, above the beacon: ship presence and hazard.
        const std::string hz = run.scanHazard(i);
        const char* hazard = hz == "asteroid" ? "ASTEROIDS" : hz == "sun" ? "SUN" : hz == "pulsar" ? "PULSAR"
                             : hz == "storm" ? "ION STORM" : hz == "PDS" ? "ASB" : "";
        std::string scan = run.scanShip(i) ? "SHIP" : "";
        if (*hazard) scan += (scan.empty() ? "" : " ") + std::string(hazard);
        if (scan.empty()) continue;
        // Above the beacon; if another label is there: right, left, or below its own tag.
        const float sw = float(small->measure(scan.c_str()));
        const Box at[4] = {{x - sw / 2, y - 5 - lh, sw, lh},
                           {x + 8, y - lh / 2, sw, lh},
                           {x - 8 - sw, y - lh / 2, sw, lh},
                           {x - sw / 2, y + 4 + lh, sw, lh}};
        int pick = 0;
        for (int c = 0; c < 4; ++c) {
            bool hit = at[c].x < 0 || at[c].x + sw > float(plat::kScreenW);
            for (const Box& u : used)  // the ink is a little smaller than the line box
                hit |= at[c].x < u.x + u.w && u.x < at[c].x + sw && at[c].y + 2 < u.y + u.h && u.y + 2 < at[c].y + lh;
            if (!hit) {
                pick = c;
                break;
            }
        }
        small->draw(floorf(at[pick].x), floorf(at[pick].y), scan.c_str(), rgba(255, 170, 60));
        used.push_back(at[pick]);
    }
    if (warnX >= 0) {
        const char* w = "WARNING";
        const int ww = small->measure(w);
        const float wx = warnX - ww - 3 >= int(kMapX) - 4 ? float(warnX - ww - 3) : float(warnX + 3);
        small->draw(wx, kMapY + kMapH - 4, w, rgba(255, 110, 90));
    }
    char hdr[128];
    snprintf(hdr, sizeof hdr, "SECTOR %d: %s", run.sector, run.sectorTitle().c_str());
    title->draw(10, 12, hdr, rgba(255, 200, 60));
    drawResources(run, ship, float(20 + title->measure(hdr)), 8, true);
    if (run.finalSector() && run.flagship() >= 0) {
        char st[96];
        if (run.baseTurns() > 0)
            snprintf(st, sizeof st, "Flagship stage %d/3 - ATTACKING THE BASE (%d/3)", run.bossPhase(), run.baseTurns());
        else
            snprintf(st, sizeof st, "Flagship stage %d/3 - %s", run.bossPhase(),
                     run.flagshipJumpsNext() ? "jumps after your next move" : "jumps in two moves");
        small->draw(kMapX - 2, kMapY - 4, st, run.baseTurns() > 0 ? rgba(255, 90, 70) : rgba(255, 150, 130));
    }
    const bool combat = run.phase() == game::Run::Phase::Combat;
    char hint[160];
    const char* alt = !run.canOpenStore() || run.atExit() ? ""
                      : run.fuel <= 0 ? "  {TRI} Distress call" : run.canWait() ? "  {TRI} Wait" : "";
    snprintf(hint, sizeof hint, "{DPAD} Beacon  {X} %s  {O} Close  {R} Sectors%s%s%s", combat ? "Jump away (escape)" : "Jump (1 fuel)",
             run.atExit() ? "  {TRI} Next sector" : "",
             run.canOpenStore() ? "  {SQ} Store" : run.fuel <= 0 && !combat ? "  {SQ} Distress call"
                                                   : run.canWait() ? "  {SQ} Wait" : "", alt);
    qb.rect(0, plat::kScreenH - 16, plat::kScreenW, 16, rgba(0, 0, 0, 220));
    qb.flush();
    icons->drawRich(*small, 6, plat::kScreenH - 17, hint, rgba(225, 225, 230));
    if (!run.toast.empty()) small->draw(10, 232, run.toast.c_str(), rgba(255, 220, 120));
}

// Event window like the original's (window_base: light 2 px outline, cut corners, warm grey fill).
void RunUi::windowFrame(gfx::QuadBatch& qb, int x, int y, int w, int h, uint32_t fill) const {
    const uint32_t edge = rgba(220, 240, 232);
    if (!fill) fill = rgba(66, 60, 62, 242);
    const int c = 5;  // corner cut
    for (int i = 0; i < c; ++i) {  // fill rows with the corners cut diagonally
        int in = c - i;
        qb.rect(x + in, y + i, w - 2 * in, 1, fill);
        qb.rect(x + in, y + h - 1 - i, w - 2 * in, 1, fill);
        qb.rect(x + in - 1, y + i, 2, 1, edge);  // diagonal edges
        qb.rect(x + w - in - 1, y + i, 2, 1, edge);
        qb.rect(x + in - 1, y + h - 1 - i, 2, 1, edge);
        qb.rect(x + w - in - 1, y + h - 1 - i, 2, 1, edge);
    }
    qb.rect(x, y + c, w, h - 2 * c, fill);
    qb.rect(x + c, y, w - 2 * c, 2, edge);
    qb.rect(x + c, y + h - 2, w - 2 * c, 2, edge);
    qb.rect(x, y + c, 2, h - 2 * c, edge);
    qb.rect(x + w - 2, y + c, 2, h - 2 * c, edge);
    qb.flush();
}

// Rewards / costs box (original: centred, black, white outline, green icons + white numbers).
// `summary` = Run::eventSummary(): parts separated by two spaces; "{TOKEN}+n" parts become
// icons, anything else (weapon names, hull damage, crew) a centred text line.
int RunUi::outcomeBox(gfx::QuadBatch& qb, int cx, int y, const std::string& summary, bool measureOnly) const {
    struct Res { int kind, value; };
    Res res[8];
    int nr = 0;
    std::vector<std::string> lines;
    size_t p = 0;
    while (p < summary.size()) {
        size_t e = summary.find("  ", p);
        if (e == std::string::npos) e = summary.size();
        std::string part = summary.substr(p, e - p);
        p = e + 2;
        if (part.empty()) continue;
        int tk = -1;
        size_t close = part.find('}');
        if (part[0] == '{' && close != std::string::npos) tk = tokenKind(part.c_str(), int(close) + 1);
        if (tk >= 0 && nr < 8) res[nr++] = Res{tk, atoi(part.c_str() + close + 1)};
        else lines.push_back(part);
    }
    const int icon = kIconPx;
    int rowW = 0;
    char num[16];
    for (int i = 0; i < nr; ++i) {
        snprintf(num, sizeof num, "%d", res[i].value);
        rowW += icon + 2 + body->measure(num) + (i + 1 < nr ? 8 : 0);
    }
    int w = rowW;
    // Lines may hold an icon token mid-text ("(already owned, {SCRAP}+25)"): drawn with drawRich.
    auto lineWidth = [&](const std::string& l) {
        const size_t a = l.find('{'), b = l.find('}');
        if (a == std::string::npos || b == std::string::npos || b < a) return body->measure(l.c_str());
        return body->measure((l.substr(0, a) + l.substr(b + 1)).c_str()) + icon + 1;
    };
    int textH = 0;
    for (const std::string& l : lines) {
        w = lineWidth(l) > w ? lineWidth(l) : w;
        textH += richPitch(*body, l.c_str());
    }
    w += 16;
    const int h = (nr ? icon + 2 : 0) + textH + 8;
    if (measureOnly || (nr == 0 && lines.empty())) return nr == 0 && lines.empty() ? 0 : h;
    const int x = cx - w / 2;
    qb.rect(x, y, w, h, rgba(255, 255, 255));
    qb.rect(x + 1, y + 1, w - 2, h - 2, rgba(12, 12, 14, 245));
    qb.flush();
    int ry = y + 4;
    if (nr) {
        int rx = cx - rowW / 2;
        for (int i = 0; i < nr; ++i) {
            const bool loss = res[i].value < 0;
            if (const gfx::Texture* t = tc ? tc->get(kUiIcon[res[i].kind]) : nullptr) {
                plat::Sprite sp{float(rx), float(ry), float(icon), float(icon), 0, 0, float(t->w), float(t->h),
                                loss ? rgba(255, 90, 75) : rgba(110, 250, 110)};
                plat::drawSprites(t->handle, &sp, 1, false);
            }
            snprintf(num, sizeof num, "%d", res[i].value);
            body->draw(float(rx + icon + 2), body->inkCenterY(num, float(ry) + float(icon) / 2), num,
                       loss ? rgba(255, 140, 125) : rgba(240, 240, 240));
            rx += icon + 2 + body->measure(num) + 8;
        }
        ry += icon + 2;
    }
    for (const std::string& l : lines) {
        drawRich(*body, float(cx - lineWidth(l) / 2), float(ry), 0, l.c_str(), rgba(235, 235, 235));
        ry += richPitch(*body, l.c_str());
    }
    return h;
}

void RunUi::drawEvent(const game::Run& run, gfx::QuadBatch& qb) const {
    const int x = 28, y = 20, w = 424, h = 230;
    windowFrame(qb, x, y, w, h);
    // Top-down like the original: text, outcome box, choices. The text gets what's left and
    // scrolls with L/R when it doesn't fit.
    const int cw = w - 40;
    const int lh = body->lineHeight();
    const auto& cs = run.choices();
    int choiceLines[8] = {}, previewH[8] = {};
    int choicesH = 0;
    for (int i = 0; i < int(cs.size()) && i < 8; ++i) {
        choiceLines[i] = body->drawWrapped(0, 0, cw, cs[size_t(i)].text.c_str(), 0, 0, 1 << 20, true);
        const std::string& pv = cs[size_t(i)].preview;
        if (!pv.empty()) previewH[i] = drawRich(*small, 0, 0, cw, pv.c_str(), 0, true) * richPitch(*small, pv.c_str());
        choicesH += choiceLines[i] * lh + previewH[i] + 3;
    }
    const std::string& summ = run.eventSummary();
    const int boxH = outcomeBox(qb, 0, 0, summ, true);
    const int top = y + 10, bottom = y + h - 8;
    int textLines = (bottom - top - choicesH - (boxH ? boxH + 10 : 0) - 10) / lh;
    if (textLines < 2) textLines = 2;
    const int nText = body->drawWrapped(0, 0, w - 24, run.eventText().c_str(), 0, 0, 1 << 20, true);
    const int shown = nText < textLines ? nText : textLines;
    const int maxScroll = nText > textLines ? nText - textLines : 0;
    const int sc = scroll_ < maxScroll ? scroll_ : maxScroll;
    body->drawWrapped(float(x + 12), float(top), w - 24, run.eventText().c_str(), rgba(240, 240, 240), sc, textLines);
    int cyTop = top + shown * lh + 8;
    if (maxScroll > 0) icons->drawRich(*small, float(x + w - 60), float(cyTop - 12), "{L}{R} more", rgba(170, 175, 185));
    if (boxH) {
        outcomeBox(qb, x + w / 2, cyTop, summ, false);
        cyTop += boxH + 10;
    }
    icons->drawRich(*small, float(x + 4), float(y + h + 4), "{UPDOWN} Choose  {X} Confirm", rgba(190, 195, 210));
    int cy = cyTop;
    for (int i = 0; i < int(cs.size()) && i < 8; ++i) {
        const game::Run::ChoiceView& c = cs[size_t(i)];
        bool s = i == sel_;
        uint32_t col = c.disabled ? (s ? rgba(170, 150, 110) : rgba(110, 110, 120))
                     : s ? rgba(255, 210, 60) : c.blue ? rgba(110, 190, 255) : rgba(225, 225, 230);
        char num[8];
        snprintf(num, sizeof num, "%d.", i + 1);
        body->draw(float(x + 12), float(cy), num, col);
        body->drawWrapped(float(x + 28), float(cy), cw, c.text.c_str(), col);
        cy += choiceLines[i] * lh;
        if (previewH[i]) {
            const std::string& p = c.preview;
            bool cost = p.find('-') != std::string::npos || p.find("Lose") != std::string::npos ||
                        p.find("Fight") != std::string::npos;
            uint32_t pc = c.disabled ? rgba(200, 90, 80) : cost ? rgba(255, 170, 90) : rgba(120, 220, 140);
            drawRich(*small, float(x + 28), float(cy), cw, p.c_str(), pc);
            cy += previewH[i];
        }
        cy += 3;
    }
    if (!run.toast.empty())
        small->draw(float(x + w - 8 - small->measure(run.toast.c_str())), float(y + h + 4), run.toast.c_str(),
                    rgba(255, 120, 100));
}

void RunUi::drawStore(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const {
    const int x = 20, y = 14, w = 440, h = 236;
    frame(qb, x, y, w, h, rgba(10, 16, 30, 240), rgba(110, 190, 140));
    qb.flush();
    title->draw(float(x + 10), float(y + 10), "STORE", rgba(120, 230, 140));
    drawResources(run, ship, float(x + 70), float(y + 8));
    const int rows = storeRows(run, ship);
    const int lh = kIconPx + 1;  // rows may carry a 16 px resource icon
    const int visible = (h - 58) / lh;
    int first = sel_ - visible / 2;
    if (first > rows - visible) first = rows - visible;
    if (first < 0) first = 0;
    int ry = y + 38;
    for (int i = first; i < rows && i < first + visible; ++i) {
        char buf[128];
        uint32_t col;
        bool dim = false;  // sold out / can't be bought: dim even when selected
        int k;
        const StoreRow kind = storeRow(run, ship, i, k);
        if (kind == StoreRow::Stock) {
            const game::StoreItem& it = run.store()[size_t(k)];
            snprintf(buf, sizeof buf, "%s", it.label.c_str());
            // Augments that can't be bought are greyed out (FTL wiki "Augmentations").
            const bool blocked = it.kind == game::StoreItem::Augment && (run.augments().size() >= 3 || run.ownsUnique(it.name));
            dim = it.soldOut || blocked;
            col = dim ? rgba(110, 110, 120) : run.scrap >= it.price ? rgba(230, 230, 235) : rgba(200, 120, 110);
            char price[24];
            snprintf(price, sizeof price, it.soldOut ? "SOLD" : "%d", it.price);
            small->draw(float(x + kListW - 10 - small->measure(price)), float(ry + (lh - small->lineHeight()) / 2), price, col);
        } else {
            const char* what = "weapon";
            const std::string* name = nullptr;
            if (kind == StoreRow::Weapon) {
                name = &ship.weapons()[size_t(k)].bp->name;
            } else if (kind == StoreRow::Drone) {
                what = "drone";
                name = &ship.drones()[size_t(k)].bp->name;
            } else if (kind == StoreRow::Augment) {
                what = "augment";
                name = &run.augments()[size_t(k)];
            } else {
                what = "cargo";
                name = &run.cargo[size_t(k)];
            }
            snprintf(buf, sizeof buf, "Sell: %s", run.itemTitle(*name).c_str());
            (void)what;
            col = rgba(200, 200, 150);
            char price[24];
            snprintf(price, sizeof price, "+%d", run.sellPrice(*name));
            small->draw(float(x + kListW - 10 - small->measure(price)), float(ry + (lh - small->lineHeight()) / 2), price, col);
        }
        if (i == sel_) {
            qb.rect(x + 6, ry, kListW - 6, lh, rgba(60, 90, 140, 160));
            qb.flush();
        }
        if (!strchr(buf, '{')) {  // keep plain labels clear of the price column
            for (size_t L = strlen(buf); L > 2 && small->measure(buf) > kListW - 42; --L) buf[L - 1] = 0;
        }
        const int off = (lh - small->lineHeight()) / 2;  // plain text centred in the 17 px row
        drawRich(*small, float(x + 12), float(strchr(buf, '{') ? ry : ry + off), 0, buf,
                 i != sel_ ? col : dim ? rgba(170, 150, 110) : rgba(255, 210, 60));
        ry += lh;
    }
    if (rows > 0) {  // the selected row's card
        int k;
        const StoreRow kind = storeRow(run, ship, sel_ < rows ? sel_ : 0, k);
        const ItemInfoSources& is = info;
        ItemCard card;
        if (kind == StoreRow::Stock) {
            const game::StoreItem& it = run.store()[size_t(k)];
            using SI = game::StoreItem;
            auto simple = [&](const char* t, const char* d, int ico, int price) {
                ItemCard c;
                c.title = t;
                c.desc = d;
                c.icon = kUiIcon[ico];
                if (price > 0) c.stats.push_back("Cost " + std::to_string(price));
                return c;
            };
            switch (it.kind) {
                case SI::Fuel: card = simple("Fuel", "Each jump to another beacon uses 1 fuel.", 1, it.price); break;
                case SI::Missiles: card = simple("Missile", "Ammunition for missile weapons.", 2, it.price); break;
                case SI::DroneParts: card = simple("Drone part", "One part is spent each time a drone is launched.", 3, it.price); break;
                case SI::Repair: card = simple("Hull repair", "Restores 1 hull point.", 0, it.price); card.icon.clear(); break;
                case SI::Crew: card = crewCard(is, it.name); break;
                case SI::System: {
                    const data::SystemId id = data::systemFromName(it.name.c_str());
                    const data::ItemInfo* si = is.bps ? is.bps->systemInfo(it.name.c_str()) : nullptr;
                    card = systemCard(is, id, 1, si && si->maxPower ? si->maxPower : 1, -1);
                    card.stats.insert(card.stats.begin(), "Installs at level 1");
                    break;
                }
                default: card = cardByName(is, it.name); break;
            }
            if (it.kind == SI::System) card.stats.push_back("Cost " + std::to_string(it.price));
        } else if (kind == StoreRow::Weapon) {
            card = weaponCard(is, *ship.weapons()[size_t(k)].bp);
        } else if (kind == StoreRow::Drone) {
            card = droneCard(is, *ship.drones()[size_t(k)].bp);
        } else if (kind == StoreRow::Augment) {
            card = cardByName(is, run.augments()[size_t(k)]);
        } else {
            card = cardByName(is, run.cargo[size_t(k)]);
        }
        drawCard(qb, card, x + kListW + 4, y + 34, w - kListW - 10, h - 54);
    }
    drawFooter(x, y + h - 16, w, "{UPDOWN} Choose  {X} Buy / sell  {O} Leave store", run.toast);
}

namespace {
// Filled disc (rect rows), radius r around (cx, cy).
void disc(gfx::QuadBatch& qb, int cx, int cy, int r, uint32_t c) {
    for (int dy = -r; dy <= r; ++dy) {
        const int w = int(sqrtf(float(r * r - dy * dy)) + 0.5f);
        qb.rect(cx - w, cy + dy, 2 * w + 1, 1, c);
    }
}
uint32_t kindColor(int kind, bool dim) {
    // Civilian green, Hostile red, Nebula purple (the sector map legend); the Last Stand red.
    static const int kRgb[4][3] = {{70, 200, 80}, {220, 60, 50}, {150, 85, 210}, {230, 50, 40}};
    const int* c = kRgb[kind >= 0 && kind <= 3 ? kind : 1];
    return dim ? rgba(c[0] * 3 / 5, c[1] * 3 / 5, c[2] * 3 / 5) : rgba(c[0], c[1], c[2]);
}
// Sector map area (inside the window).
constexpr int kSmX = 6, kSmY = 4, kSmW = 468, kSmH = 246;
float smx(int col) { return 40.0f + float(col) * (400.0f / float(game::SectorTree::kCols - 1)); }
float smy(float y) { return 40.0f + y * 168.0f; }
}  // namespace

void RunUi::drawSectorSelect(const game::Run& run, gfx::QuadBatch& qb) const { drawSectorMap(run, qb, true); }

void RunUi::drawSectorMap(const game::Run& run, gfx::QuadBatch& qb, bool choosing) const {
    qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, 200));
    qb.flush();
    windowFrame(qb, kSmX, kSmY, kSmW, kSmH, rgba(28, 22, 24, 248));
    const game::SectorTree& tree = run.sectorTree();
    const auto& ns = tree.nodes();
    const std::string ttl = run.uiText("sector_title", "SECTOR MAP");
    title->draw(float(kSmX + 12), float(kSmY + 8), ttl.c_str(), rgba(235, 235, 235));
    char sub[48];
    snprintf(sub, sizeof sub, "SECTOR %d", run.sector);
    small->draw(float(kSmX + kSmW - 12 - small->measure(sub)), float(kSmY + 10), sub, rgba(190, 195, 205));
    if (ns.empty()) return;
    // Choices: the next column's nodes linked from here (sector select), or that would be.
    std::vector<int> choice = choosing ? run.nextNodes()
                                       : tree.reachable(run.sector < game::SectorTree::kCols ? run.sector : game::SectorTree::kCols - 1);
    auto isChoice = [&](int n) {
        for (int c : choice) if (c == n) return true;
        return false;
    };
    const int cur = tree.current();
    // Column numbers.
    for (int c = 0; c < game::SectorTree::kCols; ++c) {
        char b[4];
        snprintf(b, sizeof b, "%d", c + 1);
        small->draw(floorf(smx(c) - float(small->measure(b)) / 2), 26, b,
                    c == run.sector - 1 ? rgba(255, 210, 60) : rgba(120, 120, 130));
    }
    // Links: dotted grey; the path flown solid white; from here to the choices yellow.
    for (int i = 0; i < int(ns.size()); ++i)
        for (int l : ns[size_t(i)].next) {
            const float x0 = smx(ns[size_t(i)].col), y0 = smy(ns[size_t(i)].y);
            const float x1 = smx(ns[size_t(l)].col), y1 = smy(ns[size_t(l)].y);
            if (ns[size_t(i)].visited && ns[size_t(l)].visited) thickLine(qb, x0, y0, x1, y1, rgba(225, 225, 230), 1, 0);
            else if (i == cur && isChoice(l)) thickLine(qb, x0, y0, x1, y1, rgba(255, 210, 60), 1, 0);
            else line(qb, x0, y0, x1, y1, rgba(120, 120, 135));
        }
    qb.flush();
    // Nodes.
    for (int i = 0; i < int(ns.size()); ++i) {
        const game::SectorNode& n = ns[size_t(i)];
        const int x = int(smx(n.col)), y = int(smy(n.y));
        const bool fin = n.kind == game::SectorNode::Final;
        const int r = fin ? 7 : 5;
        disc(qb, x, y, r + 1, rgba(0, 0, 0));
        if (fin) disc(qb, x, y, r, rgba(235, 235, 235));
        disc(qb, x, y, fin ? r - 1 : r, kindColor(n.kind, n.visited && i != cur));
        if (n.visited && i != cur) disc(qb, x, y, 1, rgba(20, 20, 20));  // been there
    }
    qb.flush();
    // Reachable next nodes: yellow bracket corners (the selected one green).
    for (int k = 0; k < int(choice.size()); ++k) {
        const int c = choice[size_t(k)];
        if (c < 0) continue;
        const int x = int(smx(ns[size_t(c)].col)), y = int(smy(ns[size_t(c)].y));
        const bool s = choosing && k == sel_;
        const uint32_t bc = s ? rgba(120, 255, 120) : rgba(255, 210, 60);
        for (int sx = -1; sx <= 1; sx += 2)
            for (int sy = -1; sy <= 1; sy += 2) {
                const int cx = x + sx * 9, cy = y + sy * 9;  // corner pixel
                qb.rect(sx < 0 ? cx : cx - 4, sy < 0 ? cy : cy - 1, 5, 2, bc);
                qb.rect(sx < 0 ? cx : cx - 1, sy < 0 ? cy : cy - 4, 2, 5, bc);
            }
        qb.flush();
    }
    // The ship, left of the current node.
    if (cur >= 0) {
        const int x = int(smx(ns[size_t(cur)].col)), y = int(smy(ns[size_t(cur)].y));
        if (const gfx::Texture* t = tc ? tc->get("img/map/map_icon_ship.png") : nullptr) {
            // 1:1 (the art's ship is small inside its 32 px frame), centred left of the node.
            plat::Sprite sp{float(x - 18 - t->w / 2), float(y - t->h / 2), float(t->w), float(t->h), 0, 0, float(t->w), float(t->h), 0xFFFFFFFF};
            plat::drawSprites(t->handle, &sp, 1, false);
        } else {
            for (int k = 0; k < 5; ++k) qb.rect(x - 16 + k, y - k / 2 - 1, 1, k + 2, rgba(120, 200, 255));
            qb.flush();
        }
    }
    // Obstacles for the label boxes: every node, the ship, the Last Stand's name.
    struct R {
        float x, y, w, h;
        bool hit(const R& o) const { return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h; }
    };
    std::vector<R> nodeBoxes, placed;
    for (int i = 0; i < int(ns.size()); ++i)
        nodeBoxes.push_back(R{smx(ns[size_t(i)].col) - 7, smy(ns[size_t(i)].y) - 7, 15, 15});
    if (cur >= 0) nodeBoxes.push_back(R{smx(ns[size_t(cur)].col) - 30, smy(ns[size_t(cur)].y) - 8, 20, 16});
    // The Last Stand's name under its node.
    for (int i = 0; i < int(ns.size()); ++i)
        if (ns[size_t(i)].kind == game::SectorNode::Final && !isChoice(i)) {
            const std::string l = run.nodeLabel(i);
            const float x = smx(ns[size_t(i)].col), y = smy(ns[size_t(i)].y);
            const float lw = float(small->measure(l.c_str()));
            float lx = x - lw / 2;
            if (lx + lw > float(kSmX + kSmW - 6)) lx = float(kSmX + kSmW - 6) - lw;
            small->draw(floorf(lx), y + 10, l.c_str(), rgba(235, 150, 140));
            placed.push_back(R{lx, y + 10, lw, float(small->lineHeight())});
        }
    // Label boxes "1. <name>": compact, directly above (upper choices) or below (lower ones) the
    // node; the middle of three takes the freer side. Horizontally centred on the node, or
    // starting / ending at it; clamped to the panel. Least overlap with nodes and labels wins.
    const int nc = int(choice.size());
    const float minX = float(kSmX + 4), maxX = float(kSmX + kSmW - 4);
    const float minY = 36.0f, maxY = float(kSmY + kSmH - 24);  // below the column numbers, above the legend
    for (int k = 0; k < nc; ++k) {
        const int c = choice[size_t(k)];
        std::string label = c >= 0 ? run.nodeLabel(c) : run.sectorLabel(run.nextSectors()[size_t(k)]);
        char b[96];
        snprintf(b, sizeof b, "%d. %s", k + 1, label.c_str());
        const float w = float(small->measure(b) + 6), h = 13;  // ink is ~8 px of the 19 px line
        const float x = c >= 0 ? smx(ns[size_t(c)].col) : float(plat::kScreenW / 2);
        const float y = c >= 0 ? smy(ns[size_t(c)].y) : 120.0f;
        const int pref = 2 * k + 1 < nc ? 0 : 2 * k + 1 > nc ? 1 : -1;  // 0 above, 1 below, -1 either
        R best{0, 0, w, h};
        int bestScore = 1 << 30;
        for (int side = 0; side < 2; ++side)
            for (int hz = 0; hz < 3; ++hz) {
                R r{hz == 0 ? x - w / 2 : hz == 1 ? x - 6 : x + 6 - w, side == 0 ? y - 9 - h : y + 9, w, h};
                if (r.x + r.w > maxX) r.x = maxX - r.w;
                if (r.x < minX) r.x = minX;
                int score = (pref >= 0 && side != pref ? 30 : 0) + hz;  // centred first
                if (r.y < minY - 12 || r.y + r.h > maxY) score += 400;  // title / legend rows
                else if (r.y < minY) score += 40;                       // over the column numbers
                for (size_t q = 0; q < nodeBoxes.size(); ++q)
                    if (int(q) != c && r.hit(nodeBoxes[q])) score += 100;
                for (const R& o : placed)
                    if (r.hit(o)) score += 1000;
                if (score < bestScore) {
                    bestScore = score;
                    best = r;
                }
            }
        if (best.y < minY - 12) best.y = minY - 12;
        if (best.y + best.h > maxY) best.y = maxY - best.h;
        placed.push_back(best);
        const bool s = choosing && k == sel_;
        frame(qb, int(best.x), int(best.y), int(w), int(h), rgba(0, 0, 0, 200), s ? rgba(120, 255, 120) : rgba(255, 210, 60));
        qb.flush();
        small->draw(floorf(best.x + 3), small->inkCenterY(b, best.y + h / 2), b, s ? rgba(140, 255, 140) : rgba(240, 240, 240));
    }
    // Legend.
    static const char* const kLegend[3][2] = {{"sector_legend_civilian", "Civilian"},
                                              {"sector_legend_hostile", "Hostile"},
                                              {"sector_legend_nebula", "Nebula"}};
    float lx = float(kSmX + 16);
    const float ly = float(kSmY + kSmH - 20);
    for (int k = 0; k < 3; ++k) {
        disc(qb, int(lx) + 4, int(ly) + 5, 5, rgba(0, 0, 0));
        disc(qb, int(lx) + 4, int(ly) + 5, 4, kindColor(k, false));
        qb.flush();
        const std::string t = run.uiText(kLegend[k][0], kLegend[k][1]);
        body->draw(lx + 13, ly, t.c_str(), rgba(225, 225, 230));
        lx += float(13 + body->measure(t.c_str()) + 16);
    }
    const char* hint = choosing ? "{DPAD} Choose  {X} Jump to sector" : "{O} Close";
    icons->drawRich(*small, float(kSmX + kSmW - 10 - icons->measureRich(*small, hint)), ly + 1, hint, rgba(200, 205, 215));
}

}  // namespace ui
