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
// Star map: the framed view (galaxy background) and, inset, the area the beacons spread over.
constexpr int kViewX = 6, kViewY = 17, kViewW = 468, kViewH = 218;
constexpr float kMapX = 28, kMapY = 32, kMapW = 424, kMapH = 188;
float mx(float x) { return kMapX + x * kMapW; }
float my(float y) { return kMapY + y * kMapH; }

// Sprite of the sub-rect (u0,v0)-(u1,v1) of t at x,y,w,h (u0 < u1), cut to the star map view (no
// scissor on the GE path we use, so clipping is done on the quad and its UVs).
void viewSprite(const gfx::Texture* t, float x, float y, float w, float h, float u0, float v0, float u1, float v1,
                uint32_t tint, bool linear, bool flipX = false) {
    if (!t || w <= 0 || h <= 0) return;
    const float L = float(kViewX), T = float(kViewY), R = float(kViewX + kViewW), B = float(kViewY + kViewH);
    if (x >= R || y >= B || x + w <= L || y + h <= T) return;
    const float du = (u1 - u0) / w, dv = (v1 - v0) / h;
    // Mirrored: the screen's left edge shows the texture's right side, so a cut on one screen side
    // trims the opposite end of the U range.
    const float cutL = x < L ? L - x : 0, cutR = x + w > R ? x + w - R : 0;
    if (flipX) { u1 -= cutL * du; u0 += cutR * du; }
    else { u0 += cutL * du; u1 -= cutR * du; }
    x += cutL;
    w -= cutL + cutR;
    if (y < T) { v0 += (T - y) * dv; h -= T - y; y = T; }
    if (y + h > B) { v1 -= (y + h - B) * dv; h = B - y; }
    plat::Sprite sp{x, y, w, h, u0, v0, u1, v1, tint};
    sp.flipX = flipX;
    plat::drawSprites(t->handle, &sp, 1, linear);
}
// Filled disc of radius r (rows of rects).
void mapDisc(gfx::QuadBatch& qb, int cx, int cy, int r, uint32_t c) {
    for (int dy = -r; dy <= r; ++dy) {
        int hw = int(sqrtf(float(r * r - dy * dy)) + 0.5f);
        qb.rect(cx - hw, cy + dy, 2 * hw + 1, 1, c);
    }
}
uint32_t mapHash(uint32_t a) {
    a ^= a >> 16;
    a *= 0x7feb352dU;
    a ^= a >> 15;
    a *= 0x846ca68bU;
    return a ^ (a >> 16);
}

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
            oskOpen_ = plat::textInputStart("Rename crew", nameBuf_.c_str(), kNameMax);  // else the built-in keyboard
            return;
    }
    if (!ok && run.toast.empty()) run.toast = "Can't do that (scrap, max level or no space).";
    if (audio) audio->play(ok ? (r.kind <= 1 ? "upgradeSystem" : "acceptUpgrades") : "powerUpFail");
    int n2 = shipRows(run, rows, 64);
    if (sel_ >= n2) sel_ = n2 - 1;
}

// Item card: icon + title on top, the game's description, then the computed stats.
void RunUi::drawCard(gfx::QuadBatch& qb, const ItemCard& c, int x, int y, int w, int h) const {
    hexPanel(qb, x, y, w, h);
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
        if (!lines.empty() && small->measure((lines.back() + "   " + st).c_str()) <= iw) {
            lines.back() += "   " + st;
        } else if (small->measure(st.c_str()) <= iw) {
            lines.push_back(st);
        } else {  // too long for one line (crew powers: "Telepathic powers reveal rooms ..."): wrap by words
            std::string cur;
            size_t i = 0;
            while (i < st.size()) {
                size_t j = st.find(' ', i);
                if (j == std::string::npos) j = st.size();
                const std::string word = st.substr(i, j - i);
                const std::string trial = cur.empty() ? word : cur + " " + word;
                if (!cur.empty() && small->measure(trial.c_str()) > iw) {
                    lines.push_back(cur);
                    cur = word;
                } else {
                    cur = trial;
                }
                i = j + 1;
            }
            if (!cur.empty()) lines.push_back(cur);
        }
    }
    const int skillH = c.skills.empty() ? 0 : ((int(c.skills.size()) + 1) / 2) * 18 + 4;
    const int statsH = int(lines.size()) * lh + skillH;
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
    // Crew skills like the original's crew panel: icon (white / green / gold by level) with an XP bar
    // beside it, 2 columns x 3 rows (column-major), always inside the card.
    if (!c.skills.empty()) {
        const int rowH = 18, colW = iw / 2;
        const int rows = (int(c.skills.size()) + 1) / 2;
        cy = bottom - rows * rowH;
        if (cy < y + pad) cy = y + pad;
        for (int k = 0; k < int(c.skills.size()); ++k) {
            const ItemCard::SkillRow& s = c.skills[size_t(k)];
            const int sx = x + pad + (k / rows) * colW, sy = cy + (k % rows) * rowH;
            int ix = 16;
            if (const gfx::Texture* t = tc ? tc->get(s.icon.c_str()) : nullptr) {
                plat::Sprite sp{float(sx), float(sy), float(t->w), float(t->h), 0, 0, float(t->w), float(t->h), rgba(225, 230, 240)};
                plat::drawSprites(t->handle, &sp, 1, false);
                ix = t->w + 4;
            }
            // Double bar, no numbers: green (level 1) below, yellow (mastery) above.
            const int bx = sx + ix, bw = colW - ix - 6;
            const int step = s.step > 0 ? s.step : 1;
            const int g = s.xp < step ? s.xp : step, y2 = s.xp > step ? s.xp - step : 0;
            qb.rect(bx, sy + 1, bw, 6, rgba(40, 46, 58));
            qb.rect(bx, sy + 1, bw * y2 / step, 6, rgba(255, 200, 60));
            qb.rect(bx, sy + 9, bw, 6, rgba(40, 46, 58));
            qb.rect(bx, sy + 9, bw * g / step, 6, rgba(110, 230, 90));
        }
        qb.flush();
    }
}

