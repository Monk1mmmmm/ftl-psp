#include "game/run.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "data/names.h"
#include "data/text_db.h"
#include "game/enemy_gen.h"
#include "platform/platform.h"

namespace game {

namespace {
// ALL UNVERIFIED approximations (docs/mechanics/events.md).
constexpr int kCols = 6, kRows = 4, kSkip = 3;
constexpr float kLinkDist = 1.65f;      // in cell units
constexpr float kFleetStep = 1.0f / 7.5f;  // map width per jump
// Sector start: the fleet's edge reaches the map's left border on the 3rd jump (observed:
// "the rebel fleet appears after your 3rd jump", gaming.stackexchange / TV Tropes; it starts
// "a couple of jumps" left of the map). Was -0.12, which showed it after the 1st jump.
constexpr float kFleetStart = 0.01f - 3.0f * kFleetStep;
constexpr int kStartFuel = 16;  // all difficulties; starting scrap depends on difficulty
constexpr float kOutcomeDelay = 2.8f;  // s between a fight's end and its dialog (explosion)
// The flagship's stages: until its wreck has faded out completely, plus a moment of empty space.
constexpr float kFlagshipOutcomeDelay = kWreckTime + 0.5f;
constexpr int kRepairArmHull = 2;      // FTL wiki "Augmentations": hull per scrap pickup
constexpr int kDuplicateAugScrap = 25;  // FTL wiki "Augmentations": looted non-stackable duplicate
// Last Stand (FTL wiki "Rebel Flagship" / "The Last Stand"; docs/mechanics/flagship.md).
constexpr int kBossCrew = 11;       // phase 1: 11 humans (not in the blueprint)
constexpr int kFlagshipEvery = 2;   // player turns per flagship jump
constexpr int kBaseTurnsLost = 3;   // turns at the base until it falls
constexpr int kWarnPerTurn = 2;     // beacons the Rebels mark per turn (UNVERIFIED)
constexpr const char* kSecretSector = "CRYSTAL_HOME";  // <secretSector/> destination
const char* const kRaces[] = {"human", "engi", "mantis", "rock", "energy", "slug", "anaerobic"};
// A random crew race; the Lanius (last) only with Advanced Edition content.
const char* randomRace(core::Rng& rng, bool advanced) {
    const uint32_t n = sizeof kRaces / sizeof kRaces[0];
    return kRaces[rng.below(advanced ? n : n - 1)];
}
Run::ChoiceView plainChoice(const char* text) {
    Run::ChoiceView v;
    v.text = text;
    return v;
}
}  // namespace

// Scrap reward of a tier (0 low, 1 medium, 2 high) at the current "scrap sector": the sector on
// Easy, one less on Normal, two less on Hard (min 0). Ranges from Mike Hopley's tables / FTL wiki
// (Template:Scrap rewards (Easy/Normal/Hard)) [Data]; uniform within the range (the original makes
// the extremes slightly rarer).
void Run::scrapRange(int sector, int difficulty, int tier, int& lo, int& hi) {
    static const int16_t kScrap[9][3][2] = {
        {{7, 10}, {12, 19}, {19, 23}},  {{10, 14}, {16, 27}, {27, 32}}, {{13, 18}, {21, 35}, {35, 41}},
        {{16, 23}, {26, 42}, {42, 51}}, {{19, 27}, {31, 50}, {50, 60}}, {{22, 31}, {36, 58}, {58, 69}},
        {{25, 35}, {40, 66}, {66, 79}}, {{28, 39}, {45, 74}, {74, 88}}, {{31, 44}, {50, 81}, {81, 97}},
    };
    int ss = sector - (difficulty == kEasy ? 0 : difficulty == kHard ? 2 : 1);
    ss = ss < 0 ? 0 : ss > 8 ? 8 : ss;
    tier = tier < 0 ? 0 : tier > 2 ? 2 : tier;
    lo = kScrap[ss][tier][0];
    hi = kScrap[ss][tier][1];
}

int Run::scrapReward(int tier) {
    int lo, hi;
    scrapRange(sector, difficulty, tier, lo, hi);
    return rng_.range(lo, hi);
}

// Resource amounts by tier, the same on every difficulty (FTL wiki, Template:Resources rewards).
int Run::resourceReward(char kind, int tier) {
    static const int8_t kRes[3][3][2] = {
        {{1, 3}, {2, 4}, {3, 6}},  // fuel
        {{1, 2}, {2, 4}, {4, 8}},  // missiles
        {{1, 1}, {1, 1}, {1, 2}},  // drone parts
    };
    const int k = kind == 'f' ? 0 : kind == 'm' ? 1 : 2;
    tier = tier < 0 ? 0 : tier > 2 ? 2 : tier;
    return rng_.range(kRes[k][tier][0], kRes[k][tier][1]);
}

void Run::start(const data::Blueprints& bps, const data::EventDb& ev, const data::TextDb& text, Ship* player,
                uint64_t seed) {
    bps_ = &bps;
    ev_ = &ev;
    text_ = &text;
    player_ = player;
    seed_ = seed;
    rng_ = core::Rng(seed, 31);
    if (difficulty < kEasy || difficulty > kHard) difficulty = kNormal;
    bps.setAdvanced(advanced);
    ev.setAdvanced(advanced);
    scrap = difficulty == kEasy ? 30 : difficulty == kHard ? 0 : 10;  // FTL wiki "Score"
    fuel = kStartFuel;
    sector = 1;
    jumps = 0;
    stats = RunStats{};
    stats.beaconsExplored = 1;  // the first beacon counts (wiki "Score")
    for (CrewBest& b : crewBest) b = CrewBest{};
    questUnlocks.clear();
    cargo.clear();
    usedSectors_.clear();
    usedUnique_.clear();
    pendingQuests_.clear();
    pendingAugs_.clear();
    discarding_ = false;
    encounter_ = nullptr;
    hostile_ = false;
    inCombatDialog_ = false;
    flagship_ = flagNext_ = -1;
    bossFight_ = bossAuto_ = won_ = falling_ = false;
    bossPhase_ = 1;
    devSkipped = false;
    tree_.generate(ev, seed);
    nextSectors_.clear();
    nextNodes_.clear();
    genSector(tree_.nodes()[0].name);
    snapshot(Pending::SectorStart);
    enterSectorStart();
}

void Run::enterSectorStart() {
    player_->onJump();
    const data::SectorDesc* d = ev_->sector(sectorName_.c_str());
    // The Last Stand opens with the war-room briefing (fuel, repairs); its sector startEvent is a
    // plain neutral beacon ("STUPID" says the data's own comment).
    const char* start = finalSector() ? "LAST_STAND_START" : d && !d->startEvent.empty() ? d->startEvent.c_str() : "START_BEACON";
    int idx = ev_->resolve(ev_->find(start), rng_);
    enterEvent(idx);
}

// ---------------------------------------------------------------------------
// Save / continue

namespace {
constexpr int kSaveVersion = 1;
}

void Run::snapshot(Pending p) {
    if (!player_) return;
    updateCrewBest();
    core::SaveWriter w;
    w.key("ftlpsp_save").i(kSaveVersion);
    w.key("data").i(ev_->eventCount());
    w.key("ship_bp").s(shipName);
    if (!shipDisplayName.empty()) w.key("ship_name").s(shipDisplayName);
    w.key("difficulty").i(difficulty);
    w.key("advanced").i(advanced);
    w.key("run").u64(seed_).i(scrap).i(fuel).i(sector).i(jumps).i(cur_).f(fleetX_).i(int(p));
    w.key("rng").u64(rng_.state()).u64(rng_.increment());
    w.key("sector_name").s(sectorName_);
    for (const std::string& s : usedSectors_) w.key("used_sector").s(s);
    for (const std::string& s : usedUnique_) w.key("used_unique").s(s);
    for (const std::string& s : cargo) w.key("cargo").s(s);
    for (int q : pendingQuests_) w.key("pending_quest").i(q);
    tree_.save(w);
    if (devSkipped) w.key("dev_skipped");
    if (mapRevealed_) w.key("map_revealed");
    if (flagship_ >= 0 || won_)
        w.key("final").i(flagship_).i(flagNext_).i(flagTimer_).i(baseTurns_).i(bossPhase_).i(bossCrew_).i(won_);
    const RunStats& st = stats;
    w.key("stats").i(st.upgradedSystem).i(st.upgradedReactor).i(st.upgradedWeapons).i(st.fired).i(st.offensiveDrone)
        .i(st.teleported).i(st.storeRepair).i(st.storeBought).i(st.usedMissiles).i(st.usedDrones).i(st.crewLost)
        .i(st.hazardJump).i(st.oxygenHigh).i(st.hullAtOne).i(st.nebulaJumps).i(st.blueChoices).i(st.crewKilledShips)
        .i(st.rockShipsDestroyed).i(st.scrapCollected).i(st.beaconsExplored).i(st.shipsDefeated).i(st.crewHired);
    for (int k = 0; k < CrewBest::kCount; ++k)
        if (crewBest[k].value > 0)
            w.key("crew_best").i(k).i(crewBest[k].value).i(crewBest[k].female).s(crewBest[k].name).s(crewBest[k].race);
    for (const Beacon& b : beacons_) {
        w.key("beacon").f(b.x).f(b.y).i(b.event).i(b.visited).i(b.exit).i(b.store).i(b.nebula).i(b.distress).i(b.quest)
            .s(b.env).s(b.envTarget).i(b.base).i(b.rebel).i(b.warn);
        w.key("links");
        for (int l : b.links) w.i(l);
        // stock: kind name label price soldOut slot count bonus hireName female skills[6]
        for (const StoreItem& it : b.stock) {
            w.key("stock").i(int(it.kind)).s(it.name).s(it.label).i(it.price).i(it.soldOut).i(it.slot).i(it.count)
                .s(it.bonus).s(it.hire.name).i(it.hire.female);
            for (int k = 0; k < SK_COUNT; ++k) w.i(it.hire.skill[k]);
        }
    }
    w.key("ship_begin");
    player_->saveState(w);
    w.key("end");
    saveBlob = std::move(w.str());
    saveReady = true;
}

std::string Run::savedShip(const std::string& blob) {
    core::SaveReader r(blob);
    if (!r.next() || !r.is("ftlpsp_save") || r.i(0) != kSaveVersion) return std::string();
    bool ended = false;
    std::string ship;
    while (r.next()) {
        if (r.is("ship_bp")) ship = r.s(0);
        else if (r.is("end")) ended = true;
    }
    return ended ? ship : std::string();
}

bool Run::restore(const std::string& blob, const data::Blueprints& bps, const data::EventDb& ev,
                  const data::TextDb& text, Ship* player) {
    bps_ = &bps;
    ev_ = &ev;
    text_ = &text;
    player_ = nullptr;
    core::SaveReader r(blob);
    if (!r.next() || !r.is("ftlpsp_save") || r.i(0) != kSaveVersion) return false;
    beacons_.clear();
    mapRevealed_ = false;
    usedSectors_.clear();
    usedUnique_.clear();
    cargo.clear();
    pendingQuests_.clear();
    pendingAugs_.clear();  // not saved: the checkpoint is from before the loot
    discarding_ = false;
    store_.clear();
    stats = RunStats{};
    for (CrewBest& b : crewBest) b = CrewBest{};
    questUnlocks.clear();
    flagship_ = flagNext_ = -1;
    flagTimer_ = kFlagshipEvery;
    baseTurns_ = 0;
    bossPhase_ = 1;
    bossCrew_ = kBossCrew;
    bossFight_ = bossAuto_ = won_ = falling_ = false;
    devSkipped = false;
    difficulty = kNormal;  // saves from before difficulty select
    advanced = true;       // saves from before the AE choice
    shipDisplayName.clear();  // saves without a hangar name use the blueprint's
    tree_.clear();
    Pending pend = Pending::None;
    bool ended = false, shipOk = false, dataOk = false;
    std::vector<int> legacyStock;  // beacons with old-format store stock
    while (r.next()) {
        if (tree_.load(r)) {
            continue;
        } else if (r.is("data")) {
            dataOk = r.i(0) == ev.eventCount();
        } else if (r.is("ship_bp")) {
            shipName = r.s(0);
        } else if (r.is("ship_name")) {
            shipDisplayName = r.s(0);
        } else if (r.is("difficulty")) {
            difficulty = int(r.i(0));
            if (difficulty < kEasy || difficulty > kHard) difficulty = kNormal;
        } else if (r.is("advanced")) {
            advanced = r.i(0) != 0;
        } else if (r.is("run")) {
            seed_ = r.u64(0);
            scrap = int(r.i(1));
            fuel = int(r.i(2));
            sector = int(r.i(3));
            jumps = int(r.i(4));
            cur_ = int(r.i(5));
            fleetX_ = r.f(6);
            pend = Pending(r.i(7));
        } else if (r.is("rng")) {
            rng_.restore(r.u64(0), r.u64(1));
        } else if (r.is("sector_name")) {
            sectorName_ = r.s(0);
        } else if (r.is("used_sector")) {
            usedSectors_.push_back(r.s(0));
        } else if (r.is("used_unique")) {
            usedUnique_.push_back(r.s(0));
        } else if (r.is("cargo")) {
            cargo.push_back(r.s(0));
        } else if (r.is("pending_quest")) {
            const int q = int(r.i(0));
            if (q >= 0 && q < ev.eventCount()) pendingQuests_.push_back(q);
        } else if (r.is("stats")) {
            RunStats& st = stats;
            bool* flags[] = {&st.upgradedSystem, &st.upgradedReactor, &st.upgradedWeapons, &st.fired, &st.offensiveDrone,
                             &st.teleported, &st.storeRepair, &st.storeBought, &st.usedMissiles, &st.usedDrones,
                             &st.crewLost, &st.hazardJump, &st.oxygenHigh, &st.hullAtOne};
            const int nf = int(sizeof flags / sizeof flags[0]);
            for (int k = 0; k < nf; ++k) *flags[k] = r.i(k) != 0;
            st.nebulaJumps = int(r.i(nf));
            st.blueChoices = int(r.i(nf + 1));
            st.crewKilledShips = int(r.i(nf + 2));
            st.rockShipsDestroyed = int(r.i(nf + 3));
            st.scrapCollected = int(r.i(nf + 4));  // score counters (older saves: 0)
            st.beaconsExplored = int(r.i(nf + 5));
            st.shipsDefeated = int(r.i(nf + 6));
            st.crewHired = int(r.i(nf + 7));
        } else if (r.is("crew_best")) {
            const int k = int(r.i(0));
            if (k >= 0 && k < CrewBest::kCount) {
                CrewBest& b = crewBest[k];
                b.value = int(r.i(1));
                b.female = r.i(2) != 0;
                b.name = r.s(3);
                b.race = r.s(4);
            }
        } else if (r.is("beacon")) {
            Beacon b;
            b.x = r.f(0);
            b.y = r.f(1);
            b.event = int(r.i(2));
            if (b.event >= ev.eventCount()) b.event = -1;
            b.visited = r.i(3) != 0;
            b.exit = r.i(4) != 0;
            b.store = r.i(5) != 0;
            b.nebula = r.i(6) != 0;
            b.distress = r.i(7) != 0;
            b.quest = r.i(8) != 0 && !b.visited;  // saves from before quest tags cleared on arrival
            b.env = r.s(9);
            b.envTarget = r.s(10);
            if (r.count() > 13) {
                b.base = r.i(11) != 0;
                b.rebel = r.i(12) != 0;
                b.warn = r.i(13) != 0;
            }
            beacons_.push_back(b);
        } else if (r.is("dev_skipped")) {
            devSkipped = true;
        } else if (r.is("map_revealed")) {
            mapRevealed_ = true;
        } else if (r.is("final")) {
            flagship_ = int(r.i(0));
            flagNext_ = int(r.i(1));
            flagTimer_ = int(r.i(2));
            baseTurns_ = int(r.i(3));
            bossPhase_ = int(r.i(4));
            bossCrew_ = int(r.i(5));
            won_ = r.i(6) != 0;
        } else if (r.is("links") && !beacons_.empty()) {
            for (int k = 0; k < r.count(); ++k) beacons_.back().links.push_back(int(r.i(k)));
        } else if (r.is("stock") && !beacons_.empty()) {
            // Stock from before the store rework (5 fields: no sections / stock counts) is dropped;
            // the store is generated again on the next visit.
            if (r.count() < 7) {
                legacyStock.push_back(int(beacons_.size()) - 1);
                continue;
            }
            const int kind = int(r.i(0));
            if (kind < 0 || kind > int(StoreItem::RepairAll)) continue;
            StoreItem it;
            it.kind = StoreItem::Kind(kind);
            it.name = r.s(1);
            it.label = r.s(2);
            it.price = int(r.i(3));
            it.soldOut = r.i(4) != 0;
            it.slot = int(r.i(5));
            if (it.slot < -1 || it.slot > 3) it.slot = -1;
            it.count = int(r.i(6));
            it.bonus = r.s(7);
            if (it.kind == StoreItem::Crew) {
                it.hire.race = it.name;
                it.hire.name = r.s(8);
                it.hire.female = r.i(9) != 0;
                for (int k = 0; k < SK_COUNT; ++k) {
                    const int lv = int(r.i(10 + k));
                    it.hire.skill[k] = lv < 0 ? 0 : lv > 2 ? 2 : lv;
                }
            }
            beacons_.back().stock.push_back(it);
        } else if (r.is("ship_begin")) {
            shipOk = player->loadState(r, bps);
        } else if (r.is("end")) {
            ended = true;
            break;
        }
    }
    bps.setAdvanced(advanced);
    ev.setAdvanced(advanced);
    for (int b : legacyStock) beacons_[size_t(b)].stock.clear();
    const int n = int(beacons_.size());
    bool linksOk = n > 0;
    for (const Beacon& b : beacons_)
        for (int l : b.links) linksOk &= l >= 0 && l < n;
    if (!ended || !shipOk || !dataOk || !linksOk || cur_ < 0 || cur_ >= n) {
        plat::log("save: rejected (end %d ship %d data %d links %d cur %d/%d)", ended, shipOk, dataOk, linksOk, cur_, n);
        return false;
    }
    player_ = player;
    if (!tree_.valid()) {  // saves from before the sector map: the run's tree, placed at this sector
        tree_.generate(ev, seed_);
        if (sectorName_ != kSecretSector) tree_.place(sector - 1, sectorName_, ev);
        else {  // in the hidden sector: somewhere in the column before it
            std::vector<int> c;
            if (tree_.column(sector - 2, c)) tree_.enter(c[0]);
        }
    }
    const data::SectorDesc* desc = ev_->sector(sectorName_.c_str());
    sectorTitle_ = desc && !desc->nameId.empty() ? std::string(text_->get(desc->nameId.c_str())) : sectorName_;
    encounter_ = nullptr;
    hostile_ = inCombatDialog_ = pendingStore_ = pendingSecret_ = combatLoaded_ = false;
    outcomeDelay_ = combatTime_ = 0;
    evIdx_ = -1;
    evText_.clear();
    evSummary_.clear();
    choices_.clear();
    toast.clear();
    nextSectors_.clear();
    nextNodes_.clear();
    shipChanged = true;
    ++dialogId;
    phase_ = Phase::Map;
    plat::log("save: continue sector %d (%s), beacon %d, pending %d", sector, sectorName_.c_str(), cur_, int(pend));
    if (pend == Pending::Arrive) arrive();
    else if (pend == Pending::SectorStart) enterSectorStart();
    return true;
}

// ---------------------------------------------------------------------------
// Sector map

bool Run::known(int b) const {
    if (b < 0 || b >= int(beacons_.size())) return false;
    const Beacon& x = beacons_[size_t(b)];
    if (mapRevealed_ || x.visited || b == cur_) return true;
    for (int l : x.links)
        if (l >= 0 && l < int(beacons_.size()) && beacons_[size_t(l)].visited) return true;
    return false;
}

bool Run::scanned(int b) const {
    if (!player_ || !player_->hasAugment("ADV_SCANNERS") || b < 0 || b >= int(beacons_.size()) || overtaken(b))
        return false;
    for (int l : beacons_[size_t(b)].links)
        if (beacons_[size_t(l)].visited) return true;
    return false;
}

bool Run::scanShip(int b) const {
    if (!scanned(b)) return false;
    const Beacon& x = beacons_[size_t(b)];
    if (x.visited || x.event < 0) return false;
    // Only a ship the arrival event itself loads; ships from later choices are not detected.
    const data::EventDef& e = ev_->event(x.event);
    return e.hasShip && !e.shipLoad.empty();
}

const char* Run::scanHazard(int b) const {
    if (!scanned(b)) return "";
    const Beacon& x = beacons_[size_t(b)];
    const char* env = x.env.c_str();  // set once visited
    if (!x.visited && x.event >= 0) env = ev_->event(x.event).environment.c_str();
    return strcmp(env, "nebula") == 0 ? "" : env;
}

void Run::genSector(const std::string& name) {
    sectorName_ = name;
    mapRevealed_ = false;
    usedSectors_.push_back(name);
    const data::SectorDesc* desc = ev_->sector(name.c_str());
    if (!desc) desc = ev_->sector("STANDARD_SPACE");
    sectorTitle_ = desc && !desc->nameId.empty() ? text_->get(desc->nameId.c_str()) : name;
    beacons_.clear();
    bool skip[kCols * kRows] = {};
    for (int k = 0; k < kSkip; ++k) skip[(1 + rng_.below(kCols - 2)) + kCols * rng_.below(kRows)] = true;
    for (int c = 0; c < kCols; ++c)
        for (int r = 0; r < kRows; ++r) {
            if (skip[c + kCols * r]) continue;
            Beacon b;
            b.x = (float(c) + 0.2f + 0.6f * float(rng_.below(101)) / 100.0f) / kCols;
            b.y = (float(r) + 0.2f + 0.6f * float(rng_.below(101)) / 100.0f) / kRows;
            beacons_.push_back(b);
        }
    const int n = int(beacons_.size());
    auto dist = [&](int a, int b) {
        float dx = (beacons_[size_t(a)].x - beacons_[size_t(b)].x) * kCols, dy = (beacons_[size_t(a)].y - beacons_[size_t(b)].y) * kRows;
        return sqrtf(dx * dx + dy * dy);
    };
    auto link = [&](int a, int b) {
        beacons_[size_t(a)].links.push_back(b);
        beacons_[size_t(b)].links.push_back(a);
    };
    for (int a = 0; a < n; ++a)
        for (int b = a + 1; b < n; ++b)
            if (dist(a, b) < kLinkDist && beacons_[size_t(a)].links.size() < 5 && beacons_[size_t(b)].links.size() < 5) link(a, b);
    // Connectivity: join the closest reachable/unreachable pair until everything is reachable.
    for (;;) {
        std::vector<char> seen(size_t(n), 0);
        std::vector<int> q{0};
        seen[0] = 1;
        for (size_t i = 0; i < q.size(); ++i)
            for (int l : beacons_[size_t(q[i])].links)
                if (!seen[size_t(l)]) {
                    seen[size_t(l)] = 1;
                    q.push_back(l);
                }
        if (int(q.size()) == n) break;
        int ba = -1, bb = -1;
        float best = 1e9f;
        for (int a = 0; a < n; ++a)
            for (int b = 0; b < n; ++b)
                if (seen[size_t(a)] && !seen[size_t(b)] && dist(a, b) < best) {
                    best = dist(a, b);
                    ba = a;
                    bb = b;
                }
        link(ba, bb);
    }
    int start = 0, exit = 0;
    for (int i = 0; i < n; ++i) {
        if (beacons_[size_t(i)].x < beacons_[size_t(start)].x) start = i;
        if (beacons_[size_t(i)].x > beacons_[size_t(exit)].x) exit = i;
    }
    beacons_[size_t(exit)].exit = true;
    // Events from the sector description, shuffled over the other beacons.
    std::vector<std::string> names;
    if (desc)
        for (const data::SectorEventCount& c : desc->events) {
            int k = rng_.range(c.min, c.max >= c.min ? c.max : c.min);
            for (int i = 0; i < k; ++i) names.push_back(c.name);
        }
    for (int i = int(names.size()) - 1; i > 0; --i) {
        int j = int(rng_.below(uint32_t(i + 1)));
        std::swap(names[size_t(i)], names[size_t(j)]);
    }
    std::vector<int> order;
    for (int i = 0; i < n; ++i)
        if (i != start && i != exit) order.push_back(i);
    for (int i = int(order.size()) - 1; i > 0; --i) {
        int j = int(rng_.below(uint32_t(i + 1)));
        std::swap(order[size_t(i)], order[size_t(j)]);
    }
    const bool nebulaSector = name.find("NEBULA") != std::string::npos || name.find("SLUG") != std::string::npos;
    auto pick = [&](const std::string& evName) {
        for (int tries = 0; tries < 6; ++tries) {
            int idx = ev_->resolve(ev_->find(evName.c_str()), rng_);
            if (idx < 0) return -1;
            const data::EventDef& e = ev_->event(idx);
            bool used = false;
            if (e.unique && !e.name.empty())
                for (const std::string& u : usedUnique_) used |= u == e.name;
            if (used) continue;
            if (e.unique && !e.name.empty()) usedUnique_.push_back(e.name);
            return idx;
        }
        return -1;
    };
    for (size_t k = 0; k < order.size(); ++k) {
        Beacon& b = beacons_[size_t(order[k])];
        b.event = pick(k < names.size() ? names[k] : std::string("NOTHING"));
        if (b.event < 0) b.event = pick("NOTHING");
    }
    beacons_[size_t(exit)].event = pick(nebulaSector ? "FINISH_BEACON_NEBULA" : "FINISH_BEACON");
    for (Beacon& b : beacons_) {
        if (b.event < 0) continue;
        const data::EventDef& e = ev_->event(b.event);
        b.store = e.store;
        b.distress = e.distress;  // marked within 1 jump like stores (FTL wiki "Beacons")
        b.nebula = e.environment == "nebula" || e.environment == "storm";  // an ion storm sits in a nebula
    }
    cur_ = start;
    beacons_[size_t(start)].visited = true;
    // Distraction Buoys: the fleet starts <value> (1) jumps further back (not in the Last Stand).
    fleetX_ = kFleetStart - kFleetStep * player_->augValue("FLEET_DISTRACTION", 1.0f);
    flagship_ = flagNext_ = -1;
    if (name == "FINAL") {
        // No exit: the Federation base sits a little right of centre, the flagship starts at the
        // right edge (where the exit would be). The Rebel band is replaced by single beacons.
        beacons_[size_t(exit)].exit = false;
        beacons_[size_t(exit)].event = pick("BOSS_NEUTRAL");
        int base = -1;
        float bd = 1e9f;
        for (int i = 0; i < n; ++i) {
            if (i == start || i == exit) continue;
            const float dx = beacons_[size_t(i)].x - 0.6f, dy = (beacons_[size_t(i)].y - 0.5f) * 0.6f;
            if (dx * dx + dy * dy < bd) {
                bd = dx * dx + dy * dy;
                base = i;
            }
        }
        if (base >= 0) {
            Beacon& b = beacons_[size_t(base)];
            b.base = true;
            b.store = b.nebula = false;
            b.event = pick("FEDERATION_BASE");
        }
        fleetX_ = -100.0f;
        flagship_ = exit;
        flagTimer_ = kFlagshipEvery;
        baseTurns_ = 0;
        bossPhase_ = 1;
        bossCrew_ = kBossCrew + (difficulty == kHard ? 2 : 0);  // Hard: 2 more in the main body (wiki)
        bossFight_ = bossAuto_ = won_ = falling_ = false;
        flagNext_ = stepToward(flagship_, base);
        warnBeacons();
    }
    // Quests that had no room in an earlier sector (none in the Last Stand: dropped, UNVERIFIED).
    std::vector<int> waiting;
    waiting.swap(pendingQuests_);
    if (name != "FINAL")
        for (int q : waiting) {
            const int b = questBeacon();
            if (b < 0) {
                pendingQuests_.push_back(q);
                continue;
            }
            beacons_[size_t(b)].event = q;
            beacons_[size_t(b)].quest = true;
        }
    plat::log("run: sector %d %s (%s), %d beacons, scrap %d, fuel %d", sector, name.c_str(), sectorTitle_.c_str(), n,
              scrap, fuel);
}

int Run::questBeacon() {
    std::vector<int> free;
    // FTL wiki "Beacons": the quest overwrites an ordinary beacon ahead (right) of the ship, never a
    // store / exit / quest, never in a nebula area. Never one the Rebels hold or have overtaken
    // (fleet arc or captured), nor a visited / Federation base beacon (UNVERIFIED, see events.md).
    const float minX = cur_ >= 0 ? beacons_[size_t(cur_)].x : -1.0f;
    for (int i = 0; i < int(beacons_.size()); ++i) {
        const Beacon& b = beacons_[size_t(i)];
        if (i == cur_ || b.visited || b.exit || b.store || b.quest || b.base || b.nebula) continue;
        if (overtaken(i) || b.x <= minX) continue;
        free.push_back(i);
    }
    return free.empty() ? -1 : free[rng_.below(uint32_t(free.size()))];
}

float Run::fleetStep(int to) const {
    // Jumping into a nebula beacon slows the fleet: half the advance, or 4/5 of it in a nebula
    // sector (FTL wiki, "Rebel Fleet"; exact numbers UNVERIFIED).
    if (to < 0 || to >= int(beacons_.size()) || !beacons_[size_t(to)].nebula) return kFleetStep;
    const bool nebulaSector = sectorName_.find("NEBULA") != std::string::npos || sectorName_.find("SLUG") != std::string::npos;
    return kFleetStep * (nebulaSector ? 0.8f : 0.5f);
}

bool Run::reachable(int b) const {
    if (b < 0 || b >= int(beacons_.size()) || cur_ < 0 || b == cur_) return false;
    for (int l : beacons_[size_t(cur_)].links)
        if (l == b) return true;
    return beacons_[size_t(b)].visited && player_->hasAugment("FTL_JUMPER");
}

bool Run::canJump(int b) const {
    return phase_ == Phase::Map && fuel > 0 && reachable(b) && (!player_ || player_->pilotReady());
}

bool Run::pilotMissing() const { return player_ && !player_->pilotReady(); }

bool Run::jump(int b) {
    if (!canJump(b)) return false;
    --fuel;
    player_->clearPowerLimits();  // event status effects only last at their beacon
    fleetX_ += fleetStep(b);
    cur_ = b;
    const Beacon& to = beacons_[size_t(b)];
    if (to.nebula) ++stats.nebulaJumps;
    if (to.nebula || !to.env.empty()) stats.hazardJump = true;  // environmental danger (known before the jump)
    if (finalSector()) {
        finalTurn();
        if (phase_ == Phase::GameOver) return true;
    }
    // Score: a beacon the Rebels hold (or overrun as you arrive) does not count (wiki "Score").
    if (!overtaken(b)) ++stats.beaconsExplored;
    crewJumped();
    snapshot(Pending::Arrive);
    arrive();
    return true;
}

bool Run::fleeTo(int b) {
    if (phase_ != Phase::Combat || !player_->ftlReady() || fuel <= 0) return false;
    if (!reachable(b) || !player_->pilotReady()) return false;
    if (bossFight_ && outcomeDelay_ > 0) return false;  // it is exploding: jumping now would undo the win
    if (bossFight_) {  // the flagship repairs; its crew is replaced only in phase 1 (FTL wiki)
        bossFight_ = false;
        bossCrew_ = bossPhase_ == 1 ? kBossCrew : bossCrewNow_;
    }
    encounter_ = nullptr;
    hostile_ = false;
    phase_ = Phase::Map;
    return jump(b);
}

bool Run::fleeNextSector() {
    // At the sector exit with the FTL drive charged: leave the fight for the next sector (no fuel, as
    // from the map). UNVERIFIED: the original may differ for fuel cost.
    if (phase_ != Phase::Combat || !atExit() || !player_->ftlReady() || bossFight_ || !player_->pilotReady()) return false;
    encounter_ = nullptr;
    hostile_ = false;
    phase_ = Phase::Map;
    openSectorSelect();
    return phase_ == Phase::SectorSelect;
}

void Run::waitForRescue() {
    if (fuel > 0 || phase_ != Phase::Map) return;
    fleetX_ += kFleetStep;
    int f = rng_.range(1, 3);
    fuel += f;
    char m[256];
    snprintf(m, sizeof m, tl("A passing trader answers your distress call: +%d fuel. The fleet draws closer."), f);
    toast = m;
    if (finalSector()) {
        finalTurn();
        if (phase_ == Phase::GameOver) return;
    }
    if (overtaken(cur_) || (finalSector() && cur_ == flagship_)) {
        snapshot(Pending::Arrive);
        arrive();
    } else {
        snapshot();
    }
}

// ---------------------------------------------------------------------------
// The Last Stand (docs/mechanics/flagship.md)

int Run::baseBeacon() const {
    for (int i = 0; i < int(beacons_.size()); ++i)
        if (beacons_[size_t(i)].base) return i;
    return -1;
}

int Run::stepToward(int from, int to) const {
    const int n = int(beacons_.size());
    if (from < 0 || to < 0 || from >= n || to >= n || from == to) return from;
    std::vector<int> d(size_t(n), -1), q{to};
    d[size_t(to)] = 0;
    for (size_t i = 0; i < q.size(); ++i)
        for (int l : beacons_[size_t(q[i])].links)
            if (d[size_t(l)] < 0) {
                d[size_t(l)] = d[size_t(q[i])] + 1;
                q.push_back(l);
            }
    int best = from;
    for (int l : beacons_[size_t(from)].links)
        if (d[size_t(l)] >= 0 && (best == from || d[size_t(l)] < d[size_t(best)])) best = l;
    return best;
}

int Run::turnsUntilBase() const {
    const int base = baseBeacon(), n = int(beacons_.size());
    if (flagship_ < 0 || base < 0 || flagship_ >= n) return -1;
    if (flagship_ == base) return 0;
    std::vector<int> d(size_t(n), -1), q{base};  // hops to the base
    d[size_t(base)] = 0;
    for (size_t i = 0; i < q.size(); ++i)
        for (int l : beacons_[size_t(q[i])].links)
            if (d[size_t(l)] < 0) {
                d[size_t(l)] = d[size_t(q[i])] + 1;
                q.push_back(l);
            }
    const int hops = d[size_t(flagship_)];
    return hops < 0 ? -1 : flagTimer_ + (hops - 1) * kFlagshipEvery;  // first jump after the timer, then every 2nd turn
}

int Run::baseTurnsLeft() const {
    const int base = baseBeacon();
    if (flagship_ < 0 || base < 0 || flagship_ != base) return -1;
    return kBaseTurnsLost - baseTurns_;
}

bool Run::repairBeacon(int i) const {
    if (i < 0 || i >= int(beacons_.size()) || !ev_) return false;
    const Beacon& b = beacons_[size_t(i)];
    return !b.visited && b.event >= 0 && ev_->event(b.event).repair;
}

void Run::warnBeacons() {
    std::vector<int> pool;
    for (int i = 0; i < int(beacons_.size()); ++i) {
        const Beacon& b = beacons_[size_t(i)];
        if (!b.base && !b.rebel && !b.warn && i != cur_ && i != flagship_) pool.push_back(i);
    }
    for (int k = 0; k < kWarnPerTurn && !pool.empty(); ++k) {
        const size_t j = rng_.below(uint32_t(pool.size()));
        beacons_[size_t(pool[j])].warn = true;
        pool.erase(pool.begin() + long(j));
    }
}

void Run::finalTurn() {
    for (Beacon& b : beacons_)
        if (b.warn) {
            b.warn = false;
            b.rebel = !b.base;
        }
    warnBeacons();
    if (flagship_ < 0 || bossPhase_ > 3) return;
    const int base = baseBeacon();
    const bool wasAtBase = flagship_ == base;
    if (--flagTimer_ <= 0) {
        flagship_ = flagNext_ >= 0 ? flagNext_ : flagship_;
        flagTimer_ = kFlagshipEvery;
        flagNext_ = stepToward(flagship_, base);
    }
    beacons_[size_t(flagship_)].warn = false;
    if (flagship_ != base) {
        baseTurns_ = 0;
        return;
    }
    // The base falls after the flagship *spends* 3 turns there ("boss_jumps": "Turns until the base is
    // destroyed"): the turn it arrives on doesn't count, so the countdown starts at 3.
    if (!wasAtBase) {
        baseTurns_ = 0;
        char m[256];
        snprintf(m, sizeof m, tl("The flagship has reached the Federation base! %d turns until it falls."), kBaseTurnsLost);
        toast = m;
        return;
    }
    if (++baseTurns_ < kBaseTurnsLost) {
        const int left = kBaseTurnsLost - baseTurns_;
        char m[256];
        snprintf(m, sizeof m, left == 1 ? tl("The flagship is attacking the Federation base! %d turn left.")
                                        : tl("The flagship is attacking the Federation base! %d turns left."), left);
        toast = m;
        return;
    }
    phase_ = Phase::GameOver;
    ++dialogId;
    evSummary_.clear();
    choices_.clear();
    inCombatDialog_ = false;
    evText_ = uiText("gameover_fedbase", "The Rebel Flagship has destroyed the Federation Base. All is lost.");
    plat::log("run: the flagship destroyed the base");
}

void Run::waitTurn() {
    if (!canWait()) return;
    finalTurn();
    if (phase_ == Phase::GameOver) return;
    // Score: waiting in the Last Stand counts as a beacon, except with the flagship arriving here
    // or attacking the base you wait at (wiki "Score").
    const int base = baseBeacon();
    const bool flagHere = cur_ == flagship_ || (cur_ == base && (flagNext_ == base || flagship_ == base));
    if (!flagHere && !overtaken(cur_)) ++stats.beaconsExplored;
    toast = "You hold position for a turn.";
    if (cur_ == flagship_ || overtaken(cur_)) {
        snapshot(Pending::Arrive);
        arrive();
    } else {
        snapshot();
    }
}

void Run::devEvent(const char* name) {
    const data::EventRef r = ev_->find(name);
    const int idx = ev_->resolve(r, rng_);
    if (idx >= 0) enterEvent(idx);
}

void Run::devEndRun(bool victory) {
    if (!player_) return;
    if (victory) {
        encounter_ = nullptr;
        hostile_ = bossFight_ = false;
        winRun();
    } else {
        shipDestroyed();
    }
}

void Run::devStore() {
    if (!player_ || cur_ < 0 || phase_ == Phase::Combat || phase_ == Phase::GameOver) return;
    inCombatDialog_ = false;
    pendingStore_ = false;
    Beacon& b = beacons_[size_t(cur_)];
    b.store = true;
    b.stock.clear();
    phase_ = Phase::Map;
    openStore();
}

void Run::devGotoFinal() {
    if (!player_ || phase_ == Phase::Combat || phase_ == Phase::GameOver) return;
    sector = 8;
    devSkipped = true;  // no profile progress from this run (main.cpp / AchTracker)
    scrap += 500;       // roughly what a run has earned by now, to spend on upgrades
    pendingAugs_.clear();
    discarding_ = false;
    inCombatDialog_ = false;
    encounter_ = nullptr;
    hostile_ = false;
    std::vector<int> fin;
    if (tree_.column(SectorTree::kCols - 1, fin)) tree_.enter(fin[0]);
    genSector("FINAL");
    snapshot(Pending::SectorStart);
    enterSectorStart();
}

void Run::startBoss() {
    static const char* const kText[] = {"BOSS_TEXT_1", "BOSS_TEXT_2", "BOSS_TEXT_3"};
    const int ph = bossPhase_ < 1 ? 1 : bossPhase_ > 3 ? 3 : bossPhase_;
    enterEvent(ev_->resolve(ev_->find(kText[ph - 1]), rng_));
    // BOSS_<n>_<EASY|NORMAL|HARD>, with AE content the _DLC variant (adds the hacking system).
    // Hard: weapon rooms joined to the hull.
    const char* dn = difficulty == kEasy ? "EASY" : difficulty == kHard ? "HARD" : "NORMAL";
    char bn[32];
    snprintf(bn, sizeof bn, "BOSS_%d_%s_DLC", ph, dn);
    const data::ShipBlueprint* bp = advanced ? bps_->ship(bn) : nullptr;
    if (!bp) {
        snprintf(bn, sizeof bn, "BOSS_%d_%s", ph, dn);
        bp = bps_->ship(bn);
    }
    if (!bp) {
        snprintf(bn, sizeof bn, advanced ? "BOSS_%d_NORMAL_DLC" : "BOSS_%d_NORMAL", ph);
        bp = bps_->ship(bn);
    }
    if (!bp) {
        plat::log("run: no flagship blueprint %s", bn);
        return;
    }
    enemyBp_ = *bp;  // as is: the flagship is not scaled by sector
    enemyBp_.crewClasses.assign(size_t(bossCrew_ > 0 ? bossCrew_ : 0), "human");
    enemyBp_.crewCount = bossCrew_;
    if (ph == 3 && player_) {
        finalCrew.clear();
        for (int i = 0; i < player_->crewCount(); ++i) {
            const Crew& c = player_->crew(i);
            if (c.alive && c.trueOwner() == 0 && !c.traits.drone && !c.name.empty()) finalCrew.push_back(c.name);
        }
    }
    encounter_ = nullptr;
    hostile_ = true;
    bossFight_ = true;
    bossAuto_ = false;
    bossCrewNow_ = bossCrew_;
    combatLoaded_ = false;
    surrenderAt_ = escapeAt_ = -1;
    surrenderOffered_ = escaping_ = false;
    if (choices_.empty()) choices_.push_back(plainChoice("Battle stations!"));
    plat::log("run: flagship phase %d (%s), crew %d", ph, bn, bossCrew_);
}

void Run::bossBeaten(const Ship& enemy) {
    bossFight_ = false;
    hostile_ = false;
    bossCrew_ = enemy.nativeCount();
    // The section lost with the stage takes its gunner along (wiki): the ion gun after stage 1,
    // the beam gun after stage 2.
    const char* lost = bossPhase_ == 1 ? "ARTILLERY_BOSS_4" : bossPhase_ == 2 ? "ARTILLERY_BOSS_3" : nullptr;
    for (const WeaponState& a : enemy.artillery()) {
        if (!lost || !a.bp || a.bp->name != lost || a.sys < 0) continue;
        const int room = enemy.systems()[size_t(a.sys)].room;
        for (int i = 0; i < enemy.crewCount(); ++i) {
            const Crew& c = enemy.crew(i);
            if (c.alive && c.trueOwner() == 1 && !c.traits.drone && c.room == room) --bossCrew_;
        }
    }
    if (bossCrew_ < 0) bossCrew_ = 0;
    player_->setFtlCharge(1.0f);
    if (bossPhase_ >= 3) {
        plat::log("run: flagship destroyed - victory");
        winRun();  // no BOSS_DESTROYED dialog (docs/mechanics/flagship.md)
        return;
    }
    ++bossPhase_;
    // It jumps away: toward the base, or off the base for a turn before coming back.
    const int base = baseBeacon();
    const Beacon& here = beacons_[size_t(flagship_)];
    if (flagship_ == base && !here.links.empty()) {
        flagship_ = here.links[rng_.below(uint32_t(here.links.size()))];
        flagNext_ = base;
    } else {
        flagship_ = stepToward(flagship_, base);
        flagNext_ = stepToward(flagship_, base);
    }
    flagTimer_ = kFlagshipEvery;
    baseTurns_ = 0;
    beacons_[size_t(flagship_)].warn = false;
    plat::log("run: flagship phase cleared, now phase %d at beacon %d, crew %d", bossPhase_, flagship_, bossCrew_);
    enterEvent(ev_->resolve(ev_->find("BOSS_ESCAPED"), rng_));
}

void Run::arrive() {
    player_->onJump();  // clone bay jump heal
    ++jumps;
    ++dialogId;
    toast.clear();
    evSummary_.clear();
    choices_.clear();
    pendingStore_ = pendingSecret_ = false;
    encounter_ = nullptr;
    hostile_ = false;
    enemyStatus_.clear();
    Beacon& b = beacons_[size_t(cur_)];
    b.distress = false;  // answered by visiting it: the marker goes away
    b.quest = false;     // the same for a quest: arriving plays its event, and the QUEST tag is gone (FTL)
    if (finalSector() && cur_ == flagship_ && bossPhase_ <= 3) {
        b.visited = true;
        startBoss();
        return;
    }
    if (overtaken(cur_)) {
        // Our own text (the original hardcodes this encounter).
        evIdx_ = -1;
        evText_ = "The Rebel fleet has caught up with you. An elite warship moves to intercept!";
        setupEncounter("LONG_FLEET", true);
        // The Fleet's anti-ship batteries always fire here, except at a nebula beacon, or at the exit
        // beacon on Easy (wiki "Anti-Ship Battery"). An ion storm is a nebula too: no battery, and the
        // beacon keeps its nebula / storm. UNVERIFIED: the out-of-fuel / nebula special cases.
        const std::string evEnv = b.event >= 0 ? ev_->event(b.event).environment.str() : b.env;
        const bool nebula = b.nebula || evEnv == "nebula" || evEnv == "storm" || b.env == "nebula" || b.env == "storm";
        if (!nebula) {
            b.env.clear();
            b.envTarget.clear();
            if (!(b.exit && difficulty == kEasy)) {
                b.env = "PDS";
                b.envTarget = "player";
            }
        }
        choices_.push_back(plainChoice("Battle stations!"));
        phase_ = Phase::Event;
        b.visited = true;
        return;
    }
    if (!b.visited && b.event >= 0) {
        b.visited = true;
        enterEvent(b.event);
        return;
    }
    b.visited = true;
    evIdx_ = -1;
    evText_ = b.store ? "The store is still here." : "There is nothing more of interest at this beacon.";
    pendingStore_ = b.store;
    choices_.push_back(plainChoice(uiText("continue", "Continue...").c_str()));
    phase_ = Phase::Event;
}

// ---------------------------------------------------------------------------
// Sector progression

std::string Run::sectorLabel(const std::string& name) const {
    const data::SectorDesc* d = ev_->sector(name.c_str());
    return d && !d->nameId.empty() ? std::string(text_->get(d->nameId.c_str())) : name;
}

std::string Run::uiText(const char* id, const char* fallback) const {
    const char* t = text_ ? text_->get(id) : id;
    return t && strcmp(t, id) != 0 ? std::string(t) : std::string(fallback);
}

std::string Run::nodeLabel(int node) const {
    const std::vector<SectorNode>& ns = tree_.nodes();
    if (node < 0 || node >= int(ns.size())) return std::string();
    const SectorNode& n = ns[size_t(node)];
    bool named = n.visited || n.kind == SectorNode::Final;
    for (int x : nextNodes_) named |= x == node && phase_ == Phase::SectorSelect;
    for (int x : tree_.reachable(sector < SectorTree::kCols ? sector : SectorTree::kCols - 1)) named |= x == node;
    if (named) return sectorLabel(n.name);
    switch (n.kind) {
        case SectorNode::Civilian: return uiText("sector_civilian", "Unidentified Civilian Sector");
        case SectorNode::Nebula: return uiText("sector_nebula", "Unidentified Nebula Sector");
        default: return uiText("sector_hostile", "Unidentified Hostile Sector");
    }
}

void Run::openSectorSelect() {
    if (!atExit() || phase_ != Phase::Map) return;
    nextSectors_.clear();
    nextNodes_.clear();
    // Next column (0-based = sector) nodes linked from the current one; after the hidden Crystal
    // sector (no node of its own) the column after it, reached through any linked node.
    const int col = sector < SectorTree::kCols ? sector : SectorTree::kCols - 1;
    for (int n : tree_.reachable(col)) {
        nextNodes_.push_back(n);
        nextSectors_.push_back(tree_.nodes()[size_t(n)].name);
    }
    if (nextSectors_.empty()) {
        nextNodes_.push_back(-1);
        nextSectors_.push_back(sector >= 7 ? "FINAL" : "STANDARD_SPACE");
    }
    phase_ = Phase::SectorSelect;
}

void Run::pickSector(int i) {
    if (phase_ != Phase::SectorSelect || i < 0 || i >= int(nextSectors_.size())) return;
    ++sector;
    std::string name = nextSectors_[size_t(i)];
    if (size_t(i) < nextNodes_.size()) tree_.enter(nextNodes_[size_t(i)]);
    player_->clearPowerLimits();  // event <status> limits end with the beacon, also at a sector exit
    enemyStatus_.clear();
    genSector(name);
    ++stats.beaconsExplored;  // the new sector's start beacon (UNVERIFIED: counted like any beacon)
    crewJumped();
    snapshot(Pending::SectorStart);
    enterSectorStart();
}

// ---------------------------------------------------------------------------
// Events

bool Run::reqMet(const data::ChoiceDef& c) const {
    if (c.req.empty()) return true;
    const char* r = c.req.c_str();
    int lvl = c.lvl > 0 ? c.lvl : 1;
    auto inRange = [&](int have) { return have >= lvl && (c.maxLvl <= 0 || have <= c.maxLvl); };
    if (c.req == "reactor") return inRange(player_->reactorBase());
    data::SystemId sid = data::systemFromName(r);
    if (sid != data::SYS_NONE) {
        const SystemState* s = player_->system(sid);
        return s && inRange(s->capacity);
    }
    static const char* const kAllRaces[] = {"human", "engi", "mantis", "rock", "energy", "slug", "anaerobic", "crystal"};
    for (const char* race : kAllRaces)
        if (c.req == race) {
            int n = 0;
            for (int i = 0; i < player_->crewCount(); ++i)
                n += player_->crew(i).alive && !player_->hostile(player_->crew(i)) && player_->crew(i).race == c.req;
            return inRange(n);
        }
    auto owned = [&](const std::string& name) {
        for (const WeaponState& w : player_->weapons()) if (w.bp->name == name) return true;
        for (const DroneState& d : player_->drones()) if (d.bp->name == name) return true;
        for (const std::string& a : player_->augments()) if (a == name) return true;
        for (const std::string& x : cargo) if (x == name) return true;
        return false;
    };
    if (const std::vector<std::string>* l = bps_->list(r)) {
        for (const std::string& x : *l)
            if (owned(x)) return true;
        return false;
    }
    return owned(c.req);
}

void Run::setupEncounter(const std::string& shipName, bool hostile) {
    encounter_ = ev_->ship(shipName.c_str());
    hostile_ = hostile;
    combatLoaded_ = false;
    surrenderAt_ = escapeAt_ = -1;
    surrenderOffered_ = escaping_ = false;
    if (!encounter_) return;
    std::string bpName = encounter_->autoBlueprint;
    for (int depth = 0; depth < 4; ++depth) {
        const std::vector<std::string>* l = bps_->list(bpName.c_str());
        if (!l || l->empty()) break;
        bpName = (*l)[rng_.below(uint32_t(l->size()))];
    }
    const data::ShipBlueprint* bp = bps_->ship(bpName.c_str());
    if (!bp || bp->layout.empty()) {
        plat::log("run: encounter %s: no blueprint '%s'", shipName.c_str(), bpName.c_str());
        encounter_ = nullptr;
        hostile_ = false;
        return;
    }
    enemyBp_ = generateEnemy(*bp, *bps_, sector, rng_, difficulty);
    {
        const data::ShipSystemDef* sh = enemyBp_.system(data::SYS_SHIELDS);
        const data::ShipSystemDef* wp = enemyBp_.system(data::SYS_WEAPONS);
        plat::log("run: enemy %s (sector %d, %s): hull %d, shields %d, weapons %d, crew %d", enemyBp_.name.c_str(), sector,
                  difficultyName(difficulty), enemyBp_.health, sh && sh->start ? sh->power : 0,
                  wp && wp->start ? wp->power : 0, enemyBp_.crewCount);
    }
    if (encounter_->hasSurrender && rng_.below(100) < uint32_t(encounter_->surrenderChance * 100))
        surrenderAt_ = rng_.range(encounter_->surrenderMin, encounter_->surrenderMax);
    if (encounter_->hasEscape && rng_.below(100) < uint32_t(encounter_->escapeChance * 100))
        escapeAt_ = rng_.range(encounter_->escapeMin, encounter_->escapeMax);
}

int Run::rollItem(const data::ItemMod& m) {
    return rng_.range(m.min, m.max >= m.min ? m.max : m.min);
}

// <remove name=X>: X's weapon / drone / augment / cargo copy leaves the ship.
void Run::removeItem(const std::string& name, std::string& summary) {
    bool gone = false;
    for (int i = 0; i < int(player_->weapons().size()) && !gone; ++i)
        if (player_->weapons()[size_t(i)].bp->name == name) gone = player_->removeWeapon(i);
    for (int i = 0; i < int(player_->drones().size()) && !gone; ++i)
        if (player_->drones()[size_t(i)].bp->name == name) gone = player_->removeDrone(i);
    std::vector<std::string>& aug = player_->augments();
    for (size_t i = 0; i < aug.size() && !gone; ++i)
        if (aug[i] == name) {
            aug.erase(aug.begin() + long(i));
            gone = true;
        }
    for (size_t i = 0; i < cargo.size() && !gone; ++i)
        if (cargo[i] == name) {
            cargo.erase(cargo.begin() + long(i));
            gone = true;
        }
    if (!gone) return;
    shipChanged = true;
    summary += tl("  Lost: ") + itemTitle(name);
}

void Run::giveItem(const std::string& what, char kind, std::string& summary) {
    std::string name = what;
    if (name.empty()) return;
    if (name == "RANDOM") {
        if (kind == 'w' && !bps_->lootWeapons().empty()) name = bps_->lootWeapons()[rng_.below(uint32_t(bps_->lootWeapons().size()))]->name;
        else if (kind == 'd' && !bps_->lootDrones().empty()) name = bps_->lootDrones()[rng_.below(uint32_t(bps_->lootDrones().size()))]->name;
        else if (kind == 'a' && !bps_->lootAugments().empty()) name = bps_->lootAugments()[rng_.below(uint32_t(bps_->lootAugments().size()))]->name;
    } else if (const std::vector<std::string>* l = bps_->list(name.c_str())) {
        if (l->empty()) return;
        name = (*l)[rng_.below(uint32_t(l->size()))];
    }
    char buf[256];
    // No slot and a full cargo hold: sold for half its price. UNVERIFIED.
    auto stow = [&](bool fit, int cost) -> std::string {
        if (fit) return "";
        if (!cargoFull()) {
            cargo.push_back(name);
            return tl(" (cargo)");
        }
        scrap += cost / 2;
        return tl(" (cargo full, sold {SCRAP}+") + std::to_string(cost / 2) + ")";
    };
    if (kind == 'w') {
        const data::WeaponBlueprint* w = bps_->weapon(name.c_str());
        if (!w) return;
        const bool fit = player_->addWeapon(w);
        const std::string note = stow(fit, w->cost);
        shipChanged |= fit;
        snprintf(buf, sizeof buf, tl("  Weapon: %s%s"), !w->titleId.empty() ? text_->get(w->titleId.c_str()) : w->name.c_str(),
                 note.c_str());
    } else if (kind == 'd') {
        const data::DroneBlueprint* d = bps_->drone(name.c_str());
        if (!d) return;
        const bool fit = player_->addDrone(d);
        const std::string note = stow(fit, d->cost);
        shipChanged |= fit;
        snprintf(buf, sizeof buf, tl("  Drone: %s%s"), !d->titleId.empty() ? text_->get(d->titleId.c_str()) : d->name.c_str(),
                 note.c_str());
    } else {
        const data::ItemInfo* a = bps_->augment(name.c_str());
        if (!a) return;
        const char* title = !a->titleId.empty() ? text_->get(a->titleId.c_str()) : a->name.c_str();
        bool waiting = false;  // already looted, not yet placed
        for (const std::string& p : pendingAugs_) waiting |= p == name;
        if (ownsUnique(name) || (waiting && !a->stackable)) {  // before the slots: no slot needed for the scrap
            std::string armNote;
            const int got = collectScrap(kDuplicateAugScrap, armNote);
            snprintf(buf, sizeof buf, tl("  Augment: %s (already owned, {SCRAP}+%d)"), title, got);
            summary += buf + armNote;
            return;
        }
        if (player_->augments().size() < 3) {
            player_->augments().push_back(name);
            snprintf(buf, sizeof buf, tl("  Augment: %s"), title);
        } else {  // no free slot: the player picks one to leave behind (offerDiscard)
            pendingAugs_.push_back(name);
            snprintf(buf, sizeof buf, tl("  Augment: %s (no free slot)"), title);
        }
    }
    summary += buf;
}

bool Run::ownsUnique(const std::string& n) const {
    const data::ItemInfo* a = bps_->augment(n.c_str());
    return a && !a->stackable && player_->hasAugment(n.c_str());
}

int Run::collectScrap(int amount, std::string& note) {
    if (amount <= 0) return 0;
    stats.scrapCollected += amount;  // score: the base amount, before Recovery / Repair Arm (wiki "Score")
    // Percentages add up and the result is rounded down (FTL wiki). Recovery arms stack. Repair
    // Arm neither repairs nor takes its cut at full hull (wiki).
    auto percent = [&](const char* aug, float fallback) { return int(player_->augValue(aug, fallback) * 100.0f + 0.5f); };
    int pct = 100;
    for (const std::string& a : player_->augments())
        if (a == "SCRAP_COLLECTOR") pct += percent("SCRAP_COLLECTOR", 0.10f);
    const bool repair = player_->hasAugment("REPAIR_ARM") && player_->hull() < player_->hullMax();
    if (repair) pct -= percent("REPAIR_ARM", 0.15f);
    const int got = amount * pct / 100;
    scrap += got;
    if (repair) {
        const int before = player_->hull();
        player_->repairHull(kRepairArmHull);
        char buf[128];
        snprintf(buf, sizeof buf, tl("  Repair Arm: hull +%d"), player_->hull() - before);
        note += buf;
    }
    return got;
}

int Run::scoreOf(int scrap, int beacons, int ships, int difficulty) {
    // floor((s + 10 b + 20 k) x D), D = 1, 1.25, 1.5 (FTL wiki "Score"): exact in quarters.
    const int d = difficulty < kEasy ? kEasy : difficulty > kHard ? kHard : difficulty;
    const long long sum = (long long)scrap + 10LL * beacons + 20LL * ships;
    return int(sum * (4 + d) / 4);
}

void Run::crewJumped() {
    for (int i = 0; i < player_->crewCount(); ++i) {
        Crew& c = player_->crewMut(i);
        if (c.alive && c.trueOwner() == 0 && !c.traits.drone) ++c.jumps;
    }
}

void Run::updateCrewBest() {
    if (!player_) return;
    for (int i = 0; i < player_->crewCount(); ++i) {
        const Crew& c = player_->crew(i);
        if (c.trueOwner() != 0 || c.traits.drone || c.owner != 0) continue;  // own crew aboard (alive or just died)
        const int v[CrewBest::kCount] = {c.repairs, c.kills, c.evasions, c.jumps, c.masteries};
        for (int k = 0; k < CrewBest::kCount; ++k)
            if (v[k] > crewBest[k].value) crewBest[k] = CrewBest{c.name, c.race, c.female, v[k]};
    }
}

void Run::reward(const std::string& level0, const std::string& type, std::string& summary) {
    std::string level = level0;
    if (level == "RANDOM") {
        static const char* kL[] = {"LOW", "MED", "HIGH"};
        level = kL[rng_.below(3)];
    }
    // Auto-rewards (FTL wiki "Rewards"): T = this reward's tier.
    const int t = level == "HIGH" ? 2 : level == "MED" ? 1 : 0;
    int sc = 0, fu = 0, mi = 0, dr = 0;
    // Two different random resources out of fuel / missiles / drone parts, at tier `rt`.
    auto twoResources = [&](int rt) {
        const int skip = int(rng_.below(3));  // the one left out
        if (skip != 0) fu = resourceReward('f', rt);
        if (skip != 1) mi = resourceReward('m', rt);
        if (skip != 2) dr = resourceReward('d', rt);
    };
    // Bonus weapon / augment / drone (equal odds), percent chance. True if given.
    auto bonusItem = [&](uint32_t pct) {
        if (rng_.below(100) >= pct) return false;
        static const char kKinds[3] = {'w', 'a', 'd'};
        giveItem("RANDOM", kKinds[rng_.below(3)], summary);
        return true;
    };
    if (type == "standard") {  // T scrap + low resources + ~3% item
        sc = scrapReward(t);
        twoResources(0);
        bonusItem(3);
    } else if (type == "stuff") {  // T resources + low scrap (T scrap with the ~6% item)
        twoResources(t);
        sc = scrapReward(bonusItem(6) ? t : 0);
    } else if (type == "scrap_only") {
        sc = scrapReward(t);
    } else if (type == "fuel") {
        sc = scrapReward(t);
        fu = resourceReward('f', t);
    } else if (type == "fuel_only") {
        fu = resourceReward('f', t);
    } else if (type == "missiles") {
        sc = scrapReward(t);
        mi = resourceReward('m', t);
    } else if (type == "droneparts") {
        sc = scrapReward(t);
        dr = resourceReward('d', t);
    } else if (type == "weapon" || type == "drone" || type == "augment") {
        sc = scrapReward(t);
        giveItem("RANDOM", type == "weapon" ? 'w' : type == "drone" ? 'd' : 'a', summary);
    } else {
        sc = scrapReward(t);
    }
    std::string armNote;
    sc = collectScrap(sc, armNote);
    fuel += fu;
    player_->addMissiles(mi);
    player_->addDroneParts(dr);
    char buf[192];
    if (sc) { snprintf(buf, sizeof buf, tl("  {SCRAP}+%d"), sc); summary += buf; }
    if (fu) { snprintf(buf, sizeof buf, tl("  {FUEL}+%d"), fu); summary += buf; }
    if (mi) { snprintf(buf, sizeof buf, tl("  {MISSILES}+%d"), mi); summary += buf; }
    if (dr) { snprintf(buf, sizeof buf, tl("  {DRONES}+%d"), dr); summary += buf; }
    summary += armNote;
}

void Run::enterEvent(int idx) {
    phase_ = Phase::Event;
    ++dialogId;
    toast.clear();
    evSummary_.clear();
    choices_.clear();
    evIdx_ = idx;
    if (idx < 0) {
        evText_ = "Nothing happens.";
        choices_.push_back(plainChoice(uiText("continue", "Continue...").c_str()));
        return;
    }
    const data::EventDef& e = ev_->event(idx);
    evText_ = ev_->text(e.text, *text_, rng_);
    if (!e.unlockShip.empty()) questUnlocks.push_back(atoi(e.unlockShip.c_str()));
    std::string summary;
    char buf[192];
    // Amounts rolled when the choice leading here was offered (shown in its preview), else now.
    const std::vector<int> rolls = std::move(pendingRolls_);
    pendingRolls_.clear();
    std::vector<CrewHire> hires = std::move(pendingHires_);
    pendingHires_.clear();
    const bool preRolled = rolls.size() == e.items.size();
    std::string armNote;
    for (size_t k = 0; k < e.items.size(); ++k) {
        const data::ItemMod& m = e.items[k];
        // A cost larger than what you have only happens with steal="true": it takes what is there.
        int v = preRolled ? rolls[k] : rollItem(m);
        int before = 0, after = 0;  // the change actually made (a steal takes at most what you have)
        if (m.type == "fuel") {
            before = fuel;
            fuel = after = fuel + v < 0 ? 0 : fuel + v;
        } else if (m.type == "scrap") {
            before = scrap;
            if (v > 0) collectScrap(v, armNote);
            else scrap = scrap + v < 0 ? 0 : scrap + v;
            after = scrap;
        } else if (m.type == "missiles") {
            before = player_->missiles();
            player_->addMissiles(v);
            after = player_->missiles();
        } else if (m.type == "drones") {
            before = player_->droneParts();
            player_->addDroneParts(v);
            after = player_->droneParts();
        } else {
            continue;
        }
        if (after == before) continue;
        snprintf(buf, sizeof buf, "  %s%+d", m.type == "drones" ? "{DRONES}" : m.type == "fuel" ? "{FUEL}"
                                              : m.type == "scrap" ? "{SCRAP}" : "{MISSILES}", after - before);
        summary += buf;
    }
    summary += armNote;
    if (!e.rewardType.empty()) reward(e.rewardLevel, e.rewardType, summary);
    for (const data::EventDamage& d : e.damage) {
        if (d.amount > 0) player_->damageHull(d.amount);
        else if (d.amount < 0) player_->repairHull(-d.amount);
        if (d.amount != 0) {
            snprintf(buf, sizeof buf, tl("  Hull %+d"), -d.amount);
            summary += buf;
        }
        // system: random = a random system's room, room = a random room, else that system's room.
        // The system there takes the damage too, and fire / breach start in that same room.
        int room = -1;
        if (d.system == "random") room = player_->randomSystemRoom();
        else if (d.system == "room") room = player_->randomRoom();
        else if (!d.system.empty()) {
            if (const SystemState* s = player_->system(data::systemFromName(d.system.c_str()))) room = s->room;
        }
        if (room >= 0 && d.amount > 0) player_->damageSystemInRoom(room, d.amount);
        const int at = room >= 0 ? room : player_->randomRoom();
        bool fire = d.effect == "fire" || d.effect == "all", breach = d.effect == "breach" || d.effect == "all";
        if (d.effect == "random") (rng_.below(2) ? fire : breach) = true;
        if (fire) player_->startFire(at);
        if (breach) player_->breachRoom(at);
    }
    if (e.crewAmount > 0) {
        for (int i = 0; i < e.crewAmount; ++i) {
            // The crewman the preview showed (rolled when the dialog opened), else roll now.
            CrewHire h;
            if (i < int(hires.size())) {
                h = hires[size_t(i)];
            } else {
                std::string race = e.crewClass.empty() || e.crewClass == "random" || e.crewClass == "traitor"
                                       ? std::string(randomRace(rng_, advanced)) : e.crewClass.str();
                if (race == "ghost") race = "human";  // no ghost art in the game files (UNVERIFIED look)
                h = rollHire(race, e.crewSkills, e.crewSkill);
                if (!e.crewNameId.empty() && text_->has(e.crewNameId.c_str())) h.name = text_->get(e.crewNameId.c_str());
            }
            const int idx = hire(h);
            if (idx < 0) continue;
            const std::string& nm = player_->crew(idx).name;
            snprintf(buf, sizeof buf, tl("  New crew: %s"), nm.empty() ? h.race.c_str() : nm.c_str());
            summary += buf;
            shipChanged = true;
        }
    }
    if (e.crewAmount < 0) {
        // Only class="traitor" in the game: one of your crew turns on you (fight them aboard).
        for (int i = 0; i < -e.crewAmount; ++i) {
            if (e.crewClass == "traitor" ? player_->turnTraitor() : player_->killCrew("")) {
                summary += e.crewClass == "traitor" ? "  A crew member turned hostile!" : "  A crew member was lost";
                shipChanged = true;
            }
        }
    }
    if (e.removeCrew) {
        // With <clone>true</clone> a clone bay brings them back: the event's clone text is added.
        if (e.removeCrewClone && player_->system(data::SYS_CLONEBAY)) {
            const std::string t = ev_->text(e.removeCrewCloneText, *text_, rng_);
            if (!t.empty()) evText_ += "\n\n" + t;
        } else if (player_->killCrew(e.removeCrewClass) || (!e.removeCrewClass.empty() && player_->killCrew(""))) {
            summary += "  A crew member was lost";
            shipChanged = true;
        }
    }
    if (!e.removeItem.empty()) removeItem(e.removeItem, summary);
    if (!e.weapon.empty()) giveItem(e.weapon, 'w', summary);
    if (!e.drone.empty()) giveItem(e.drone, 'd', summary);
    if (!e.augment.empty()) giveItem(e.augment, 'a', summary);
    if (e.repair) {
        player_->repairAll();
        summary += "  Hull fully repaired";
    }
    if (e.upgradeAmount > 0 && !e.upgradeSystem.empty()) {
        // "reactor" is not a system: it raises the reactor's power bars (cap 25, as on the ship screen).
        int done = 0;
        if (e.upgradeSystem == "reactor") {
            for (int i = 0; i < e.upgradeAmount && player_->reactorBase() < 25; ++i, ++done) player_->upgradeReactor(1);
        } else {
            data::SystemId sid = data::systemFromName(e.upgradeSystem.c_str());
            for (int i = 0; i < e.upgradeAmount; ++i) done += player_->upgradeSystem(sid) ? 1 : 0;
        }
        if (done > 0) {
            std::string nm = e.upgradeSystem;
            nm[0] = char(toupper(nm[0]));
            snprintf(buf, sizeof buf, "  %s +%d", nm.c_str(), done);
            summary += buf;
            shipChanged = true;  // power bars / HUD relayout
        }
    }
    if (e.boardersMax > 0) {
        int nb = rng_.range(e.boardersMin, e.boardersMax);
        for (int i = 0; i < nb; ++i) {
            Crew c;
            c.race = e.boardersClass.empty() || e.boardersClass == "random" ? std::string(randomRace(rng_, advanced)) : e.boardersClass.str();
            if (c.race == "ghost") c.race = "human";  // no ghost art in the game files
            c.traits = raceTraits(c.race);
            c.hp = c.traits.maxHp;
            c.owner = 1;
            c.uid = 500000 + int(rng_.below(100000));
            player_->addCrew(c, player_->randomSystemRoom());
        }
        if (nb) {
            snprintf(buf, sizeof buf, tl("  %d intruders boarded!"), nb);
            summary += buf;
        }
    }
    for (const data::EventStatus& st : e.status) {  // system power limits at this beacon
        if (st.target == "enemy") {  // applied when the enemy ship loads (applyEnemyStatus)
            enemyStatus_.push_back(st);
            continue;
        }
        if (st.target != "player") continue;
        int cap = applyStatus(*player_, st);
        if (cap >= 0) {
            snprintf(buf, sizeof buf, tl("  %s limited to %d"), st.system.c_str(), cap);
            summary += buf;
        }
    }
    if (e.modifyPursuit) fleetX_ += kFleetStep * float(e.modifyPursuit);
    if (!e.environment.empty() && cur_ >= 0) {
        beacons_[size_t(cur_)].env = e.environment;
        beacons_[size_t(cur_)].envTarget = e.envTarget;
        if (e.environment == "nebula") beacons_[size_t(cur_)].nebula = true;
    }
    // (A <distressBeacon/> in an event used to mark the beacon we are standing on; a visited beacon
    // no longer shows the distress marker, so nothing is set here.)
    if (e.revealMap && !mapRevealed_) {
        mapRevealed_ = true;
        summary += "  Sector map revealed";
    }
    // <secretSector/>: after this dialog the ship jumps straight to the hidden Crystal sector,
    // which counts as the next sector (not from sector 7 on: the Last Stand comes next). UNVERIFIED.
    if (e.secretSector && sector < 7 && ev_->sector(kSecretSector)) {
        pendingSecret_ = true;
        summary += "  Course set for a hidden sector";
    }
    if (e.store) {
        pendingStore_ = true;
        if (cur_ >= 0) beacons_[size_t(cur_)].store = true;
    }
    if (!e.quest.empty()) {  // place the quest event at a random unvisited beacon
        const int b = questBeacon();
        const int q = ev_->resolve(ev_->find(e.quest.c_str()), rng_);
        if (q >= 0 && b >= 0) {
            beacons_[size_t(b)].event = q;
            beacons_[size_t(b)].quest = true;
            summary += "  Quest marked on the map";
        } else if (q >= 0 && sector < 7) {
            // No room: it carries over to the next sector (FTL wiki, "Quests"). From sector 7 on
            // the next sector is the Last Stand, so the quest is lost. UNVERIFIED.
            pendingQuests_.push_back(q);
            summary += "  Quest: will appear in the next sector";
        }
    }
    if (e.hasShip) {
        if (!e.shipLoad.empty()) setupEncounter(e.shipLoad, e.shipHostile);
        else hostile_ = e.shipHostile;
    }
    if (!summary.empty()) evSummary_ = summary.substr(2);
    // Choices with a max_group come after the others (as in the original); of each group only
    // the first one whose requirement is met is offered.
    std::vector<int> order, groups;
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < int(e.choices.size()); ++i)
            if ((e.choices[size_t(i)].maxGroup >= 0) == (pass == 1)) order.push_back(i);
    for (int i : order) {
        const data::ChoiceDef& c = e.choices[size_t(i)];
        if (!reqMet(c)) continue;
        if (c.maxGroup >= 0) {
            bool seen = false;
            for (int g : groups) seen |= g == c.maxGroup;
            if (seen) continue;
            groups.push_back(c.maxGroup);
        }
        ChoiceView v;
        v.text = ev_->text(c.text, *text_, rng_);
        if (v.text.empty()) v.text = uiText("continue", "Continue...");
        v.choice = i;
        v.blue = !c.req.empty() && c.blue;
        // Fix the outcome now: the list pick and its resource amounts.
        data::EventRef r = c.event;
        if (r.kind == data::EventRef::Named) r = ev_->find(r.name.c_str());
        if (r.kind == data::EventRef::List) v.next = ev_->resolve(r, rng_);
        const int out = r.kind == data::EventRef::Event ? r.index : v.next;
        if (out >= 0)
            for (const data::ItemMod& m : ev_->event(out).items) v.rolls.push_back(rollItem(m));
        if (out >= 0) {
            const data::EventDef& oe = ev_->event(out);
            for (int k = 0; k < oe.crewAmount && k < 8; ++k) {
                std::string race = oe.crewClass.empty() || oe.crewClass == "random" || oe.crewClass == "traitor"
                                       ? std::string(randomRace(rng_, advanced)) : oe.crewClass.str();
                if (race == "ghost") race = "human";  // no ghost art in the game files (UNVERIFIED look)
                v.hires.push_back(rollHire(race, oe.crewSkills, oe.crewSkill));
                if (!oe.crewNameId.empty() && text_->has(oe.crewNameId.c_str()))
                    v.hires.back().name = text_->get(oe.crewNameId.c_str());
            }
        }
        previewChoice(c, v);
        choices_.push_back(v);
    }
    if (choices_.empty()) choices_.push_back(plainChoice(uiText("continue", "Continue...").c_str()));
}

