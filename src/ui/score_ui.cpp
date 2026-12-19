#include "ui/score_ui.h"

#include <stdio.h>
#include <string.h>

#include <vector>

#include "data/achievements.h"
#include "data/blueprints.h"
#include "data/text_db.h"
#include "game/profile.h"

namespace ui {

using namespace col;

namespace {

constexpr float kS = 0.375f;  // original px -> screen (the art is stored at 0.5: drawn at 0.75)
constexpr int kLeftX = 0, kRightX = 242, kPanelY = -10;
int X(int ox, int o) { return ox + int(float(o) * kS + 0.5f); }
int Y(int oy, int o) { return oy + int(float(o) * kS + 0.5f); }

constexpr int kRowY[5][2] = {{94, 203}, {208, 319}, {324, 435}, {440, 552}, {557, 666}};
constexpr int kAchBarY[3] = {153, 323, 493};  // achievement bars (84 px tall) on score_main_right_2
constexpr int kPerGroup = 7;
const uint32_t kYellow = rgba(255, 216, 70);

std::string subst(std::string s, const char* v) {
    const size_t k = s.find("\\1");
    if (k != std::string::npos) s.replace(k, 2, v);
    return s;
}

// "SCORE     \\1" (the original pads with spaces for its wide list): one space here.
std::string collapse(const std::string& s) {
    std::string r;
    for (char c : s)
        if (!(c == ' ' && !r.empty() && r.back() == ' ')) r += c;
    return r;
}

// s cut (ending in ".") to maxW.
std::string fitTo(const gfx::Font& f, std::string s, int maxW) {
    if (f.measure(s.c_str()) <= maxW) return s;
    while (s.size() > 1 && f.measure((s + ".").c_str()) > maxW) gfx::utf8PopBack(s);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s + ".";
}

// First letter to upper case: ASCII, Latin-1 (U+00E0..U+00FE) and Cyrillic (U+0430..U+044F).
std::string capitalise(std::string s) {
    const unsigned char c0 = s.empty() ? 0 : (unsigned char)s[0];
    if (c0 >= 'a' && c0 <= 'z') s[0] = char(c0 - 32);
    else if (s.size() >= 2) {
        const unsigned cp = ((c0 & 0x1Fu) << 6) | ((unsigned char)s[1] & 0x3Fu);
        unsigned up = 0;
        if (c0 >= 0xC0 && c0 < 0xE0) {
            if (cp >= 0xE0 && cp <= 0xFE && cp != 0xF7) up = cp - 0x20;
            else if (cp >= 0x430 && cp <= 0x44F) up = cp - 0x20;
        }
        if (up) {
            s[0] = char(0xC0 | (up >> 6));
            s[1] = char(0x80 | (up & 0x3F));
        }
    }
    return s;
}

void outline(gfx::QuadBatch& q, int x, int y, int w, int h, uint32_t c) {
    q.rect(x, y, w, 1, c);
    q.rect(x, y + h - 1, w, 1, c);
    q.rect(x, y, 1, h, c);
    q.rect(x + w - 1, y, 1, h, c);
}

}  // namespace

std::string ScoreUi::tx(const char* id, const char* fallback) const {
    return text && text->has(id) ? std::string(text->get(id)) : std::string(fallback);
}

std::string ScoreUi::shipName(const std::string& bp) const {
    const data::ShipBlueprint* sb = bps ? bps->ship(bp.c_str()) : nullptr;
    if (!sb) return bp;
    if (!sb->nameId.empty() && text) return text->get(sb->nameId.c_str());
    return !sb->nameText.empty() ? sb->nameText : className(bp);
}

std::string ScoreUi::className(const std::string& bp) const {
    const data::ShipBlueprint* sb = bps ? bps->ship(bp.c_str()) : nullptr;
    if (!sb) return bp;
    if (!sb->classId.empty() && text) return text->get(sb->classId.c_str());
    return sb->classText;
}

int ScoreUi::generalAchievements(const data::AchievementDef** out, int max) const {
    int n = 0;
    if (achievements)
        for (const data::AchievementDef& d : achievements->all())
            if (d.ship.empty() && n < max) out[n++] = &d;
    return n;
}

void ScoreUi::open(const std::string& shipBp, const Session& s) {
    open_ = true;
    session_ = s;
    leftTab_ = rightTab_ = 0;
    focusRight_ = false;
    achSel_ = 0;
    family_ = shipBp.empty() ? 0 : game::Profile::familyOf(shipBp);
    if (family_ < 0) family_ = 0;
    layout_ = shipBp.empty() ? 0 : game::Profile::layoutOf(shipBp);
}

void ScoreUi::update(const plat::InputState& in) {
    using namespace plat;
    if (!open_) return;
    if (in.pressed & (BTN_CIRCLE | BTN_START)) {
        open_ = false;
        return;
    }
    if (in.pressed & (BTN_L | BTN_R)) {
        leftTab_ ^= 1;
        focusRight_ = false;
    }
    if (in.pressed & BTN_TRIANGLE) {
        rightTab_ ^= 1;
        focusRight_ = true;
    }
    if (in.pressed & BTN_SQUARE) focusRight_ = !focusRight_;  // focus without switching
    if (!focusRight_ && leftTab_ == 1) {
        const int nf = game::Profile::familyCount();
        if (in.pressed & BTN_RIGHT) family_ = (family_ + 1) % nf;
        if (in.pressed & BTN_LEFT) family_ = (family_ + nf - 1) % nf;
        const int nl = game::Profile::family(family_).layouts;
        if (in.pressed & BTN_DOWN) layout_ = (layout_ + 1) % nl;
        if (in.pressed & BTN_UP) layout_ = (layout_ + nl - 1) % nl;
        if (layout_ >= nl) layout_ = nl - 1;
    }
    if (focusRight_ && rightTab_ == 1) {
        const data::AchievementDef* list[32];
        const int n = generalAchievements(list, 32);
        if (n > 0) {
            int c = achSel_ % kPerGroup, r = achSel_ / kPerGroup;
            const int rows = (n + kPerGroup - 1) / kPerGroup;
            if (in.pressed & BTN_RIGHT) c = (c + 1) % kPerGroup;
            if (in.pressed & BTN_LEFT) c = (c + kPerGroup - 1) % kPerGroup;
            if (in.pressed & BTN_DOWN) r = (r + 1) % rows;
            if (in.pressed & BTN_UP) r = (r + rows - 1) % rows;
            achSel_ = r * kPerGroup + c;
            if (achSel_ >= n) achSel_ = n - 1;
        }
    }
}

void ScoreUi::draw() const {
    if (!open_ || !skin.ok()) return;
    gfx::QuadBatch& q = *skin.qb;
    // Backdrop: the title art dimmed (as the original shows the screen over the menu / game).
    q.clear();
    q.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(10, 12, 16));
    q.flush();
    if (const gfx::Texture* bg = skin.tex("img/main_menus/main_base2.png")) {
        plat::Sprite sp{0, 0, float(plat::kScreenW), float(plat::kScreenH), 0, 0, float(bg->w), float(bg->h), rgba(90, 90, 90)};
        plat::drawSprites(bg->handle, &sp, 1, false);
    }
    // Panels and tabs.
    const char* left = leftTab_ == 0 ? "img/scoreUI/score_main_left_1.png" : "img/scoreUI/score_main_left_2.png";
    const char* right = rightTab_ == 0 ? "img/scoreUI/score_main_right_1.png" : "img/scoreUI/score_main_right_2.png";
    if (!skin.art(left, float(kLeftX), float(kPanelY), 0.75f)) skin.window(X(kLeftX, 50), Y(kPanelY, 88), 220, 220);
    if (!skin.art(right, float(kRightX), float(kPanelY), 0.75f)) skin.window(X(kRightX, 13), Y(kPanelY, 88), 216, 192);
    struct Tab {
        const char* art;
        const char* id;
        const char* def;
        int ox, x;
        bool active, focus;
    };
    const Tab tabs[4] = {
        {"tab_topscores", "stats_topscores", "TOP SCORES", kLeftX, 50, leftTab_ == 0, !focusRight_},
        {"tab_shipbest", "stats_shipbest", "SHIP BEST", kLeftX, 330, leftTab_ == 1, !focusRight_},
        {"tab_stats", "stats_stats", "STATS", kRightX, 15, rightTab_ == 0, focusRight_},
        {"tab_achieve", "stats_achievements", "ACHIEVEMENTS", kRightX, 186, rightTab_ == 1, focusRight_},
    };
    for (const Tab& t : tabs) {
        char p[64];
        const char* st = !t.active ? "off" : t.focus ? "select2" : "on";
        snprintf(p, sizeof p, "img/scoreUI/%s_%s.png", t.art, st);
        const int x = X(t.ox, t.x), y = Y(kPanelY, 40);
        const gfx::Texture* tt = skin.tex(p);
        int w = tt ? int(float(tt->w) * 0.75f) : 100;
        if (!skin.art(p, float(x), float(y), 0.75f)) skin.tab(x, y, w, 18, "", t.active, t.active && t.focus);
        const std::string l0 = tx(t.id, t.def);
        // Long translations ("MEILLEURS SCORES"): the small font, then cut.
        const gfx::Font& f = skin.head->measure(l0.c_str()) <= w - 8 ? *skin.head : *skin.small;
        const std::string l = fitTo(f, l0, w - 8);
        const uint32_t c = t.active ? kHeadText : rgba(60, 66, 66);
        f.draw(float(x + (w - f.measure(l.c_str())) / 2), f.inkCenterY(l.c_str(), float(y) + 10.5f), l.c_str(), c);
    }
    if (leftTab_ == 0) drawTopScores(kLeftX, kPanelY);
    else drawShipBest(kLeftX, kPanelY);
    if (rightTab_ == 0) drawStats(kRightX, kPanelY);
    else drawAchievements(kRightX, kPanelY);
    // Control hints (no CLOSE button: O closes, shown right-aligned on the hint line).
    if (skin.icons) {
        const char* h = !focusRight_ && leftTab_ == 1 ? "{L}{R} Scores  {TRI} Stats  {LEFTRIGHT} Ship  {UPDOWN} Type"
                        : focusRight_ && rightTab_ == 1 ? "{L}{R} Scores  {TRI} Stats  {DPAD} Achievement  {SQ} Left side"
                                                         : "{L}{R} Scores  {TRI} Stats/Achievements";
        // Over the backdrop's copyright line: a dark strip under the hint (long translations reach it).
        q.clear();
        const int hw = skin.icons->measureRich(*skin.small, tl(h)) + 8;
        q.rect(0, plat::kScreenH - 18, hw > 222 ? 336 : hw, 18, rgba(10, 12, 16, 235));  // all of the line once it's reached
        q.flush();
        skin.icons->drawRich(*skin.small, 4, float(plat::kScreenH - 16), h, rgba(225, 225, 230));
        const std::string c = "{O} Close";  // same case as the other hints
        const int cw = skin.icons->measureRich(*skin.small, c.c_str());
        skin.icons->drawRich(*skin.small, float(plat::kScreenW - 4 - cw), float(plat::kScreenH - 16), c.c_str(), rgba(225, 225, 230));
    }
}

