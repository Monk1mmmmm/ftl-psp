// Run fixes: cargo cap, quest carry-over to the next sector. Synthetic XML only.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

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

}  // namespace

void testRunFixes() {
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
        blob.insert(blob.find('\n', at + 1), "\nstock 4 W_T Gun 10 0");  // kind 4 = Weapon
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
}
