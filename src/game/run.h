// A playthrough (M6): sector maps, beacons, rebel fleet pursuit, FTL jumps, event dialogs with
// choices and effects, rewards, ship encounters (surrender / escape), stores, sector progression.
// No rendering here; ui/run_ui draws it and main.cpp drives combat when phase() == Combat.
// Rules / assumptions: docs/mechanics/events.md (UNVERIFIED values marked there).
#pragma once
#include <math.h>
#include <stdint.h>

#include <string>
#include <vector>

#include "core/rng.h"
#include "data/blueprints.h"
#include "data/events.h"
#include "game/battle.h"
#include "game/sector_tree.h"
#include "game/ship_state.h"

namespace data { class TextDb; }

namespace game {

// A crewman offered by an event or a store, rolled when the offer is made (the preview shows the
// same name and skills the hire gets). skill[] = level 0..2 per Skill.
struct CrewHire {
    std::string race, name;
    bool female = false;
    int skill[SK_COUNT] = {0, 0, 0, 0, 0, 0};
};

// Store stock (docs/mechanics/store.md). Resources and repair first (slot -1), then 2-4 sections
// ("slots") of up to 3 items of one category (Weapon / Drone / Augment / Crew / System kind).
struct StoreItem {
    enum Kind : uint8_t { Fuel, Missiles, DroneParts, Repair, Weapon, Drone, Augment, Crew, System, RepairAll } kind;
    std::string name;  // blueprint / race / system name
    std::string label;
    int price = 0;     // Repair / RepairAll: per hull point (Run::repairAllPrice for the whole job)
    bool soldOut = false;
    int slot = -1;     // store section 0..3; -1 = resources / repair
    int count = 1;     // fuel / missiles / drone parts: units left in stock
    std::string bonus;  // Drone Control: the drone that comes with it (blueprint name)
    CrewHire hire;     // crew offer: rolled name / sex / skills
};

struct Beacon {
    float x = 0, y = 0;  // normalized map coordinates 0..1
    std::vector<int> links;
    int event = -1;      // resolved event pool index
    bool visited = false, exit = false, store = false, nebula = false, distress = false, quest = false;
    // Last Stand: Federation base; taken by the Rebels; warned (taken at the end of the next turn).
    bool base = false, rebel = false, warn = false;
    std::string env, envTarget;  // hazard from <environment> (asteroid / sun / pulsar / storm / PDS / nebula)
    std::vector<StoreItem> stock;  // store inventory, generated on the first visit
};

// Per-run progress flags for achievements (saved with the run). Run sets the ones it sees
// (upgrades, store, jumps, choices, fight results); AchTracker sets the combat ones.
struct RunStats {
    bool upgradedSystem = false, upgradedReactor = false, upgradedWeapons = false;  // bought with scrap
    bool fired = false, offensiveDrone = false, teleported = false;  // pacifist broken
    bool storeRepair = false, storeBought = false;
    bool usedMissiles = false, usedDrones = false;
    bool crewLost = false, hazardJump = false;
    bool oxygenHigh = false;  // Lanius: net O2 above 20 % after the first jump
    bool hullAtOne = false;   // Kestrel "Tough Little Ship": hull was at 1
    int nebulaJumps = 0, blueChoices = 0, crewKilledShips = 0, rockShipsDestroyed = 0;
    // Score (FTL wiki "Score"; docs/mechanics/score.md): scrap collected (no starting scrap, sales
    // or Scrap Recovery Arm bonus), beacons explored, ships defeated, crew hired.
    int scrapCollected = 0, beaconsExplored = 0, shipsDefeated = 0, crewHired = 0;
};

// Best crewman of this run per crew record (score screen), kept across deaths (saved with the run).
struct CrewBest {
    enum Kind : int { Repairs, Kills, Evasions, Jumps, Masteries, kCount };
    std::string name, race;
    bool female = false;
    int value = 0;
};

class Run {
public:
    enum class Phase : uint8_t { Map, Event, Combat, Store, SectorSelect, GameOver };