int Run::applyStatus(Ship& ship, const data::EventStatus& st) {
    data::SystemId sid = data::systemFromName(st.system.c_str());
    const SystemState* s = ship.system(sid);
    if (!s) return -1;
    if (st.type == "clear") {
        ship.setPowerLimit(sid, -1);
        return -1;
    }
    int cap = -1;
    if (st.type == "limit") cap = st.amount;
    else if (st.type == "divide") cap = st.amount > 0 ? s->capacity / st.amount : s->capacity;
    else if (st.type == "loss") cap = s->capacity - st.amount;
    else return -1;
    if (cap < 0) cap = 0;
    ship.setPowerLimit(sid, cap);
    return cap;
}

void Run::applyEnemyStatus(Ship& enemy) const {
    for (const data::EventStatus& st : enemyStatus_) {
        int cap = applyStatus(enemy, st);
        if (cap >= 0) plat::log("run: enemy %s limited to %d", st.system.c_str(), cap);
    }
    if (bossFight_) {
        enemy.setAiTakeover(true);                         // crew dead: AI flies it (BOSS_AUTOMATED)
        if (bossPhase_ == 3) enemy.setSuperShield(12, 12);  // Zoltan shield, 12 points (FTL wiki)
        // Wiki: every gun is level 3 in stages 1-2 and 4 in stage 3 (the blueprints say 4 for the
        // laser / missile guns in all stages; its charge-time table matches level 3).
        else enemy.capArtillery(3);
        if (bossCrew_ <= 0) enemy.setAutomated(true);
    }
}

