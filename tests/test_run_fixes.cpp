// Run fixes: cargo cap, quest carry-over to the next sector. Synthetic XML only.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "core/pak.h"
#include "core/rng.h"
#include "core/xml.h"
#include "data/events.h"
#include "data/text_db.h"
#include "game/run.h"

extern int g_fail, g_pass;
#define FCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

// The first sector (always CIVILIAN_SECTOR) is all stores, so its start quest has no room.
const char* kXml =
    "<FTL>"
    "<event name=\"GIVER\"><text>Quest and gun.</text><quest event=\"TARGET\"/><weapon name=\"W_T\"/></event>"
    "<event name=\"TARGET\"><text>Quest target.</text></event>"
    "<event name=\"QUIET\"><text>Quiet.</text></event>"
    "<event name=\"NOTHING\"><text>Empty.</text></event>"
    "<event name=\"STORE\"><text>A store.</text><store/></event>"
    "<event name=\"FINISH_BEACON\"><text>Exit.</text></event>"
    "<sectorDescription name=\"CIVILIAN_SECTOR\" minSector=\"0\"><startEvent>GIVER</startEvent>"
    "  <event name=\"STORE\" min=\"40\" max=\"40\"/></sectorDescription>"
    "<sectorDescription name=\"ROOMY\" minSector=\"0\"><startEvent>QUIET</startEvent></sectorDescription>"
    "<sectorType name=\"CIVILIAN\"><sector>ROOMY</sector></sectorType>"
    "<sectorType name=\"NEBULA\"><sector>ROOMY</sector></sectorType>"
    "<sectorType name=\"OVERRIDE_HOSTILE\"><sector>ROOMY</sector></sectorType>"
    "</FTL>";

int quests(const game::Run& run) {
    int n = 0;
    for (const game::Beacon& b : run.beacons()) n += b.quest;
    return n;
}

// Breadth-first first step from the current beacon towards a quest beacon.
int towardQuest(const game::Run& run) {
    const auto& bs = run.beacons();
    std::vector<int> first(bs.size(), -1), queue{run.current()};
    for (size_t i = 0; i < queue.size(); ++i)
        for (int l : bs[size_t(queue[i])].links) {
            if (l == run.current() || first[size_t(l)] >= 0) continue;
            first[size_t(l)] = queue[i] == run.current() ? l : first[size_t(queue[i])];
            if (bs[size_t(l)].quest) return first[size_t(l)];
            queue.push_back(l);
        }
    return -1;
}

// Breadth-first first step from the current beacon towards the exit.
int towardExit(const game::Run& run) {
    const auto& bs = run.beacons();
    std::vector<int> first(bs.size(), -1), queue{run.current()};
    for (size_t i = 0; i < queue.size(); ++i)
        for (int l : bs[size_t(queue[i])].links) {
            if (l == run.current() || first[size_t(l)] >= 0) continue;
            first[size_t(l)] = queue[i] == run.current() ? l : first[size_t(queue[i])];
            if (bs[size_t(l)].exit) return first[size_t(l)];
            queue.push_back(l);
        }
    return -1;
}

void loadEvents(data::EventDb& db, const char* xml) {
    core::XmlDoc doc;
    const size_t n = strlen(xml);
    char* buf = static_cast<char*>(malloc(n));
    memcpy(buf, xml, n);
    doc.parse(buf, n);
    db.addDocument(doc.ftl());
    db.link();
}

// Drones, augments and systems only come from a PAK: a one-entry uncompressed one (docs/formats/pak.md).
void loadBlueprints(data::Blueprints& bps, const char* xml) {
    const char name[] = "data/blueprints.xml";
    const uint32_t len = uint32_t(strlen(xml));
    const uint32_t head[7] = {1, 1, 32, 32 + 24, uint32_t(sizeof name), 0, 0};
    const core::PakEntry e = {core::fnv1a32(name), 0, uint32_t(32 + 24 + sizeof name), len, len, core::PAK_DATA, 0};
    const char* path = "test_run_store.pak";
    FILE* f = fopen(path, "wb");
    FCHECK(f != nullptr);
    if (!f) return;
    fwrite("FPAK", 1, 4, f);
    fwrite(head, sizeof head, 1, f);
    fwrite(&e, sizeof e, 1, f);
    fwrite(name, 1, sizeof name, f);
    fwrite(xml, 1, len, f);
    fclose(f);
    core::Pak pak;
    FCHECK(pak.open(path));
    bps.load(pak);
    pak.close();
    remove(path);
}

int systemOffer(const game::Run& run) {
    for (int i = 0; i < int(run.store().size()); ++i)
        if (run.store()[size_t(i)].kind == game::StoreItem::System) return i;
    return -1;
}