    void start(const data::Blueprints& bps, const data::EventDb& ev, const data::TextDb& text, Ship* player,
               uint64_t seed);
    // Difficulty (docs/mechanics/difficulty.md): set before start(); saved with the run.
    enum : int { kEasy = 0, kNormal = 1, kHard = 2 };
    int difficulty = kNormal;
    static const char* difficultyName(int d) { return d == kEasy ? "Easy" : d == kHard ? "Hard" : "Normal"; }
    // Advanced Edition content (docs/mechanics/advanced-edition.md): set before start(); saved with the
    // run. start() / restore() put the blueprint and event lookups in this mode.
    bool advanced = true;
    bool active() const { return player_ != nullptr; }
    const Ship* player() const { return player_; }
    const std::string& environment() const { static const std::string none; return cur_ >= 0 ? beacons_[size_t(cur_)].env : none; }
    const std::string& environmentTarget() const { static const std::string none; return cur_ >= 0 ? beacons_[size_t(cur_)].envTarget : none; }
    Phase phase() const { return phase_; }

    // Resources (missiles / drone parts live on the ship).
    int scrap = 0, fuel = 0, sector = 1;
    std::vector<std::string> cargo;  // weapons / drones that didn't fit
    static constexpr int kCargoMax = 4;
    bool cargoFull() const { return int(cargo.size()) >= kCargoMax; }

    // ---- Map ----
    const std::vector<Beacon>& beacons() const { return beacons_; }
    int current() const { return cur_; }
    float fleetX() const { return fleetX_; }
    // Fleet advance when jumping to beacon `to` (-1 = a normal beacon), and where it ends up.
    float fleetStep(int to = -1) const;
    float fleetNextX(int to = -1) const { return fleetX_ + fleetStep(to); }
    // The fleet front is an arc (apex at fleet x, at mid-height of the map), as drawn on the beacon
    // map: a beacon is behind it when its x is left of the arc at its y. Arc radius 1.45 x the map
    // view height (art match, UNVERIFIED); in map units x 0..1 spans kFrontMapW px, y kFrontMapH px.
    static constexpr float kFrontRadPx = 1.45f * 218.0f, kFrontMapW = 424.0f, kFrontMapH = 188.0f, kFrontMidY = 0.5f;
    static float frontX(float apex, float y) {
        const float dy = (y - kFrontMidY) * kFrontMapH;
        const float d = kFrontRadPx * kFrontRadPx - dy * dy;
        return apex + ((d > 0 ? sqrtf(d) : 0.0f) - kFrontRadPx) / kFrontMapW;
    }
    bool behindFront(float apex, int b) const { return beacons_[size_t(b)].x < frontX(apex, beacons_[size_t(b)].y); }
    bool overtaken(int b) const { return b >= 0 && (behindFront(fleetX_, b) || beacons_[size_t(b)].rebel); }
    // Run augments (docs/mechanics/augments.md). reachable: linked to the current beacon, or visited
    // before with FTL_JUMPER (ignores phase and fuel; canJump / fleeTo check those).
    bool reachable(int b) const;
    bool canJump(int b) const;
    bool jump(int b);
    bool pilotMissing() const;  // nobody on the pilot's seat: no jump
    bool upgradesLocked() const { return fighting(); }  // reactor / system upgrades wait until the battle is over
    bool atExit() const { return cur_ >= 0 && beacons_[size_t(cur_)].exit; }
    // Beacon contents (store / distress tags; quests are always marked) are known when visited, one jump from a
    // visited beacon, or after an event <reveal_map/> (rest of the sector). UNVERIFIED.
    bool known(int b) const;
    bool mapRevealed() const { return mapRevealed_; }
    // ADV_SCANNERS: beacons next to a visited one show ship presence and hazards.
    bool scanned(int b) const;
    bool scanShip(int b) const;
    const char* scanHazard(int b) const;  // <environment type> except nebula (drawn anyway); "" = none
    bool inNebula() const { return cur_ >= 0 && beacons_[size_t(cur_)].nebula; }  // sensors blind
    const std::string& sectorTitle() const { return sectorTitle_; }
    const std::string& sectorName() const { return sectorName_; }  // sectorDescription name
    void waitForRescue();  // out of fuel: fleet advances, small fuel gain / random event