void ScoreUi::drawScoreRow(int ox, int oy, int oy0, int oy1, int rank, const game::ScoreEntry& e, bool isNew) const {
    gfx::QuadBatch& q = *skin.qb;
    const int y0 = Y(oy, oy0), y1 = Y(oy, oy1), h = y1 - y0;
    // Rank in the narrow brown column.
    if (rank > 0) {
        char n[16];
        snprintf(n, sizeof n, "%d", rank);
        const std::string r = subst(tx("stats_ranking", "#\\1"), n);
        const int rx = X(ox, 54), rw = X(ox, 113) - rx;
        skin.title->draw(float(rx + (rw - skin.title->measure(r.c_str())) / 2), skin.title->inkCenterY(r.c_str(), float(y0 + h / 2)),
                         r.c_str(), kText);
    }
    // Hull art fitted into the dark box.
    const data::ShipBlueprint* sb = bps ? bps->ship(e.bp.c_str()) : nullptr;
    if (sb) {
        char p[96];
        snprintf(p, sizeof p, "img/ship/%s_base.png", sb->img.c_str());
        if (const gfx::Texture* t = skin.tex(p)) {
            const int bx = X(ox, 118) + 3, by = y0 + 3, bw = X(ox, 300) - X(ox, 118) - 6, bh = h - 6;
            float s = float(bw) / float(t->w);
            if (float(t->h) * s > float(bh)) s = float(bh) / float(t->h);
            const float w = float(t->w) * s, hh = float(t->h) * s;
            q.flush();
            plat::Sprite sp{float(bx) + (float(bw) - w) / 2, float(by) + (float(bh) - hh) / 2, w, hh, 0, 0, float(t->w), float(t->h), 0xFFFFFFFF};
            plat::drawSprites(t->handle, &sp, 1, true);
        }
    }
    // Name / score + victory / sector + difficulty / Advanced (4 short lines; the row is ~41 px).
    const int ix = X(ox, 310), iw = X(ox, 628) - ix;
    const gfx::Font& bf = *skin.body;
    const gfx::Font& sf = *skin.small;
    auto cy = [&](float f) { return float(y0) + f * float(h); };
    auto left = [&](const gfx::Font& f, float c, const std::string& s, uint32_t col) {
        f.draw(float(ix), f.inkCenterY(s.c_str(), c), s.c_str(), col);
    };
    auto right = [&](const gfx::Font& f, float c, const std::string& s, uint32_t col) {
        f.draw(float(ix + iw - f.measure(s.c_str())), f.inkCenterY(s.c_str(), c), s.c_str(), col);
    };
    const std::string nw = isNew ? tx("new_score", "New!") : std::string();
    std::string nm = e.shipName;
    const int nameW = iw - (isNew ? sf.measure(nw.c_str()) + 4 : 0);
    while (nm.size() > 3 && bf.measure(nm.c_str()) > nameW) gfx::utf8PopBack(nm);
    left(bf, cy(0.17f), nm, kText);
    if (isNew) right(sf, cy(0.17f), nw, kYellow);
    char v[16];
    snprintf(v, sizeof v, "%d", e.score);
    left(sf, cy(0.42f), subst(collapse(tx("scorelist_score", "SCORE \\1")), v), kText);
    if (e.victory) right(sf, cy(0.42f), tx("victory", "Victory"), kYellow);
    snprintf(v, sizeof v, "%d", e.sector);
    left(sf, cy(0.64f), subst(collapse(tx("scorelist_sector", "SECTOR \\1")), v), kText);
    static const char* const kDiff[3] = {"easy", "normal", "hard"};
    static const char* const kDiffDef[3] = {"Easy", "Normal", "Hard"};
    const int d = e.difficulty < 0 ? 0 : e.difficulty > 2 ? 2 : e.difficulty;
    right(sf, cy(0.64f), tx(kDiff[d], kDiffDef[d]), kText);
    if (e.advanced) right(sf, cy(0.86f), tx("advanced", "Advanced"), kYellow);  // AE content was on
}