// What a choice's (already fixed) outcome costs / gives, shown like the original only for
// choices that are not hidden="true". Whether shown or not, a choice whose outcome costs more
// than you have is disabled, unless the outcome steals (steal="true" takes what is there).
void Run::previewChoice(const data::ChoiceDef& c, ChoiceView& v) const {
    data::EventRef r = c.event;
    if (r.kind == data::EventRef::Named) r = ev_->find(r.name.c_str());
    const int idx = r.kind == data::EventRef::Event ? r.index : v.next;
    const bool reveal = !c.hidden;
    if (idx < 0) return;
    const data::EventDef& e = ev_->event(idx);
    std::string p;
    char buf[128];
    auto add = [&](const char* s) {
        if (!p.empty()) p += ", ";
        p += tl(s);  // our own labels (Weapon, Store, Fight, ...) in the player's language
    };
    for (size_t k = 0; k < e.items.size(); ++k) {
        const data::ItemMod& m = e.items[k];
        const char* nm = m.type == "fuel" ? "Fuel" : m.type == "scrap" ? "Scrap" : m.type == "missiles" ? "Missiles"
                       : m.type == "drones" ? "Drone parts" : nullptr;
        const char* tok = m.type == "fuel" ? "{FUEL}" : m.type == "scrap" ? "{SCRAP}" : m.type == "missiles" ? "{MISSILES}"
                        : "{DRONES}";
        if (!nm) continue;
        const int amount = k < v.rolls.size() ? v.rolls[k] : m.min;  // fixed when the dialog opened
        if (amount == 0) continue;
        snprintf(buf, sizeof buf, "%s%+d", tok, amount);
        add(buf);
        if (amount < 0 && !e.itemsSteal) {  // can't pay what you don't have
            int have = m.type == "fuel" ? fuel : m.type == "scrap" ? scrap : m.type == "missiles" ? player_->missiles()
                                                                                                   : player_->droneParts();
            if (have < -amount && !v.disabled) {
                v.disabled = true;
                snprintf(buf, sizeof buf, tl("Not enough %s (need %d)"), tl(nm), -amount);
                v.why = buf;
            }
        }
    }
    for (const data::EventDamage& d : e.damage)
        if (d.amount != 0) {
            snprintf(buf, sizeof buf, tl("Hull %+d"), -d.amount);
            add(buf);
        }
    if (e.crewAmount > 0 && v.hires.empty()) {
        snprintf(buf, sizeof buf, tl("+%d crew"), e.crewAmount);
        add(buf);
    }
    v.showHires = reveal && !v.hires.empty();
    if (e.removeCrew || e.crewAmount < 0) add("Lose a crew member");
    if (!e.weapon.empty()) add("Weapon");
    if (!e.drone.empty()) add("Drone");
    if (!e.augment.empty()) add("Augment");
    if (!e.rewardType.empty()) add(e.rewardType == "scrap_only" ? "{SCRAP}" : e.rewardType == "fuel_only" ? "{FUEL}" : "Reward");
    if (e.repair) add("Full repair");
    if (e.upgradeAmount > 0 && !e.upgradeSystem.empty()) {
        // Only what can actually be applied (system installed, below its cap; reactor cap 25).
        int can = 0;
        if (e.upgradeSystem == "reactor") {
            can = 25 - player_->reactorBase();
        } else {
            const data::SystemId sid = data::systemFromName(e.upgradeSystem.c_str());
            if (const SystemState* s = player_->system(sid)) can = player_->systemMax(sid) - s->capacity;
        }
        if (can > e.upgradeAmount) can = e.upgradeAmount;
        if (can > 0) {
            std::string u = e.upgradeSystem;
            u[0] = char(toupper(u[0]));
            snprintf(buf, sizeof buf, "%s +%d", tl(u.c_str()), can);
            add(buf);
        }
    }
    if (!e.removeItem.empty()) add((tl("Lose ") + itemTitle(e.removeItem)).c_str());
    if (e.store) add("Store");
    if (e.hasShip && e.shipHostile) add("Fight");
    if (reveal) v.preview = p;
}