    // ---- The Last Stand (sector 8, M9; docs/mechanics/flagship.md) ----
    // The flagship moves one beacon toward the Federation base every second player turn (jump or
    // wait); 3 turns at the base (after the one it arrives on) lose the run. Rebels take single warned beacons each turn.
    bool finalSector() const { return sectorName_ == "FINAL"; }
    int flagship() const { return flagship_; }          // beacon, -1 = none
    int flagshipNext() const { return flagNext_; }      // beacon it jumps to next
    bool flagshipJumpsNext() const { return flagTimer_ <= 1; }  // ... at the end of the next turn
    int baseBeacon() const;
    int baseTurns() const { return baseTurns_; }
    int baseTurnsLeft() const;         // flagship at the base: turns until it falls (3 on arrival), else -1
    int turnsUntilBase() const;        // player turns until the flagship reaches the base (0 there, -1 no flagship)
    bool repairBeacon(int i) const;    // an unvisited Rebel-sector repair station (event with <repair/>)
    int bossPhase() const { return bossPhase_; }  // 1..3, 4 = destroyed
    bool bossFight() const { return bossFight_; }
    bool won() const { return won_; }
    // The flagship's last stage has hull 0: true from that moment on, through its explosion and the end screens.
    bool flagshipFalling() const { return won_ || falling_; }
    bool canWait() const { return finalSector() && phase_ == Phase::Map && fuel > 0; }
    void waitTurn();  // Last Stand: stay at this beacon for a turn
    void devStore();      // dev hook (FTLPSP_STORE): a fresh store at the current beacon, opened now
    void devGotoFinal();  // developer menu / tests: skip to sector 8 (+500 scrap)
    void devEvent(const char* name);  // tests / screenshots: play this event (or event list) now
    bool devSkipped = false;
    void devEndRun(bool victory);  // desktop hook FTLPSP_GAMEOVER: end the run now (victory / ship destroyed)  // run used devGotoFinal: no achievements / unlocks / wins (saved)

    // ---- Event dialog ----
    struct ChoiceView {
        std::string text;
        int choice = -1;  // index in event choices, -1 = plain continue
        bool blue = false;
        std::string preview;  // known costs / gains of the outcome, e.g. "Fuel -2, Scrap +10~20"
        bool disabled = false;  // costs more than you have
        std::string why;        // reason when disabled
        // The outcome is fixed when the dialog opens, as in the original: a random list's pick
        // (-2 = not a list) and the outcome's resource amounts (its <item_modify>, in order).
        // The preview shows those exact amounts; a choice you cannot pay for is disabled.
        int next = -2;
        std::vector<int> rolls;
        std::vector<CrewHire> hires;  // crew the outcome gives (<crewMember amount>0), rolled now
        bool showHires = false;       // preview shows them (race, name, skills)
    };
    const std::string& eventText() const { return evText_; }
    // Outcome line (rewards / losses) with {SCRAP} {FUEL} {MISSILES} {DRONES} icon tokens.
    const std::string& eventSummary() const { return evSummary_; }
    const std::vector<ChoiceView>& choices() const { return choices_; }
    void choose(int i);