// Store: systems for sale, selling drones / augments / cargo.
void testStore() {
    static data::EventDb db;
    loadEvents(db,
               "<FTL><event name=\"START_BEACON\"><text>A store.</text><store/></event>"
               "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>");
    static data::TextDb text;
    static data::Blueprints bps;
    loadBlueprints(bps,
                   "<FTL><weaponBlueprint name=\"W_S\"><cost>45</cost></weaponBlueprint>"
                   "<droneBlueprint name=\"D_S\"><power>2</power><cost>61</cost></droneBlueprint>"
                   "<augBlueprint name=\"A_S\"><cost>50</cost></augBlueprint>"
                   "<augBlueprint name=\"ENERGY_SHIELD\"><cost>80</cost></augBlueprint>"
                   "<systemBlueprint name=\"engines\"><cost>40</cost></systemBlueprint>"
                   "<systemBlueprint name=\"medbay\"><cost>50</cost></systemBlueprint>"
                   "<systemBlueprint name=\"clonebay\"><cost>50</cost></systemBlueprint></FTL>");
    FCHECK(bps.drone("D_S") && bps.systemInfo("engines") && bps.systemInfo("engines")->cost == 40);

    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{1, 2, 0, 2, 2};
    L.doors[L.doorCount++] = data::Door{2, 0, 0, 1, true};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 30;
    bp.maxPower = 8;
    bp.droneSlots = 2;
    bp.crewClasses = {"human"};
    bp.crewCount = 1;
    auto system = [](data::SystemId id, int room, bool start) {
        data::ShipSystemDef d;
        d.id = id;
        d.room = room;
        d.power = 2;
        d.start = start;
        return d;
    };
    bp.systems = {system(data::SYS_DRONES, 0, true), system(data::SYS_ENGINES, 1, false)};

    auto open = [&](game::Run& run, game::Ship& ship) {
        run.shipName = "TEST";
        run.forceStoreSlots = {game::StoreItem::System};
        run.start(bps, db, text, &ship, 11);
        run.choose(0);
        FCHECK(run.phase() == game::Run::Phase::Store);
    };

    {  // an uninstalled system is offered, bought at level 1 and saved
        game::Ship ship;
        ship.init(bp, L, &bps);
        game::Run run;
        open(run, ship);
        const int at = systemOffer(run);
        FCHECK(at >= 0 && !ship.system(data::SYS_ENGINES));
        if (at < 0) return;
        FCHECK(run.store()[size_t(at)].name == "engines" && run.store()[size_t(at)].price == 40);
        run.scrap = 39;
        FCHECK(!run.buy(at) && !ship.system(data::SYS_ENGINES) && run.scrap == 39);
        run.scrap = 100;
        run.shipChanged = false;
        FCHECK(run.buy(at));
        FCHECK(run.scrap == 60 && run.shipChanged && run.store()[size_t(at)].soldOut);
        FCHECK(ship.system(data::SYS_ENGINES) && ship.system(data::SYS_ENGINES)->capacity == 1);
        FCHECK(ship.system(data::SYS_ENGINES) && ship.system(data::SYS_ENGINES)->room == 1);
        FCHECK(!run.buy(at) && run.scrap == 60);

        run.leaveStore();
        FCHECK(run.canOpenStore());  // still at the beacon: reopenable (menu / star map)
        run.snapshot();
        game::Ship ship2;
        ship2.init(bp, L, &bps);
        game::Run run2;
        FCHECK(run2.restore(run.saveBlob, bps, db, text, &ship2));
        FCHECK(ship2.system(data::SYS_ENGINES) && ship2.system(data::SYS_ENGINES)->capacity == 1);
        FCHECK(ship2.system(data::SYS_ENGINES) && ship2.system(data::SYS_ENGINES)->room == 1);
        run2.openStore();  // same stock, still sold
        FCHECK(systemOffer(run2) == at && run2.store()[size_t(at)].soldOut);

        game::Run fresh;  // a new store doesn't offer an installed system
        open(fresh, ship);
        FCHECK(systemOffer(fresh) < 0);
    }
    {  // another system took the room after the stock was made: refused
        game::Ship ship;
        ship.init(bp, L, &bps);
        game::Run run;
        open(run, ship);
        const int at = systemOffer(run);
        FCHECK(at >= 0);
        FCHECK(ship.installSystem(system(data::SYS_OXYGEN, 1, false), 1));
        run.scrap = 100;
        FCHECK(at >= 0 && !run.buy(at));
        FCHECK(run.scrap == 100 && !ship.system(data::SYS_ENGINES) && run.toast == "No room for this system.");
    }
    {  // room occupied by another system: not offered
        data::ShipBlueprint taken = bp;
        taken.systems.push_back(system(data::SYS_OXYGEN, 1, true));
        game::Ship ship;
        ship.init(taken, L, &bps);
        game::Run run;
        open(run, ship);
        FCHECK(systemOffer(run) < 0);
    }
    for (int k = 0; k < 2; ++k) {  // medbay <-> clone bay: buying one replaces the other
        const data::SystemId had = k ? data::SYS_CLONEBAY : data::SYS_MEDBAY;
        const data::SystemId buys = k ? data::SYS_MEDBAY : data::SYS_CLONEBAY;
        data::ShipBlueprint med = bp;
        med.systems = {system(had, 1, true), system(buys, 1, false)};
        game::Ship ship;
        ship.init(med, L, &bps);
        game::Run run;
        open(run, ship);
        const int at = systemOffer(run);
        FCHECK(at >= 0);
        if (at < 0) return;
        FCHECK(run.store()[size_t(at)].name == data::systemName(buys));
        FCHECK(run.store()[size_t(at)].label == std::string("System: ") + data::systemName(buys) + " (replaces " +
                                                    data::systemName(had) + ")");
        run.scrap = 10;
        FCHECK(!run.buy(at) && ship.system(had) && !ship.system(buys));  // too expensive: nothing removed
        run.scrap = 100;
        FCHECK(run.buy(at) && run.scrap == 50 && run.shipChanged);
        FCHECK(!ship.system(had) && ship.system(buys) && ship.system(buys)->room == 1);
        FCHECK(ship.system(buys) && ship.system(buys)->capacity == 1);

        run.leaveStore();
        run.snapshot();
        game::Ship ship2;
        ship2.init(med, L, &bps);
        game::Run run2;
        FCHECK(run2.restore(run.saveBlob, bps, db, text, &ship2));
        FCHECK(ship2.system(buys) && !ship2.system(had));
    }
    {  // sell drone, augment, cargo: half cost
        game::Ship ship;
        ship.init(bp, L, &bps);
        FCHECK(ship.addDrone(bps.drone("D_S")));
        ship.augments() = {"A_S", "ENERGY_SHIELD"};
        ship.setSuperShield(5, 5);
        game::Run run;
        FCHECK(!run.sellCargo(0));
        open(run, ship);
        run.cargo = {"W_S", "D_S"};
        run.scrap = 0;
        FCHECK(run.sellPrice("W_S") == 22 && run.sellPrice("D_S") == 30 && run.sellPrice("A_S") == 25);
        FCHECK(run.sellPrice("NOPE") == 0);
        FCHECK(!run.sellDrone(-1) && !run.sellDrone(1) && !run.sellAugment(-1) && !run.sellAugment(2));
        FCHECK(!run.sellCargo(-1) && !run.sellCargo(2) && run.scrap == 0);

        ship.addDroneParts(1);
        FCHECK(ship.setDronePowered(0, true));
        const int free0 = ship.reactorFree();
        run.shipChanged = false;
        FCHECK(run.sellDrone(0));
        FCHECK(ship.drones().empty() && run.scrap == 30 && run.shipChanged);
        FCHECK(ship.reactorFree() == free0 + 2 && ship.system(data::SYS_DRONES)->power == 0);

        FCHECK(run.sellAugment(0));
        FCHECK(run.augments() == std::vector<std::string>{"ENERGY_SHIELD"} && run.scrap == 55);
        FCHECK(ship.superShieldMax() == 5);  // the Zoltan shield stays with its augment
        FCHECK(run.sellAugment(0));
        FCHECK(run.augments().empty() && run.scrap == 95);
        FCHECK(ship.superShield() == 0 && ship.superShieldMax() == 0);

        FCHECK(run.sellCargo(1));
        FCHECK(run.cargo == std::vector<std::string>{"W_S"} && run.scrap == 125);
        FCHECK(run.sellCargo(0));
        FCHECK(run.cargo.empty() && run.scrap == 147);

        run.leaveStore();
        FCHECK(ship.addDrone(bps.drone("D_S")));
        ship.augments() = {"A_S"};
        run.cargo = {"W_S"};
        FCHECK(!run.sellDrone(0) && !run.sellAugment(0) && !run.sellCargo(0));  // not at a store
        FCHECK(ship.drones().size() == 1 && ship.augments().size() == 1 && run.cargo.size() == 1);
        FCHECK(run.scrap == 147);
    }
    {  // no Drone Control: drones can't take a slot, they go to the cargo and sell from there
        data::ShipBlueprint noDrones = bp;
        noDrones.systems = {system(data::SYS_ENGINES, 1, true)};
        game::Ship ship;
        ship.init(noDrones, L, &bps);
        FCHECK(!ship.system(data::SYS_DRONES) && ship.droneSlots() == 2);
        FCHECK(!ship.addDrone(bps.drone("D_S")) && ship.drones().empty());
        game::Run run;
        open(run, ship);
        run.cargo.clear();
        FCHECK(!run.equipCargo(0));
        run.cargo = {"D_S"};
        FCHECK(!run.equipCargo(0) && run.cargo.size() == 1);  // no slot without the system
        run.scrap = 0;
        FCHECK(run.sellCargo(0) && run.cargo.empty() && run.scrap == 30);
    }
}