void Run::choose(int i) {
    if (phase_ != Phase::Event || i < 0 || i >= int(choices_.size())) return;
    if (choices_[size_t(i)].disabled) {
        toast = choices_[size_t(i)].why;
        return;
    }
    if (discarding_) {
        discard(i);
        return;
    }
    int ci = choices_[size_t(i)].choice;
    if (choices_[size_t(i)].blue) ++stats.blueChoices;
    if (ci < 0 || evIdx_ < 0) {
        endDialog();
        return;
    }
    const data::ChoiceDef& c = ev_->event(evIdx_).choices[size_t(ci)];
    if (c.event.kind == data::EventRef::None) {
        endDialog();
        return;
    }
    const int pre = choices_[size_t(i)].next;
    int next = pre != -2 ? pre : ev_->resolve(c.event, rng_);
    if (next < 0) {
        endDialog();
        return;
    }
    const data::EventDef& ne = ev_->event(next);
    pendingRolls_ = choices_[size_t(i)].rolls;  // the amounts the preview promised
    pendingHires_ = choices_[size_t(i)].hires;
    enterEvent(next);
    // A follow-up with nothing to read (e.g. "<event/>" = decline, or one that only sets a
    // status / pursuit / quest) has had its effects applied: close the dialog.
    if (ne.text.empty() && ne.choices.empty() && !ne.hasShip && !ne.store && evSummary_.empty() && evText_.empty())
        endDialog();
}