    // ---- Combat (main.cpp loads the enemy when wantsCombat() turns true) ----
    bool wantsCombat() const { return phase_ == Phase::Combat && !combatLoaded_; }
    bool inCombatDialog() const { return inCombatDialog_; }
    // Enemy present on screen: fighting, or a dialog (surrender) over a paused fight.
    bool fighting() const { return phase_ == Phase::Combat || (phase_ == Phase::Event && inCombatDialog_); }
    const data::ShipBlueprint& enemyBlueprint() const { return enemyBp_; }
    void combatLoaded() { combatLoaded_ = true; }
    // Event <status target="enemy"> limits of this beacon (call after the enemy ship is init()'d).
    void applyEnemyStatus(Ship& enemy) const;
    // Applies one <status> to a ship; returns the power cap set, -1 for clear / no such system.
    static int applyStatus(Ship& ship, const data::EventStatus& st);
    // Called every frame during combat. Returns true if the combat ended (phase changed).
    bool tickCombat(float dt, Battle& battle, Ship& enemy);
    bool fleeNextSector();  // exit beacon, mid-combat, FTL charged: pick the next sector
    bool fleeTo(int b);  // jump away mid-combat (FTL charged)
    // All own crew died outside a fight (intruders, events, fire, suffocation): game over.
    void crewDied();
    void shipDestroyed();  // hull 0 outside a fight (event damage, fire, ...): game over

    // ---- Crew offers (events, stores) ----
    // Rolls name / sex and skills. Skills: `fixed` (per skill, -1 = unset) / allSkills when the event
    // sets them, else random training by sector (docs/mechanics/crew.md, UNVERIFIED rates).
    CrewHire rollHire(const std::string& race, int allSkills = 0, const int* fixed = nullptr);
    int hire(const CrewHire& h);  // adds the crewman to the player ship; crew index or -1 (no room)

    // ---- Store ----
    const std::vector<StoreItem>& store() const { return store_; }
    int storeSlots() const;      // sections in this store (0..4)
    int repairAllPrice() const;  // FIX ALL: per-point price x missing hull (0 = hull full / no repair)
    // A system offer that can't be bought now: "" if it can, else the reason ("No room", "System limit").
    std::string systemBlocked(const StoreItem& it) const;
    // Tests / dev hook: categories (StoreItem::Kind) of the sections of the next generated store.
    std::vector<int> forceStoreSlots;
    bool buy(int i);
    // A non-stackable augment the ship already has: can't be bought, and looting it pays scrap.
    bool ownsUnique(const std::string& augment) const;
    void leaveStore();
    // Selling, at the store only: half the blueprint cost.
    bool sellWeapon(int i);   // player weapon slot i
    bool sellDrone(int i);    // player drone slot i
    bool sellAugment(int i);  // index in the ship's augments
    bool sellCargo(int i);    // cargo item i
    int sellPrice(const std::string& name) const;  // weapon / drone / augment blueprint; unknown = 0
    const std::vector<std::string>& augments() const { return player_->augments(); }  // for the sell list
    // Display name of a weapon / drone / augment blueprint or crew race (the game's text, not
    // the blueprint id); unknown names come back unchanged.
    std::string itemTitle(const std::string& name) const;

    // ---- Ship screen (M7): upgrades with scrap, cargo ----
    int upgradeCost(data::SystemId id) const;  // -1 = not installed / at max
    // Highest level the ship screen can buy (blueprint max, systemBlueprint maxPower); 0 = not installed.
    int upgradeMax(data::SystemId id) const;
    // Scrap to raise system `id` from `capacity` to capacity + 1; -1 = not installed / at max.
    int upgradeCostAt(data::SystemId id, int capacity) const;
    // Ship screen (pending upgrades until ACCEPT): total scrap for levels[id] more levels per system
    // (levels may be null) and reactorLevels more bars; -1 if any of them is impossible.
    int pendingUpgradeCost(const int* levels, int reactorLevels) const;
    // ACCEPT: buys them all (all or nothing). Sets the upgrade stats; false if locked / unaffordable / none.
    bool applyUpgrades(const int* levels, int reactorLevels);
    // Dismiss a crewman for good (not a crew loss). Not the last one, not during a fight (UNVERIFIED).
    bool dismissCrew(int crewIndex);
    // Ship screen equipment moves: weapon / drone slots and cargo. A ship slot index past the row's end
    // (an empty slot) means "the end of the row"; same row = swap (reorder); ship <-> cargo = swap,
    // equip or unequip. Types must match (weapons only in weapon slots).
    enum class Slot : uint8_t { Weapon, Drone, Cargo };
    bool moveItem(Slot fromKind, int from, Slot toKind, int to);
    bool upgrade(data::SystemId id);
    int reactorCost() const;                   // -1 = at max
    static int reactorCostAt(int reactorBase);  // scrap for the next bar, -1 = at max (25)
    // Scrap reward range of a tier (0 low, 1 medium, 2 high) in a sector (1..8) and difficulty.
    static void scrapRange(int sector, int difficulty, int tier, int& lo, int& hi);
    bool upgradeReactor();
    bool equipCargo(int i);                    // move cargo item i into a free slot
    bool unequipWeapon(int i);                 // weapon slot i -> cargo
    bool unequipDrone(int i);
    bool renameCrew(int crewIndex, const std::string& name);

