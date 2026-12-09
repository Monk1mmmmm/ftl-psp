// Score formula, run counters, crew record counters and profile score lists
// (docs/mechanics/score.md). Synthetic data only.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/xml.h"
#include "data/blueprints.h"
#include "data/events.h"
#include "data/text_db.h"
#include "game/profile.h"
#include "game/run.h"

extern int g_fail, g_pass;
#define SCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

const char* kXml =
    "<FTL>"
    "<event name=\"START_BEACON\"><text>Start here.</text></event>"
    "<event name=\"NOTHING\"><text>Empty space.</text></event>"
    "<sectorDescription name=\"CIVILIAN_SECTOR\" minSector=\"0\">"
    "  <nameList><name id=\"sec_civ\"/></nameList><startEvent>START_BEACON</startEvent>"
    "  <event name=\"NOTHING\" min=\"8\" max=\"8\"/>"
    "</sectorDescription>"
    "<sectorType name=\"CIVILIAN\"><sector>CIVILIAN_SECTOR</sector></sectorType>"
    "</FTL>";

void makeShip(data::ShipBlueprint& bp, data::ShipLayout& L) {
    L = data::ShipLayout{};
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{1, 2, 0, 2, 2};
    L.doors[L.doorCount++] = data::Door{2, 0, 0, 1, true};
    bp = data::ShipBlueprint{};
    bp.name = "TEST";
    bp.health = 30;
    bp.maxPower = 8;
    data::ShipSystemDef ox;
    ox.id = data::SYS_OXYGEN;
    ox.room = 1;
    ox.power = 1;
    ox.start = true;
    bp.systems.push_back(ox);
    bp.crewClasses = {"human", "engi"};
    bp.crewCount = 2;
}

game::ScoreEntry entry(const char* bp, int score) {
    game::ScoreEntry e;
    e.bp = bp;
    e.shipName = "Ship";
    e.score = score;
    e.sector = 3;
    return e;
}

}  // namespace