bool Run::offerDiscard() {
    // A slot may have freed up since (an event took an augment away).
    while (!pendingAugs_.empty() && player_->augments().size() < 3) {
        player_->augments().push_back(pendingAugs_.front());
        pendingAugs_.erase(pendingAugs_.begin());
    }
    if (pendingAugs_.empty()) return false;
    const std::string title = itemTitle(pendingAugs_.front());
    discarding_ = true;
    phase_ = Phase::Event;
    ++dialogId;
    evIdx_ = -1;
    evSummary_.clear();
    // Our own text.
    {
        char b[512];
        snprintf(b, sizeof b, tl("All augmentation slots are full. Choose one augmentation to leave behind to make room "
                                 "for %s, or leave the new one. Nothing is paid for it."), title.c_str());
        evText_ = b;
    }
    // The new one first: pressing through never costs an installed augment.
    char d[192];
    snprintf(d, sizeof d, tl("Discard %s (new)"), title.c_str());
    choices_.push_back(plainChoice(d));
    for (const std::string& a : player_->augments()) {
        snprintf(d, sizeof d, tl("Discard %s"), itemTitle(a).c_str());
        choices_.push_back(plainChoice(d));
    }
    return true;
}

void Run::discard(int i) {
    if (i > 0) {
        removeAugment(i - 1);
        player_->augments().push_back(pendingAugs_.front());
    }
    pendingAugs_.erase(pendingAugs_.begin());
    discarding_ = false;
    endDialog();  // the next one, else what the closed dialog led to
}