namespace {
constexpr int kListW = 200;  // list column of the ship screen and store; the item card takes the rest
}

void RunUi::drawShip(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const {
    const int x = 20, y = 28, w = 440, h = 224;  // below the combat HUD's resource row
    folderFrame(qb, x, y, w, h, "SHIP");
    ShipRow rows[64];
    int n = shipRows(run, rows, 64);
    const int lh = small->lineHeight() + 1;
    const int visible = (h - 58) / lh;
    int first = sel_ - visible / 2;
    if (first > n - visible) first = n - visible;
    if (first < 0) first = 0;
    hexPanel(qb, x + 6, y + 30, kListW - 4, h - 52);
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
        if (i == sel_) selectBar(qb, x + 8, ry - 1, kListW - 8, lh + 1);
        uint32_t col = i == sel_ ? rgba(255, 230, 120) : rgba(230, 230, 235);
        {  // keep the label inside the list column
            const int maxW = cap > 0 ? 106 - 16 : kListW - 22 - (right[0] ? small->measure(right) + 8 : 0);
            for (size_t L = strlen(label); L > 2 && small->measure(label) > maxW; --L) label[L - 1] = 0;
        }
        small->draw(float(x + 12), float(ry), label, col);
        if (cap > 0) {  // level pips
            const int step = cap > 12 ? 3 : 5, pw = step - (cap > 12 ? 1 : 1);
            for (int b = 0; b < cap && b < 25; ++b)
                qb.rect(x + 106 + b * step, ry + 3, pw, lh - 6, b < level ? rgba(120, 255, 120) : rgba(90, 92, 96));
            qb.flush();
        }
        if (right[0]) small->draw(float(x + kListW - 2 - small->measure(right)), float(ry), right, col);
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
                // Skills with their XP (wiki "Crew skills"): level 1 at one step of XP, mastery at two.
                static const char* kIcon[game::SK_COUNT] = {"pilot", "engines", "shields", "weapons", "repair", "combat"};
                card.skills.clear();
                for (int k = 0; k < game::SK_COUNT; ++k) {
                    ItemCard::SkillRow s;
                    s.icon = std::string("img/people/skill_") + kIcon[k] + "_white.png";
                    s.name = game::skillName(k);
                    s.level = c.skillLevel(k);
                    const int step = game::skillStep(c.race, k);
                    s.xp = c.skillXp[k] < 2 * step ? c.skillXp[k] : 2 * step;
                    s.step = step;
                    card.skills.push_back(s);
                }
                card.desc.clear();  // the skills take the description's room
                action = "Rename";
                break;
            }
        }
    }
    drawCard(qb, card, x + kListW + 4, y + 30, w - kListW - 10, h - 52);
    char hint[96];
    snprintf(hint, sizeof hint, "{UPDOWN} Choose  %s%s%s  {O} Close", action ? "{X} " : "", action ? action : "", "");
    hexPanel(qb, x + 6, y + h - 20, w - 12, 17);
    drawFooter(x, y + h - 18, w, hint, run.toast);
    if (renameCrew_ >= 0 && !oskOpen_) drawRename(qb);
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
    if (waitFlash > 0) waitFlash -= 1.0f / 60.0f;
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
        waitFlash = 1.4f;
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
        waitFlash = 1.4f;
        if (run.phase() != P::Map) mapOpen = false;
    }
    if ((in.pressed & BTN_CROSS) && run.pilotMissing() && mapSel_ >= 0 && run.reachable(mapSel_)) {
        run.toast = "WARNING! NO PILOT: put a crewman on the pilot's seat to jump";
        return;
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

// Star map ("beacon map"): framed galaxy view with the game's map art from the PAK (background,
// nebula clouds, beacon / ship / warning icons, fleet stripes), drawn at 480x272. Unlike the
// original, every FTL lane is shown all the time (faint); the lanes from the current beacon are
// highlighted. Without the art it falls back to rects.
void RunUi::drawMap(const game::Run& run, gfx::QuadBatch& qb, const game::Ship& ship) const {
    auto tex = [&](const char* n) -> const gfx::Texture* { return tc ? tc->get(n) : nullptr; };
    const auto& bs = run.beacons();
    const game::Beacon& cur = bs[size_t(run.current())];
    const float vl = float(kViewX), vt = float(kViewY), vr = float(kViewX + kViewW), vb = float(kViewY + kViewH);
    const uint32_t edge = rgba(226, 240, 228), teal = rgba(91, 141, 148);

    // --- background: one of the three galaxy images (fixed per run and sector), cropped to fill.
    qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(6, 9, 12));
    qb.flush();
    char zn[32];
    snprintf(zn, sizeof zn, "img/map/zone_%u.png", unsigned(1 + mapHash(uint32_t(run.seed()) + uint32_t(run.sector) * 977u) % 3));
    if (const gfx::Texture* z = tex(zn)) {
        const float sw = float(z->w), sh = sw * float(kViewH) / float(kViewW);
        const float v0 = sh < float(z->h) ? (float(z->h) - sh) / 2 : 0;
        viewSprite(z, vl, vt, float(kViewW), float(kViewH), 0, v0, sw, v0 + fminf(sh, float(z->h)), 0xFFFFFFFF, true);
    }
    qb.rect(kViewX, kViewY, kViewW, kViewH, rgba(0, 0, 0, 60));  // a little darker: icons and text read better
    if (run.finalSector()) {  // the Last Stand: the whole map is Rebel territory, a red tint with diagonal bands
        qb.rect(kViewX, kViewY, kViewW, kViewH, rgba(120, 22, 22, 55));
        for (int ry = 0; ry < kViewH; ry += 2)
            for (int b0 = -kViewH; b0 < kViewW; b0 += 70) {
                int x0 = b0 + ry, x1 = x0 + 26;
                if (x1 <= 0 || x0 >= kViewW) continue;
                if (x0 < 0) x0 = 0;
                if (x1 > kViewW) x1 = kViewW;
                qb.rect(kViewX + x0, kViewY + ry, x1 - x0, 2, rgba(150, 30, 28, 46));
            }
    }
    qb.flush();

    // --- nebula clouds: a large cloud on every nebula beacon and a small one between linked ones.
    for (int i = 0; i < int(bs.size()); ++i) {
        const game::Beacon& b = bs[size_t(i)];
        if (!b.nebula) continue;
        const uint32_t h = mapHash(uint32_t(i) * 131u + uint32_t(run.sector));
        char n[40];
        snprintf(n, sizeof n, "img/map/nebula_large_%u.png", unsigned(h % 3));
        const gfx::Texture* t = tex(n);
        if (t) {
            const float w = float(t->w) * 0.8f, hh = float(t->h) * 0.8f;
            viewSprite(t, mx(b.x) - w / 2, my(b.y) - hh / 2, w, hh, 0, 0, float(t->w), float(t->h), rgba(255, 255, 255, 235),
                       true, (h >> 8) & 1);
        } else {
            qb.rect(int(mx(b.x)) - 30, int(my(b.y)) - 28, 60, 56, rgba(200, 110, 170, 110));
        }
        for (int l : b.links) {
            if (l <= i || !bs[size_t(l)].nebula) continue;
            snprintf(n, sizeof n, "img/map/nebula_%u.png", unsigned(mapHash(uint32_t(i * 37 + l)) % 4));
            if (const gfx::Texture* s = tex(n)) {
                const float cx = (mx(b.x) + mx(bs[size_t(l)].x)) / 2, cy = (my(b.y) + my(bs[size_t(l)].y)) / 2;
                viewSprite(s, cx - float(s->w) / 2, cy - float(s->h) / 2, float(s->w), float(s->h), 0, 0, float(s->w),
                           float(s->h), rgba(255, 255, 255, 235), true);
            }
        }
    }
    qb.flush();

    // --- Rebel fleet: striped area from the left up to a curved front (white), and the front after
    // the next jump (red, with arrows). The front is an arc of a circle of radius 1.45 x the view
    // height, like the original's art; the next front follows the selected beacon (nebula slows it).
    const float fx = run.fleetX();
    const int to = run.reachable(mapSel_) ? mapSel_ : -1;
    const float nx = run.fleetNextX(to);
    // Same arc as Run::overtaken (Run::frontX), so the drawn front and the "!" marks agree.
    static_assert(game::Run::kFrontMapW == kMapW && game::Run::kFrontMapH == kMapH, "fleet arc scale");
    const float cyv = my(game::Run::kFrontMidY);
    auto arcX = [&](float apex, float y) { return mx(game::Run::frontX((apex - kMapX) / kMapW, (y - kMapY) / kMapH)); };
    const float apexNow = mx(fx), apexNext = mx(nx);
    if (arcX(apexNext, vt) > vl || apexNext > vl) {
        const gfx::Texture* tile = tex("img/map/map_warningcircle_tile.png");
        static plat::Sprite strips[512];
        int ns = 0;
        auto flushStrips = [&]() {
            if (ns && tile) plat::drawSprites(tile->handle, strips, ns, false);
            ns = 0;
        };
        for (int y = kViewY; y < kViewY + kViewH; y += 2) {
            const float yc = float(y) + 1.0f;
            const float a = fminf(arcX(apexNow, yc), vr), a2 = fminf(arcX(apexNext, yc), vr);
            if (a2 > vl && a2 > a) qb.rect(int(fmaxf(a, vl)), y, int(a2 - fmaxf(a, vl)), 2, rgba(246, 128, 125, 34));
            if (a <= vl) continue;
            qb.rect(kViewX, y, int(a) - kViewX, 2, rgba(90, 10, 10, 70));
            if (!tile) continue;
            const float tw = float(tile->w), th = float(tile->h);
            const float v = fmodf(float(y - kViewY), th);
            for (float x = vl; x < a;) {
                const float u = fmodf(x - vl, tw);
                const float w = fminf(tw - u, a - x);
                if (ns == int(sizeof strips / sizeof strips[0])) flushStrips();
                strips[ns++] = plat::Sprite{x, float(y), w, 2, u, v, u + w, fminf(v + 2, th), 0xFFFFFFFF};
                x += w;
            }
        }
        qb.flush();
        flushStrips();
        for (int y = kViewY; y < kViewY + kViewH; ++y) {
            const float a = arcX(apexNow, float(y)), a2 = arcX(apexNext, float(y));
            if (a2 > vl && a2 < vr && nx > fx) qb.rect(int(a2) - 1, y, 2, 1, rgba(205, 95, 90));
            if (a > vl && a < vr) qb.rect(int(a) - 1, y, 2, 1, rgba(250, 248, 246));
        }
        qb.flush();
        const gfx::Texture* pt = tex("img/map/map_warningcircle_point.png");
        if (nx > fx && apexNext > vl + 14) {  // arrows just behind the next front: the way it moves
            for (float y = vt + 24; y < vb - 12; y += 48) {
                const float ax = arcX(apexNext, y) - 16;
                if (ax < vl || ax + 13 > vr) continue;
                if (pt && pt->h >= 224) viewSprite(pt, ax, y - 4, 13, 9, 73, 214, 86, 223, 0xFFFFFFFF, false);
                else {
                    qb.rect(int(ax), int(y) - 1, 8, 3, rgba(240, 140, 135));
                    for (int k = 0; k < 4; ++k) qb.rect(int(ax) + 8 + k, int(y) - 3 + k, 1, 7 - 2 * k, rgba(240, 140, 135));
                }
            }
            qb.flush();
        }
        // "WARNING!" (vertical, from the fleet art) right of the current front.
        const gfx::Texture* wc = tex("img/map/map_warningcircle.png");
        const float wx = arcX(apexNow, cyv) + 3;
        if (apexNow > vl && wx + 7 < vr) {
            if (wc && wc->h >= 272) viewSprite(wc, wx, cyv - 23, 6, 45, 94, 227, 100, 272, 0xFFFFFFFF, false);
            else {
                const char* w = "WARNING";
                small->draw(fminf(wx, vr - float(small->measure(w)) - 2), vb - 12, w, rgba(255, 110, 90));
            }
        }
    }

    // --- FTL lanes: all of them, faint; the ones from the current beacon brighter, the selected one solid.
    for (int i = 0; i < int(bs.size()); ++i)
        for (int l : bs[size_t(i)].links)
            if (l > i) line(qb, mx(bs[size_t(i)].x), my(bs[size_t(i)].y), mx(bs[size_t(l)].x), my(bs[size_t(l)].y), rgba(185, 200, 225, 120));
    for (int l : cur.links) {
        const float x1 = mx(bs[size_t(l)].x), y1 = my(bs[size_t(l)].y);
        if (l == mapSel_) thickLine(qb, mx(cur.x), my(cur.y), x1, y1, rgba(255, 235, 120), 2, 0);
        else thickLine(qb, mx(cur.x), my(cur.y), x1, y1, rgba(235, 225, 150, 210), 1, 3);
    }
    // Last Stand: the flagship's next jump, solid when it jumps at the end of the next turn.
    const int fs = run.flagship(), fn = run.flagshipNext();
    if (fs >= 0 && fn >= 0 && fn != fs) {
        const float x0 = mx(bs[size_t(fs)].x), y0 = my(bs[size_t(fs)].y), x1 = mx(bs[size_t(fn)].x), y1 = my(bs[size_t(fn)].y);
        if (run.flagshipJumpsNext()) thickLine(qb, x0, y0, x1, y1, rgba(255, 60, 50), 2, 0);
        else thickLine(qb, x0, y0, x1, y1, rgba(255, 90, 70, 220), 2, 4);
    }
    qb.flush();

    // --- beacons
    const gfx::Texture* dYellow = tex("img/map/map_icon_diamond_yellow.png");
    const gfx::Texture* dBlue = tex("img/map/map_icon_diamond_blue.png");
    const gfx::Texture* warnIcon = tex("img/map/map_icon_warning.png");
    const gfx::Texture* hazIcon = tex("img/map/map_icon_triangle_yellow.png");
    const gfx::Texture* shipIcon = tex("img/map/map_icon_ship.png");
    const gfx::Texture* bossIcon = tex("img/map/map_icon_boss.png");
    const gfx::Texture* target = tex("img/map/map_icon_diamond_circle.png");
    auto icon = [&](const gfx::Texture* t, float cx, float cy, uint32_t tint = 0xFFFFFFFF) {
        if (t) viewSprite(t, floorf(cx - float(t->w) / 2), floorf(cy - float(t->h) / 2), float(t->w), float(t->h), 0, 0,
                          float(t->w), float(t->h), tint, false);
    };
    const bool blink = (plat::timeUs() / 400000) % 2 == 0;
    for (int i = 0; i < int(bs.size()); ++i) {  // under-layer: nebula discs, rings
        const game::Beacon& b = bs[size_t(i)];
        const int x = int(mx(b.x)), y = int(my(b.y));
        if (b.nebula && !run.overtaken(i)) {
            mapDisc(qb, x, y, 6, rgba(110, 120, 230));
            mapDisc(qb, x, y, 5, rgba(36, 40, 120));
        }
        if (b.base) frame(qb, x - 7, y - 7, 15, 15, 0, rgba(120, 230, 140));
        bool linked = false;
        for (int l : cur.links) linked |= l == i;
        if (!linked && run.reachable(i)) frame(qb, x - 5, y - 5, 11, 11, 0, rgba(150, 200, 255));  // FTL_JUMPER
    }
    qb.flush();
    for (int i = 0; i < int(bs.size()); ++i) {
        const game::Beacon& b = bs[size_t(i)];
        const float x = mx(b.x), y = my(b.y);
        if (run.overtaken(i) && warnIcon) icon(warnIcon, x, y);
        else if (run.overtaken(i)) mapDisc(qb, int(x), int(y), 4, rgba(230, 70, 60));
        else if (b.visited && dBlue) icon(dBlue, x, y);
        else if (dYellow) icon(dYellow, x, y);
        else {
            qb.rect(int(x) - 3, int(y) - 3, 7, 7, rgba(0, 0, 0));
            qb.rect(int(x) - 2, int(y) - 2, 5, 5, b.visited ? rgba(90, 100, 230) : rgba(250, 220, 90));
        }
        // Lost after the next jump / taken at the end of the next turn (Last Stand): warning, faint or flashing.
        const bool lostNext = run.behindFront(nx, i);
        if (!run.overtaken(i) && (lostNext || (b.warn && blink)) && warnIcon)
            icon(warnIcon, x + 6, y - 6, b.warn ? 0xFFFFFFFF : rgba(255, 255, 255, 150));
        else if (!run.overtaken(i) && (lostNext || (b.warn && blink)))
            frame(qb, int(x) - 4, int(y) - 4, 9, 9, 0, rgba(255, 90, 70));
        if (*run.scanHazard(i)) {  // known environment hazard (Long-Ranged Scanners / revealed)
            if (hazIcon) icon(hazIcon, x - 7, y - 9);
            else qb.rect(int(x) - 10, int(y) - 12, 5, 5, rgba(250, 210, 60));
        }
        if (i == fs) {
            if (bossIcon) icon(bossIcon, x, y);
            else
                for (int k = 0; k < 9; ++k) {  // red diamond around the beacon
                    qb.rect(int(x) - 9 + k, int(y) - k, 1, 1, rgba(255, 60, 50));
                    qb.rect(int(x) - 9 + k, int(y) + k, 1, 1, rgba(255, 60, 50));
                    qb.rect(int(x) + 9 - k, int(y) - k, 1, 1, rgba(255, 60, 50));
                    qb.rect(int(x) + 9 - k, int(y) + k, 1, 1, rgba(255, 60, 50));
                }
        }
        if (i == mapSel_) {
            if (target) viewSprite(target, floorf(x) - 10, floorf(y) - 10, 21, 21, 0, 0, float(target->w), float(target->h),
                                   rgba(150, 235, 255), false);
            else frame(qb, int(x) - 6, int(y) - 6, 13, 13, 0, rgba(90, 220, 255));
        }
        if (i == run.current()) {  // the ship slowly orbits the beacon it is at
            const float a = float(plat::timeUs() % 14000000ull) / 14000000.0f * 6.28318531f;  // exactly one lap per 14 s, no jump at the wrap
            const float R = 13.0f;
            const float ox = x + R * cosf(a), oy = y + R * sinf(a);
            // The icon art points up; turn it along the clockwise tangent of the circle.
            if (shipIcon) {
                const float w = float(shipIcon->w), h = float(shipIcon->h);
                plat::Sprite sp{ox - w / 2, oy - h / 2, w, h, 0, 0, w, h, 0xFFFFFFFF};  // sub-pixel position: smooth motion
                sp.angle = a + 3.14159265f;  // clockwise on screen: a + pi turns an up-pointing nose along the orbit
                plat::drawSprites(shipIcon->handle, &sp, 1, true);
            }
            else frame(qb, int(ox) - 4, int(oy) - 4, 9, 9, 0, rgba(255, 210, 60));
        }
    }
    qb.flush();

    // --- labels: boxed tags with a pointer down to the beacon (EXIT green, flagship red), then the
    // Long-Ranged Scanner "SHIP" marks avoiding them.
    struct Box {
        float x, y, w, h;
    };
    std::vector<Box> used;
    for (int i = 0; i < int(bs.size()); ++i) {  // beacons and the ship icon are obstacles too
        used.push_back(Box{mx(bs[size_t(i)].x) - 4, my(bs[size_t(i)].y) - 4, 9, 9});
        if (i == run.current()) used.push_back(Box{mx(bs[size_t(i)].x) - 13, my(bs[size_t(i)].y) - 11, 27, 22});  // orbit
    }
    const size_t obstacles = used.size();
    auto hits = [&](const Box& c, size_t from) {
        if (c.x < vl + 1 || c.x + c.w > vr - 1 || c.y < vt + 1 || c.y + c.h > vb - 1) return true;
        for (size_t k = from; k < used.size(); ++k) {
            const Box& u = used[k];
            if (c.x < u.x + u.w && u.x < c.x + c.w && c.y < u.y + u.h && u.y < c.y + c.h) return true;
        }
        return false;
    };
    const float lh = float(small->lineHeight());
    const float bh = 11;
    for (int i = 0; i < int(bs.size()); ++i) {
        const game::Beacon& b = bs[size_t(i)];
        const bool k = run.known(i);  // contents hidden until scouted / revealed
        const char* tag = i == fs ? "FLAGSHIP" : b.base ? (run.finalSector() ? "BASE" : "FED BASE") : b.exit ? "EXIT"
                          : b.quest ? "QUEST" : run.repairBeacon(i) ? "REPAIR"
                          : !k ? nullptr : b.store ? "STORE" : (b.distress && !b.visited) ? "DISTRESS" : nullptr;
        if (!tag) continue;
        const float x = floorf(mx(b.x)), y = floorf(my(b.y));
        const float bw = float(small->measure(tag)) + 6;
        // Up-right of the beacon, else up-left, down-right, down-left (pointer from the near corner).
        const Box at[4] = {{x + 5, y - 5 - bh, bw, bh}, {x - 5 - bw, y - 5 - bh, bw, bh},
                           {x + 5, y + 5, bw, bh}, {x - 5 - bw, y + 5, bw, bh}};
        int pick = 0;
        for (int c = 0; c < 4; ++c)
            if (!hits(at[c], 0)) {
                pick = c;
                break;
            }
        const Box& r = at[pick];
        const uint32_t ec = i == fs ? rgba(255, 110, 95) : b.exit ? rgba(90, 240, 90) : b.base ? rgba(120, 230, 140)
                            : b.quest ? rgba(190, 160, 255) : edge;
        const uint32_t fill = i == fs ? rgba(70, 18, 16, 225) : b.exit ? rgba(14, 60, 18, 225) : rgba(26, 46, 50, 225);
        frame(qb, int(r.x), int(r.y), int(r.w), int(r.h), fill, ec);
        // pointer: a short diagonal from the box corner nearest the beacon
        const int px = pick % 2 == 0 ? int(r.x) : int(r.x + r.w) - 1, py = pick < 2 ? int(r.y + r.h) - 1 : int(r.y);
        const int sx = pick % 2 == 0 ? -1 : 1, sy = pick < 2 ? 1 : -1;
        for (int s = 1; s <= 3; ++s) qb.rect(px + sx * s, py + sy * s, 1, 1, ec);
        used.push_back(r);
        qb.flush();
        small->draw(r.x + 3, floorf(small->inkCenterY(tag, r.y + r.h / 2)), tag, ec);
    }
    for (int i = 0; i < int(bs.size()); ++i) {
        if (!run.scanShip(i)) continue;
        const float x = mx(bs[size_t(i)].x), y = my(bs[size_t(i)].y);
        const char* s = "SHIP";
        const float sw = float(small->measure(s));
        const Box at[4] = {{x - sw / 2, y - 6 - lh, sw, lh}, {x + 8, y - lh / 2, sw, lh}, {x - 8 - sw, y - lh / 2, sw, lh},
                           {x - sw / 2, y + 5, sw, lh}};
        int pick = 0;
        for (int c = 0; c < 4; ++c)
            if (!hits(Box{at[c].x, at[c].y + 2, at[c].w, at[c].h - 3}, obstacles)) {
                pick = c;
                break;
            }
        small->draw(floorf(at[pick].x), floorf(at[pick].y), s, rgba(255, 170, 60));
        used.push_back(at[pick]);
    }

    // --- frame: "BEACON MAP" tab (art from the map overlay) and a light 2 px outline.
    const gfx::Texture* ov = tex("img/map/map_overlay.png");
    qb.rect(kViewX - 2, kViewY - 2, kViewW + 4, 2, edge);
    qb.rect(kViewX - 2, kViewY + kViewH, kViewW + 4, 2, edge);
    qb.rect(kViewX - 2, kViewY, 2, kViewH, edge);
    qb.rect(kViewX + kViewW, kViewY, 2, kViewH, edge);
    qb.flush();
    if (ov && ov->w >= 136 && ov->h >= 211) {
        plat::Sprite tab{3, 0, 126, 17, 4, 3, 130, 20, 0xFFFFFFFF};
        plat::drawSprites(ov->handle, &tab, 1, false);
    } else {
        qb.rect(kViewX - 2, 1, 120, 15, edge);
        for (int k = 0; k < 14; ++k) qb.rect(kViewX + 118 + k - 2, 2 + k, 1, 14 - k, edge);
        qb.flush();
        title->draw(10, 2, "BEACON MAP", teal);
    }
    // Last Stand status (the original's "Jumps until the flagship is in range" box, right of the tab) and
    // the red warning when the flagship jumps at the end of the next turn.
    if (run.finalSector() && run.flagship() >= 0) {
        const bool attack = run.baseTurns() > 0;
        char st[64], nm[8];
        if (attack) snprintf(st, sizeof st, "Flagship attacking the base");
        else snprintf(st, sizeof st, "Jumps until the flagship is in range");
        snprintf(nm, sizeof nm, "%d", attack ? run.baseTurns() : run.turnsUntilBase());
        const int tw = small->measure(st), px = 136, pw = tw + 14, nw = 22;
        const uint32_t ec = attack ? rgba(255, 110, 95) : edge;
        frame(qb, px, 1, pw, 15, rgba(84, 62, 60, 235), ec);
        frame(qb, px + pw + 2, 1, nw, 15, rgba(12, 14, 18, 240), ec);
        qb.flush();
        small->draw(float(px + 7), small->inkCenterY(st, 8.5f), st, rgba(236, 226, 222));
        body->draw(float(px + pw + 2 + nw / 2 - body->measure(nm) / 2), body->inkCenterY(nm, 8.5f), nm, rgba(245, 250, 248));
        if (run.flagshipJumpsNext() && !attack && ((plat::timeUs() / 450000) % 2 == 0)) {
            const char* w1 = "WARNING!";
            const char* w2 = "FLAGSHIP JUMPING";
            const int wx = plat::kScreenW - 6 - small->measure(w2);
            small->draw(float(wx + (small->measure(w2) - small->measure(w1)) / 2), 0, w1, rgba(255, 90, 76));
            small->draw(float(wx), 9, w2, rgba(255, 90, 76));
        }
    }

    // --- bottom row: SECTOR [n] [name], what the selected beacon holds, fuel.
    const int by = kViewY + kViewH + 2;  // 237
    char num[8];
    snprintf(num, sizeof num, "%d", run.sector);
    const std::string& name = run.sectorTitle();
    const int numW = 22, nameW = small->measure(name.c_str()) + 16 > 150 ? small->measure(name.c_str()) + 16 : 150;
    int x = kViewX - 2;
    if (ov && ov->w >= 136 && ov->h >= 211) {
        // Art x 4..71 holds the whole label (the "R" and the cell wall right of it end at ~70).
        qb.rect(x, by, 69, 16, edge);
        qb.flush();
        plat::Sprite sec{float(x + 1), float(by), 67, 16, 4, 194, 71, 210, 0xFFFFFFFF};
        plat::drawSprites(ov->handle, &sec, 1, false);
        x += 69;
    } else {
        qb.rect(x, by, 52, 16, edge);
        qb.flush();
        body->draw(float(x + 3), float(by + 1), "SECTOR", teal);
        x += 52;
    }
    qb.rect(x, by, numW + nameW + 6, 16, edge);
    for (int k = 0; k < 16; ++k) qb.rect(x + numW + nameW + 6 + k, by, 1, 16 - k, edge);  // slanted end
    qb.rect(x + 1, by + 2, numW, 12, teal);
    qb.rect(x + numW + 4, by + 2, nameW, 12, teal);
    qb.flush();
    body->draw(floorf(float(x + 1 + numW / 2) - float(body->measure(num)) / 2), body->inkCenterY(num, float(by + 8)), num,
               rgba(245, 250, 248));
    small->draw(floorf(float(x + numW + 4 + nameW / 2) - float(small->measure(name.c_str())) / 2),
                small->inkCenterY(name.c_str(), float(by + 8)), name.c_str(), rgba(245, 250, 248));
    const int infoX = x + numW + nameW + 26;
    // Selected beacon: what is known about it (tags, hazard, ship, nebula, fleet).
    if (mapSel_ >= 0 && mapSel_ < int(bs.size())) {
        const game::Beacon& b = bs[size_t(mapSel_)];
        std::string info;
        auto add = [&](const char* s) {
            if (!info.empty()) info += "  ";
            info += s;
        };
        const std::string hz = run.scanHazard(mapSel_);
        if (mapSel_ == run.current()) add("HERE");
        if (mapSel_ == fs) add("FLAGSHIP");
        if (b.base) add("FED BASE");
        if (b.exit) add("EXIT");
        if (b.quest) add("QUEST");
        if (run.known(mapSel_) && b.store) add("STORE");
        if (run.known(mapSel_) && b.distress && !b.visited) add("DISTRESS");
        if (b.nebula) add("NEBULA");
        if (!hz.empty())
            add(hz == "asteroid" ? "ASTEROIDS" : hz == "sun" ? "SUN" : hz == "pulsar" ? "PULSAR" : hz == "storm" ? "ION STORM"
                : hz == "PDS" ? "ASB" : hz.c_str());
        if (run.scanShip(mapSel_)) add("SHIP");
        if (run.overtaken(mapSel_)) add("REBELS");
        if (info.empty()) add(b.visited ? "Visited" : "Unexplored");
        const int maxW = plat::kScreenW - 46 - infoX;
        while (!info.empty() && small->measure(info.c_str()) > maxW) info.pop_back();
        small->draw(float(infoX), small->inkCenterY(info.c_str(), float(by + 8)), info.c_str(), rgba(210, 225, 230));
    }
    drawResources(run, ship, float(plat::kScreenW - 44), float(by - 1), true);

    // WAIT button at the right edge of the map (the original's), and the red "Waiting..." text after a wait.
    if (run.canWait() && !run.atExit()) {
        const int ww = small->measure("WAIT") + 12, wx = kViewX + kViewW - ww + 2, wy = kViewY + kViewH / 2 - 8;
        frame(qb, wx, wy, ww, 16, rgba(30, 40, 46, 235), edge);
        qb.flush();
        small->draw(float(wx + 6), small->inkCenterY("WAIT", float(wy + 8)), "WAIT", rgba(236, 242, 238));
    }
    if (waitFlash > 0) {
        const char* t = "Waiting...";
        const int a = waitFlash > 0.5f ? 255 : int(waitFlash * 510.0f);
        title->draw(float(kViewX + kViewW / 2 - title->measure(t) / 2), float(kViewY + kViewH / 2 - 10), t, rgba(255, 100, 90, a));
    }

    // --- hints
    const bool combat = run.phase() == game::Run::Phase::Combat;
    char hint[160];
    const char* alt = !run.canOpenStore() || run.atExit() ? ""
                      : run.fuel <= 0 ? "  {TRI} Distress call" : run.canWait() ? "  {TRI} Wait" : "";
    snprintf(hint, sizeof hint, "{DPAD} Beacon  {X} %s  {O} Close  {R} Sectors%s%s%s", combat ? "Jump away (escape)" : "Jump (1 fuel)",
             run.atExit() ? "  {TRI} Next sector" : "",
             run.canOpenStore() ? "  {SQ} Store" : run.fuel <= 0 && !combat ? "  {SQ} Distress call"
                                                   : run.canWait() ? "  {SQ} Wait" : "", alt);
    qb.rect(0, plat::kScreenH - 16, plat::kScreenW, 16, rgba(0, 0, 0, 230));
    if (!run.toast.empty()) qb.rect(kViewX, kViewY + kViewH - 13, small->measure(run.toast.c_str()) + 8, 13, rgba(0, 0, 0, 200));
    qb.flush();
    icons->drawRich(*small, 6, plat::kScreenH - 17, hint, rgba(225, 225, 230));
    if (!run.toast.empty()) small->draw(float(kViewX + 4), float(kViewY + kViewH - 13), run.toast.c_str(), rgba(255, 220, 120));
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

// Draw a source rect (original-art pixels) of a PAK texture; false-free no-op without the art.
void RunUi::artSprite(const char* name, float u0, float v0, float u1, float v1, int x, int y, int w, int h,
                      uint32_t col) const {
    const gfx::Texture* t = tc ? tc->get(name) : nullptr;
    if (!t || w <= 0 || h <= 0) return;
    plat::Sprite sp{float(x), float(y), float(w), float(h), u0 * t->sx(), v0 * t->sy(),
                    fminf(float(t->w), u1 * t->sx()), fminf(float(t->h), v1 * t->sy()), col};
    plat::drawSprites(t->handle, &sp, 1, false);
}

// Pale folder window like store_buy_main / the upgrade screen: tab with the title at top-left,
// body below with cut corners. Title text dark on the pale tab.
void RunUi::folderFrame(gfx::QuadBatch& qb, int x, int y, int w, int h, const char* t) const {
    const int tabH = 22, tabW = title->measure(t) + 30, c = 6;
    // Dim the whole view behind; main redraws the hull + resource row on top (dimsHud).
    qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, 200));
    const uint32_t fill = rgba(226, 236, 222, 250), edge = rgba(196, 238, 240);
    windowFrame(qb, x, y + tabH - 4, w, h - tabH + 4, fill);
    for (int r = 0; r < tabH; ++r) {  // tab: top-left corner cut, right side slanting out downwards
        const int l = r < c ? c - r : 0, right = tabW + r;
        qb.rect(x + l, y + r, right - l, 1, fill);
        qb.rect(x + l, y + r, 2, 1, edge);
        qb.rect(x + right - 1, y + r, 1, 1, edge);
    }
    qb.rect(x + c, y, tabW - c, 2, edge);
    qb.rect(x + 2, y + tabH - 4, tabW + tabH - 3, 2, fill);  // open the body's top edge under the tab
    qb.flush();
    title->draw(float(x + 14), float(y + 5), t, rgba(40, 44, 48));
}

