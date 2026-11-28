#include "game/profile.h"

#include <string.h>

#include "core/serial.h"
#include "data/achievements.h"
#include "platform/platform.h"

namespace game {

namespace {

// Hangar order = the flagship-win unlock chain, then the two quest-only ships.
enum { kKestrel, kEngi, kFed, kZoltan, kMantis, kSlug, kRock, kStealth, kLanius, kCrystal, kCount };
const ShipFamily kFamilies[kCount] = {
    {"PLAYER_SHIP_HARD", "Kestrel", "KESTREL", -1, 3, kEngi},
    {"PLAYER_SHIP_CIRCLE", "Engi", "ENGI", -1, 3, kFed},
    {"PLAYER_SHIP_FED", "Federation", "FED", 4, 3, kZoltan},
    {"PLAYER_SHIP_ENERGY", "Zoltan", "ENERGY", 7, 3, kMantis},
    {"PLAYER_SHIP_MANTIS", "Mantis", "MANTIS", 2, 3, kSlug},
    {"PLAYER_SHIP_JELLY", "Slug", "JELLY", 5, 3, kRock},
    {"PLAYER_SHIP_ROCK", "Rock", "ROCK", 6, 3, kStealth},
    {"PLAYER_SHIP_STEALTH", "Stealth", "STEALTH", 1, 3, -1},
    {"PLAYER_SHIP_ANAEROBIC", "Lanius", "ANAEROBIC", -1, 2, -1},
    {"PLAYER_SHIP_CRYSTAL", "Crystal", "CRYSTAL", 8, 2, -1},
};
constexpr int kProfileVersion = 1;

}  // namespace

int Profile::familyCount() { return kCount; }
const ShipFamily& Profile::family(int i) { return kFamilies[i]; }

int Profile::familyOf(const std::string& bp) {
    for (int i = 0; i < kCount; ++i) {
        const size_t n = strlen(kFamilies[i].base);
        if (bp.compare(0, n, kFamilies[i].base) != 0) continue;
        if (bp.size() == n || bp == std::string(kFamilies[i].base) + "_2" || bp == std::string(kFamilies[i].base) + "_3")
            return i;
    }
    return -1;
}

int Profile::layoutOf(const std::string& bp) {
    if (bp.size() > 2 && bp[bp.size() - 2] == '_') {
        if (bp.back() == '2') return 1;
        if (bp.back() == '3') return 2;
    }
    return 0;
}

std::string Profile::blueprint(int fam, int layout) {
    std::string s = kFamilies[fam].base;
    if (layout == 1) s += "_2";
    if (layout == 2) s += "_3";
    return s;
}

bool Profile::unlocked(const std::string& bp) const {
    const int f = familyOf(bp);
    if (f < 0) return false;
    if (layoutOf(bp) >= kFamilies[f].layouts) return false;
    return (f == kKestrel && layoutOf(bp) == 0) || layouts_.count(bp) != 0;
}

void Profile::unlockLayout(int fam, int layout) {
    if (layout >= kFamilies[fam].layouts) return;
    const std::string bp = blueprint(fam, layout);
    if (unlocked(bp)) return;
    layouts_.insert(bp);
    notes.push_back(Note{layout == 0 ? Note::Ship : Note::Layout, bp});
    dirty = true;
    plat::log("profile: unlocked %s", bp.c_str());
}

void Profile::recompute() {
    for (int pass = 0; pass < 3; ++pass) {
        // Type B: 2 of the family's achievements.
        if (db_)
            for (int f = 0; f < kCount; ++f) {
                int got = 0;
                for (const data::AchievementDef* a : db_->forShip(kFamilies[f].base)) got += hasAchievement(a->id);
                if (got >= 2) unlockLayout(f, 1);
            }
        // Lanius: 4 type-A ships besides the Kestrel (the Lanius itself excluded).
        int ships = 0, all = 0;
        for (int f = 0; f < kCount; ++f) {
            const bool a = unlocked(blueprint(f, 0));
            all += a;
            if (f != kKestrel && f != kLanius && a) ++ships;
        }
        if (ships >= 4) unlockLayout(kLanius, 0);
        // Crystal alt: flagship wins with A and B of every ship except Lanius / Crystal.
        bool allWins = true;
        for (int f = 0; f < kCount; ++f) {
            if (f == kLanius || f == kCrystal) continue;
            allWins &= wins_.count(blueprint(f, 0)) && wins_.count(blueprint(f, 1));
        }
        if (allWins) unlockLayout(kCrystal, 0);
        if (all == kCount && !hasAchievement("ACH_UNLOCK_ALL")) {
            ach_.insert("ACH_UNLOCK_ALL");
            notes.push_back(Note{Note::Achievement, "ACH_UNLOCK_ALL"});
            dirty = true;
        }
    }
}

void Profile::award(const std::string& id) {
    if (hasAchievement(id)) return;
    ach_.insert(id);
    notes.push_back(Note{Note::Achievement, id});
    dirty = true;
    plat::log("profile: achievement %s", id.c_str());
    recompute();
}

void Profile::questUnlock(int id) {
    for (int f = 0; f < kCount; ++f)
        if (kFamilies[f].quest == id) unlockLayout(f, 0);
    recompute();
}

void Profile::reachedSector(const std::string& bp, int sector) {
    const int f = familyOf(bp);
    if (f < 0) return;
    if (f == kKestrel && sector >= 5) unlockLayout(kEngi, 0);
    if (layoutOf(bp) == 1 && sector >= 8) unlockLayout(f, 2);
    recompute();
}

void Profile::victory(const std::string& bp) {
    const int f = familyOf(bp);
    if (f < 0) return;
    wins_.insert(bp);
    dirty = true;
    if (kFamilies[f].winUnlocks >= 0) unlockLayout(kFamilies[f].winUnlocks, 0);
    recompute();
}

void Profile::addScrap(int n) {
    if (n <= 0) return;
    scrap_ += n;
    dirty = true;
    if (scrap_ >= 10000) award("ACH_SCRAP");
}

void Profile::shipDefeated() {
    ++ships_;
    dirty = true;
    if (ships_ >= 1000) award("ACH_SHIPS");
}

void Profile::unlockAll() {
    for (int f = 0; f < kCount; ++f)
        for (int l = 0; l < kFamilies[f].layouts; ++l) unlockLayout(f, l);
    recompute();
}

void Profile::reset() {
    layouts_.clear();
    ach_.clear();
    wins_.clear();
    scrap_ = 0;
    ships_ = 0;
    notes.clear();
    dirty = false;
}

std::string Profile::save() const {
    core::SaveWriter w;
    w.key("ftlpsp_profile").i(kProfileVersion);
    for (const std::string& s : layouts_) w.key("layout").s(s);
    for (const std::string& s : ach_) w.key("ach").s(s);
    for (const std::string& s : wins_) w.key("win").s(s);
    w.key("scrap").i(scrap_);
    w.key("ships").i(ships_);
    w.key("end");
    return w.str();
}

bool Profile::load(const std::string& text) {
    core::SaveReader r(text);
    if (!r.next() || !r.is("ftlpsp_profile") || r.i(0) > kProfileVersion) return false;
    Profile p;
    p.db_ = db_;
    bool ended = false;
    while (r.next()) {
        if (r.is("layout")) p.layouts_.insert(r.s(0));
        else if (r.is("ach")) p.ach_.insert(r.s(0));
        else if (r.is("win")) p.wins_.insert(r.s(0));
        else if (r.is("scrap")) p.scrap_ = r.i(0);
        else if (r.is("ships")) p.ships_ = int(r.i(0));
        else if (r.is("end")) ended = true;
    }
    if (!ended) return false;
    *this = p;
    return true;
}

}  // namespace game
