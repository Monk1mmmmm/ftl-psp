#include "ui/credits.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "core/pak.h"
#include "data/text_db.h"
#include "platform/platform.h"

namespace ui {

namespace {
uint32_t rgba(int r, int g, int b, int a = 255) {
    return uint32_t(r * a / 255) | (uint32_t(g * a / 255) << 8) | (uint32_t(b * a / 255) << 16) | (uint32_t(a) << 24);
}
constexpr int kWrapW = 440;  // paragraph width
constexpr int kShipScale = 2;  // the ship's name on the victory page: the crew names' font, enlarged
constexpr int kCols = 3;
constexpr float kColX[kCols] = {80, 240, 400};
constexpr float kFadeH = 22;  // lines fade in / out over this many px at the top and bottom
}  // namespace

// The fonts' line boxes carry a lot of empty space above the glyphs; stack lines tighter than that.
float Credits::pitch(Kind k) {
    return k == Big ? 17.0f : k == Name ? 13.0f : k == Small ? 12.0f : 12.0f;
}

const gfx::Font* Credits::fontOf(Kind k) const {
    const gfx::Font* f = k == Label || k == Small ? label : k == Big || k == Ship ? big : name;
    if (!f || !f->valid()) f = name ? name : label;
    return f;
}

void Credits::add(Kind k, const std::string& text, float x, float& y) {
    const gfx::Font* f = fontOf(k);
    if (!f) return;
    lines_.push_back(Line{y, x, k, text});
    y += pitch(k);
}

// Greedy word wrap, every line centred.
void Credits::addWrapped(Kind k, const std::string& text, int maxW, float& y, float linePitch) {
    const gfx::Font* f = fontOf(k);
    if (!f) return;
    std::string cur;
    size_t i = 0;
    while (i < text.size()) {
        size_t j = text.find(' ', i);
        if (j == std::string::npos) j = text.size();
        std::string w = text.substr(i, j - i);
        std::string next = cur.empty() ? w : cur + " " + w;
        if (!cur.empty() && f->measure(next.c_str()) > maxW) {
            const float y0 = y;
            add(k, cur, 240, y);
            if (linePitch > 0) y = y0 + linePitch;
            cur = w;
        } else {
            cur = next;
        }
        i = j + 1;
    }
    if (!cur.empty()) add(k, cur, 240, y);
}

void Credits::start(const core::Pak& pak, const data::TextDb& text, bool victory, const std::string& shipName,
                    const std::vector<std::string>& crew) {
    lines_.clear();
    float y = 0;
    const float gap = 16;
    auto T = [&](const char* id) { return std::string(text.get(id)); };
    // Caption over a name (or a paragraph of names), like the original's pairs.
    auto pair = [&](const std::string& cap, const std::string& val) {
        add(Label, cap, 240, y);
        y += 3;
        addWrapped(Name, val, kWrapW, y);
        y += gap;
    };

    page_.clear();
    pageT_ = 0;
    if (victory) {  // positions as in the original's page (docs/mechanics/credits.md)
        y = 14;
        add(Label, T("thank_ship"), 240, y);
        y = 48;  // the middle of the name
        add(Ship, shipName, 240, y);
        y = 80;
        add(Label, T("thank_crew"), 240, y);
        y = 98;
        std::string names;
        for (size_t i = 0; i < crew.size(); ++i) {
            if (i) names += i + 1 == crew.size() ? " " + T("crewlist_and") + " " : T("crewlist_comma") + " ";  // trimmed in the XML
            names += crew[i];
        }
        addWrapped(Big, names, 400, y, 19);
        y = 218;
        addWrapped(Label, T("credit_victory"), kWrapW, y, 16);
        page_.swap(lines_);
        y = 0;
    }

    pair(T("game_from"), T("subset_games"));
    pair(T("created_by"), T("matthew_justin"));
    pair(T("addition_code"), T("andrew_church"));
    pair(T("music_by"), T("ben_prunty"));
    pair(T("writing_by"), T("tom_jubert"));
    pair(T("guest_writer"), T("chris_a"));
    pair(T("additional_art"), T("bryan_ma"));
    pair(T("editing"), T("alison_w"));
    pair(T("additional_testing"), T("family_friends"));
    addWrapped(Name, T("credits_loc_riotloc"), kWrapW, y);
    y += gap;
    pair(T("credits_loc_project"), T("credits_loc_project_names"));
    static const char* const kLoc[] = {"fr", "it", "de", "es", "pl", "pt_BR", "ru"};
    for (const char* l : kLoc) {
        char a[40], b[48];
        snprintf(a, sizeof a, "credits_loc_%s", l);
        snprintf(b, sizeof b, "credits_loc_%s_names", l);
        pair(T(a), T(b));
    }
    add(Label, T("credits_loc_ja"), 240, y);
    y += 2;
    add(Name, T("credits_loc_ja_84"), 240, y);
    addWrapped(Name, T("credits_loc_ja_names"), kWrapW, y);
    y += gap;
    y += gap;

    // Backers: three columns, filled row by row (data/credits.txt, one name per line).
    addWrapped(Label, T("kickstarter"), kWrapW, y);
    y += 6;
    if (const core::PakEntry* e = pak.find("data/credits.txt")) {
        std::string raw(e->rawSize, '\0');
        if (pak.read(*e, &raw[0])) {
            size_t i = 0;
            int col = 0;
            const float rowH = pitch(Small);
            std::vector<std::string> wide;  // long names waiting for the current row to fill
            auto flushWide = [&]() {
                for (const std::string& w : wide) {
                    lines_.push_back(Line{y, 240, Small, w});
                    y += rowH;
                }
                wide.clear();
            };
            while (i < raw.size()) {
                size_t j = raw.find_first_of("\r\n", i);
                if (j == std::string::npos) j = raw.size();
                if (j > i) {
                    const std::string nm = raw.substr(i, j - i);
                    const gfx::Font* f = fontOf(Small);
                    // Too wide for a column (the smallest game font is already in use, and pixel fonts
                    // don't shrink legibly): the name gets a centred row of its own, right after the
                    // row being filled, so the 3-column rows stay full.
                    if (f && f->measure(nm.c_str()) > plat::kScreenW / kCols - 12) {
                        wide.push_back(nm);
                        if (col == 0) flushWide();
                    } else {
                        lines_.push_back(Line{y, kColX[col], Small, nm});
                        if (++col == kCols) {
                            col = 0;
                            y += rowH;
                            flushWide();
                        }
                    }
                }
                i = j + 1;
            }
            if (col) y += rowH;
            flushWide();
        }
    }
    y += gap * 2;

    addWrapped(Label, T("third_party"), kWrapW, y);
    y += gap;
    static const char* const kLibs[] = {"rapidxml", "freetype", "font_halflife", "font_dotgothic"};
    for (const char* l : kLibs) {
        addWrapped(Label, T(l), kWrapW, y);
        y += gap / 2;
    }
    total_ = y;
    pos_ = -float(plat::kScreenH);  // starts just below the screen
    running_ = !lines_.empty();
    plat::log("credits: %d lines, %.0f px, font heights %d/%d/%d", int(lines_.size()), total_, label ? label->lineHeight() : 0, name ? name->lineHeight() : 0, big ? big->lineHeight() : 0);
}

uint32_t Credits::colorOf(Kind k, float alpha) {
    const int al = int(alpha * 255);
    return k == Label ? rgba(190, 190, 200, al) : k == Small ? rgba(235, 235, 240, al) : rgba(255, 255, 255, al);
}

bool Credits::update(float dt, bool fast) {
    if (!running_) return false;
    dt *= fast ? kFast : 1.0f;
    if (!page_.empty()) {
        pageT_ += dt;
        if (pageT_ < kPageTime) return true;
        dt = pageT_ - kPageTime;
        page_.clear();
    }
    pos_ += dt * kSpeed;
    if (pos_ > total_) running_ = false;  // last line scrolled off the top
    return running_;
}

void Credits::draw(gfx::QuadBatch& qb, gfx::TextureCache& tc) const {
    qb.clear();
    qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(3, 3, 8));
    qb.flush();
    // The same dark nebula the original's credits scroll over, cropped to fill the screen.
    if (const gfx::Texture* bg = tc.get("img/stars/bg_darknebula.png")) {
        const float sc = fmaxf(float(plat::kScreenW) / float(bg->w), float(plat::kScreenH) / float(bg->h));
        const float vw = float(plat::kScreenW) / sc, vh = float(plat::kScreenH) / sc;
        const float u0 = (float(bg->w) - vw) / 2, v0 = (float(bg->h) - vh) / 2;
        plat::Sprite sp{0, 0, float(plat::kScreenW), float(plat::kScreenH), u0, v0, u0 + vw, v0 + vh, 0xFFFFFFFF};
        plat::drawSprites(bg->handle, &sp, 1, false);
    }
    if (!page_.empty()) {
        const float a = fmaxf(0, fminf(1, fminf(pageT_, kPageTime - pageT_) / kPageFade));
        qb.clear();  // the page's backdrop is darker than the roll's
        qb.rect(0, 0, plat::kScreenW, plat::kScreenH, rgba(0, 0, 0, int(a * 130)));
        qb.flush();
        for (const Line& l : page_)
            if (const gfx::Font* f = fontOf(l.kind)) {
                const int w = f->measure(l.text.c_str());
                int sc = l.kind == Ship ? kShipScale : 1;
                while (sc > 1 && w * sc > kWrapW) --sc;  // long names from the hangar
                // Centred on the line's middle for any scale (Ship: y is that middle).
                const float ly = l.kind == Ship ? floorf(l.y + f->inkCenterY(l.text.c_str(), 0) * float(sc)) : l.y;
                f->draw(floorf(l.x - float(w * sc) / 2), ly, l.text.c_str(), colorOf(l.kind, a), sc);
            }
        return;
    }
    for (const Line& l : lines_) {
        const float sy = l.y - pos_;
        const gfx::Font* f = fontOf(l.kind);
        if (!f) continue;
        const float h = float(f->lineHeight());
        if (sy + h < 0 || sy > float(plat::kScreenH)) continue;
        float a = 1;
        if (sy < kFadeH) a = fmaxf(0, sy / kFadeH);
        const float bot = float(plat::kScreenH) - pitch(l.kind) - 6 - sy;
        if (bot < kFadeH) a = fminf(a, fmaxf(0, bot / kFadeH));
        if (a <= 0) continue;
        const uint32_t col = colorOf(l.kind, a);
        // multi-line values ("8-4, Ltd.\nnames") are centred line by line
        std::string s = l.text;
        float yy = floorf(sy);
        size_t i = 0;
        while (true) {
            size_t j = s.find('\n', i);
            std::string part = s.substr(i, j == std::string::npos ? std::string::npos : j - i);
            const float w = float(f->measure(part.c_str()));
            f->draw(floorf(l.x - w / 2), yy, part.c_str(), col);
            if (j == std::string::npos) break;
            i = j + 1;
            yy += h;
        }
    }
}

}  // namespace ui