void testScore() {
    using game::Run;
    // Formula: floor((s + 10 b + 20 k) x D).
    SCHECK(Run::scoreOf(100, 20, 5, Run::kEasy) == 400);
    SCHECK(Run::scoreOf(100, 20, 5, Run::kNormal) == 500);
    SCHECK(Run::scoreOf(100, 20, 5, Run::kHard) == 600);
    SCHECK(Run::scoreOf(1, 0, 0, Run::kNormal) == 1);  // 1.25 rounds down
    SCHECK(Run::scoreOf(3, 0, 0, Run::kHard) == 4);    // 4.5
    SCHECK(Run::scoreOf(0, 1, 1, Run::kEasy) == 30);
    SCHECK(Run::scoreOf(0, 0, 0, Run::kHard) == 0);

    // Masteries: counted once when a skill reaches level 2 by training.
    {
        game::Crew c;
        c.race = "human";
        const int step = game::skillStep("human", game::SK_PILOT);
        for (int i = 0; i < 2 * step + 5; ++i) c.addXp(game::SK_PILOT);
        SCHECK(c.skillLevel(game::SK_PILOT) == 2 && c.masteries == 1);
        game::Crew e = c;
        e.owner = 1;  // enemy crew never train
        e.addXp(game::SK_ENGINES, 100);
        SCHECK(e.masteries == 1);
    }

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
    {  // run counters: first beacon, jumps, hires; saved and restored without double counting
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        Run run;
        run.shipName = "TEST";
        run.start(bps, db, text, &ship, 77);
        SCHECK(run.stats.beaconsExplored == 1 && run.stats.scrapCollected == 0 && run.score() == 12);  // 10 x 1.25
        while (run.phase() == Run::Phase::Event) run.choose(0);
        const int to = run.beacons()[size_t(run.current())].links[0];
        SCHECK(!run.overtaken(to));
        SCHECK(run.jump(to));
        SCHECK(run.stats.beaconsExplored == 2);
        SCHECK(ship.crew(0).jumps == 1 && ship.crew(1).jumps == 1);
        const std::string blob = run.saveBlob;  // the arrival checkpoint (Pending::Arrive)
        game::CrewHire h = run.rollHire("human");
        h.name = "Newbie";
        SCHECK(run.hire(h) >= 0 && run.stats.crewHired == 1);
        ship.crewMut(0).repairs = 4;
        ship.crewMut(1).kills = 3;
        run.snapshot();
        SCHECK(run.crewBest[game::CrewBest::Repairs].value == 4 && run.crewBest[game::CrewBest::Kills].value == 3);
        SCHECK(run.crewBest[game::CrewBest::Jumps].value == 1);

        game::Ship ship2;
        ship2.init(bp, L);
        Run run2;
        SCHECK(run2.restore(blob, bps, db, text, &ship2));
        SCHECK(run2.stats.beaconsExplored == 2);  // the replayed arrival does not count again
        SCHECK(ship2.crew(0).jumps == 1);

        game::Ship ship3;
        ship3.init(bp, L);
        Run run3;
        SCHECK(run3.restore(run.saveBlob, bps, db, text, &ship3));
        SCHECK(run3.stats.crewHired == 1 && run3.stats.beaconsExplored == 2);
        SCHECK(run3.crewBest[game::CrewBest::Repairs].value == 4 && run3.crewBest[game::CrewBest::Repairs].name == ship.crew(0).name);
        bool counters = false;
        for (int i = 0; i < ship3.crewCount(); ++i) counters |= ship3.crew(i).repairs == 4 && ship3.crew(i).jumps == 1;
        SCHECK(counters);
    }
    {  // profile score lists and records
        game::Profile p;
        const int none[4] = {0, 0, 0, 0};
        SCHECK(p.recordRun(entry("PLAYER_SHIP_HARD", 500), none) == 0);
        SCHECK(p.recordRun(entry("PLAYER_SHIP_HARD", 300), none) == 1);
        SCHECK(p.recordRun(entry("PLAYER_SHIP_HARD", 900), none) == 0);
        SCHECK(p.recordRun(entry("PLAYER_SHIP_HARD_2", 100), none) == 3);
        SCHECK(p.recordRun(entry("PLAYER_SHIP_HARD", 200), none) == 3);
        SCHECK(p.recordRun(entry("PLAYER_SHIP_HARD", 50), none) == -1);  // 6th: off the top 5
        SCHECK(p.topScores().size() == 5 && p.topScores()[0].score == 900 && p.topScores()[4].score == 100);
        const std::vector<game::ScoreEntry> a = p.shipBest("PLAYER_SHIP_HARD");
        SCHECK(a.size() == 4 && a[0].score == 900 && a[3].score == 200);  // 50 dropped (4 per ship)
        SCHECK(p.shipBest("PLAYER_SHIP_HARD_2").size() == 1);
        const int rec[4] = {7, 30, 400, 2};
        p.recordRun(entry("PLAYER_SHIP_CIRCLE", 10), rec);
        const int rec2[4] = {5, 40, 100, 1};
        p.recordRun(entry("PLAYER_SHIP_CIRCLE", 20), rec2);
        SCHECK(p.sessionRecord(game::Profile::RecShips) == 7 && p.sessionRecord(game::Profile::RecBeacons) == 40);
        SCHECK(p.sessionRecord(game::Profile::RecScrap) == 400 && p.sessionRecord(game::Profile::RecCrew) == 2);
        p.recordCrew(game::Profile::CrewKills, game::CrewRecord{"Ann Lee", "mantis", false, 12});
        p.recordCrew(game::Profile::CrewKills, game::CrewRecord{"Bob", "human", false, 9});  // not better
        SCHECK(p.crewRecord(game::Profile::CrewKills).name == "Ann Lee" && p.crewRecord(game::Profile::CrewKills).value == 12);

        game::Profile q;
        SCHECK(q.load(p.save()));
        SCHECK(q.topScores().size() == 5 && q.topScores()[0].score == 900 && q.topScores()[0].bp == "PLAYER_SHIP_HARD");
        SCHECK(q.shipBest("PLAYER_SHIP_HARD").size() == 4 && q.shipBest("PLAYER_SHIP_CIRCLE")[0].score == 20);
        SCHECK(q.sessionRecord(game::Profile::RecBeacons) == 40);
        SCHECK(q.crewRecord(game::Profile::CrewKills).name == "Ann Lee" && q.crewRecord(game::Profile::CrewKills).race == "mantis");

        game::Profile old;  // a profile from before the score lists still loads
        SCHECK(old.load("ftlpsp_profile 1\nach ACH_SECTOR_5\nscrap 50\nships 3\nend\n"));
        SCHECK(old.hasAchievement("ACH_SECTOR_5") && old.topScores().empty() && old.sessionRecord(0) == 0);
    }
}
