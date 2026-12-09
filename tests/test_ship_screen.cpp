// Ship screen logic (Run): pending upgrade costs + ACCEPT, crew dismissal, equipment moves. Synthetic data.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "core/pak.h"
#include "core/xml.h"
#include "data/events.h"
#include "data/text_db.h"
#include "game/run.h"

extern int g_fail, g_pass;
#define SCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

void loadEvents(data::EventDb& db, const char* xml) {
    core::XmlDoc doc;
    const size_t n = strlen(xml);
    char* buf = static_cast<char*>(malloc(n));
    memcpy(buf, xml, n);
    doc.parse(buf, n);
    db.addDocument(doc.ftl());
    db.link();
}

// Blueprints come from a PAK: a one-entry uncompressed one (docs/formats/pak.md).
void loadBlueprints(data::Blueprints& bps, const char* xml) {
    const char name[] = "data/blueprints.xml";
    const uint32_t len = uint32_t(strlen(xml));
    const uint32_t head[7] = {1, 1, 32, 32 + 24, uint32_t(sizeof name), 0, 0};
    const core::PakEntry e = {core::fnv1a32(name), 0, uint32_t(32 + 24 + sizeof name), len, len, core::PAK_DATA, 0};
    const char* path = "test_ship_screen.pak";
    FILE* f = fopen(path, "wb");
    SCHECK(f != nullptr);
    if (!f) return;
    fwrite("FPAK", 1, 4, f);
    fwrite(head, sizeof head, 1, f);
    fwrite(&e, sizeof e, 1, f);
    fwrite(name, 1, sizeof name, f);
    fwrite(xml, 1, len, f);
    fclose(f);
    core::Pak pak;
    SCHECK(pak.open(path));
    bps.load(pak);
    pak.close();
    remove(path);
}

data::ShipSystemDef sys(data::SystemId id, int room, int power, int max = 0) {
    data::ShipSystemDef d;
    d.id = id;
    d.room = room;
    d.power = power;
    d.maxPower = max;
    d.start = true;
    return d;
}

}  // namespace