void ScoreUi::drawTopScores(int ox, int oy) const {
    if (!profile) return;
    const std::vector<game::ScoreEntry>& top = profile->topScores();
    for (int i = 0; i < 5; ++i) {
        if (i >= int(top.size())) continue;
        drawScoreRow(ox, oy, kRowY[i][0], kRowY[i][1], i + 1, top[size_t(i)], session_.valid && profile->lastTop == i);
    }
}

void ScoreUi::drawShipBest(int ox, int oy) const {
    if (!profile) return;
    gfx::QuadBatch& q = *skin.qb;
    const game::ShipFamily& fam = game::Profile::family(family_);
    const std::string bp = game::Profile::blueprint(family_, layout_);
    const bool open = profile->unlocked(bp);
    // Class name bar.
    {
        const std::string cn = className(game::Profile::blueprint(family_, 0));
        const int x = X(ox, 57), w = X(ox, 380) - x, cy = (Y(oy, 96) + Y(oy, 133)) / 2;
        const gfx::Font& f = skin.body->measure(cn.c_str()) <= w - 4 ? *skin.body : *skin.small;
        f.draw(float(x + (w - f.measure(cn.c_str())) / 2), f.inkCenterY(cn.c_str(), float(cy)), cn.c_str(), kText);
    }
    const bool focus = !focusRight_;
    // "< LIST >": the ship list (D-pad left / right).
    {
        const int x = X(ox, 54), w = X(ox, 228) - x, cy = (Y(oy, 147) + Y(oy, 194)) / 2;
        const char* l = "<  LIST  >";
        const gfx::Font& f = *skin.head;
        f.draw(float(x + (w - f.measure(l)) / 2), f.inkCenterY(l, float(cy)), l, focus ? kText : kDim);
    }
    // Layout buttons A / B / C (locked dimmed, current yellow).
    {
        const int x = X(ox, 242), w = X(ox, 381) - x, y0 = Y(oy, 150), y1 = Y(oy, 191);
        const int n = 3, bw = (w - 2 * (n + 1)) / n;
        for (int l = 0; l < n; ++l) {
            const int bx = x + 2 + l * (bw + 2);
            const bool exists = l < fam.layouts;
            const bool un = exists && profile->unlocked(game::Profile::blueprint(family_, l));
            const char s[2] = {char('A' + l), 0};
            if (l == layout_) {
                outline(q, bx, y0, bw, y1 - y0, focus ? kYellow : kPale);
                q.flush();
            }
            const uint32_t c = !exists ? rgba(70, 70, 70) : !un ? rgba(120, 120, 120) : l == layout_ ? kYellow : kText;
            skin.title->draw(float(bx + (bw - skin.title->measure(s)) / 2), skin.title->inkCenterY(s, float(y0 + y1) / 2), s, c);
        }
    }
    // The ship's three achievements (colour when earned).
    if (achievements) {
        const std::vector<const data::AchievementDef*> list = achievements->forShip(fam.base);
        const int x = X(ox, 391), w = X(ox, 628) - x, y0 = Y(oy, 96), y1 = Y(oy, 200);
        const int sz = 24, n = int(list.size()) < 3 ? int(list.size()) : 3;
        const int gap = n > 0 ? (w - n * sz) / (n + 1) : 0;
        for (int i = 0; i < n; ++i) {
            const gfx::Texture* t = skin.tex(list[size_t(i)]->img.c_str());
            if (!t) continue;
            const bool got = profile->hasAchievement(list[size_t(i)]->id);
            q.flush();
            plat::Sprite sp{float(x + gap + i * (sz + gap)), float((y0 + y1 - sz) / 2), float(sz), float(sz), 0, 0, float(t->w),
                            float(t->h), got ? 0xFFFFFFFFu : rgba(80, 80, 80)};
            plat::drawSprites(t->handle, &sp, 1, true);
        }
    }
    if (!open) {
        const char* l = "LOCKED";
        skin.head->draw(float(X(ox, 340) - skin.head->measure(l) / 2), float(Y(oy, 400)), l, kDim);
        return;
    }
    const std::vector<game::ScoreEntry> best = profile->shipBest(bp);
    for (int i = 0; i < 4 && i < int(best.size()); ++i) {
        const bool isNew = session_.valid && profile->lastShipBp == bp && profile->lastShipScore == best[size_t(i)].score;
        drawScoreRow(ox, oy, kRowY[i + 1][0], kRowY[i + 1][1], i + 1, best[size_t(i)], isNew);
    }
}