void Run::removeAugment(int i) {
    std::vector<std::string>& aug = player_->augments();
    aug.erase(aug.begin() + i);
    // The Zoltan shield is ship state set up by init(), so it has to be dropped with the augment.
    if (!player_->hasAugment("ENERGY_SHIELD")) player_->setSuperShield(0, 0);
}

void Run::endDialog() {
    choices_.clear();
    if (offerDiscard()) return;
    if (inCombatDialog_) {
        inCombatDialog_ = false;
        if (!hostile_ || (!encounter_ && !bossFight_)) {  // surrender accepted / peace
            encounter_ = nullptr;
            phase_ = Phase::Map;
            player_->setFtlCharge(1.0f);
            toast = "The enemy ship stands down.";
        } else {
            phase_ = Phase::Combat;
        }
        return;
    }
    if ((encounter_ || bossFight_) && hostile_) {
        phase_ = Phase::Combat;
        combatLoaded_ = false;
        combatTime_ = 0;
        player_->setFtlCharge(0.0f);
        return;
    }
    encounter_ = nullptr;
    player_->setFtlCharge(1.0f);
    if (pendingSecret_) {
        pendingSecret_ = pendingStore_ = false;
        ++sector;
        player_->clearPowerLimits();
        enemyStatus_.clear();
        genSector(kSecretSector);
        ++stats.beaconsExplored;
        crewJumped();
        snapshot(Pending::SectorStart);
        enterSectorStart();
        return;
    }
    if (pendingStore_) {
        pendingStore_ = false;
        phase_ = Phase::Map;
        openStore();
        return;
    }
    phase_ = Phase::Map;
}

bool Run::canOpenStore() const {
    return phase_ == Phase::Map && cur_ >= 0 && beacons_[size_t(cur_)].store && !overtaken(cur_);
}

void Run::openStore() {
    if (!canOpenStore()) return;
    Beacon& b = beacons_[size_t(cur_)];
    if (b.stock.empty()) {
        genStore();
        b.stock = store_;
    } else {
        store_ = b.stock;
    }
    phase_ = Phase::Store;
}

void Run::winRun() {
    won_ = true;
    falling_ = false;
    bossPhase_ = 4;
    flagship_ = flagNext_ = -1;
    phase_ = Phase::GameOver;
    ++dialogId;
    evSummary_.clear();
    choices_.clear();
    inCombatDialog_ = false;
    pendingAugs_.clear();
    discarding_ = false;
    evText_ = uiText("gameover_win", "You have defeated the Rebel Flagship!");
}

void Run::crewDied() {
    if (!player_ || phase_ == Phase::GameOver) return;
    phase_ = Phase::GameOver;
    ++dialogId;
    evSummary_.clear();
    choices_.clear();
    inCombatDialog_ = false;
    pendingAugs_.clear();
    discarding_ = false;
    evText_ = uiText("gameover_crew", "All crewmembers have died.");
}

void Run::shipDestroyed() {
    if (!player_ || phase_ == Phase::GameOver) return;
    phase_ = Phase::GameOver;
    ++dialogId;
    evSummary_.clear();
    choices_.clear();
    inCombatDialog_ = false;
    pendingAugs_.clear();
    discarding_ = false;
    won_ = falling_ = false;
    evText_ = uiText("gameover_blowup", "Your ship was destroyed.");
}