// Dark inner panel of store_buy_main: near-black fill, light cyan rim, cut corners.
void RunUi::hexPanel(gfx::QuadBatch& qb, int x, int y, int w, int h) const {
    const int c = 4;
    const uint32_t rim = rgba(150, 215, 222), dark = rgba(28, 26, 28, 250);
    for (int i = 0; i < c; ++i) {
        const int in = c - i;
        qb.rect(x + in, y + i, w - 2 * in, 1, rim);
        qb.rect(x + in, y + h - 1 - i, w - 2 * in, 1, rim);
    }
    qb.rect(x, y + c, w, h - 2 * c, rim);
    for (int i = 0; i < c; ++i) {
        const int in = c - i + 1;
        qb.rect(x + in, y + 1 + i, w - 2 * in, 1, dark);
        qb.rect(x + in, y + h - 2 - i, w - 2 * in, 1, dark);
    }
    qb.rect(x + 1, y + 1 + c, w - 2, h - 2 - 2 * c, dark);
    qb.flush();
}

// Highlight bar of the selected row: store_weapons_select2 without its end icon, stretched.
void RunUi::selectBar(gfx::QuadBatch& qb, int x, int y, int w, int h) const {
    qb.flush();
    if (!tc || !tc->get("img/storeUI/store_weapons_select2.png")) {
        qb.rect(x, y, w, h, rgba(60, 90, 140, 160));
        qb.flush();
        return;
    }
    // Pieces: left cap (36..44), middle (44..300), right cap (300..308) of the 380x40 bar.
    artSprite("img/storeUI/store_weapons_select2.png", 36, 2, 44, 38, x, y, 4, h);
    artSprite("img/storeUI/store_weapons_select2.png", 44, 2, 300, 38, x + 4, y, w - 8, h);
    artSprite("img/storeUI/store_weapons_select2.png", 304, 2, 312, 38, x + w - 4, y, 4, h);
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
    const int x = 20, y = 28, w = 440, h = 224;  // below the combat HUD's resource row
    folderFrame(qb, x, y, w, h, "STORE");
    const int rows = storeRows(run, ship);
    const int lh = kIconPx + 1;  // rows may carry a 16 px resource icon
    const int visible = (h - 58) / lh;
    int first = sel_ - visible / 2;
    if (first > rows - visible) first = rows - visible;
    if (first < 0) first = 0;
    hexPanel(qb, x + 6, y + 30, kListW - 4, h - 52);
    int ry = y + 38;
    for (int i = first; i < rows && i < first + visible; ++i) {
        char buf[128];
        uint32_t col;
        bool dim = false;  // sold out / can't be bought: dim even when selected
        int k;
        const StoreRow kind = storeRow(run, ship, i, k);
        if (i == sel_) selectBar(qb, x + 8, ry, kListW - 8, lh);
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
        drawCard(qb, card, x + kListW + 4, y + 30, w - kListW - 10, h - 52);
    }
    hexPanel(qb, x + 6, y + h - 20, w - 12, 17);
    drawFooter(x, y + h - 18, w, "{UPDOWN} Choose  {X} Buy / sell  {O} Leave store", run.toast);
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
    static const int kRgb[4][3] = {{140, 210, 50}, {230, 55, 50}, {130, 65, 225}, {230, 55, 50}};
    const int* c = kRgb[kind >= 0 && kind <= 3 ? kind : 1];
    return dim ? rgba(c[0] * 3 / 10, c[1] * 3 / 10, c[2] * 3 / 10) : rgba(c[0], c[1], c[2]);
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
    const int cur = tree.current();
    // Lit: the path flown, here and everything still reachable from here; the rest is dimmed.
    std::vector<char> lit(ns.size(), 0);
    for (int i = 0; i < int(ns.size()); ++i) lit[size_t(i)] = ns[size_t(i)].visited;
    if (cur >= 0) {
        std::vector<int> q{cur};
        for (size_t k = 0; k < q.size(); ++k)
            for (int l : ns[size_t(q[k])].next)
                if (!lit[size_t(l)]) {
                    lit[size_t(l)] = 1;
                    q.push_back(l);
                }
    }
    auto ahead = [&](int i) { return cur >= 0 && ns[size_t(i)].col >= ns[size_t(cur)].col && lit[size_t(i)]; };
    // Links: solid; the path flown yellow, the way ahead white, the rest dim.
    for (int i = 0; i < int(ns.size()); ++i)
        for (int l : ns[size_t(i)].next) {
            const float x0 = smx(ns[size_t(i)].col), y0 = smy(ns[size_t(i)].y);
            const float x1 = smx(ns[size_t(l)].col), y1 = smy(ns[size_t(l)].y);
            uint32_t c = rgba(75, 70, 72);
            if (ns[size_t(i)].visited && ns[size_t(l)].visited) c = rgba(235, 215, 60);
            else if (ahead(i) && ahead(l) && (i == cur || !ns[size_t(i)].visited)) c = rgba(225, 222, 222);
            thickLine(qb, x0, y0, x1, y1, c, 1, 0);
        }
    qb.flush();
    // Nodes: type colour with a light rim; dimmed when out of reach.
    for (int i = 0; i < int(ns.size()); ++i) {
        const game::SectorNode& n = ns[size_t(i)];
        const int x = int(smx(n.col)), y = int(smy(n.y));
        const bool on = lit[size_t(i)] != 0;
        disc(qb, x, y, 5, on ? rgba(230, 228, 228) : rgba(80, 76, 78));
        disc(qb, x, y, 4, kindColor(n.kind, !on));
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