void ScoreUi::drawStats(int ox, int oy) const {
    if (!profile) return;
    const gfx::Font& hf = *skin.body;
    const gfx::Font& f = *skin.small;
    const int x0 = X(ox, 30), x1 = X(ox, 570);
    int y = Y(oy, 92);
    const uint32_t head = kYellow;
    auto line = [&](const std::string& label, int value, int indent = 6) {
        char v[16];
        snprintf(v, sizeof v, "%d", value);
        f.draw(float(x0 + indent), float(y), fitTo(f, label, x1 - f.measure(v) - 6 - (x0 + indent)).c_str(), kText);
        f.draw(float(x1 - f.measure(v)), float(y), v, kText);
        y += 10;
    };
    hf.draw(float(x0), float(y), tx("records_heading", "Session Records:").c_str(), head);
    y += 12;
    line(tx("most_defeated_stat", "Most Ships Defeated"), profile->sessionRecord(game::Profile::RecShips));
    line(tx("most_beacons_stat", "Most Beacons Explored"), profile->sessionRecord(game::Profile::RecBeacons));
    line(tx("most_scrap_stat", "Most Scrap Collected"), profile->sessionRecord(game::Profile::RecScrap));
    line(tx("most_crew_stat", "Most Crew Hired"), profile->sessionRecord(game::Profile::RecCrew));
    y += 1;
    hf.draw(float(x0), float(y), tx("crew_heading", "Crew Records:").c_str(), head);
    y += 12;
    static const char* const kIds[5] = {"most_crew_repairs", "most_crew_kills", "most_crew_evasions", "most_crew_jumps",
                                        "most_crew_masteries"};
    static const char* const kDef[5] = {"Most Repairs", "Most Combat Kills", "Most Piloted Evasions", "Most Jumps Survived",
                                        "Most Skill Masteries Earned"};
    // Room for the crew name: the words all five labels start with ("Most", de "Meiste", fr "Plus de" /
    // "Plus d'", ru "Максимум") go, so "Most Repairs" shows "Repairs".
    std::string labels[game::Profile::kCrewRecs];
    size_t common = std::string::npos;
    for (int k = 0; k < game::Profile::kCrewRecs; ++k) {
        labels[k] = tx(kIds[k], kDef[k]);
        if (k == 0) common = labels[0].size();
        size_t i = 0;
        while (i < common && i < labels[k].size() && labels[k][i] == labels[0][i]) ++i;
        common = i;
    }
    while (common > 0 && labels[0][common - 1] != ' ') --common;  // whole words only
    for (std::string& l : labels) {
        l = l.substr(common);
        for (const char* p : {"de ", "d'", "d\u2019"})  // fr / es / pt "Plus de" / "Máx de": the article goes too
            if (common > 0 && l.compare(0, strlen(p), p) == 0) l = l.substr(strlen(p));
        l = capitalise(l);
    }
    for (int k = 0; k < game::Profile::kCrewRecs; ++k) {
        const game::CrewRecord& r = profile->crewRecord(k);
        std::string label = labels[k];
        const int nx = x0 + 110;  // crew icon + name column
        char vb[16];
        snprintf(vb, sizeof vb, "%d", r.value);
        // The whole label when no crew name stands beside it (no record yet).
        const int maxL = r.value > 0 ? nx - x0 - 10 : x1 - f.measure(vb) - 6 - (x0 + 6);
        bool dropped = false;
        while (f.measure(label.c_str()) > maxL) {  // drop words that don't fit ("Skill Masteries")
            const size_t sp = label.rfind(' ');
            if (sp == std::string::npos) break;
            label.resize(sp);
            dropped = true;
        }
        // and a short word left dangling (es "Bajas en", pl "Zabitych w", fr "Esquives avec")
        for (size_t sp; dropped && (sp = label.rfind(' ')) != std::string::npos && label.size() - sp - 1 <= 4;) label.resize(sp);
        label = fitTo(f, label, maxL);
        f.draw(float(x0 + 6), float(y), label.c_str(), kText);
        char v[16];
        snprintf(v, sizeof v, "%d", r.value);
        f.draw(float(x1 - f.measure(v)), float(y), v, kText);
        if (r.value > 0) {
            std::string nm = r.name;
            const int maxW = x1 - f.measure(v) - 4 - (nx + 15);
            while (nm.size() > 3 && f.measure(nm.c_str()) > maxW) gfx::utf8PopBack(nm);
            skin.crew(r.race.c_str(), r.female, float(nx - 6), float(y - 7), 1.2f);
            f.draw(float(nx + 15), float(y), nm.c_str(), rgba(200, 225, 255));
        }
        y += 11;
    }
    y += 1;
    if (session_.valid) {
        hf.draw(float(x0), float(y), tx("stats_heading", "Session Stats:").c_str(), head);
        y += 12;
        line(tx("defeated_stat", "Ships Defeated"), session_.ships);
        line(tx("beacons_stat", "Beacons Explored"), session_.beacons);
        line(tx("scrap_stat", "Scrap Collected"), session_.scrap);
        line(tx("crew_stat", "Crew Hired"), session_.crew);
        y += 1;
        char v[16];
        snprintf(v, sizeof v, "%d", session_.score);
        const std::string fs = tx("final_score", "Final Score");
        hf.draw(float(x0 + 6), float(y), fs.c_str(), kText);
        hf.draw(float(x1 - hf.measure(v)), float(y), v, kYellow);
    } else {
        hf.draw(float(x0), float(y), tx("total_heading", "Totals:").c_str(), head);
        y += 12;
        line(tx("total_defeated_stat", "Total Ships Defeated"), profile->shipsDefeated());
        line(tx("total_scrap_stat", "Total Scrap Collected"), int(profile->scrapTotal()));
    }
}