bool Run::tickCombat(float dt, Battle& battle, Ship& enemy) {
    if (phase_ != Phase::Combat) return false;
    combatTime_ += dt;
    using R = Battle::Result;
    R r = battle.result();
    falling_ = bossFight_ && bossPhase_ >= 3 && r == R::EnemyDestroyed;
    if (r == R::None) outcomeDelay_ = 0;  // left over from a fight fled during its explosion
    const float delay = bossFight_ && r == R::EnemyDestroyed ? kFlagshipOutcomeDelay : kOutcomeDelay;
    if (r != R::None && outcomeDelay_ < delay) {  // let the explosion play
        outcomeDelay_ += dt;
        return false;
    }
    outcomeDelay_ = 0;
    if (r != R::None) {
        evSummary_.clear();
        ++dialogId;
    }
    if (r == R::PlayerDestroyed || r == R::PlayerCrewDead) {
        phase_ = Phase::GameOver;
        evText_ = r == R::PlayerDestroyed ? uiText("gameover_blowup", "Your ship was destroyed.")
                                           : uiText("gameover_crew", "All crewmembers have died.");
        return true;
    }
    if (bossFight_) {
        if (r == R::None) {
            bossCrewNow_ = enemy.nativeCount();
            if (enemy.automated() && !bossAuto_) {  // crew dead: its AI takes over (Battle)
                bossAuto_ = true;
                inCombatDialog_ = true;
                enterEvent(ev_->resolve(ev_->find("BOSS_AUTOMATED"), rng_));
            }
            return false;
        }
        bossBeaten(enemy);
        return true;
    }
    if (r == R::EnemyDestroyed || r == R::EnemyCrewDead) {
        ++stats.shipsDefeated;  // score (the flagship's phases are handled above and do not count)
        const data::ShipEventDef* enc = encounter_;
        encounter_ = nullptr;
        hostile_ = false;
        int idx = -1;
        if (enc) idx = ev_->resolve(r == R::EnemyDestroyed ? enc->destroyed : enc->deadCrew, rng_);
        if (idx >= 0) {
            enterEvent(idx);
        } else {
            phase_ = Phase::Event;
            evIdx_ = -1;
            evText_ = r == R::EnemyDestroyed ? "The enemy ship explodes. You salvage what you can."
                                             : "The enemy crew is dead. You strip their ship for parts.";
            std::string summary;
            reward(r == R::EnemyDestroyed ? "MED" : "HIGH", "standard", summary);
            if (!summary.empty()) evSummary_ = summary.substr(2);
            choices_.clear();
            choices_.push_back(plainChoice(uiText("continue", "Continue...").c_str()));
        }
        player_->setFtlCharge(1.0f);
        return true;
    }
    if (!encounter_) return false;
    // Escape: once the hull is down to the rolled threshold the enemy charges its FTL drive, in
    // <escape timer> seconds when given (e.g. Mantis ships, timer="5"), else at its engines' rate.
    // The timer is a charge time, not a delay from the start of the fight (docs/mechanics/events.md).
    if (escapeAt_ >= 0 && !escaping_ && enemy.hull() <= escapeAt_) {
        escaping_ = true;
        enemy.setFtlCharge(0.0f);
        enemy.setFtlChargeTime(encounter_->escapeTimer > 0 ? encounter_->escapeTimer : 0.0f);
        // The ship's <escape load="..."> event (e.g. PIRATE_ESCAPE: "...powering up its FTL. It's
        // trying to escape!") as a dialog over the paused fight, like a surrender offer.
        int idx = ev_->resolve(encounter_->escape, rng_);
        plat::log("run: enemy charging FTL to escape (hull %d, event %d)", enemy.hull(), idx);
        if (idx >= 0) {
            inCombatDialog_ = true;
            enterEvent(idx);
            return false;
        }
        toast = "The enemy ship is trying to escape!";
    }
    if (escaping_ && enemy.ftlReady()) {
        int idx = ev_->resolve(encounter_->gotaway, rng_);
        encounter_ = nullptr;
        hostile_ = false;
        if (idx >= 0) enterEvent(idx);
        else {
            phase_ = Phase::Event;
            evIdx_ = -1;
            evText_ = "The enemy ship jumped away.";
            choices_.clear();
            choices_.push_back(plainChoice(uiText("continue", "Continue...").c_str()));
        }
        player_->setFtlCharge(1.0f);
        return true;
    }
    if (surrenderAt_ >= 0 && !surrenderOffered_ && enemy.hull() <= surrenderAt_) {
        surrenderOffered_ = true;
        int idx = ev_->resolve(encounter_->surrender, rng_);
        if (idx >= 0) {
            inCombatDialog_ = true;
            enterEvent(idx);
            return false;  // dialog over a paused fight
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Store

namespace {

// Medbay and clone bay share a room: installing one replaces the other.
data::SystemId counterpart(data::SystemId id) {
    if (id == data::SYS_MEDBAY) return data::SYS_CLONEBAY;
    if (id == data::SYS_CLONEBAY) return data::SYS_MEDBAY;
    return data::SYS_NONE;
}

}  // namespace

CrewHire Run::rollHire(const std::string& race, int allSkills, const int* fixed) {
    CrewHire h;
    h.race = race;
    const bool fem = rng_.below(2) != 0;
    h.female = fem && race == "human";
    if (const data::NameDb* n = data::NameDb::global()) h.name = n->pick(rng_, fem);
    bool set = allSkills > 0;
    for (int k = 0; k < SK_COUNT; ++k) {
        h.skill[k] = allSkills > 2 ? 2 : allSkills;
        if (fixed && fixed[k] >= 0) {
            h.skill[k] = fixed[k] > 2 ? 2 : fixed[k];
            set = true;
        }
    }
    if (set) return h;
    // Random training (FTL wiki "Skills": hires may come trained in one or two skills at level 1
    // or 2, more often near the end). Rates UNVERIFIED: trained with 8 % x sector, two skills 35 %,
    // each trained skill at level 2 with sector / 16.
    const int sec = sector < 1 ? 1 : sector > 8 ? 8 : sector;
    if (int(rng_.below(100)) >= 8 * sec) return h;
    const int n = rng_.below(100) < 35 ? 2 : 1;
    for (int i = 0; i < n; ++i) {
        int k = int(rng_.below(SK_COUNT));
        if (h.skill[k]) k = (k + 1 + int(rng_.below(SK_COUNT - 1))) % SK_COUNT;
        h.skill[k] = int(rng_.below(16)) < sec ? 2 : 1;
    }
    return h;
}

int Run::hire(const CrewHire& h) {
    const int idx = player_->addCrewMember(h.race);
    if (idx < 0) return -1;
    Crew& c = player_->crewMut(idx);
    if (!h.name.empty()) c.name = h.name;
    c.female = h.female;
    for (int k = 0; k < SK_COUNT; ++k) c.skillXp[k] = skillStep(c.race, k) * h.skill[k];
    ++stats.crewHired;
    shipChanged = true;
    return idx;
}

namespace {

bool subsystem(data::SystemId id) {
    return id == data::SYS_PILOT || id == data::SYS_SENSORS || id == data::SYS_DOORS || id == data::SYS_BATTERY;
}
constexpr int kMainSystemLimit = 8;  // FTL wiki "Systems": at most 8 main systems (UNVERIFIED, docs/mechanics/store.md)
// Drones that can come with a bought Drone Control (FTL wiki "Stores": System Repair 75, Combat I /
// Defense I 85 scrap = 60 + half the drone's cost). Odds UNVERIFIED: uniform.
const char* const kDroneControlBonus[] = {"REPAIR", "COMBAT_1", "DEFENSE_1"};

}  // namespace

// Store generation (docs/mechanics/store.md; FTL wiki "Stores", Mike Hopley's store statistics).
void Run::genStore() {
    store_.clear();
    auto add = [&](StoreItem::Kind k, const std::string& name, const std::string& label, int price, int slot,
                   int count) -> StoreItem& {
        StoreItem it;
        it.kind = k;
        it.name = name;
        it.label = label;
        it.price = price;
        it.slot = slot;
        it.count = count;
        store_.push_back(it);
        return store_.back();
    };
    // Resources: limited stock, one unit per purchase.
    add(StoreItem::Fuel, "fuel", "Fuel", 3, -1, 3 + int(rng_.below(5)));           // 3-7
    add(StoreItem::Missiles, "missiles", "Missiles", 6, -1, 2 + int(rng_.below(5)));  // 2-6
    add(StoreItem::DroneParts, "drones", "Drone parts", 8, -1, 2 + int(rng_.below(3)));  // 2-4
    // Hull repair: unlimited, 2 / 3 / 4 scrap per point in sectors 1-3 / 4-6 / 7-8.
    const int sec = sector < 1 ? 1 : sector > 8 ? 8 : sector;
    const int per = 2 + (sec - 1) / 3;
    add(StoreItem::Repair, "repair", "Repair 1 hull", per, -1, 1);
    add(StoreItem::RepairAll, "repair_all", "Repair entire hull", per, -1, 1);

    auto title = [&](data::SystemId id) -> std::string {
        const data::ItemInfo* info = bps_->systemInfo(data::systemName(id));
        if (info && !info->titleId.empty()) return text_->get(info->titleId.c_str());
        return data::systemName(id);
    };
    // Systems the ship could install (a room for it in the blueprint, not installed).
    std::vector<const data::ShipSystemDef*> sysCand;
    int installed = 0;
    for (int id = 0; id < data::SYS_COUNT; ++id) installed += player_->system(data::SystemId(id)) != nullptr;
    if (const data::ShipBlueprint* sb = player_->blueprint()) {
        for (const data::ShipSystemDef& d : sb->systems) {
            if (!canInstall(d)) continue;
            bool dup = false;
            for (const data::ShipSystemDef* c : sysCand) dup |= c->id == d.id;
            const data::ItemInfo* si = bps_->systemInfo(data::systemName(d.id));
            if (!dup && si && si->cost > 0) sysCand.push_back(&d);
        }
    }

    // Sections: 2 (35 %), 3 (28 %) or 4 (37 %), distinct categories. With fewer than 11 systems the
    // first is Systems half of the time, the rest are drawn uniformly (UNVERIFIED model).
    std::vector<StoreItem::Kind> cats;
    if (!forceStoreSlots.empty()) {
        for (int k : forceStoreSlots)
            if (cats.size() < 4) cats.push_back(StoreItem::Kind(k));
    } else {
        const uint32_t r = rng_.below(100);
        const size_t n = r < 35 ? 2 : r < 63 ? 3 : 4;
        std::vector<StoreItem::Kind> pool;
        if (!bps_->lootWeapons().empty()) pool.push_back(StoreItem::Weapon);
        if (!bps_->lootDrones().empty()) pool.push_back(StoreItem::Drone);
        if (!bps_->lootAugments().empty()) pool.push_back(StoreItem::Augment);
        pool.push_back(StoreItem::Crew);
        if (!sysCand.empty()) {
            if (installed < 11 && rng_.below(2)) cats.push_back(StoreItem::System);
            else pool.push_back(StoreItem::System);
        }
        while (cats.size() < n && !pool.empty()) {
            const size_t i = rng_.below(uint32_t(pool.size()));
            cats.push_back(pool[i]);
            pool.erase(pool.begin() + long(i));
        }
    }
    bool sellsDrones = false;
    for (StoreItem::Kind k : cats) sellsDrones |= k == StoreItem::Drone;

    // Rarity weighting as for rewards: rarity 1 always passes, 5 one time in two (0 = never sold).
    auto weighted = [&](int rarity) { return rarity > 0 && rng_.below(6) >= uint32_t(rarity - 1); };
    auto has = [&](const std::string& name) {
        for (const StoreItem& s : store_) if (s.name == name) return true;
        return false;
    };
    int slot = 0;
    for (StoreItem::Kind cat : cats) {
        const size_t before = store_.size();
        switch (cat) {
            case StoreItem::Weapon:
                for (int k = 0, tries = 0; k < 3 && tries < 200; ++tries) {
                    const auto& l = bps_->lootWeapons();
                    if (l.empty()) break;
                    const data::WeaponBlueprint* w = l[rng_.below(uint32_t(l.size()))];
                    if (!weighted(w->rarity) || has(w->name)) continue;
                    add(StoreItem::Weapon, w->name, itemTitle(w->name), w->cost, slot, 1);
                    ++k;
                }
                break;
            case StoreItem::Drone:
                for (int k = 0, tries = 0; k < 3 && tries < 200; ++tries) {
                    const auto& l = bps_->lootDrones();
                    if (l.empty()) break;
                    const data::DroneBlueprint* d = l[rng_.below(uint32_t(l.size()))];
                    if (!weighted(d->rarity) || has(d->name)) continue;
                    add(StoreItem::Drone, d->name, itemTitle(d->name), d->cost, slot, 1);
                    ++k;
                }
                break;
            case StoreItem::Augment:
                for (int k = 0, tries = 0; k < 3 && tries < 200; ++tries) {
                    const auto& l = bps_->lootAugments();
                    if (l.empty()) break;
                    const data::ItemInfo* a = l[rng_.below(uint32_t(l.size()))];
                    if (!weighted(a->rarity) || has(a->name)) continue;
                    add(StoreItem::Augment, a->name, itemTitle(a->name), a->cost, slot, 1);
                    ++k;
                }
                break;
            case StoreItem::Crew:
                for (int k = 0; k < 3; ++k) {  // races may repeat
                    const char* race = randomRace(rng_, advanced);
                    const data::ItemInfo* ci = bps_->crew(race);
                    StoreItem& it = add(StoreItem::Crew, race, itemTitle(race), ci && ci->cost > 0 ? ci->cost : 45, slot, 1);
                    it.hire = rollHire(race);
                }
                break;
            case StoreItem::System: {
                // Up to 3: Shields if missing, a medical system if there is none, Drone Control when the
                // store sells drones; the rest at random.
                std::vector<const data::ShipSystemDef*> pick, rest = sysCand;
                auto take = [&](size_t i) {
                    pick.push_back(rest[i]);
                    rest.erase(rest.begin() + long(i));
                };
                auto takeId = [&](data::SystemId id) {
                    for (size_t i = 0; i < rest.size(); ++i)
                        if (rest[i]->id == id) {
                            take(i);
                            return true;
                        }
                    return false;
                };
                takeId(data::SYS_SHIELDS);
                if (!player_->system(data::SYS_MEDBAY) && !player_->system(data::SYS_CLONEBAY)) {
                    const data::SystemId a = rng_.below(2) ? data::SYS_CLONEBAY : data::SYS_MEDBAY;
                    if (!takeId(a)) takeId(counterpart(a));
                }
                if (sellsDrones) takeId(data::SYS_DRONES);
                while (pick.size() < 3 && !rest.empty()) take(rng_.below(uint32_t(rest.size())));
                if (pick.size() > 3) pick.resize(3);
                for (const data::ShipSystemDef* d : pick) {
                    std::string label = tl("System: ") + title(d->id);
                    const data::SystemId old = counterpart(d->id);
                    if (old != data::SYS_NONE && player_->system(old)) label += tl(" (replaces ") + title(old) + ")";
                    const data::ItemInfo* si = bps_->systemInfo(data::systemName(d->id));
                    StoreItem& it = add(StoreItem::System, si->name, label, si->cost, slot, 1);
                    if (d->id == data::SYS_DRONES) {
                        std::vector<const data::DroneBlueprint*> bonus;
                        for (const char* n : kDroneControlBonus)
                            if (const data::DroneBlueprint* db = bps_->drone(n)) bonus.push_back(db);
                        if (!bonus.empty()) {
                            const data::DroneBlueprint* db = bonus[rng_.below(uint32_t(bonus.size()))];
                            it.bonus = db->name;
                            it.price += db->cost / 2;
                        }
                    }
                }
                break;
            }
            default: break;
        }
        if (store_.size() > before) ++slot;  // an empty category (no loot data) takes no section
    }
}

int Run::storeSlots() const {
    int n = 0;
    for (const StoreItem& it : store_) n = it.slot + 1 > n ? it.slot + 1 : n;
    return n;
}

int Run::repairAllPrice() const {
    if (!player_) return 0;
    for (const StoreItem& it : store_)
        if (it.kind == StoreItem::RepairAll) return it.price * (player_->hullMax() - player_->hull());
    return 0;
}

std::string Run::systemBlocked(const StoreItem& it) const {
    if (it.kind != StoreItem::System || !player_) return std::string();
    const data::SystemId id = data::systemFromName(it.name.c_str());
    if (player_->system(id)) return "Already installed";
    const data::ShipBlueprint* sb = player_->blueprint();
    const data::ShipSystemDef* d = sb ? sb->system(id) : nullptr;
    if (!d || !canInstall(*d) || !player_->layout().room(d->room)) return "No room";
    if (!subsystem(id) && !player_->system(counterpart(id))) {
        int main = 0;
        for (int k = 0; k < data::SYS_COUNT; ++k)
            if (!subsystem(data::SystemId(k)) && player_->system(data::SystemId(k))) ++main;
        if (main >= kMainSystemLimit) return "System limit";
    }
    return std::string();
}

// A system can be bought when the ship has a room for it, it isn't installed, and no other
// system sits in that room, except the medbay / clone bay it replaces.
bool Run::canInstall(const data::ShipSystemDef& d) const {
    if (d.id == data::SYS_NONE || d.id == data::SYS_ARTILLERY || player_->system(d.id)) return false;
    if (!advanced && data::Blueprints::advancedSystem(d.id)) return false;  // AE systems: not sold
    const SystemState* other = player_->systemInRoom(d.room);
    return !other || other->id == counterpart(d.id);
}

bool Run::buy(int i) {
    if (phase_ != Phase::Store || i < 0 || i >= int(store_.size())) return false;
    StoreItem& it = store_[size_t(i)];
    if (it.soldOut) return false;
    if (scrap < it.price) {
        toast = "Not enough scrap.";
        return false;
    }
    bool ok = true;
    int cost = it.price;
    auto takeOne = [&]() {  // limited resource stock
        if (--it.count <= 0) {
            it.count = 0;
            it.soldOut = true;
        }
    };
    switch (it.kind) {
        case StoreItem::Fuel: ++fuel; takeOne(); break;
        case StoreItem::Missiles: player_->addMissiles(1); takeOne(); break;
        case StoreItem::DroneParts: player_->addDroneParts(1); takeOne(); break;
        case StoreItem::Repair:
        case StoreItem::RepairAll: {
            const int missing = player_->hullMax() - player_->hull();
            if (missing <= 0) {
                toast = "Hull is already at full strength.";
                ok = false;
                break;
            }
            // FIX ALL with too little scrap repairs what it can pay for (UNVERIFIED).
            int n = it.kind == StoreItem::Repair ? 1 : missing;
            if (it.price > 0 && n * it.price > scrap) n = scrap / it.price;
            player_->repairHull(n);
            cost = n * it.price;
            break;
        }
        case StoreItem::Weapon: {
            const data::WeaponBlueprint* w = bps_->weapon(it.name.c_str());
            if (!w) ok = false;
            else if (player_->addWeapon(w)) shipChanged = true;
            else if (!cargoFull()) cargo.push_back(it.name);
            else {  // no slot and no cargo room: purchase refused (game text max_weapons)
                toast = "Cargo is full.";
                ok = false;
            }
            it.soldOut = ok;
            break;
        }
        case StoreItem::Drone: {
            const data::DroneBlueprint* d = bps_->drone(it.name.c_str());
            if (!d) ok = false;
            else if (player_->addDrone(d)) shipChanged = true;
            else if (!cargoFull()) cargo.push_back(it.name);
            else {  // no slot and no cargo room: purchase refused (game text max_drones)
                toast = "Cargo is full.";
                ok = false;
            }
            it.soldOut = ok;
            break;
        }
        case StoreItem::Augment:
            if (ownsUnique(it.name)) {
                toast = "Already installed.";
                ok = false;
            } else if (player_->augments().size() >= 3) {
                toast = "No free augment slot.";
                ok = false;
            } else {
                player_->augments().push_back(it.name);
                it.soldOut = true;
            }
            break;
        case StoreItem::Crew: {
            CrewHire h = it.hire;
            if (h.race.empty()) h.race = it.name;
            if (hire(h) < 0) {
                toast = "No room for more crew.";
                ok = false;
            } else {
                it.soldOut = true;
            }
            break;
        }
        case StoreItem::System: {
            const data::SystemId id = data::systemFromName(it.name.c_str());
            const data::ShipBlueprint* sb = player_->blueprint();
            const data::ShipSystemDef* d = sb ? sb->system(id) : nullptr;
            const std::string why = systemBlocked(it);
            if (!why.empty()) {
                toast = why == "Already installed" ? "Already installed." : why == "No room" ? "No room for this system."
                                                                                           : "You've reached the System Limit.";
                ok = false;
            } else {
                player_->removeSystem(counterpart(id));  // no-op for other systems
                player_->installSystem(*d, 1);
                shipChanged = true;
                it.soldOut = true;
                // Drone Control comes with a drone: into a drone slot, else cargo (lost if both are full).
                if (const data::DroneBlueprint* bd = it.bonus.empty() ? nullptr : bps_->drone(it.bonus.c_str())) {
                    if (!player_->addDrone(bd)) {
                        if (!cargoFull()) cargo.push_back(bd->name);
                        else toast = "Cargo is full: the free drone was left behind.";
                    }
                }
            }
            break;
        }
    }
    if (ok) {
        scrap -= cost;
        if (it.kind == StoreItem::Repair || it.kind == StoreItem::RepairAll) stats.storeRepair = true;
        else stats.storeBought = true;
    }
    return ok;
}

std::string Run::itemTitle(const std::string& n) const {
    auto pick = [&](const std::string& id, const std::string& lit) -> std::string {
        if (!id.empty() && text_) {
            const std::string s = text_->get(id.c_str());
            if (!s.empty() && s != id) return s;
        }
        return lit.empty() ? n : lit;
    };
    if (!bps_) return n;
    if (const data::WeaponBlueprint* w = bps_->weapon(n.c_str())) return pick(w->titleId, w->title);
    if (const data::DroneBlueprint* d = bps_->drone(n.c_str())) return pick(d->titleId, "");
    if (const data::ItemInfo* a = bps_->augment(n.c_str())) return pick(a->titleId, a->title);
    if (const data::ItemInfo* c = bps_->crew(n.c_str())) return pick(c->titleId, c->title);
    return n;
}

int Run::sellPrice(const std::string& n) const {
    if (!bps_) return 0;
    if (const data::WeaponBlueprint* w = bps_->weapon(n.c_str())) return w->cost / 2;
    if (const data::DroneBlueprint* d = bps_->drone(n.c_str())) return d->cost / 2;
    if (const data::ItemInfo* a = bps_->augment(n.c_str())) return a->cost / 2;
    return 0;
}

bool Run::sellWeapon(int i) {
    if (phase_ != Phase::Store || i < 0 || i >= int(player_->weapons().size())) return false;
    scrap += player_->weapons()[size_t(i)].bp->cost / 2;
    player_->removeWeapon(i);
    shipChanged = true;
    return true;
}

bool Run::sellDrone(int i) {
    if (phase_ != Phase::Store || i < 0 || i >= int(player_->drones().size())) return false;
    scrap += player_->drones()[size_t(i)].bp->cost / 2;
    player_->removeDrone(i);  // depowers it first
    shipChanged = true;
    return true;
}

bool Run::sellAugment(int i) {
    if (phase_ != Phase::Store) return false;
    std::vector<std::string>& aug = player_->augments();
    if (i < 0 || i >= int(aug.size())) return false;
    scrap += sellPrice(aug[size_t(i)]);
    removeAugment(i);
    return true;
}

bool Run::sellCargo(int i) {
    if (phase_ != Phase::Store || i < 0 || i >= int(cargo.size())) return false;
    scrap += sellPrice(cargo[size_t(i)]);
    cargo.erase(cargo.begin() + i);
    return true;
}

// ---------------------------------------------------------------------------
// Ship screen

int Run::upgradeCost(data::SystemId id) const {
    const SystemState* s = player_->system(id);
    return s ? upgradeCostAt(id, s->capacity) : -1;
}

int Run::upgradeMax(data::SystemId id) const {
    if (!player_ || !player_->system(id)) return 0;
    const data::ItemInfo* info = bps_->systemInfo(data::systemName(id));
    int cap = player_->systemMax(id);
    if (info && info->maxPower > 0 && info->maxPower < cap) cap = info->maxPower;
    return cap;
}

int Run::upgradeCostAt(data::SystemId id, int capacity) const {
    if (!player_ || !player_->system(id) || capacity < 1 || capacity >= upgradeMax(id)) return -1;
    const data::ItemInfo* info = bps_->systemInfo(data::systemName(id));
    const int idx = capacity - 1;  // upgradeCost[0] = to level 2
    if (info && idx < int(info->upgradeCost.size())) return info->upgradeCost[size_t(idx)];
    return 15 + 10 * capacity;  // UNVERIFIED fallback
}

int Run::pendingUpgradeCost(const int* levels, int reactorLevels) const {
    if (!player_) return -1;
    int total = 0;
    for (int id = 0; levels && id < data::SYS_COUNT; ++id) {
        const SystemState* s = player_->system(data::SystemId(id));
        for (int k = 0; k < levels[id]; ++k) {
            const int c = s ? upgradeCostAt(data::SystemId(id), s->capacity + k) : -1;
            if (c < 0) return -1;
            total += c;
        }
    }
    for (int k = 0; k < reactorLevels; ++k) {
        const int c = reactorCostAt(player_->reactorBase() + k);
        if (c < 0) return -1;
        total += c;
    }
    return total;
}

bool Run::applyUpgrades(const int* levels, int reactorLevels) {
    if (upgradesLocked()) {
        toast = "Upgrades are locked during battle.";
        return false;
    }
    const int total = pendingUpgradeCost(levels, reactorLevels);
    if (total <= 0 || scrap < total) return false;
    for (int id = 0; levels && id < data::SYS_COUNT; ++id)
        for (int k = 0; k < levels[id]; ++k) {
            if (!player_->upgradeSystem(data::SystemId(id))) break;  // cannot happen: costs were checked
            stats.upgradedSystem = true;
            if (id == data::SYS_WEAPONS) stats.upgradedWeapons = true;
        }
    if (reactorLevels > 0) {
        player_->upgradeReactor(reactorLevels);
        stats.upgradedReactor = true;
    }
    scrap -= total;
    shipChanged = true;  // power bars / HUD relayout
    if (phase_ == Phase::Map) snapshot();
    return true;
}

bool Run::dismissCrew(int i) {
    if (!player_ || i < 0 || i >= player_->crewCount()) return false;
    const Crew& c = player_->crew(i);
    if (!c.alive || player_->hostile(c) || c.traits.drone) return false;
    if (fighting()) {
        toast = "Can't dismiss crew during battle.";
        return false;
    }
    if (player_->nativeCount() <= 1) {
        toast = "You can't dismiss your last crew member.";
        return false;
    }
    player_->removeCrew(i);  // gone for good; not a crew loss (stats.crewLost untouched)
    shipChanged = true;
    if (phase_ == Phase::Map) snapshot();
    return true;
}

bool Run::moveItem(Slot fk, int from, Slot tk, int to) {
    if (!player_) return false;
    Ship& s = *player_;
    auto count = [&](Slot k) {
        return k == Slot::Weapon ? int(s.weapons().size()) : k == Slot::Drone ? int(s.drones().size()) : int(cargo.size());
    };
    auto slots = [&](Slot k) { return k == Slot::Weapon ? s.weaponSlots() : k == Slot::Drone ? s.droneSlots() : kCargoMax; };
    if (from < 0 || from >= count(fk) || to < 0 || to >= slots(tk)) return false;
    if (fk == tk && from == to) return true;
    // Drone indices are referenced by deployed drones / boarders: no drone shuffling mid-fight.
    if ((fk == Slot::Drone || tk == Slot::Drone) && fighting()) {
        toast = "Can't move drones during battle.";
        return false;
    }
    auto done = [&]() {
        shipChanged = true;
        if (phase_ == Phase::Map) snapshot();
        return true;
    };
    if (fk == tk) {  // reorder within one row: swap, or move to the end when the target slot is empty
        if (fk == Slot::Cargo) {
            if (to >= int(cargo.size())) to = int(cargo.size()) - 1;
            std::swap(cargo[size_t(from)], cargo[size_t(to)]);
        } else if (fk == Slot::Weapon) {
            std::vector<WeaponState>& v = s.weaponsMut();
            if (to >= int(v.size())) to = int(v.size()) - 1;
            std::swap(v[size_t(from)], v[size_t(to)]);
        } else {
            std::vector<DroneState>& v = s.dronesMut();
            if (to >= int(v.size())) to = int(v.size()) - 1;
            std::swap(v[size_t(from)], v[size_t(to)]);
        }
        return done();
    }
    if (fk != Slot::Cargo && tk != Slot::Cargo) {
        toast = "Weapons and drones need their own slots.";
        return false;
    }
    // Ship slot <-> cargo. `slot` = weapon / drone row, `ci` = cargo index (may be empty).
    const Slot k = fk == Slot::Cargo ? tk : fk;
    const int slot = fk == Slot::Cargo ? to : from, ci = fk == Slot::Cargo ? from : to;
    const bool slotFull = slot < count(k), cargoFull = ci < int(cargo.size());
    const data::WeaponBlueprint* cw = cargoFull ? bps_->weapon(cargo[size_t(ci)].c_str()) : nullptr;
    const data::DroneBlueprint* cd = cargoFull ? bps_->drone(cargo[size_t(ci)].c_str()) : nullptr;
    if (cargoFull && (k == Slot::Weapon ? !cw : !cd)) {
        toast = k == Slot::Weapon ? "Only weapons fit a weapon slot." : "Only drones fit a drone slot.";
        return false;
    }
    if (!cargoFull) {  // ship slot -> empty cargo slot
        if (!slotFull) return false;
        return k == Slot::Weapon ? unequipWeapon(slot) : unequipDrone(slot);
    }
    const std::string item = cargo[size_t(ci)];
    if (!slotFull) {  // cargo -> empty ship slot: equipped at the end of the row
        return equipCargo(ci);
    }
    // Swap: the equipped item goes to the cargo slot, the cargo item takes its place (unpowered).
    if (k == Slot::Weapon) {
        cargo[size_t(ci)] = s.weapons()[size_t(slot)].bp->name;
        s.removeWeapon(slot);
        s.addWeapon(cw);
        std::vector<WeaponState>& v = s.weaponsMut();
        std::rotate(v.begin() + slot, v.end() - 1, v.end());
    } else {
        cargo[size_t(ci)] = s.drones()[size_t(slot)].bp->name;
        s.removeDrone(slot);
        s.addDrone(cd);
        std::vector<DroneState>& v = s.dronesMut();
        std::rotate(v.begin() + slot, v.end() - 1, v.end());
    }
    return done();
}

bool Run::upgrade(data::SystemId id) {
    if (upgradesLocked()) {
        toast = "Upgrades are locked during battle.";
        return false;
    }
    int c = upgradeCost(id);
    if (c < 0 || scrap < c) return false;
    if (!player_->upgradeSystem(id)) return false;
    scrap -= c;
    stats.upgradedSystem = true;
    if (id == data::SYS_WEAPONS) stats.upgradedWeapons = true;
    if (phase_ == Phase::Map) snapshot();
    return true;
}

int Run::reactorCost() const { return reactorCostAt(player_->reactorBase()); }

int Run::reactorCostAt(int r) {
    if (r >= 25) return -1;
    // Scrap per bar by the reactor level reached (FTL wiki "Reactor" [Wiki]: 1-5 30, 6-10 20,
    // 11-15 25, 16-20 30, 21-25 35; 8 -> 25 costs 490). docs/mechanics/power.md.
    const int reached = r + 1;
    return reached <= 5 ? 30 : reached <= 10 ? 20 : reached <= 15 ? 25 : reached <= 20 ? 30 : 35;
}

bool Run::upgradeReactor() {
    if (upgradesLocked()) {
        toast = "Upgrades are locked during battle.";
        return false;
    }
    int c = reactorCost();
    if (c < 0 || scrap < c) return false;
    player_->upgradeReactor(1);
    scrap -= c;
    stats.upgradedReactor = true;
    if (phase_ == Phase::Map) snapshot();
    return true;
}

bool Run::equipCargo(int i) {
    if (i < 0 || i >= int(cargo.size())) return false;
    const std::string& n = cargo[size_t(i)];
    bool ok = false;
    if (const data::WeaponBlueprint* w = bps_->weapon(n.c_str())) ok = player_->addWeapon(w);
    else if (const data::DroneBlueprint* d = bps_->drone(n.c_str())) ok = player_->addDrone(d);
    if (!ok) {
        toast = "No free slot.";
        return false;
    }
    cargo.erase(cargo.begin() + i);
    shipChanged = true;
    if (phase_ == Phase::Map) snapshot();
    return true;
}

bool Run::unequipWeapon(int i) {
    if (i < 0 || i >= int(player_->weapons().size()) || cargoFull()) return false;
    cargo.push_back(player_->weapons()[size_t(i)].bp->name);
    player_->removeWeapon(i);
    shipChanged = true;
    if (phase_ == Phase::Map) snapshot();
    return true;
}

bool Run::unequipDrone(int i) {
    if (i < 0 || i >= int(player_->drones().size()) || cargoFull()) return false;
    cargo.push_back(player_->drones()[size_t(i)].bp->name);
    player_->removeDrone(i);
    shipChanged = true;
    if (phase_ == Phase::Map) snapshot();
    return true;
}

bool Run::renameCrew(int i, const std::string& name) {
    if (!player_ || i < 0 || i >= player_->crewCount() || name.empty()) return false;
    player_->crewMut(i).name = name.substr(0, 20);
    if (phase_ == Phase::Map) snapshot();
    return true;
}

void Run::leaveStore() {
    if (phase_ != Phase::Store) return;
    if (cur_ >= 0) beacons_[size_t(cur_)].stock = store_;
    phase_ = Phase::Map;
}

}  // namespace game