// Store generation rules (docs/mechanics/store.md): sections, stock limits, repair, Drone Control.
void testStoreGen() {
    using SI = game::StoreItem;
    static data::EventDb db;
    loadEvents(db,
               "<FTL><event name=\"START_BEACON\"><text>A store.</text><store/></event>"
               "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>");
    static data::TextDb text;
    static data::Blueprints bps;
    loadBlueprints(bps,
                   "<FTL>"
                   "<weaponBlueprint name=\"W_1\"><cost>30</cost><rarity>1</rarity></weaponBlueprint>"
                   "<weaponBlueprint name=\"W_2\"><cost>40</cost><rarity>2</rarity></weaponBlueprint>"
                   "<weaponBlueprint name=\"W_3\"><cost>50</cost><rarity>1</rarity></weaponBlueprint>"
                   "<weaponBlueprint name=\"W_4\"><cost>60</cost><rarity>3</rarity></weaponBlueprint>"
                   "<droneBlueprint name=\"COMBAT_1\"><cost>50</cost><rarity>2</rarity></droneBlueprint>"
                   "<droneBlueprint name=\"DEFENSE_1\"><cost>50</cost><rarity>1</rarity></droneBlueprint>"
                   "<droneBlueprint name=\"REPAIR\"><cost>30</cost><rarity>1</rarity></droneBlueprint>"
                   "<droneBlueprint name=\"D_4\"><cost>70</cost><rarity>2</rarity></droneBlueprint>"
                   "<augBlueprint name=\"A_1\"><cost>50</cost><rarity>1</rarity></augBlueprint>"
                   "<augBlueprint name=\"A_2\"><cost>60</cost><rarity>2</rarity></augBlueprint>"
                   "<augBlueprint name=\"A_3\"><cost>70</cost><rarity>1</rarity></augBlueprint>"
                   "<crewBlueprint name=\"human\"><cost>45</cost></crewBlueprint>"
                   "<systemBlueprint name=\"shields\"><cost>125</cost></systemBlueprint>"
                   "<systemBlueprint name=\"medbay\"><cost>50</cost></systemBlueprint>"
                   "<systemBlueprint name=\"clonebay\"><cost>50</cost></systemBlueprint>"
                   "<systemBlueprint name=\"drones\"><cost>60</cost></systemBlueprint>"
                   "<systemBlueprint name=\"teleporter\"><cost>90</cost></systemBlueprint>"
                   "<systemBlueprint name=\"sensors\"><cost>40</cost></systemBlueprint>"
                   "<systemBlueprint name=\"doors\"><cost>60</cost></systemBlueprint></FTL>");
    FCHECK(bps.lootWeapons().size() == 4 && bps.lootDrones().size() == 4 && bps.lootAugments().size() == 3);

    data::ShipLayout L;
    for (int r = 0; r < 8; ++r) L.rooms[L.roomCount++] = data::Room{r, 2 * r, 0, 2, 2};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 30;
    bp.maxPower = 8;
    bp.droneSlots = 2;
    bp.crewClasses = {"human"};
    bp.crewCount = 1;
    auto system = [](data::SystemId id, int room, bool start) {
        data::ShipSystemDef d;
        d.id = id;
        d.room = room;
        d.power = 1;
        d.start = start;
        return d;
    };
    bp.systems = {system(data::SYS_PILOT, 0, true),     system(data::SYS_SHIELDS, 1, false),
                  system(data::SYS_MEDBAY, 2, false),   system(data::SYS_CLONEBAY, 2, false),
                  system(data::SYS_DRONES, 3, false),   system(data::SYS_TELEPORTER, 4, false),
                  system(data::SYS_SENSORS, 5, false),  system(data::SYS_DOORS, 6, false)};

    auto open = [&](game::Run& run, game::Ship& ship, uint64_t seed, int sector, std::vector<int> force) {
        ship.init(bp, L, &bps);
        run.shipName = "TEST";
        run.forceStoreSlots = force;
        run.start(bps, db, text, &ship, seed);
        run.sector = sector;
        run.choose(0);
        FCHECK(run.phase() == game::Run::Phase::Store);
    };

    int slotsHist[5] = {}, withSystems = 0;
    const int kStores = 400;
    for (int seed = 1; seed <= kStores; ++seed) {
        game::Ship ship;
        game::Run run;
        open(run, ship, uint64_t(seed) * 7919, 1, {});
        const auto& st = run.store();
        const int ns = run.storeSlots();
        FCHECK(ns >= 2 && ns <= 4);
        if (ns >= 0 && ns <= 4) ++slotsHist[ns];
        int kindOf[4] = {-1, -1, -1, -1}, perSlot[4] = {};
        bool sys = false, drones = false, droneCtl = false, shields = false, medical = false;
        for (size_t i = 0; i < st.size(); ++i) {
            const SI& it = st[i];
            if (i < 5) {  // resources + repair first, in this order
                FCHECK(it.slot == -1 && it.kind == SI::Kind(i < 3 ? i : i == 3 ? SI::Repair : SI::RepairAll));
                continue;
            }
            FCHECK(it.slot >= 0 && it.slot < ns);
            if (it.slot < 0 || it.slot > 3) continue;
            if (kindOf[it.slot] < 0) kindOf[it.slot] = it.kind;
            FCHECK(kindOf[it.slot] == it.kind);
            ++perSlot[it.slot];
            if (it.kind != SI::Crew)  // no duplicate weapons / drones / augments / systems
                for (size_t j = 5; j < i; ++j) FCHECK(st[j].name != it.name);
            sys |= it.kind == SI::System;
            drones |= it.kind == SI::Drone;
            droneCtl |= it.kind == SI::System && it.name == "drones";
            shields |= it.kind == SI::System && it.name == "shields";
            medical |= it.kind == SI::System && (it.name == "medbay" || it.name == "clonebay");
            if (it.kind == SI::Crew) FCHECK(it.hire.race == it.name && it.price == 45);
        }
        for (int a = 0; a < ns; ++a) {
            FCHECK(perSlot[a] == 3);
            for (int b = 0; b < a; ++b) FCHECK(kindOf[a] != kindOf[b]);  // no duplicate categories
        }
        if (sys) {  // guaranteed systems
            ++withSystems;
            FCHECK(shields && medical);
            if (drones) FCHECK(droneCtl);
        }
        FCHECK(st[0].count >= 3 && st[0].count <= 7 && st[0].price == 3);
        FCHECK(st[1].count >= 2 && st[1].count <= 6 && st[1].price == 6);
        FCHECK(st[2].count >= 2 && st[2].count <= 4 && st[2].price == 8);
        FCHECK(st[3].price == 2 && st[4].price == 2);
    }
    // Mike Hopley's store statistics: 2 / 3 / 4 sections ~35 / 28 / 37 %, systems in ~80 %.
    FCHECK(slotsHist[2] > kStores * 27 / 100 && slotsHist[2] < kStores * 43 / 100);
    FCHECK(slotsHist[3] > kStores * 20 / 100 && slotsHist[3] < kStores * 36 / 100);
    FCHECK(slotsHist[4] > kStores * 29 / 100 && slotsHist[4] < kStores * 45 / 100);
    FCHECK(withSystems > kStores * 72 / 100 && withSystems < kStores * 88 / 100);

    {  // limited resource stock: one unit per purchase
        game::Ship ship;
        game::Run run;
        open(run, ship, 5, 1, {SI::Crew, SI::Weapon});
        run.scrap = 1000;
        const int fuel0 = run.fuel, n = run.store()[0].count, m0 = ship.missiles(), nm = run.store()[1].count;
        for (int k = 0; k < n; ++k) FCHECK(run.buy(0));
        FCHECK(run.fuel == fuel0 + n && run.store()[0].count == 0 && run.store()[0].soldOut);
        FCHECK(!run.buy(0) && run.fuel == fuel0 + n && run.scrap == 1000 - 3 * n);
        for (int k = 0; k < nm; ++k) FCHECK(run.buy(1));
        FCHECK(!run.buy(1) && ship.missiles() == m0 + nm);
        FCHECK(run.storeSlots() == 2 && run.store()[5].kind == SI::Crew && run.store()[8].kind == SI::Weapon);

        // crew offers are hired with their rolled skills
        const int crew0 = ship.crewCount();
        game::StoreItem& offer = const_cast<game::StoreItem&>(run.store()[5]);
        offer.hire.skill[game::SK_PILOT] = 2;
        FCHECK(run.buy(5) && ship.crewCount() == crew0 + 1 && run.store()[5].soldOut);
        FCHECK(ship.crew(crew0).skillXp[game::SK_PILOT] == 2 * game::skillStep(ship.crew(crew0).race, game::SK_PILOT));

        // stock, sections and crew offers survive a save
        run.leaveStore();
        run.snapshot();
        game::Ship ship2;
        ship2.init(bp, L, &bps);
        game::Run run2;
        FCHECK(run2.restore(run.saveBlob, bps, db, text, &ship2));
        run2.openStore();
        FCHECK(run2.store().size() == run.store().size());
        for (size_t i = 0; i < run2.store().size() && i < run.store().size(); ++i) {
            const SI &a = run.store()[i], &b = run2.store()[i];
            FCHECK(a.kind == b.kind && a.name == b.name && a.price == b.price && a.soldOut == b.soldOut);
            FCHECK(a.slot == b.slot && a.count == b.count && a.bonus == b.bonus && a.hire.name == b.hire.name);
            for (int k = 0; k < game::SK_COUNT; ++k) FCHECK(a.hire.skill[k] == b.hire.skill[k]);
        }

        // stock saved before the store rework (5 fields) is dropped and generated again
        std::string blob = run.saveBlob;
        size_t at = 0;
        int lines = 0;
        while ((at = blob.find("\nstock ", at)) != std::string::npos) {
            blob.erase(at + 1, blob.find('\n', at + 1) - at);
            ++lines;
        }
        FCHECK(lines == int(run.store().size()));
        at = blob.find("\nlinks");
        blob.insert(blob.find('\n', at + 1), "\nstock 0 fuel Fuel 3 0");
        game::Run run3;
        game::Ship ship3;
        ship3.init(bp, L, &bps);
        FCHECK(run3.restore(blob, bps, db, text, &ship3));
        for (const game::Beacon& b : run3.beacons()) FCHECK(b.stock.empty());
    }
    for (int sector = 1; sector <= 8; ++sector) {  // repair 2 / 3 / 4 scrap per point; FIX ALL
        game::Ship ship;
        game::Run run;
        open(run, ship, 9, sector, {SI::Crew, SI::Augment});
        const int per = sector <= 3 ? 2 : sector <= 6 ? 3 : 4;
        FCHECK(run.store()[3].price == per && run.store()[4].price == per);
        FCHECK(run.repairAllPrice() == 0);
        run.scrap = 100;
        FCHECK(!run.buy(4) && !run.buy(3) && run.scrap == 100);  // hull full
        ship.damageHull(10);
        FCHECK(run.repairAllPrice() == 10 * per);
        FCHECK(run.buy(3) && ship.hull() == 21 && run.scrap == 100 - per);
        FCHECK(run.buy(4) && ship.hull() == 30 && run.scrap == 100 - 10 * per && !run.store()[4].soldOut);
        ship.damageHull(10);
        run.scrap = 2 * per + 1;  // FIX ALL short of scrap: as much as it can pay for
        FCHECK(run.buy(4) && ship.hull() == 22 && run.scrap == 1);
        FCHECK(!run.buy(4) && ship.hull() == 22);
    }
    {  // Drone Control comes with a drone; its price is 60 + half the drone's cost
        game::Ship ship;
        game::Run run;
        open(run, ship, 3, 1, {SI::System, SI::Drone});
        int at = -1;
        for (int i = 0; i < int(run.store().size()); ++i)
            if (run.store()[size_t(i)].name == "drones") at = i;
        FCHECK(at >= 0);
        if (at < 0) return;
        const SI& it = run.store()[size_t(at)];
        const data::DroneBlueprint* d = bps.drone(it.bonus.c_str());
        FCHECK(d && (it.bonus == "REPAIR" || it.bonus == "COMBAT_1" || it.bonus == "DEFENSE_1"));
        FCHECK(d && it.price == 60 + d->cost / 2);
        run.scrap = 200;
        FCHECK(run.systemBlocked(it).empty());
        FCHECK(run.buy(at) && ship.system(data::SYS_DRONES) && ship.drones().size() == 1);
        FCHECK(!ship.drones().empty() && ship.drones()[0].bp->name == run.store()[size_t(at)].bonus);
        FCHECK(run.systemBlocked(run.store()[size_t(at)]) == "Already installed");
    }
}