    // ---- Sector select ----
    const std::vector<std::string>& nextSectors() const { return nextSectors_; }
    const std::vector<int>& nextNodes() const { return nextNodes_; }  // tree nodes of nextSectors()
    std::string sectorLabel(const std::string& name) const;
    // The whole-run sector map (docs/mechanics/sector-map.md). Node names: visited and the next
    // choices by name, the rest "Unidentified <type> Sector" (game text sector_civilian etc.).
    const SectorTree& sectorTree() const { return tree_; }
    std::string nodeLabel(int node) const;
    std::string uiText(const char* id, const char* fallback) const;  // game text with a fallback
    void pickSector(int i);
    void openSectorSelect();

    // At a store beacon on the map: reopen its store (stock is kept per beacon).
    bool canOpenStore() const;
    void openStore();

    // ---- Save / continue ----
    // The run saves at checkpoints: on arriving at a beacon (before its event plays, so a
    // continue replays the same event), at a sector start, whenever the map is shown again
    // and after ship-screen changes. A checkpoint is a text blob; main.cpp writes it to disk.
    // Quitting mid-fight and continuing restarts that beacon's encounter from its beginning.
    enum class Pending : uint8_t { None, Arrive, SectorStart };
    void snapshot(Pending p = Pending::None);
    bool saveReady = false;
    std::string saveBlob;
    uint64_t seed() const { return seed_; }
    // Player ship blueprint name stored in a save ("" if the blob isn't a valid save).
    static std::string savedShip(const std::string& blob);
    // `player` must be freshly init()'d with savedShip(blob). Returns false (run inactive) on
    // a corrupt or incompatible save.
    bool restore(const std::string& blob, const data::Blueprints& bps, const data::EventDb& ev,
                 const data::TextDb& text, Ship* player);
    std::string shipName;  // player ship blueprint (set by main.cpp, saved)
    // Our living crew when the flagship's last stage began (credits); not saved, that stage starts anew on load.
    std::vector<std::string> finalCrew;
    std::string shipDisplayName;  // the name given in the hangar ("" = the blueprint's, e.g. "The Kestrel"; saved)