void ScoreUi::drawAchievements(int ox, int oy) const {
    if (!profile) return;
    gfx::QuadBatch& q = *skin.qb;
    const data::AchievementDef* list[32];
    const int n = generalAchievements(list, 32);
    // Group headings from the game text; the grouping (data order, 7 each) is UNVERIFIED.
    static const char* const kGroupIds[3] = {"progression_heading", "distance_heading", "skill_heading"};
    static const char* const kGroups[3] = {"General Progression:", "Going the Distance:", "Skill and Equipment Feats:"};
    const int x0 = X(ox, 36), x1 = X(ox, 562);
    const int sz = 24;
    for (int g = 0; g < 3; ++g) {
        const int by0 = Y(oy, kAchBarY[g]), by1 = Y(oy, kAchBarY[g] + 84);
        skin.body->draw(float(x0), float(by0 - skin.body->lineHeight() - 2), tx(kGroupIds[g], kGroups[g]).c_str(), kYellow);
        const int step = (x1 - x0) / kPerGroup;
        for (int i = 0; i < kPerGroup; ++i) {
            const int k = g * kPerGroup + i;
            if (k >= n) break;
            const int ix = x0 + i * step + (step - sz) / 2, iy = (by0 + by1 - sz) / 2;
            const bool got = profile->hasAchievement(list[k]->id);
            if (const gfx::Texture* t = skin.tex(list[k]->img.c_str())) {
                q.flush();
                plat::Sprite sp{float(ix), float(iy), float(sz), float(sz), 0, 0, float(t->w), float(t->h),
                                got ? 0xFFFFFFFFu : rgba(70, 70, 70)};
                plat::drawSprites(t->handle, &sp, 1, true);
            }
            if (k == achSel_ && focusRight_) {
                outline(q, ix - 2, iy - 2, sz + 4, sz + 4, kYellow);
                q.flush();
            }
        }
    }
    if (focusRight_ && achSel_ < n) {
        const data::AchievementDef& d = *list[achSel_];
        // Over the group that does not hold the selection, full panel width.
        const int g = achSel_ / kPerGroup;
        const int ty = g < 2 ? Y(oy, kAchBarY[2] - 56) : Y(oy, kAchBarY[0] - 56);
        skin.tooltip(X(ox, 24), ty, X(ox, 574) - X(ox, 24), d.name.c_str(), d.desc.c_str());
    }
}

}  // namespace ui