// Run augments (docs/mechanics/augments.md).
void testRunAugments() {
    static data::EventDb db;
    loadEvents(db,
               "<FTL><event name=\"START_BEACON\"><text>s</text>"
               "<choice><text>pay</text><event><text>p</text><item_modify><item type=\"scrap\" min=\"39\" max=\"39\"/></item_modify></event></choice>"
               "<choice><text>lose</text><event><text>l</text><item_modify><item type=\"scrap\" min=\"-5\" max=\"-5\"/></item_modify></event></choice>"
               "<choice req=\"STASIS_POD\"><text>pod</text><event><text>o</text><remove name=\"STASIS_POD\"/></event></choice>"
               "<choice><text>get</text><event><text>g</text><augment name=\"STASIS_POD\"/></event></choice>"
               "</event>"
               "<event name=\"FOE\"><text>f</text><ship load=\"X\" hostile=\"false\"/><environment type=\"asteroid\"/></event>"
               "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent>"
               "<event name=\"FOE\" min=\"40\" max=\"40\"/></sectorDescription></FTL>");
    static data::TextDb text;
    static data::Blueprints bps;
    loadBlueprints(bps,
                   "<FTL><augBlueprint name=\"SCRAP_COLLECTOR\"><value>0.10</value></augBlueprint>"
                   "<augBlueprint name=\"REPAIR_ARM\"><value>0.15</value></augBlueprint>"
                   "<augBlueprint name=\"FLEET_DISTRACTION\"><value>1.f</value></augBlueprint>"
                   "<augBlueprint name=\"FTL_JUMPER\"/><augBlueprint name=\"ADV_SCANNERS\"/>"
                   "<augBlueprint name=\"STASIS_POD\"><cost>30</cost></augBlueprint></FTL>");
    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 30;
    bp.crewClasses = {"human"};
    bp.crewCount = 1;

    // Scrap after the start event's choice `c`, from 100, with these augments and hull damage.
    auto scrapAfter = [&](std::vector<std::string> augs, int damage, int c, int* hull) {
        game::Ship ship;
        ship.init(bp, L, &bps);
        ship.augments() = augs;
        if (damage) ship.damageHull(damage);
        game::Run run;
        run.start(bps, db, text, &ship, 5);
        run.scrap = 100;
        run.choose(c);
        if (hull) *hull = ship.hull();
        return run.scrap;
    };
    int hull = 0;
    FCHECK(scrapAfter({}, 0, 0, nullptr) == 139);
    FCHECK(scrapAfter({"SCRAP_COLLECTOR"}, 0, 0, nullptr) == 142);                     // 42.9 rounded down
    FCHECK(scrapAfter({"SCRAP_COLLECTOR", "SCRAP_COLLECTOR"}, 0, 0, nullptr) == 146);  // 46.8
    FCHECK(scrapAfter({"SCRAP_COLLECTOR"}, 0, 1, nullptr) == 95);                      // losses unchanged
    FCHECK(scrapAfter({"REPAIR_ARM"}, 5, 0, &hull) == 133 && hull == 27);              // 33.15, +2 hull
    FCHECK(scrapAfter({"REPAIR_ARM"}, 0, 0, &hull) == 139 && hull == 30);              // full hull: no cut
    FCHECK(scrapAfter({"REPAIR_ARM"}, 5, 1, &hull) == 95 && hull == 25);               // not a pickup
    FCHECK(scrapAfter({"REPAIR_ARM", "SCRAP_COLLECTOR"}, 5, 0, nullptr) == 137);       // 37.05

    {  // stasis pod: given by an event, enables and is consumed by a blue option
        game::Ship ship;
        ship.init(bp, L, &bps);
        game::Run run;
        run.start(bps, db, text, &ship, 5);
        FCHECK(run.choices().size() == 3);
        run.choose(2);
        FCHECK(ship.hasAugment("STASIS_POD"));
        run.snapshot(game::Run::Pending::SectorStart);
        game::Ship s2;
        s2.init(bp, L, &bps);
        game::Run r2;
        FCHECK(r2.restore(run.saveBlob, bps, db, text, &s2));
        FCHECK(r2.choices().size() == 4);
        r2.choose(2);
        FCHECK(!s2.hasAugment("STASIS_POD"));
    }

    auto fleetAtStart = [&](bool buoys) {
        game::Ship ship;
        ship.init(bp, L, &bps);
        if (buoys) ship.augments() = {"FLEET_DISTRACTION"};
        game::Run run;
        run.start(bps, db, text, &ship, 5);
        const float step = run.fleetStep();
        return run.fleetX() / step;
    };
    FCHECK(fabsf(fleetAtStart(false) - fleetAtStart(true) - 1.0f) < 1e-4f);

    game::Ship ship;
    ship.init(bp, L, &bps);
    game::Run run;
    run.start(bps, db, text, &ship, 5);
    run.choose(1);
    run.choose(0);
    FCHECK(run.phase() == game::Run::Phase::Map);
    run.fuel = 10;

    const int start = run.current();
    int next = run.beacons()[size_t(start)].links[0];
    for (int l : run.beacons()[size_t(start)].links)
        if (!run.beacons()[size_t(l)].exit) next = l;
    FCHECK(!run.scanned(next) && !run.scanShip(next) && !*run.scanHazard(next));
    ship.augments() = {"ADV_SCANNERS"};
    FCHECK(run.scanShip(next) && std::string(run.scanHazard(next)) == "asteroid");
    for (int i = 0; i < int(run.beacons().size()); ++i) {
        bool adjacent = false;
        for (int l : run.beacons()[size_t(i)].links) adjacent |= l == start;
        if (!adjacent) FCHECK(!run.scanned(i));
    }

    // Walk two links away from the start, then jump straight back.
    auto linkedTo = [&](int a, int b) {
        for (int l : run.beacons()[size_t(a)].links)
            if (l == b) return true;
        return false;
    };
    auto go = [&](int b) {
        FCHECK(run.jump(b));
        while (run.phase() == game::Run::Phase::Event) run.choose(0);
    };
    go(next);
    FCHECK(!run.scanShip(next));  // visited
    int far = -1;
    for (int l : run.beacons()[size_t(next)].links)
        if (l != start && !linkedTo(l, start)) far = l;
    FCHECK(far >= 0);
    if (far < 0) return;
    go(far);
    FCHECK(!run.reachable(start) && !run.canJump(start));
    ship.augments() = {"FTL_JUMPER"};
    FCHECK(run.reachable(start) && !run.reachable(far));
    for (int i = 0; i < int(run.beacons().size()); ++i)
        if (!run.beacons()[size_t(i)].visited && !linkedTo(far, i)) FCHECK(!run.reachable(i));
    const int fuel0 = run.fuel;
    FCHECK(run.jump(start) && run.current() == start && run.fuel == fuel0 - 1);
}

