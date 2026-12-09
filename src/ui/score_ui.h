// Stats screen (the original's score screen): two folder panels side by side, the original's
// img/scoreUI art (1280x720 layout, stored at 0.5) drawn at 0.375 of the original size.
//   Left:  TOP SCORES (5 best runs) / SHIP BEST (a ship's 4 best runs, its layouts and achievements).
//   Right: STATS (session records, crew records, this run) / ACHIEVEMENTS (the 21 general ones).
// Controls: L / R left panel tabs, TRIANGLE right panel tabs; the last panel switched has the
// focus (yellow tab) and gets the D-pad (ship best: LEFT/RIGHT ship, UP/DOWN layout; achievements:
// move the selection, its title and description show in a tooltip). O / START close.
// Rules of the numbers: docs/mechanics/score.md.
#pragma once
#include <string>

#include "platform/platform.h"
#include "ui/skin.h"

namespace data { class AchievementDb; class Blueprints; class TextDb; struct AchievementDef; }
namespace game { class Profile; struct ScoreEntry; }

namespace ui {

class ScoreUi {
public:
    Skin skin;  // qb, fonts, icons, texture cache (main.cpp copies RunUi's)
    const game::Profile* profile = nullptr;
    const data::AchievementDb* achievements = nullptr;
    const data::TextDb* text = nullptr;
    const data::Blueprints* bps = nullptr;

    // This run's numbers ("Session Stats"), valid when opened from the game over dialog.
    struct Session {
        bool valid = false;
        int ships = 0, beacons = 0, scrap = 0, crew = 0, score = 0;
    };

    // shipBp: the ship best tab starts on its family / layout ("" = the Kestrel).
    void open(const std::string& shipBp, const Session& s);
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    void update(const plat::InputState& in);
    void draw() const;  // full screen, between beginFrame / endFrame

private:
    void drawTopScores(int ox, int oy) const;
    void drawShipBest(int ox, int oy) const;
    void drawStats(int ox, int oy) const;
    void drawAchievements(int ox, int oy) const;
    // One score row (rank, hull image, name, score, sector, flags) in original-px row y0..y1.
    void drawScoreRow(int ox, int oy, int oy0, int oy1, int rank, const game::ScoreEntry& r, bool isNew) const;
    std::string tx(const char* id, const char* fallback) const;
    std::string shipName(const std::string& bp) const;     // ship's own name ("The Kestrel")
    std::string className(const std::string& bp) const;   // ship class ("Kestrel Cruiser")
    int generalAchievements(const data::AchievementDef** out, int max) const;  // no <ship>, data order

    bool open_ = false;
    Session session_;
    int leftTab_ = 0, rightTab_ = 0;  // 0 top scores / stats, 1 ship best / achievements
    bool focusRight_ = false;
    int family_ = 0, layout_ = 0;
    int achSel_ = 0;
};

}  // namespace ui
