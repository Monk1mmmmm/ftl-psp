// Persistent player profile (M7): unlocked ships / layouts, achievements, lifetime counters.
// Stored in the PROFILE savedata slot (core/serial.h text format, docs/formats/save.md).
// Unlock rules (docs/mechanics/unlocks.md; game hint texts + user-confirmed wiki rules):
//   Type A  Kestrel always; Engi: reach sector 5 with a Kestrel; others: quest events
//           (<unlockShip id>) or beating the flagship with the previous ship of the chain
//           Kestrel > Engi > Federation > Zoltan > Mantis > Slug > Rock > Stealth.
//           Lanius: 4 ships unlocked besides the Kestrel. Crystal: quest, or flagship wins with
//           type A and B of every other ship except the Lanius.
//   Type B  2 of the ship's 3 achievements.
//   Type C  reach sector 8 with Type B with Advanced Edition content on (runs without it don't
//           count; docs/mechanics/advanced-edition.md). None for Lanius / Crystal.
#pragma once
#include <set>
#include <string>
#include <vector>

namespace data { class AchievementDb; }

namespace game {

struct ShipFamily {
    const char* base;   // type A blueprint, e.g. PLAYER_SHIP_HARD; B = base + "_2", C = base + "_3"
    const char* label;  // short display name
    const char* alias;  // id used by the layout B/C hint texts (ship_PLAYER_SHIP_<alias>_2_unlock)
    int quest;          // <unlockShip id> that unlocks type A, -1 none
    int layouts;        // 2 or 3
    int winUnlocks;     // family index a flagship win unlocks, -1 none
};

// One finished run on the score lists (top scores / ship best).
struct ScoreEntry {
    std::string bp;        // player ship blueprint (layout included)
    std::string shipName;  // ship name shown on the list
    int score = 0, sector = 1, difficulty = 1;  // Run::kEasy..kHard
    bool victory = false;
    bool advanced = true;  // Advanced Edition content on (the list's "Advanced" tag)
};

// Session / crew record holder.
struct CrewRecord {
    std::string name, race;
    bool female = false;
    int value = 0;
};

class Profile {
public:
    static int familyCount();
    static const ShipFamily& family(int i);
    static int familyOf(const std::string& bp);  // -1 if not a hangar ship
    static int layoutOf(const std::string& bp);  // 0 = A, 1 = B, 2 = C
    static std::string blueprint(int fam, int layout);

    struct Note {
        enum Kind { Achievement, Ship, Layout } kind;
        std::string id;  // achievement id or blueprint
    };

    void setAchievements(const data::AchievementDb* db) { db_ = db; }
    bool unlocked(const std::string& bp) const;
    bool hasAchievement(const std::string& id) const { return ach_.count(id) != 0; }
    bool won(const std::string& bp) const { return wins_.count(bp) != 0; }  // flagship beaten with this layout
    int achievementCount() const { return int(ach_.size()); }

    // Progress events (each may queue notes and set dirty).
    void award(const std::string& achId);
    void questUnlock(int id);
    void reachedSector(const std::string& bp, int sector, bool advanced = true);
    void victory(const std::string& bp);
    void addScrap(int n);
    void shipDefeated();
    void unlockAll();  // developer menu

    // ---- Score screen records (docs/mechanics/score.md) ----
    static constexpr int kTopScores = 5, kShipBest = 4;
    enum SessionRec { RecShips, RecBeacons, RecScrap, RecCrew, kSessionRecs };
    enum CrewRec { CrewRepairs, CrewKills, CrewEvasions, CrewJumps, CrewMasteries, kCrewRecs };  // = game::CrewBest::Kind
    // Adds a finished run: top scores, the ship's best list, session records (values[kSessionRecs]).
    // Returns its place on the top list (0 = new high score), -1 = not on it. lastTop / lastShip = the
    // entry's index on the lists (the score screen marks it "New!"), -1 = none.
    int recordRun(const ScoreEntry& e, const int* sessionValues);
    void recordCrew(int kind, const CrewRecord& c);  // kept if better than the current record
    const std::vector<ScoreEntry>& topScores() const { return top_; }
    std::vector<ScoreEntry> shipBest(const std::string& bp) const;  // best first, at most kShipBest
    int sessionRecord(int k) const { return k >= 0 && k < kSessionRecs ? rec_[k] : 0; }
    const CrewRecord& crewRecord(int k) const { return crew_[k >= 0 && k < kCrewRecs ? k : 0]; }
    int lastTop = -1;                // this session's newest entry on topScores() (not saved)
    std::string lastShipBp;          // ... and its ship best list
    int lastShipScore = -1;

    long long scrapTotal() const { return scrap_; }
    int shipsDefeated() const { return ships_; }

    std::vector<Note> notes;  // pending "unlocked" toasts, oldest first
    bool dirty = false;       // needs writing to disk

    std::string save() const;
    bool load(const std::string& text);  // false: not a profile (stays default)
    void reset();

private:
    void unlockLayout(int fam, int layout);
    void recompute();
    const data::AchievementDb* db_ = nullptr;
    std::set<std::string> layouts_, ach_, wins_;
    long long scrap_ = 0;
    int ships_ = 0;
    std::vector<ScoreEntry> top_, best_;  // best_: per blueprint, at most kShipBest each
    int rec_[kSessionRecs] = {0, 0, 0, 0};
    CrewRecord crew_[kCrewRecs];
};

}  // namespace game