// Non-stackable augments already owned: loot pays 25 scrap, the store refuses.
void testDuplicateAugments() {
    static data::EventDb db;
    loadEvents(db,
               "<FTL><event name=\"START_BEACON\"><text>s</text><store/>"
               "<choice><text>u</text><event><text>g</text><augment name=\"A_ONE\"/></event></choice>"
               "<choice><text>m</text><event><text>g</text><augment name=\"A_MANY\"/></event></choice>"
               "</event><sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>");
    static data::TextDb text;
    static data::Blueprints bps;
    loadBlueprints(bps,
                   "<FTL><augBlueprint name=\"A_ONE\"><cost>80</cost><stackable>false</stackable></augBlueprint>"
                   "<augBlueprint name=\"A_MANY\"><cost>80</cost><stackable>true</stackable></augBlueprint>"
                   "<augBlueprint name=\"A_PLAIN\"><cost>80</cost></augBlueprint></FTL>");
    FCHECK(!bps.augment("A_ONE")->stackable && bps.augment("A_MANY")->stackable && bps.augment("A_PLAIN")->stackable);
    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 30;
    bp.crewClasses = {"human"};
    bp.crewCount = 1;
    for (int full = 0; full < 2; ++full)
        for (int c = 0; c < 2; ++c) {
            game::Ship ship;
            ship.init(bp, L, &bps);
            ship.augments() = {"A_ONE", "A_MANY"};
            if (full) ship.augments().push_back("A_PLAIN");
            game::Run run;
            run.start(bps, db, text, &ship, 3);
            const int scrap0 = run.scrap;
            run.choose(c);
            if (c == 0) {  // owned, non-stackable: 25 scrap, with or without a free slot
                FCHECK(run.scrap == scrap0 + 25 && ship.augments().size() == size_t(2 + full));
                FCHECK(run.eventSummary().find("(already owned, {SCRAP}+25)") != std::string::npos);
            } else {  // stackable: a second copy, or (slots full) held until the discard choice
                FCHECK(ship.augments().size() == 3 && run.scrap == scrap0);
            }
        }

    game::Ship ship;
    ship.init(bp, L, &bps);
    game::Run run;
    run.start(bps, db, text, &ship, 3);
    run.snapshot();  // add augment stock (kind 6) through the save: there is no loot table here
    std::string blob = run.saveBlob;
    for (size_t at = blob.find("\nlinks"); at != std::string::npos; at = blob.find("\nlinks", at + 1))
        blob.insert(blob.find('\n', at + 1), "\nstock 6 A_ONE one 10 0 0 1\nstock 6 A_MANY many 10 0 0 1");
    FCHECK(run.restore(blob, bps, db, text, &ship));
    ship.augments() = {"A_ONE", "A_MANY"};
    run.scrap = 100;
    run.openStore();
    FCHECK(run.phase() == game::Run::Phase::Store && run.store().size() == 2);
    if (run.store().size() != 2) return;
    FCHECK(!run.buy(0) && run.toast == "Already installed." && run.scrap == 100);
    FCHECK(run.buy(1) && run.scrap == 90 && ship.augments().size() == 3);
    FCHECK(run.sellAugment(0) && !run.ownsUnique("A_ONE"));
    FCHECK(run.buy(0) && ship.hasAugment("A_ONE"));
}