    // Set when the player ship's weapons/drones/crew changed (view must reload).
    bool shipChanged = false;
    std::string toast;  // last notable message for the HUD
    RunStats stats;
    // Score = floor((scrap + 10 x beacons + 20 x ships) x D), D = 1 / 1.25 / 1.5 by difficulty.
    static int scoreOf(int scrap, int beacons, int ships, int difficulty);
    int score() const { return scoreOf(stats.scrapCollected, stats.beaconsExplored, stats.shipsDefeated, difficulty); }
    CrewBest crewBest[CrewBest::kCount];
    void updateCrewBest();  // folds the player crew's counters into crewBest (checkpoints, run end)
    std::vector<int> questUnlocks;  // <unlockShip id> reached, consumed by main.cpp (profile)
    int jumps = 0;
    int dialogId = 0;   // increments whenever a new dialog text is shown

private:
    void genSector(const std::string& sectorName);
    void enterSectorStart();  // the sector's start beacon event
    void enterEvent(int idx);
    void endDialog();
    // Augments looted with all slots full wait here until the dialog is about to close; then a
    // "Discard ..." dialog per augment (no snapshot can happen in between).
    bool offerDiscard();  // true: the discard dialog is up
    void discard(int i);  // 0 = the new augment, 1.. = installed augment i - 1
    void removeAugment(int i);
    std::vector<std::string> pendingAugs_;
    bool discarding_ = false;
    void arrive();
    void crewJumped();  // +1 jump survived for every living player crewman (score records)
    // Every scrap gain except store sales: SCRAP_COLLECTOR / REPAIR_ARM. Returns the scrap added;
    // `note` gets the Repair Arm line.
    int collectScrap(int amount, std::string& note);
    void reward(const std::string& level, const std::string& type, std::string& summary);
    void giveItem(const std::string& what, char kind, std::string& summary);  // kind 'w','d','a'
    void removeItem(const std::string& name, std::string& summary);
    int rollItem(const data::ItemMod& m);
    bool reqMet(const data::ChoiceDef& c) const;
    void previewChoice(const data::ChoiceDef& c, ChoiceView& v) const;
    void setupEncounter(const std::string& shipName, bool hostile);
    void genStore();
    bool canInstall(const data::ShipSystemDef& d) const;
    int questBeacon();  // random beacon that can take a quest, -1 = none
    int scrapReward(int tier);                  // tier 0 low, 1 medium, 2 high (sector + difficulty)
    int resourceReward(char kind, int tier);    // kind 'f' fuel, 'm' missiles, 'd' drone parts
    void finalTurn();                         // one Last Stand turn: rebels advance, flagship moves
    void warnBeacons();                       // pick the beacons the Rebels take next turn
    int stepToward(int from, int to) const;   // neighbour of `from` on a shortest path to `to`
    void startBoss();                         // flagship phase dialog + encounter
    void bossBeaten(const Ship& enemy);       // phase cleared: escape or victory

    // Last Stand
    int flagship_ = -1, flagNext_ = -1, flagTimer_ = 2, baseTurns_ = 0;
    int bossPhase_ = 1, bossCrew_ = 0, bossCrewNow_ = 0;
    bool bossFight_ = false, bossAuto_ = false, won_ = false;
    bool falling_ = false;  // last stage destroyed, its explosion still playing
    void winRun();          // -> the credits / victory screen

    const data::Blueprints* bps_ = nullptr;
    const data::EventDb* ev_ = nullptr;
    const data::TextDb* text_ = nullptr;
    Ship* player_ = nullptr;
    core::Rng rng_;
    uint64_t seed_ = 0;
    Phase phase_ = Phase::Map;
    std::vector<Beacon> beacons_;
    int cur_ = -1;
    float fleetX_ = -0.1f;
    bool mapRevealed_ = false;
    std::string sectorName_, sectorTitle_;
    std::vector<std::string> usedSectors_, usedUnique_;
    std::vector<std::string> nextSectors_;
    std::vector<int> nextNodes_;
    SectorTree tree_;
    std::vector<int> pendingQuests_;  // quest events waiting for room in a later sector
    // dialog
    int evIdx_ = -1;
    std::string evText_, evSummary_;
    std::vector<ChoiceView> choices_;
    std::vector<int> pendingRolls_;  // the chosen choice's rolled amounts, used by the next enterEvent
    std::vector<CrewHire> pendingHires_;  // the chosen choice's rolled crew
    bool pendingStore_ = false;
    bool pendingSecret_ = false;  // <secretSector/>: jump to the hidden sector when the dialog ends
    bool inCombatDialog_ = false;
    // encounter
    const data::ShipEventDef* encounter_ = nullptr;
    bool hostile_ = false;
    data::ShipBlueprint enemyBp_;
    bool combatLoaded_ = false;
    int surrenderAt_ = -1, escapeAt_ = -1;
    bool surrenderOffered_ = false, escaping_ = false;
    float combatTime_ = 0;
    float outcomeDelay_ = 0;
    std::vector<StoreItem> store_;
    std::vector<data::EventStatus> enemyStatus_;
};

}  // namespace game
