#include "game/profile.h"

#include <string.h>

#include <utility>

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

void Profile::reachedSector(const std::string& bp, int sector, bool advanced) {
    const int f = familyOf(bp);
    if (f < 0) return;
    if (f == kKestrel && sector >= 5) unlockLayout(kEngi, 0);
    if (layoutOf(bp) == 1 && sector >= 8 && advanced) unlockLayout(f, 2);  // Type C is AE content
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

namespace {
bool better(const ScoreEntry& a, const ScoreEntry& b) { return a.score > b.score; }
// Inserts e into a list sorted best first (ties: the older entry stays ahead); returns its index or -1.
int insertScore(std::vector<ScoreEntry>& list, const ScoreEntry& e, int max) {
    size_t i = 0;
    while (i < list.size() && !better(e, list[i])) ++i;
    if (int(i) >= max) return -1;
    list.insert(list.begin() + long(i), e);
    if (int(list.size()) > max) list.resize(size_t(max));
    return int(i);
}
void writeScore(core::SaveWriter& w, const char* key, const ScoreEntry& e) {
    w.key(key).s(e.bp).s(e.shipName).i(e.score).i(e.sector).i(e.difficulty).i(e.victory).i(e.advanced);
}
ScoreEntry readScore(const core::SaveReader& r) {
    ScoreEntry e;
    e.bp = r.s(0);
    e.shipName = r.s(1);
    e.score = int(r.i(2));
    e.sector = int(r.i(3));
    e.difficulty = int(r.i(4));
    e.victory = r.i(5) != 0;
    e.advanced = r.count() < 7 || r.i(6) != 0;  // entries from before the AE choice: AE was always on
    return e;
}
}  // namespace

int Profile::recordRun(const ScoreEntry& e, const int* v) {
    const int place = insertScore(top_, e, kTopScores);
    lastTop = place;
    std::vector<ScoreEntry> mine = shipBest(e.bp);
    lastShipBp = e.bp;
    lastShipScore = insertScore(mine, e, kShipBest) >= 0 ? e.score : -1;
    std::vector<ScoreEntry> rest;
    for (const ScoreEntry& b : best_)
        if (b.bp != e.bp) rest.push_back(b);
    for (const ScoreEntry& b : mine) rest.push_back(b);
    best_ = rest;
    if (v)
        for (int k = 0; k < kSessionRecs; ++k)
            if (v[k] > rec_[k]) rec_[k] = v[k];
    dirty = true;
    plat::log("profile: run score %d (%s), top place %d", e.score, e.bp.c_str(), place);
    return place;
}

void Profile::recordCrew(int k, const CrewRecord& c) {
    if (k < 0 || k >= kCrewRecs || c.value <= crew_[k].value) return;
    crew_[k] = c;
    dirty = true;
}

std::vector<ScoreEntry> Profile::shipBest(const std::string& bp) const {
    std::vector<ScoreEntry> out;
    for (const ScoreEntry& b : best_)
        if (b.bp == bp) out.push_back(b);
    for (size_t i = 1; i < out.size(); ++i)  // stable insertion sort, best first
        for (size_t j = i; j > 0 && better(out[j], out[j - 1]); --j) std::swap(out[j], out[j - 1]);
    if (int(out.size()) > kShipBest) out.resize(size_t(kShipBest));
    return out;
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
    top_.clear();
    best_.clear();
    for (int& r : rec_) r = 0;
    for (CrewRecord& c : crew_) c = CrewRecord{};
    lastTop = lastShipScore = -1;
    lastShipBp.clear();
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
    for (const ScoreEntry& e : top_) writeScore(w, "top", e);
    for (const ScoreEntry& e : best_) writeScore(w, "best", e);
    w.key("records").i(rec_[0]).i(rec_[1]).i(rec_[2]).i(rec_[3]);
    for (int k = 0; k < kCrewRecs; ++k)
        if (crew_[k].value > 0) w.key("crew_rec").i(k).i(crew_[k].value).i(crew_[k].female).s(crew_[k].name).s(crew_[k].race);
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
        else if (r.is("top") && int(p.top_.size()) < kTopScores) p.top_.push_back(readScore(r));
        else if (r.is("best")) p.best_.push_back(readScore(r));
        else if (r.is("records"))
            for (int k = 0; k < kSessionRecs; ++k) p.rec_[k] = int(r.i(k));
        else if (r.is("crew_rec")) {
            const int k = int(r.i(0));
            if (k >= 0 && k < kCrewRecs) p.crew_[k] = CrewRecord{r.s(3), r.s(4), r.i(2) != 0, int(r.i(1))};
        }
        else if (r.is("end")) ended = true;
    }
    if (!ended) return false;
    *this = p;
    return true;
}

}  // namespace game