// Looting an augment with all slots full: choose what to leave behind, for nothing.
void testDiscardAugment() {
    static data::EventDb db;
    loadEvents(db,
               "<FTL><event name=\"START_BEACON\"><text>s</text><store/>"
               "<choice><text>one</text><event><text>g</text><augment name=\"A_NEW\"/></event></choice>"
               "<choice><text>two</text><event><text>g</text><augment name=\"A_NEW\"/>"
               "<choice><text>more</text><event><text>h</text><augment name=\"A_NEW\"/></event></choice></event></choice>"
               "<choice><text>swap</text><event><text>g</text><augment name=\"A_NEW\"/>"
               "<choice><text>give</text><event><text>h</text><remove name=\"A_1\"/></event></choice></event></choice>"
               "</event><sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>");
    static data::TextDb text;
    static data::Blueprints bps;
    loadBlueprints(bps,
                   "<FTL><augBlueprint name=\"A_NEW\"><cost>80</cost><stackable>true</stackable></augBlueprint>"
                   "<augBlueprint name=\"A_1\"><cost>50</cost></augBlueprint>"
                   "<augBlueprint name=\"ENERGY_SHIELD\"><cost>80</cost></augBlueprint></FTL>");
    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 30;
    bp.crewClasses = {"human"};
    bp.crewCount = 1;
    using V = std::vector<std::string>;
    using P = game::Run::Phase;
    const V full = {"A_1", "ENERGY_SHIELD", "A_1"};

    for (int pick = 0; pick < 4; ++pick) {  // discard the new one, or each installed one
        game::Ship ship;
        ship.init(bp, L, &bps);
        ship.augments() = full;
        ship.setSuperShield(5, 5);
        game::Run run;
        run.start(bps, db, text, &ship, 3);
        const int scrap0 = run.scrap;
        run.choose(0);
        FCHECK(ship.augments() == full && run.eventSummary() == "Augment: A_NEW (no free slot)");
        run.choose(0);  // "Continue." leads to the discard dialog, not yet to the store
        FCHECK(run.phase() == P::Event && run.choices().size() == 4);
        if (run.choices().size() != 4) return;
        FCHECK(run.choices()[0].text == "Discard A_NEW (new)" && run.choices()[2].text == "Discard ENERGY_SHIELD");
        run.choose(7);
        FCHECK(run.choices().size() == 4);
        run.choose(pick);
        V want = full;
        if (pick > 0) {
            want.erase(want.begin() + (pick - 1));
            want.push_back("A_NEW");
        }
        FCHECK(ship.augments() == want && run.scrap == scrap0);
        FCHECK(ship.superShieldMax() == (pick == 2 ? 0 : 5));
        FCHECK(run.phase() == P::Store);  // what the closed dialog led to
    }
    {  // two held: one dialog each. A checkpoint from before replays the loot.
        game::Ship ship;
        ship.init(bp, L, &bps);
        ship.augments() = full;
        game::Run run;
        run.start(bps, db, text, &ship, 3);
        const std::string blob = run.saveBlob;
        run.choose(1);
        run.choose(0);  // "more": a second one
        run.choose(0);
        FCHECK(run.choices().size() == 4);
        run.choose(1);
        FCHECK(run.phase() == P::Event && run.choices().size() == 4);
        run.choose(0);
        FCHECK(run.phase() == P::Store && ship.augments() == (V{"ENERGY_SHIELD", "A_1", "A_NEW"}));

        game::Ship s2;
        s2.init(bp, L, &bps);
        game::Run r2;
        FCHECK(run.restore(blob, bps, db, text, &ship));
        FCHECK(ship.augments() == full && run.choices().size() == 3);
        run.choose(0);
        run.choose(0);
        FCHECK(run.choices().size() == 4);
        FCHECK(r2.restore(blob, bps, db, text, &s2) && r2.choices().size() == 3);
    }
    {  // a slot freed before the dialog closes: installed without asking
        game::Ship ship;
        ship.init(bp, L, &bps);
        ship.augments() = full;
        game::Run run;
        run.start(bps, db, text, &ship, 3);
        run.choose(2);
        run.choose(0);  // "give": removes an A_1
        run.choose(0);
        FCHECK(run.phase() == P::Store && ship.augments() == (V{"ENERGY_SHIELD", "A_1", "A_NEW"}));
    }
}

}  // namespace