void testShipScreen() {
    static data::EventDb db;
    loadEvents(db,
               "<FTL><event name=\"START_BEACON\"><text>Start.</text></event>"
               "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>");
    static data::TextDb text;
    static data::Blueprints bps;
    loadBlueprints(bps,
                   "<FTL><weaponBlueprint name=\"W_A\"><power>1</power><cost>30</cost></weaponBlueprint>"
                   "<weaponBlueprint name=\"W_B\"><power>2</power><cost>40</cost></weaponBlueprint>"
                   "<weaponBlueprint name=\"W_C\"><power>1</power><cost>50</cost></weaponBlueprint>"
                   "<droneBlueprint name=\"D_A\"><power>2</power><cost>50</cost></droneBlueprint>"
                   "<systemBlueprint name=\"shields\"><maxPower>8</maxPower>"
                   "<upgradeCost><level>20</level><level>30</level><level>40</level></upgradeCost></systemBlueprint>"
                   "<systemBlueprint name=\"weapons\"><maxPower>8</maxPower>"
                   "<upgradeCost><level>40</level><level>25</level></upgradeCost></systemBlueprint></FTL>");
    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{1, 2, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{2, 4, 0, 2, 2};
    L.doors[L.doorCount++] = data::Door{2, 0, 0, 1, true};
    L.doors[L.doorCount++] = data::Door{4, 0, 1, 2, true};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 30;
    bp.maxPower = 8;
    bp.weaponSlots = 3;
    bp.droneSlots = 2;
    bp.crewClasses = {"human", "human", "engi"};
    bp.crewCount = 3;
    bp.systems = {sys(data::SYS_SHIELDS, 0, 1, 4), sys(data::SYS_WEAPONS, 1, 2), sys(data::SYS_DRONES, 2, 2)};

    auto start = [&](game::Run& run, game::Ship& ship) {
        ship.init(bp, L, &bps);
        run.shipName = "TEST";
        run.start(bps, db, text, &ship, 5);
        run.choose(0);
    };

    {  // pending upgrades: cost of several levels, ACCEPT all or nothing, stats only when applied
        game::Ship ship;
        game::Run run;
        start(run, ship);
        SCHECK(run.phase() == game::Run::Phase::Map);
        SCHECK(run.upgradeMax(data::SYS_SHIELDS) == 4);  // blueprint max 4 < systemBlueprint maxPower 8
        SCHECK(run.upgradeMax(data::SYS_ENGINES) == 0);
        SCHECK(run.upgradeCostAt(data::SYS_SHIELDS, 1) == 20 && run.upgradeCostAt(data::SYS_SHIELDS, 3) == 40);
        SCHECK(run.upgradeCostAt(data::SYS_SHIELDS, 4) == -1 && run.upgradeCostAt(data::SYS_ENGINES, 1) == -1);
        SCHECK(run.upgradeCostAt(data::SYS_WEAPONS, 3) == 15 + 30);  // past the list: fallback
        SCHECK(run.upgradeCost(data::SYS_SHIELDS) == 20);
        int lv[data::SYS_COUNT] = {};
        lv[data::SYS_SHIELDS] = 2;
        lv[data::SYS_WEAPONS] = 1;
        const int r0 = ship.reactorBase();
        SCHECK(run.pendingUpgradeCost(lv, 2) == 20 + 30 + 25 + game::Run::reactorCostAt(r0) + game::Run::reactorCostAt(r0 + 1));
        lv[data::SYS_SHIELDS] = 4;  // 1 + 4 > max 4
        SCHECK(run.pendingUpgradeCost(lv, 0) == -1);
        lv[data::SYS_SHIELDS] = 2;
        const int total = run.pendingUpgradeCost(lv, 1);
        run.scrap = total - 1;
        SCHECK(!run.applyUpgrades(lv, 1));
        SCHECK(ship.system(data::SYS_SHIELDS)->capacity == 1 && run.scrap == total - 1 && !run.stats.upgradedSystem);
        run.scrap = total + 7;
        run.shipChanged = false;
        SCHECK(run.applyUpgrades(lv, 1));
        SCHECK(run.scrap == 7 && run.shipChanged);
        SCHECK(ship.system(data::SYS_SHIELDS)->capacity == 3 && ship.system(data::SYS_WEAPONS)->capacity == 3);
        SCHECK(ship.reactorBase() == r0 + 1);
        SCHECK(run.stats.upgradedSystem && run.stats.upgradedWeapons && run.stats.upgradedReactor);
        int none[data::SYS_COUNT] = {};
        SCHECK(!run.applyUpgrades(none, 0));  // nothing to buy
    }
    {  // dismiss: removes the crewman, never the last one, not a crew loss
        game::Ship ship;
        game::Run run;
        start(run, ship);
        SCHECK(ship.nativeCount() == 3);
        const std::string second = ship.crew(1).name;
        SCHECK(run.dismissCrew(0));
        SCHECK(ship.nativeCount() == 2 && ship.crew(0).name == second && !run.stats.crewLost && run.shipChanged);
        SCHECK(!run.dismissCrew(5));
        SCHECK(run.dismissCrew(1));
        SCHECK(ship.nativeCount() == 1);
        SCHECK(!run.dismissCrew(0) && ship.nativeCount() == 1);
    }
    {  // equipment moves: reorder, swap with cargo, type checks
        game::Ship ship;
        game::Run run;
        start(run, ship);
        using S = game::Run::Slot;
        SCHECK(ship.addWeapon(bps.weapon("W_A")) && ship.addWeapon(bps.weapon("W_B")));
        SCHECK(ship.setWeaponPowered(0, true));
        // Reorder: swap slots 0 and 1; the powered state moves with the weapon.
        SCHECK(run.moveItem(S::Weapon, 0, S::Weapon, 1));
        SCHECK(ship.weapons()[0].bp->name == "W_B" && ship.weapons()[1].bp->name == "W_A" && ship.weapons()[1].powered);
        // Onto the empty third slot: moves to the end of the row (no gaps).
        SCHECK(run.moveItem(S::Weapon, 0, S::Weapon, 2));
        SCHECK(ship.weapons()[0].bp->name == "W_A" && ship.weapons()[1].bp->name == "W_B");
        SCHECK(!run.moveItem(S::Weapon, 0, S::Weapon, 3));  // past the slot count
        // Weapon -> empty cargo slot, and back to an empty weapon slot.
        SCHECK(run.moveItem(S::Weapon, 0, S::Cargo, 2));
        SCHECK(run.cargo == std::vector<std::string>{"W_A"} && ship.weapons().size() == 1);
        SCHECK(ship.system(data::SYS_WEAPONS)->power == 0);  // unpowered when it left the slot
        SCHECK(run.moveItem(S::Cargo, 0, S::Weapon, 2));
        SCHECK(run.cargo.empty() && ship.weapons().size() == 2 && ship.weapons()[1].bp->name == "W_A");
        // Cargo weapon onto an occupied slot: swap, same slot index.
        run.cargo = {"D_A", "W_C"};
        SCHECK(run.moveItem(S::Cargo, 1, S::Weapon, 0));
        SCHECK(ship.weapons()[0].bp->name == "W_C" && ship.weapons()[1].bp->name == "W_A");
        SCHECK(run.cargo == (std::vector<std::string>{"D_A", "W_B"}));
        // Types must match.
        SCHECK(!run.moveItem(S::Cargo, 0, S::Weapon, 0));  // drone into a weapon slot
        SCHECK(!run.moveItem(S::Weapon, 0, S::Drone, 0));
        SCHECK(!run.moveItem(S::Weapon, 0, S::Cargo, 0));  // swap with a drone in cargo
        SCHECK(run.moveItem(S::Cargo, 0, S::Drone, 1));
        SCHECK(ship.drones().size() == 1 && ship.drones()[0].bp->name == "D_A" && run.cargo == std::vector<std::string>{"W_B"});
        // Cargo reorder.
        run.cargo = {"W_B", "D_A", "W_A"};
        SCHECK(run.moveItem(S::Cargo, 0, S::Cargo, 2));
        SCHECK(run.cargo == (std::vector<std::string>{"W_A", "D_A", "W_B"}));
        SCHECK(run.moveItem(S::Cargo, 0, S::Cargo, 3));  // empty slot: to the end
        SCHECK(run.cargo == (std::vector<std::string>{"W_B", "D_A", "W_A"}));
        // Full cargo: an equipped weapon still swaps with a cargo weapon.
        run.cargo = {"W_B", "D_A", "W_A", "W_B"};
        SCHECK(run.moveItem(S::Weapon, 0, S::Cargo, 2));
        SCHECK(ship.weapons()[0].bp->name == "W_A" && run.cargo[2] == "W_C");
    }
}
