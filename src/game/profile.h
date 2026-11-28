// Persistent player profile (M7): unlocked ships / layouts, achievements, lifetime counters.
// Stored as profile.sav next to the EBOOT (core/serial.h text format, docs/formats/save.md).
// Unlock rules (docs/mechanics/unlocks.md; game hint texts + user-confirmed wiki rules):
//   Type A  Kestrel always; Engi: reach sector 5 with a Kestrel; others: quest events
//           (<unlockShip id>) or beating the flagship with the previous ship of the chain
//           Kestrel > Engi > Federation > Zoltan > Mantis > Slug > Rock > Stealth.
//           Lanius: 4 ships unlocked besides the Kestrel. Crystal: quest, or flagship wins with
//           type A and B of every other ship except the Lanius.
//   Type B  2 of the ship's 3 achievements.
//   Type C  reach sector 8 with Type B (Advanced Edition content is always on). None for
//           Lanius / Crystal.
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
    int achievementCount() const { return int(ach_.size()); }

    // Progress events (each may queue notes and set dirty).
    void award(const std::string& achId);
    void questUnlock(int id);
    void reachedSector(const std::string& bp, int sector);
    void victory(const std::string& bp);
    void addScrap(int n);
    void shipDefeated();
    void unlockAll();  // developer menu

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
};

}  // namespace game