// Intruders from events: boarders and traitors spawn, and stay aboard through jumps / new fights.
void testIntruders() {
    static data::EventDb db;
    loadEvents(db,
               "<FTL><event name=\"START_BEACON\"><text>Hello.</text>"
               "<boarders min=\"2\" max=\"2\" class=\"human\"/></event>"
               "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>");
    static data::TextDb text;
    static data::Blueprints bps;
    loadBlueprints(bps, "<FTL><weaponBlueprint name=\"W_S\"><cost>45</cost></weaponBlueprint></FTL>");
    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{1, 2, 0, 2, 2};
    L.doors[L.doorCount++] = data::Door{2, 0, 0, 1, true};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 30;
    bp.maxPower = 8;
    bp.crewClasses = {"human", "human", "human"};
    bp.crewCount = 3;
    game::Ship ship;
    ship.init(bp, L, &bps);
    game::Run run;
    run.shipName = "TEST";
    run.start(bps, db, text, &ship, 11);
    FCHECK(ship.intruderCount() == 2);  // the start event's boarders are aboard
    ship.onJump();
    FCHECK(ship.intruderCount() == 2);  // a jump doesn't remove them
    int dead = -1;
    for (int i = 0; i < ship.crewCount(); ++i)
        if (!ship.hostile(ship.crew(i))) { dead = i; break; }
    ship.crewMut(dead).alive = false;
    const int before = ship.crewCount();
    ship.resetForCombat();  // new fight: corpses go, living intruders stay
    FCHECK(ship.crewCount() == before - 1 && ship.intruderCount() == 2);
    FCHECK(!run.fleeNextSector());  // not in combat
    // they keep acting without any enemy ship
    for (int i = 0; i < 600; ++i) ship.tick(1.0f / 60.0f);
    FCHECK(ship.intruderCount() <= 2);
}

// Distress beacons are tagged at sector generation (visible within 1 jump, like stores), not
// only after their event has been played.
void testDistressKnown() {
    static data::EventDb db;
    loadEvents(db,
               "<FTL><event name=\"START_BEACON\"><text>Hi.</text></event>"
               "<event name=\"SOS\"><text>Help!</text><distressBeacon/></event>"
               "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent>"
               "<event name=\"SOS\" min=\"30\" max=\"30\"/></sectorDescription></FTL>");
    static data::TextDb text;
    static data::Blueprints bps;
    loadBlueprints(bps, "<FTL><weaponBlueprint name=\"W_S\"><cost>45</cost></weaponBlueprint></FTL>");
    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 30;
    bp.maxPower = 8;
    game::Ship ship;
    ship.init(bp, L, &bps);
    game::Run run;
    run.shipName = "TEST";
    run.start(bps, db, text, &ship, 5);
    int tagged = 0, knownTagged = 0;
    for (int i = 0; i < int(run.beacons().size()); ++i)
        if (run.beacons()[size_t(i)].distress && !run.beacons()[size_t(i)].visited) {
            ++tagged;
            knownTagged += run.known(i);
        }
    FCHECK(tagged > 0 && knownTagged > 0);  // unvisited neighbours already show DISTRESS
}

// The enemy Ship object is reused: an escape charge from the last fight must not carry over.
void testEnemyFtlReset() {
    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 10;
    bp.maxPower = 4;
    game::Ship enemy;
    enemy.init(bp, L, nullptr);
    enemy.setFtlCharge(0.4f);  // was escaping when the fight ended
    enemy.init(bp, L, nullptr);  // next enemy
    FCHECK(enemy.ftlReady() && enemy.ftlCharge() == 1.0f);
}

// <escape timer="5"> (Mantis ships): once escaping, the FTL charge takes 5 s instead of the engines'
// ~40 s. The timer is a charge time, not a delay from the start of the fight (docs/mechanics/events.md).
void testEscapeTimer() {
    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 10;
    bp.maxPower = 4;
    data::ShipSystemDef e;
    e.id = data::SYS_ENGINES;
    e.room = 0;
    e.power = e.maxPower = 1;
    e.start = true;
    bp.systems.push_back(e);
    e.id = data::SYS_PILOT;  // level 2 helm flies without a pilot
    e.power = e.maxPower = 2;
    bp.systems.push_back(e);
    game::Ship enemy;
    enemy.init(bp, L, nullptr);
    FCHECK(enemy.ftlReady());  // not escaping at the start of a fight
    enemy.setFtlCharge(0.0f);
    enemy.setFtlChargeTime(5.0f);
    for (int i = 0; i < 45; ++i) enemy.tick(0.1f);
    FCHECK(!enemy.ftlReady() && enemy.ftlCharge() > 0.8f);
    for (int i = 0; i < 10; ++i) enemy.tick(0.1f);
    FCHECK(enemy.ftlReady());
    enemy.init(bp, L, nullptr);  // next enemy: engine-based again (~40 s at engines 1)
    enemy.setFtlCharge(0.0f);
    for (int i = 0; i < 100; ++i) enemy.tick(0.1f);
    FCHECK(enemy.ftlCharge() < 0.3f);
}

// The fleet front is the arc drawn on the beacon map: at mid-height it is at the apex, toward the
// top / bottom edge it bends back (left), so a beacon there left of the apex can still be safe.
void testFleetArc() {
    using R = game::Run;
    FCHECK(fabsf(R::frontX(0.4f, 0.5f) - 0.4f) < 1e-6f);
    const float top = R::frontX(0.4f, 0.0f), bot = R::frontX(0.4f, 1.0f);
    FCHECK(fabsf(top - bot) < 1e-6f);
    // 94 px off centre on a 316 px radius: ~14 px back = ~0.034 of the map width.
    FCHECK(top < 0.4f - 0.03f && top > 0.4f - 0.04f);
    FCHECK(R::frontX(0.4f, 0.25f) > top && R::frontX(0.4f, 0.25f) < 0.4f);
}

void testRunFixes() {
    testFleetArc();
    testIntruders();
    testEnemyFtlReset();
    testEscapeTimer();
    testDistressKnown();
    testDiscardAugment();
    testDuplicateAugments();
    testStore();
    testStoreGen();
    testRunAugments();
    static data::EventDb db;
    {
        core::XmlDoc doc;
        const size_t n = strlen(kXml);
        char* buf = static_cast<char*>(malloc(n));
        memcpy(buf, kXml, n);
        doc.parse(buf, n);
        db.addDocument(doc.ftl());
        db.link();
    }
    static data::TextDb text;
    static data::Blueprints bps;
    data::WeaponBlueprint w;
    w.name = "W_T";
    w.cost = 50;
    bps.addWeaponForTest(w);

    data::ShipLayout L;
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    data::ShipBlueprint bp;
    bp.name = "TEST";
    bp.health = 30;
    bp.weaponSlots = 1;
    bp.crewClasses = {"human"};
    bp.crewCount = 1;

    game::Ship ship;
    ship.init(bp, L);
    FCHECK(ship.addWeapon(bps.weapon("W_T")));  // the only slot
    game::Run run;
    run.shipName = "TEST";
    run.start(bps, db, text, &ship, 11);
    FCHECK(quests(run) == 0);
    FCHECK(run.eventSummary().find("Quest: will appear in the next sector") != std::string::npos);
    FCHECK(run.cargo.size() == 1);  // the gift weapon, no free slot

    // Full cargo: a reward is sold for half price.
    run.cargo.assign(game::Run::kCargoMax, "W_T");
    {
        const int scrap0 = run.scrap;
        game::Ship s2;
        s2.init(bp, L);
        game::Run r2;
        run.snapshot(game::Run::Pending::SectorStart);  // replays GIVER with a full hold
        FCHECK(r2.restore(run.saveBlob, bps, db, text, &s2));
        FCHECK(r2.cargo.size() == size_t(game::Run::kCargoMax));
        FCHECK(r2.scrap == scrap0 + 25);
        FCHECK(r2.eventSummary().find("(cargo full, sold {SCRAP}+25)") != std::string::npos);
    }

    // Full cargo and no free slot: the store refuses a weapon. The synthetic data has no loot
    // weapons, so one is added to every beacon's stock through the save.
    run.choose(0);
    FCHECK(run.phase() == game::Run::Phase::Map);
    run.scrap = 1000;
    run.fuel = 100;
    run.snapshot();
    std::string blob = run.saveBlob;
    for (size_t at = blob.find("\nlinks"); at != std::string::npos; at = blob.find("\nlinks", at + 1))
        blob.insert(blob.find('\n', at + 1), "\nstock 4 W_T Gun 10 0 0 1");  // kind 4 = Weapon
    FCHECK(run.restore(blob, bps, db, text, &ship));  // ship state is reloaded from the blob
    FCHECK(run.cargo.size() == size_t(game::Run::kCargoMax));  // pending quest etc. round-trips
    bool refused = false;
    for (int step = 0; step < 60 && !run.atExit(); ++step) {
        FCHECK(run.jump(towardExit(run)));
        while (run.phase() == game::Run::Phase::Event) run.choose(0);
        if (run.phase() != game::Run::Phase::Store) continue;
        if (!refused) {
            int gun = -1;
            for (int i = 0; i < int(run.store().size()); ++i)
                if (run.store()[size_t(i)].name == "W_T") gun = i;
            const int scrap0 = run.scrap;
            if (gun >= 0) {
                refused = true;
                FCHECK(!run.buy(gun) && run.toast == "Cargo is full.");
                FCHECK(run.scrap == scrap0 && !run.store()[size_t(gun)].soldOut);
                FCHECK(run.cargo.size() == size_t(game::Run::kCargoMax));
            }
        }
        run.leaveStore();
    }
    FCHECK(refused);
    FCHECK(run.atExit());
    run.snapshot();
    game::Ship ship3;
    ship3.init(bp, L);
    game::Run run3;
    FCHECK(run3.restore(run.saveBlob, bps, db, text, &ship3));
    run3.openSectorSelect();
    run3.pickSector(0);
    FCHECK(run3.sector == 2 && quests(run3) == 1);
    // The carried quest sits on a free beacon ahead of the ship: not overtaken, visited, exit,
    // store, nebula or the start (FTL wiki "Beacons"; docs/mechanics/events.md).
    for (int i = 0; i < int(run3.beacons().size()); ++i) {
        const game::Beacon& b = run3.beacons()[size_t(i)];
        if (!b.quest) continue;
        FCHECK(!run3.overtaken(i) && !b.visited && !b.exit && !b.store && !b.nebula && i != run3.current());
        FCHECK(b.x > run3.beacons()[size_t(run3.current())].x);
    }
    // Arriving at the quest beacon plays its event and takes the QUEST tag off the map (FTL).
    run3.fuel = 100;
    while (run3.phase() == game::Run::Phase::Event) run3.choose(0);  // the sector's start event
    for (int step = 0; step < 60 && quests(run3) > 0; ++step) {
        const int next = towardQuest(run3);
        FCHECK(next >= 0);
        if (next < 0) break;
        FCHECK(run3.jump(next));
        while (run3.phase() == game::Run::Phase::Event) run3.choose(0);
        if (run3.phase() == game::Run::Phase::Store) run3.leaveStore();
    }
    FCHECK(quests(run3) == 0);
    FCHECK(run3.beacons()[size_t(run3.current())].visited);
}
