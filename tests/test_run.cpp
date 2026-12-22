// Event DB + run logic on synthetic XML (no game data needed).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/pak.h"
#include "core/rng.h"
#include "core/serial.h"
#include "core/xml.h"
#include "data/events.h"
#include "data/names.h"
#include "data/text_db.h"
#include "game/achievements.h"
#include "game/enemy_gen.h"
#include "game/profile.h"
#include "game/run.h"

extern int g_fail, g_pass;
#define RCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

const char* kXml =
    "<FTL>"
    "<textList name=\"GREET\"><text>Hello A</text><text>Hello B</text></textList>"
    "<event name=\"START_BEACON\"><text>Start here.</text></event>"
    "<event name=\"FUEL_GIFT\"><text>Fuel!</text><item_modify><item type=\"fuel\" min=\"2\" max=\"2\"/></item_modify></event>"
    "<event name=\"CHOICE\"><text load=\"GREET\"/>"
    "  <choice><text>Take scrap</text><event><text>Got it.</text><item_modify><item type=\"scrap\" min=\"5\" max=\"5\"/></item_modify></event></choice>"
    "  <choice><text>Fuel</text><event load=\"FUEL_GIFT\"/></choice>"
    "  <choice req=\"teleporter\"><text>Beam over</text><event load=\"FUEL_GIFT\"/></choice>"
    "  <choice><text>Leave</text><event/></choice>"
    "</event>"
    "<eventList name=\"ANY\"><event load=\"FUEL_GIFT\"/><event load=\"CHOICE\"/></eventList>"
    "<event name=\"NOTHING\"><text>Empty space.</text></event>"
    "<event name=\"STORE\"><text>A store.</text><store/></event>"
    "<event name=\"FINISH_BEACON\"><text>Exit.</text></event>"
    "<sectorDescription name=\"CIVILIAN_SECTOR\" minSector=\"0\">"
    "  <nameList><name id=\"sec_civ\"/></nameList><startEvent>START_BEACON</startEvent>"
    "  <event name=\"ANY\" min=\"4\" max=\"6\"/><event name=\"STORE\" min=\"1\" max=\"1\"/>"
    "</sectorDescription>"
    "<sectorType name=\"CIVILIAN\"><sector>CIVILIAN_SECTOR</sector></sectorType>"
    "<event name=\"LAST_STAND_START\"><text>War room.</text><item_modify><item type=\"fuel\" min=\"10\" max=\"10\"/></item_modify></event>"
    "<event name=\"FEDERATION_BASE\"><text>Base.</text></event>"
    "<event name=\"BOSS_TEXT_1\"><text>The flagship!</text></event>"
    "<event name=\"BOSS_TEXT_2\"><text>Stage two.</text></event>"
    "<event name=\"BOSS_TEXT_3\"><text>Stage three.</text></event>"
    "<event name=\"BOSS_ESCAPED\"><text>It escaped.</text></event>"
    "<event name=\"BOSS_AUTOMATED\"><text>AI took over.</text></event>"
    "<event name=\"BOSS_DESTROYED\"><text>You did it.</text></event>"
    "<event name=\"BOSS_NEUTRAL\"><text>Quiet.</text></event>"
    "<imageList name=\"BG_DARK\"><img w=\"1280\" h=\"720\">stars/a.png</img><img w=\"1280\">stars/b.png</img></imageList>"
    "<imageList name=\"BG_DARK\" ui=\"ipad\"><img w=\"1024\" h=\"768\">ipad/stars/a.png</img></imageList>"
    "<event name=\"DARK_BEACON\"><img back=\"BG_DARK\" planet=\"NONE\"/><text planet=\"PLANET_GAS\">Dark.</text></event>"
    "<sectorDescription name=\"FINAL\" minSector=\"7\" unique=\"true\">"
    "  <nameList><name id=\"sec_final\"/></nameList><startEvent>BOSS_NEUTRAL</startEvent>"
    "  <event name=\"BOSS_NEUTRAL\" min=\"7\" max=\"10\"/><event name=\"STORE\" min=\"1\" max=\"1\"/>"
    "</sectorDescription>"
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
    data::ShipSystemDef sh;
    sh.id = data::SYS_SHIELDS;
    sh.room = 0;
    sh.power = 2;
    sh.start = true;
    bp.systems.push_back(sh);
    data::ShipSystemDef ox;  // ships without an oxygen system are airless
    ox.id = data::SYS_OXYGEN;
    ox.room = 1;
    ox.power = 1;
    ox.start = true;
    bp.systems.push_back(ox);
    bp.crewClasses = {"human"};
    bp.crewCount = 1;
}

}  // namespace

void testRun() {
    static data::EventDb db;
    {
        core::XmlDoc doc;
        size_t n = strlen(kXml);
        char* buf = static_cast<char*>(malloc(n));
        memcpy(buf, kXml, n);
        doc.parse(buf, n);
        db.addDocument(doc.ftl());
        db.link();
    }
    static data::TextDb text;  // empty: ids come back as-is
    core::Rng rng(7, 1);
    {  // references, lists, text lists
        data::EventRef r = db.find("CHOICE");
        RCHECK(r.kind == data::EventRef::Event);
        int idx = db.resolve(r, rng);
        RCHECK(idx >= 0 && db.event(idx).choices.size() == 4);
        RCHECK(db.event(idx).choices[1].event.kind == data::EventRef::Event);  // linked by name
        RCHECK(db.event(idx).choices[0].event.kind == data::EventRef::Event);  // inline
        std::string t = db.text(db.event(idx).text, text, rng);
        RCHECK(t == "Hello A" || t == "Hello B");
        bool sawFuel = false, sawChoice = false;
        for (int k = 0; k < 40; ++k) {
            int e = db.resolve(db.find("ANY"), rng);
            sawFuel |= e >= 0 && db.event(e).name == "FUEL_GIFT";
            sawChoice |= e >= 0 && db.event(e).name == "CHOICE";
        }
        RCHECK(sawFuel && sawChoice);
    }
    {  // backdrop image lists (iPad variant ignored) and per-event overrides
        const std::vector<data::ListImage>* l = db.imageList("BG_DARK");
        RCHECK(l && l->size() == 2 && (*l)[0].path == "img/stars/a.png" && (*l)[0].w == 1280 && (*l)[0].h == 720);
        RCHECK(l && (*l)[1].h == 1280);  // h defaults to w
        RCHECK(!db.imageList("PLANET"));
        const data::EventRef r = db.find("DARK_BEACON");
        RCHECK(r.kind == data::EventRef::Event);
        if (r.kind == data::EventRef::Event) {
            const data::EventDef& e = db.event(r.index);
            RCHECK(e.imgBack == "BG_DARK" && e.imgPlanet == "NONE" && e.text.planet == "PLANET_GAS");
        }
        RCHECK(db.resolve(db.find("MISSING"), rng) == -1);
        RCHECK(db.sector("CIVILIAN_SECTOR") && db.sector("CIVILIAN_SECTOR")->events.size() == 2);
    }
    {  // the Last Stand: base, flagship moving every 2nd turn, base falls after 3 turns there
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        game::Run run;
        run.start(bps, db, text, &ship, 5);
        run.choose(0);
        const int fuel0 = run.fuel;
        run.devGotoFinal();
        RCHECK(run.finalSector() && run.sector == 8);
        RCHECK(run.eventText() == "War room." && run.fuel == fuel0 + 10);
        run.choose(0);
        RCHECK(run.phase() == game::Run::Phase::Map);
        const auto& bs = run.beacons();
        const int base = run.baseBeacon();
        RCHECK(base >= 0 && bs[size_t(base)].base);
        int exits = 0, rightmost = 0, warned = 0;
        for (int i = 0; i < int(bs.size()); ++i) {
            exits += bs[size_t(i)].exit;
            warned += bs[size_t(i)].warn;
            if (bs[size_t(i)].x > bs[size_t(rightmost)].x) rightmost = i;
        }
        RCHECK(exits == 0 && warned == 2);
        RCHECK(run.flagship() == rightmost && run.flagshipNext() >= 0);
        RCHECK(!run.flagshipJumpsNext());
        RCHECK(run.fleetNextX() < 0);  // no sweeping fleet band in this sector
        // Turn 1: warned beacons fall, flagship prepares; turn 2: it jumps along its line.
        const int next = run.flagshipNext();
        std::vector<int> warn;
        for (int i = 0; i < int(bs.size()); ++i) if (bs[size_t(i)].warn) warn.push_back(i);
        run.waitTurn();
        for (int w : warn) RCHECK(run.overtaken(w));
        RCHECK(run.flagship() == rightmost && run.flagshipJumpsNext());
        run.waitTurn();
        if (run.phase() == game::Run::Phase::Map) RCHECK(run.flagship() == next);
        // Keep waiting: it reaches the base and destroys it (unless it runs into us first).
        // The countdown shows 3 on the turn it arrives and the base falls 3 turns later
        // ("spends three consecutive turns there", text "boss_jumps").
        bool boss = false;
        int arrived = -1, k = 0;
        for (; k < 40 && run.phase() == game::Run::Phase::Map; ++k) {
            run.waitTurn();
            while (run.phase() == game::Run::Phase::Event && run.overtaken(run.current())) run.choose(0);  // rebel fight
            boss |= run.bossFight();
            if (run.phase() == game::Run::Phase::Combat) break;
            if (run.phase() != game::Run::Phase::Map) continue;
            if (run.flagship() == base) {
                if (arrived < 0) arrived = k;
                RCHECK(run.baseTurnsLeft() == 3 - (k - arrived));
            } else {
                RCHECK(run.baseTurnsLeft() == -1);
            }
        }
        if (!boss && run.phase() == game::Run::Phase::GameOver)
            RCHECK(!run.won() && run.baseTurns() >= 3 && arrived >= 0 && k - 1 - arrived == 3);
        else RCHECK(run.eventText() == "The flagship!");  // it came to us (no boss blueprint here)
    }
    {  // flagship stages: artillery charge, AI takeover, escape after stages 1-2, victory after 3
        static data::Blueprints bps;
        data::WeaponBlueprint art;
        art.name = "ART_T";
        art.kind = data::WeaponType::Laser;
        art.damage = 1;
        art.cooldown = 20;
        bps.addWeaponForTest(art);
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        for (int ph = 1; ph <= 3; ++ph) {
            data::ShipBlueprint boss = bp;
            char n[32];
            snprintf(n, sizeof n, "BOSS_%d_NORMAL_DLC", ph);
            boss.name = n;
            boss.crewClasses.clear();
            boss.crewCount = 0;
            data::ShipSystemDef a;
            a.id = data::SYS_ARTILLERY;
            a.room = 1;
            a.power = 2;
            a.start = true;
            a.weapon = "ART_T";
            boss.systems.push_back(a);
            bps.addShipForTest(boss);
        }
        game::Ship ship;
        ship.setSide(0);
        ship.init(bp, L, &bps);
        game::Run run;
        run.start(bps, db, text, &ship, 11);
        if (ship.crewCount() == 0) ship.addCrewMember("human");
        for (int i = 0; i < ship.crewCount(); ++i) ship.crewMut(i).name = "C" + std::to_string(i);
        run.choose(0);
        run.devGotoFinal();
        run.choose(0);
        // Fly at the flagship (shortest path each turn) until we meet it.
        for (int k = 0; k < 40 && !run.bossFight(); ++k) {
            while (run.phase() == game::Run::Phase::Event && !run.bossFight()) run.choose(0);
            if (run.phase() != game::Run::Phase::Map) break;
            const auto& bs = run.beacons();
            std::vector<int> d(bs.size(), -1), q{run.flagship()};
            d[size_t(run.flagship())] = 0;
            for (size_t i = 0; i < q.size(); ++i)
                for (int l : bs[size_t(q[i])].links)
                    if (d[size_t(l)] < 0) { d[size_t(l)] = d[size_t(q[i])] + 1; q.push_back(l); }
            int to = -1;
            for (int l : bs[size_t(run.current())].links)
                if (to < 0 || d[size_t(l)] < d[size_t(to)]) to = l;
            run.jump(to);
        }
        RCHECK(run.bossFight() && run.eventText() == "The flagship!");
        for (int ph = 1; ph <= 3 && run.bossFight(); ++ph) {
            while (run.phase() == game::Run::Phase::Event) run.choose(0);
            RCHECK(run.wantsCombat());
            RCHECK(run.enemyBlueprint().crewCount == (ph == 1 ? 11 : run.enemyBlueprint().crewCount));
            game::Ship enemy;
            enemy.setSide(1);
            enemy.init(run.enemyBlueprint(), L, &bps);
            run.applyEnemyStatus(enemy);
            RCHECK(enemy.aiTakeover() && enemy.artillery().size() == 1);
            if (ph == 1) {  // one crewman stands in the gun's room
                int inGun = 0;
                for (int i = 0; i < enemy.crewCount(); ++i) inGun += enemy.crew(i).room == 1;
                RCHECK(inGun >= 1);
            }
            if (ph == 3) RCHECK(enemy.superShield() == 12);
            game::Battle battle;
            battle.start(&ship, &enemy, 5, &bps);
            run.combatLoaded();
            // Artillery at power 2: charges in cooldown x 1.0 = 20 s. (main.cpp ticks ships, then battle)
            auto step = [&] {
                ship.tick(0.1f);
                enemy.tick(0.1f);
                battle.tick(0.1f);
            };
            for (int i = 0; i < 19 * 10; ++i) step();
            const bool early = enemy.artillery()[0].charged() || enemy.artillery()[0].shotsLeft > 0;
            for (int i = 0; i < 2 * 10 && enemy.artillery()[0].shotsLeft == 0 && battle.projectiles().empty(); ++i) step();
            if (ph == 1) RCHECK(!early && enemy.artillery()[0].shotsLeft + int(battle.projectiles().size()) > 0);
            if (ph == 1) {  // all crew dead: AI takes over, the fight goes on
                for (int i = 0; i < enemy.crewCount(); ++i) {
                    enemy.crewMut(i).hp = 0;
                    enemy.crewMut(i).alive = false;
                }
                battle.tick(0.1f);
                RCHECK(enemy.automated() && battle.result() == game::Battle::Result::None);
                run.tickCombat(0.1f, battle, enemy);
                RCHECK(run.eventText() == "AI took over.");
                run.choose(0);
                RCHECK(run.phase() == game::Run::Phase::Combat);
            }
            if (ph == 3) {  // power surge: 3 volleys of 7 lasers, then the Zoltan shield comes back
                battle.setPowerSurge(game::Battle::surgeForShip(run.enemyBlueprint().name));
                RCHECK(battle.powerSurge() == game::Battle::Surge::Lasers);
                RCHECK(game::Battle::surgeForShip("BOSS_2_NORMAL_DLC") == game::Battle::Surge::Drones);
                RCHECK(game::Battle::surgeForShip("REBEL_FAT") == game::Battle::Surge::None);
                RCHECK(battle.surgeTimer() >= 20 && battle.surgeTimer() <= 30);
                enemy.setSuperShield(0, 12);
                int surges = 0, warnTicks = 0;
                size_t maxProj = 0;
                for (int i = 0; i < 4 * 31 * 10 && surges < 4; ++i) {
                    step();
                    warnTicks += battle.surgeWarning();
                    for (const auto& e : battle.events()) surges += e.kind == game::Battle::Event::PowerSurge;
                    battle.events().clear();
                    maxProj = battle.projectiles().size() > maxProj ? battle.projectiles().size() : maxProj;
                    ship.repairHull(100);
                    for (int c = 0; c < ship.crewCount(); ++c)
                        if (ship.crew(c).alive) ship.crewMut(c).hp = 100;
                    if (surges < 3) RCHECK(enemy.superShield() == 0);
                }
                if (surges != 4 || enemy.superShield() != 12 || maxProj < 7)
                    fprintf(stderr, "surge: %d zs %d proj %d warn %d result %d timer %.1f\n", surges, enemy.superShield(),
                            int(maxProj), warnTicks, int(battle.result()), battle.surgeTimer());
                RCHECK(surges == 4 && enemy.superShield() == 12 && maxProj >= 7);
                RCHECK(warnTicks >= 4 * 49 && warnTicks <= 4 * 51);  // 5 s warning before each
            }
            enemy.damageHull(100);
            battle.tick(0.1f);
            if (ph == 3) ship.crewMut(0).alive = false;  // lost during the last stage: still in the credits
            bool ended = false;
            int waited = 0;
            for (int i = 0; i < 100 && !ended; ++i, ++waited) {
                ended = run.tickCombat(0.1f, battle, enemy);
                if (!ended) RCHECK(run.flagshipFalling() == (ph == 3));  // victory music from hull 0 on
                if (i == 20) {  // no jumping away from the explosion (it would undo the win)
                    ship.setFtlCharge(1.0f);
                    for (int l : run.beacons()[size_t(run.current())].links) RCHECK(!run.fleeTo(l));
                }
            }
            RCHECK(ended && float(waited) * 0.1f > game::kWreckTime);  // the wreck is gone before the dialog
            if (ph < 3) {
                RCHECK(run.eventText() == "It escaped." && run.bossPhase() == ph + 1);
                RCHECK(run.flagship() != run.current());
                run.choose(0);
                // Catch it again: it is one link away (wait if it comes to us).
                for (int k = 0; k < 40 && !run.bossFight(); ++k) {
                    while (run.phase() == game::Run::Phase::Event && !run.bossFight()) run.choose(0);
                    if (run.phase() != game::Run::Phase::Map) break;
                    bool linked = false;
                    for (int l : run.beacons()[size_t(run.current())].links) linked |= l == run.flagship();
                    if (linked && run.fuel > 0) run.jump(run.flagship());
                    else run.waitTurn();
                }
                RCHECK(run.bossFight());
            } else {
                // No BOSS_DESTROYED dialog: straight to the end.
                RCHECK(run.phase() == game::Run::Phase::GameOver && run.won() && run.eventText() != "You did it.");
                RCHECK(!run.finalCrew.empty() && run.finalCrew[0] == "C0");
            }
        }
    }
    {  // Last Stand state survives a save
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        game::Run run;
        run.start(bps, db, text, &ship, 6);
        run.choose(0);
        run.devGotoFinal();
        run.choose(0);
        run.waitTurn();
        run.snapshot();
        const std::string blob = run.saveBlob;
        game::Ship ship2;
        ship2.init(bp, L);
        game::Run r2;
        RCHECK(r2.restore(blob, bps, db, text, &ship2));
        RCHECK(r2.finalSector() && r2.flagship() == run.flagship() && r2.flagshipNext() == run.flagshipNext());
        RCHECK(r2.flagshipJumpsNext() == run.flagshipJumpsNext() && r2.baseBeacon() == run.baseBeacon());
        int same = 0;
        for (size_t i = 0; i < run.beacons().size(); ++i)
            same += r2.beacons()[i].rebel == run.beacons()[i].rebel && r2.beacons()[i].warn == run.beacons()[i].warn;
        RCHECK(same == int(run.beacons().size()));
    }
    {  // run: map, jump, events, store
        static data::Blueprints bps;  // empty (no loot)
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        game::Run run;
        run.start(bps, db, text, &ship, 99);
        RCHECK(run.phase() == game::Run::Phase::Event);
        RCHECK(run.eventText() == "Start here.");
        run.choose(0);
        RCHECK(run.phase() == game::Run::Phase::Map);
        const auto& bs = run.beacons();
        RCHECK(bs.size() >= 18 && bs.size() <= 24);
        // all beacons reachable, exactly one exit
        std::vector<char> seen(bs.size(), 0);
        std::vector<int> q{run.current()};
        seen[size_t(run.current())] = 1;
        for (size_t i = 0; i < q.size(); ++i)
            for (int l : bs[size_t(q[i])].links)
                if (!seen[size_t(l)]) { seen[size_t(l)] = 1; q.push_back(l); }
        RCHECK(q.size() == bs.size());
        int exits = 0, stores = 0;
        for (const game::Beacon& b : bs) { exits += b.exit; stores += b.store; }
        RCHECK(exits == 1 && stores == 1);
        // jump: fuel -1, fleet advances, an event opens
        int fuel0 = run.fuel;
        float fleet0 = run.fleetX();
        int target = bs[size_t(run.current())].links[0];
        const float predicted = run.fleetNextX(target);  // map preview line
        for (int i = 0; i < int(bs.size()); ++i)          // nebula beacons slow the fleet
            RCHECK(run.fleetStep(i) == (bs[size_t(i)].nebula ? run.fleetStep(-1) * 0.5f : run.fleetStep(-1)));
        RCHECK(run.canJump(target));
        RCHECK(run.jump(target));
        RCHECK(run.current() == target);
        RCHECK(run.fleetX() > fleet0);
        RCHECK(run.fleetX() - predicted < 1e-6f && predicted - run.fleetX() < 1e-6f);
        RCHECK(run.phase() == game::Run::Phase::Event);
        int fuelAfterJump = fuel0 - 1;
        // Walk through dialogs choosing the first option until back on the map.
        for (int k = 0; k < 10 && run.phase() == game::Run::Phase::Event; ++k) run.choose(0);
        RCHECK(run.phase() == game::Run::Phase::Map || run.phase() == game::Run::Phase::Store);
        RCHECK(run.fuel >= fuelAfterJump);
        // Requirement-gated choice hidden without a teleporter.
        int ci = db.resolve(db.find("CHOICE"), rng);
        bool any = false;
        for (const data::ChoiceDef& c : db.event(ci).choices) any |= c.req == "teleporter";
        RCHECK(any);
        // Store: find the store beacon path isn't needed; test buying via a fresh store phase.
        game::Run run2;
        run2.start(bps, db, text, &ship, 5);
        run2.choose(0);
        // Can't jump to a non-neighbour.
        int far = -1;
        for (int i = 0; i < int(run2.beacons().size()); ++i) {
            bool lk = i == run2.current();
            for (int l : run2.beacons()[size_t(run2.current())].links) lk |= l == i;
            if (!lk) { far = i; break; }
        }
        RCHECK(far >= 0 && !run2.canJump(far));
        // Determinism: same seed -> same map.
        game::Run a, b;
        a.start(bps, db, text, &ship, 1234);
        b.start(bps, db, text, &ship, 1234);
        bool same = a.beacons().size() == b.beacons().size();
        for (size_t i = 0; same && i < a.beacons().size(); ++i)
            same = a.beacons()[i].x == b.beacons()[i].x && a.beacons()[i].event == b.beacons()[i].event;
        RCHECK(same);
    }
    {  // choice previews + choices you can't afford are disabled
        static data::EventDb db2;
        const char* x =
            "<FTL><event name=\"START_BEACON\"><text>Trade?</text>"
            "<choice><text>Pay a lot</text><event><item_modify><item type=\"fuel\" min=\"-20\" max=\"-20\"/></item_modify></event></choice>"
            "<choice><text>Pay a little</text><event><item_modify><item type=\"fuel\" min=\"-2\" max=\"-1\"/>"
            "<item type=\"scrap\" min=\"10\" max=\"20\"/></item_modify></event></choice>"
            "<choice><text>Leave</text><event/></choice></event>"
            "<event name=\"NOTHING\"><text>x</text></event>"
            "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>";
        core::XmlDoc doc;
        size_t n = strlen(x);
        char* buf = static_cast<char*>(malloc(n));
        memcpy(buf, x, n);
        doc.parse(buf, n);
        db2.addDocument(doc.ftl());
        db2.link();
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        game::Run run;
        run.start(bps, db2, text, &ship, 1);
        RCHECK(run.choices().size() == 3);
        RCHECK(run.choices()[0].disabled && run.choices()[0].preview == "{FUEL}-20");
        // Amounts are fixed when the dialog opens: the preview shows them, choosing applies them.
        const std::vector<int>& rl = run.choices()[1].rolls;
        RCHECK(rl.size() == 2 && rl[0] >= -2 && rl[0] <= -1 && rl[1] >= 10 && rl[1] <= 20);
        char want[64];
        snprintf(want, sizeof want, "{FUEL}%+d, {SCRAP}%+d", rl.size() == 2 ? rl[0] : 0, rl.size() == 2 ? rl[1] : 0);
        RCHECK(!run.choices()[1].disabled && run.choices()[1].preview == want);
        const int df = rl.size() == 2 ? rl[0] : 0, ds = rl.size() == 2 ? rl[1] : 0;
        int fuel0 = run.fuel, scrap0 = run.scrap;
        run.choose(0);  // refused
        RCHECK(run.phase() == game::Run::Phase::Event && run.fuel == fuel0 && !run.toast.empty());
        run.choose(1);
        RCHECK(run.fuel == fuel0 + df && run.scrap == scrap0 + ds);
    }
    {  // a choice leading to a random list is still refused when its outcome costs too much;
       // <upgrade system="reactor"> adds a reactor bar
        static data::EventDb db3;
        const char* x =
            "<FTL><event name=\"START_BEACON\"><text>Trader.</text>"
            "<choice><text>Buy</text><event load=\"TRADER_LIST\"/></choice>"
            "<choice><text>Help the engineer</text><event><text>Done.</text><upgrade amount=\"1\" system=\"reactor\"/></event></choice>"
            "<choice><text>Leave</text><event/></choice></event>"
            "<eventList name=\"TRADER_LIST\">"
            "<event><text>a</text><item_modify><item type=\"scrap\" min=\"-45\" max=\"-45\"/></item_modify></event>"
            "<event><text>b</text><item_modify><item type=\"scrap\" min=\"-45\" max=\"-45\"/></item_modify></event>"
            "</eventList>"
            "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>";
        core::XmlDoc doc;
        size_t n = strlen(x);
        char* buf = static_cast<char*>(malloc(n));
        memcpy(buf, x, n);
        doc.parse(buf, n);
        db3.addDocument(doc.ftl());
        db3.link();
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        game::Run run;
        run.start(bps, db3, text, &ship, 3);  // Normal: 10 scrap
        RCHECK(run.choices().size() == 3);
        const int scrap0 = run.scrap;
        RCHECK(scrap0 < 45);
        // Not hidden: the rolled list outcome's cost is shown (as the original does).
        RCHECK(run.choices()[0].disabled && run.choices()[0].preview == "{SCRAP}-45");
        run.choose(0);  // refused
        RCHECK(run.phase() == game::Run::Phase::Event && run.scrap == scrap0);
        const int r0 = ship.reactorBase();
        run.choose(1);
        RCHECK(ship.reactorBase() == r0 + 1);
        RCHECK(run.eventSummary().find("Reactor +1") != std::string::npos);
    }
    {  // event effects audit: hidden previews, max_group, steal, removeCrew, traitor, remove,
       // autoReward MEDIUM, effects-only follow-ups
        static data::EventDb db4;
        const char* x =
            "<FTL><event name=\"START_BEACON\"><text>Start.</text>"
            "<choice hidden=\"true\"><text>Hidden</text><event><text>h</text><item_modify><item type=\"scrap\" min=\"-5\" max=\"-5\"/></item_modify></event></choice>"
            "<choice req=\"shields\" max_lvl=\"1\" max_group=\"0\"><text>LowShield</text><event><text>l</text></event></choice>"
            "<choice req=\"shields\" max_lvl=\"5\" max_group=\"0\"><text>AnyShield</text><event><text>a</text></event></choice>"
            "<choice req=\"shields\" max_lvl=\"8\" max_group=\"0\"><text>AlsoShield</text><event><text>b</text></event></choice>"
            "<choice><text>Rob</text><event><text>Robbed.</text>"
            "<item_modify steal=\"true\"><item type=\"scrap\" min=\"-45\" max=\"-45\"/></item_modify>"
            "<choice><text>On</text><event load=\"STEP2\"/></choice></event></choice></event>"
            "<event name=\"STEP2\"><text>Two.</text><removeCrew class=\"engi\"><clone>true</clone><text>Cloned!</text></removeCrew>"
            "<choice><text>On</text><event load=\"STEP3\"/></choice></event>"
            "<event name=\"STEP3\"><text>Three.</text><crewMember amount=\"-1\" class=\"traitor\"/>"
            "<choice><text>On</text><event load=\"STEP4\"/></choice></event>"
            "<event name=\"STEP4\"><text>Four.</text><remove name=\"TEST_AUG\"/><autoReward level=\"MEDIUM\">scrap_only</autoReward>"
            "<status type=\"limit\" target=\"player\" system=\"engine\" amount=\"1\"/>"
            "<choice><text>On</text><event><modifyPursuit amount=\"2\"/></event></choice></event>"
            "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>";
        core::XmlDoc doc;
        size_t n = strlen(x);
        char* buf = static_cast<char*>(malloc(n));
        memcpy(buf, x, n);
        doc.parse(buf, n);
        db4.addDocument(doc.ftl());
        db4.link();
        const data::EventDef& s4 = db4.event(db4.find("STEP4").index);
        RCHECK(s4.rewardLevel == "MED" && s4.status.size() == 1 && s4.status[0].system == "engines");
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        ship.addCrewMember("engi");
        ship.addCrewMember("engi");
        ship.augments().push_back("TEST_AUG");
        game::Run run;
        run.start(bps, db4, text, &ship, 9);  // Normal: 10 scrap; shields at level 2
        auto living = [&](const char* race) {
            int k = 0;
            for (int i = 0; i < ship.crewCount(); ++i)
                k += ship.crew(i).alive && !ship.hostile(ship.crew(i)) && (!race || ship.crew(i).race == race);
            return k;
        };
        const auto& ch = run.choices();
        // Ungrouped first; of group 0 only the first valid (AnyShield: shields 2 > max_lvl 1).
        RCHECK(ch.size() == 3 && ch[0].text == "Hidden" && ch[1].text == "Rob" && ch[2].text == "AnyShield");
        RCHECK(ch.size() == 3 && ch[0].preview.empty() && !ch[0].disabled);  // hidden: no preview
        RCHECK(ch.size() == 3 && !ch[1].disabled);                          // steal: never refused
        run.choose(1);
        RCHECK(run.scrap == 0 && run.eventSummary().find("{SCRAP}-10") != std::string::npos);
        const int crew0 = living(nullptr);
        run.choose(0);  // STEP2: an engi dies (no clone bay)
        RCHECK(living("engi") == 1 && living(nullptr) == crew0 - 1 && run.eventText() == "Two.");
        run.choose(0);  // STEP3: a traitor
        RCHECK(living(nullptr) == crew0 - 2 && run.eventSummary().find("hostile") != std::string::npos);
        run.choose(0);  // STEP4: the augment is taken, medium scrap reward
        RCHECK(ship.augments().empty() && run.scrap >= 12 && run.scrap <= 19);
        const float fx = run.fleetX();
        run.choose(0);  // a text-less follow-up: pursuit applied, dialog closed
        RCHECK(run.fleetX() > fx && run.phase() != game::Run::Phase::Event);
    }
    {  // crew offers: rolled with the preview (race, skills), the hire gets exactly that
        static data::EventDb db5;
        const char* x =
            "<FTL><event name=\"START_BEACON\"><text>Start.</text>"
            "<choice><text>Hire</text><event><text>Hired.</text><crewMember amount=\"1\" class=\"mantis\" pilot=\"2\" repair=\"1\"/></event></choice>"
            "<choice><text>Vet</text><event><text>Vet.</text><crewMember amount=\"1\" class=\"rock\" all_skills=\"1\"/></event></choice>"
            "</event>"
            "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription></FTL>";
        core::XmlDoc doc;
        size_t n = strlen(x);
        char* buf = static_cast<char*>(malloc(n));
        memcpy(buf, x, n);
        doc.parse(buf, n);
        db5.addDocument(doc.ftl());
        db5.link();
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        game::Run run;
        run.start(bps, db5, text, &ship, 11);
        const auto& ch = run.choices();
        RCHECK(ch.size() == 2 && ch[0].hires.size() == 1 && ch[0].showHires);
        RCHECK(ch.size() == 2 && ch[0].hires[0].race == "mantis" && ch[0].hires[0].skill[game::SK_PILOT] == 2 &&
               ch[0].hires[0].skill[game::SK_REPAIR] == 1 && ch[0].hires[0].skill[game::SK_WEAPONS] == 0);
        RCHECK(ch.size() == 2 && ch[0].preview.find("crew") == std::string::npos);  // shown as the crewman instead
        RCHECK(ch.size() == 2 && ch[1].hires[0].skill[game::SK_COMBAT] == 1 && ch[1].hires[0].skill[game::SK_PILOT] == 1);
        const int before = ship.crewCount();
        run.choose(0);
        RCHECK(ship.crewCount() == before + 1);
        const game::Crew& c = ship.crew(ship.crewCount() - 1);
        RCHECK(c.race == "mantis" && c.skillLevel(game::SK_PILOT) == 2 && c.skillLevel(game::SK_REPAIR) == 1 &&
               c.skillLevel(game::SK_SHIELDS) == 0);
        // Random training: 8 % x sector, never above mastery.
        int trained = 0;
        for (int i = 0; i < 400; ++i) {
            const game::CrewHire h = run.rollHire("human");
            int any = 0;
            for (int k = 0; k < game::SK_COUNT; ++k) {
                RCHECK(h.skill[k] >= 0 && h.skill[k] <= 2);
                any |= h.skill[k];
            }
            trained += any != 0;
        }
        RCHECK(trained > 10 && trained < 70);  // sector 1: ~8 %
    }
    {  // crew names from names.xml (English lists only)
        static data::NameDb names;
        const char* x =
            "<FTL><nameList race=\"human\" sex=\"male\"><name>Bob</name><name short=\"Mort\">Mortravenxyz</name></nameList>"
            "<nameList race=\"human\" sex=\"female\"><name>Ann</name></nameList>"
            "<nameList race=\"human\" sex=\"male\" language=\"de\"><name>Hans</name></nameList></FTL>";
        core::XmlDoc doc;
        size_t n = strlen(x);
        char* buf = static_cast<char*>(malloc(n));
        memcpy(buf, x, n);
        doc.parse(buf, n);
        names.addDocument(doc.ftl());
        RCHECK(names.size() == 3);
        core::Rng r(3, 1);
        bool sawShort = false, sawHans = false;
        for (int i = 0; i < 50; ++i) {
            std::string m = names.pick(r, false);
            sawShort |= m == "Mort";
            sawHans |= m == "Hans";
        }
        RCHECK(sawShort && !sawHans && names.pick(r, true) == "Ann");
        {  // a language with its own lists uses only those; one without falls back to English
            data::NameDb de, ja;
            de.addDocument(doc.ftl(), "de");
            ja.addDocument(doc.ftl(), "ja");
            RCHECK(de.size() == 1 && de.pick(r, false) == "Hans" && de.pick(r, true) == "Hans");
            RCHECK(ja.size() == 3);
        }
        data::NameDb::setGlobal(&names);
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.seedNames(9);
        ship.init(bp, L);
        const std::string& nm = ship.crew(0).name;
        RCHECK(nm == "Bob" || nm == "Mort" || nm == "Ann");
        RCHECK(ship.crew(0).female == (nm == "Ann"));
        data::NameDb::setGlobal(nullptr);
    }
    {  // crew stations: defaults = start tile, return after a move order, save new stations
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        bp.crewClasses = {"human", "engi"};
        game::Ship ship;
        ship.init(bp, L);
        RCHECK(ship.crewCount() == 2);
        const int sx0 = ship.crew(0).stationX, sy0 = ship.crew(0).stationY;
        RCHECK(sx0 == ship.crew(0).tileX && sy0 == ship.crew(0).tileY);
        const int other = ship.crew(0).room == 0 ? 1 : 0;
        RCHECK(ship.moveCrew(0, other));
        for (int k = 0; k < 600; ++k) ship.tick(1.0f / 60.0f);
        RCHECK(ship.crew(0).room == other && ship.crew(0).stationX == sx0);
        ship.returnToStations();
        RCHECK(ship.crew(0).destX == sx0 && ship.crew(0).destY == sy0);
        for (int k = 0; k < 600; ++k) ship.tick(1.0f / 60.0f);
        RCHECK(ship.crew(0).tileX == sx0 && ship.crew(0).tileY == sy0);
        // Swap: each crew member's station is the other's tile.
        const int ax = ship.crew(0).destX, ay = ship.crew(0).destY, bx = ship.crew(1).destX, by = ship.crew(1).destY;
        ship.crewMut(0).stationX = bx;
        ship.crewMut(0).stationY = by;
        ship.crewMut(1).stationX = ax;
        ship.crewMut(1).stationY = ay;
        ship.returnToStations();
        RCHECK(ship.crew(0).destX == bx && ship.crew(0).destY == by && ship.crew(1).destX == ax && ship.crew(1).destY == ay);
        for (int k = 0; k < 900; ++k) ship.tick(1.0f / 60.0f);
        ship.saveStations();
        RCHECK(ship.crew(0).stationX == bx && ship.crew(0).stationY == by);
        // Saved stations survive a save file.
        core::SaveWriter w;
        ship.saveState(w);
        game::Ship ship2;
        ship2.init(bp, L);
        core::SaveReader r(w.str());
        static data::Blueprints noBps;
        RCHECK(ship2.loadState(r, noBps));
        RCHECK(ship2.crew(0).stationX == bx && ship2.crew(0).stationY == by);
    }
    {  // serialization helpers
        core::SaveWriter w;
        w.key("k").s("a b%c\nd").s("").i(-5).f(0.25f).u64(18000000000000000000ull);
        core::SaveReader r(w.str());
        RCHECK(r.next() && r.is("k") && r.count() == 5);
        RCHECK(r.s(0) == "a b%c\nd" && r.s(1).empty() && r.i(2) == -5 && r.f(3) == 0.25f &&
               r.u64(4) == 18000000000000000000ull);
        RCHECK(!r.next());
    }
    {  // difficulty: starting scrap, saved with the run
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        const int want[3] = {30, 10, 0};
        for (int d = 0; d < 3; ++d) {
            game::Ship ship;
            ship.init(bp, L);
            game::Run run;
            run.shipName = "TEST";
            run.difficulty = d;
            run.start(bps, db, text, &ship, 77);
            RCHECK(run.scrap == want[d] && run.fuel == 16);
            game::Ship ship2;
            ship2.init(bp, L);
            game::Run run2;
            RCHECK(run2.restore(run.saveBlob, bps, db, text, &ship2) && run2.difficulty == d);
        }
    }
    {  // enemy generation by sector and difficulty (enemy_gen.cpp rules)
        static data::Blueprints bps;
        data::ShipBlueprint e;
        e.name = "TEST_ENEMY";
        e.health = 10;
        e.crewCount = 3;
        e.crewMax = 6;
        e.crewClasses = {"human", "human", "human"};
        auto sys = [&](data::SystemId id, int power, int max, bool start) {
            data::ShipSystemDef s;
            s.id = id;
            s.room = int(e.systems.size());
            s.power = power;
            s.maxPower = max;
            s.start = start;
            e.systems.push_back(s);
        };
        sys(data::SYS_SHIELDS, 2, 8, true);
        sys(data::SYS_WEAPONS, 2, 8, true);
        sys(data::SYS_ENGINES, 2, 5, true);
        sys(data::SYS_PILOT, 1, 3, true);
        sys(data::SYS_MEDBAY, 1, 2, false);
        core::Rng r(3, 3);
        RCHECK(game::progressionSector(1, 0) == 0 && game::progressionSector(1, 1) == 1 && game::progressionSector(8, 2) == 8);
        bool easyMin = true, s1Ok = true, s4Ok = true, s8Ok = true;
        for (int k = 0; k < 50; ++k) {
            data::ShipBlueprint a = game::generateEnemy(e, bps, 1, r, 0);  // Easy sector 1: every cap at the min
            easyMin &= a.health == 9 && a.systems[0].power == 2 && a.systems[1].power == 2 && a.systems[2].power == 2 &&
                       a.systems[3].power == 1 && a.crewCount == 3;
            data::ShipBlueprint b = game::generateEnemy(e, bps, 1, r, 1);  // Normal sector 1: one shield layer
            s1Ok &= b.health == 10 && b.systems[0].power >= 2 && b.systems[0].power <= 3 && b.systems[1].power <= 3;
            data::ShipBlueprint c = game::generateEnemy(e, bps, 4, r, 1);  // caps of the wiki's Sp 4 example
            s4Ok &= c.health == 13 && c.systems[0].power >= 2 && c.systems[0].power <= 6 && c.systems[2].power <= 5 &&
                    c.systems[3].power <= 3;
            data::ShipBlueprint d = game::generateEnemy(e, bps, 8, r, 1);
            s8Ok &= d.health == 17 && d.systems[0].power >= 3 && d.crewCount == 5;  // crew never reaches max
        }
        RCHECK(easyMin);
        RCHECK(s1Ok);
        RCHECK(s4Ok);
        RCHECK(s8Ok);
    }
    {  // save / continue: a checkpoint taken on a jump replays the same beacon event
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        game::Run run;
        run.shipName = "TEST";
        run.start(bps, db, text, &ship, 4242);
        RCHECK(run.saveReady);  // sector start checkpoint
        RCHECK(game::Run::savedShip(run.saveBlob) == "TEST");
        run.choose(0);
        RCHECK(run.phase() == game::Run::Phase::Map);
        run.scrap += 7;
        ship.damageHull(5);
        ship.startFire(1);
        ship.addMissiles(3);
        run.cargo.push_back("SOME_WEAPON");
        RCHECK(run.renameCrew(0, "Zed Q%") && run.saveReady);
        run.saveReady = false;
        int target = run.beacons()[size_t(run.current())].links[0];
        RCHECK(run.jump(target));
        RCHECK(run.saveReady);
        const std::string blob = run.saveBlob;
        const std::string text0 = run.eventText();
        const int scrap0 = run.scrap, fuel0 = run.fuel;

        game::Ship ship2;
        ship2.init(bp, L);
        game::Run run2;
        RCHECK(run2.restore(blob, bps, db, text, &ship2));
        RCHECK(run2.active() && run2.phase() == run.phase() && run2.eventText() == text0);
        RCHECK(run2.scrap == scrap0 && run2.fuel == fuel0 && run2.sector == run.sector && run2.jumps == run.jumps);
        RCHECK(run2.current() == target && run2.beacons().size() == run.beacons().size());
        RCHECK(run2.cargo.size() == 1 && run2.cargo[0] == "SOME_WEAPON");
        RCHECK(ship2.hull() == ship.hull() && ship2.missiles() == ship.missiles());
        RCHECK(ship2.crewCount() == ship.crewCount() && ship2.crew(0).race == ship.crew(0).race);
        RCHECK(ship2.crew(0).name == "Zed Q%" && ship2.crew(0).female == ship.crew(0).female);
        bool fire = false;
        for (int y = 0; y < 2; ++y)
            for (int x = 2; x < 4; ++x)
                if (const game::TileState* t = ship2.tile(x, y)) fire |= t->fire > 0;
        RCHECK(fire);
        bool sameMap = true;
        for (size_t i = 0; i < run.beacons().size(); ++i)
            sameMap &= run.beacons()[i].x == run2.beacons()[i].x && run.beacons()[i].event == run2.beacons()[i].event &&
                       run.beacons()[i].links == run2.beacons()[i].links && run.beacons()[i].visited == run2.beacons()[i].visited;
        RCHECK(sameMap);
        // Both runs continue identically.
        for (int k = 0; k < 10 && run.phase() == game::Run::Phase::Event; ++k) run.choose(0);
        for (int k = 0; k < 10 && run2.phase() == game::Run::Phase::Event; ++k) run2.choose(0);
        RCHECK(run.scrap == run2.scrap && run.fuel == run2.fuel && run.phase() == run2.phase());
        // Damaged / truncated saves are rejected.
        game::Ship ship3;
        ship3.init(bp, L);
        game::Run run3;
        RCHECK(!run3.restore(blob.substr(0, blob.size() / 2), bps, db, text, &ship3) && !run3.active());
        RCHECK(game::Run::savedShip(blob.substr(0, blob.size() / 2)).empty());
        RCHECK(!run3.restore("garbage", bps, db, text, &ship3));
    }
    {  // achievement tracker: sector rules, run stats saved, family filter, scrap counter
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        game::Run run;
        run.start(bps, db, text, &ship, 5);
        run.shipName = "PLAYER_SHIP_HARD";
        game::Profile prof;
        game::AchTracker tr;
        tr.bind(&prof, nullptr);  // no db: every id counts, no family filter
        tr.reset();
        tr.tick(0.3f, run, ship, nullptr, nullptr, "");
        run.scrap += 25;
        run.stats.storeRepair = true;  // breaks "On a Wing and a Prayer"
        run.sector = 5;
        tr.tick(0.3f, run, ship, nullptr, nullptr, "");
        RCHECK(prof.hasAchievement("ACH_SECTOR_5") && prof.hasAchievement("ACH_NO_UPGRADES"));
        RCHECK(prof.hasAchievement("ACH_PACIFIST") && !prof.hasAchievement("ACH_NO_REPAIR"));
        RCHECK(prof.unlocked("PLAYER_SHIP_CIRCLE"));  // Engi: sector 5 with a Kestrel
        RCHECK(prof.scrapTotal() == 25);
        // Run stats survive save / continue.
        run.stats.nebulaJumps = 7;
        run.snapshot();
        game::Ship ship2;
        ship2.init(bp, L);
        game::Run run2;
        RCHECK(run2.restore(run.saveBlob, bps, db, text, &ship2));
        RCHECK(run2.stats.storeRepair && run2.stats.nebulaJumps == 7 && !run2.stats.storeBought);
        // Quest unlocks reach the profile; crew death outside a fight ends the run.
        run.questUnlocks.push_back(2);
        tr.tick(0.3f, run, ship, nullptr, nullptr, "");
        RCHECK(prof.unlocked("PLAYER_SHIP_MANTIS"));
        run.crewDied();
        RCHECK(run.phase() == game::Run::Phase::GameOver);
    }
    {  // achievement tracker, combat feats: boarding drone, burning enemy, Slice and Dice, secret sector
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship, enemy;
        ship.init(bp, L);
        enemy.setSide(1);
        enemy.init(bp, L);
        game::Run run;
        run.start(bps, db, text, &ship, 5);
        game::Profile prof;
        game::AchTracker tr;
        tr.bind(&prof, nullptr);
        tr.reset();
        game::Battle battle;
        battle.start(&ship, &enemy, 1);
        auto tick = [&](float dt) {
            tr.tick(dt, run, ship, &enemy, &battle, "TEST");
            battle.events().clear();
        };
        auto add = [&](int owner, int uid, bool drone) {
            game::Crew c;
            c.race = drone ? "drone_boarder" : "human";
            c.traits = game::raceTraits(c.race);
            c.owner = owner;
            c.uid = uid;
            c.droneSlot = drone ? 0 : -1;
            return enemy.addCrew(c, 1);
        };
        while (enemy.crewCount() > 0) enemy.removeCrew(0);
        const int drone = add(0, 900000, true);
        for (int k = 0; k < 4; ++k) {
            const int v = add(1, 10 + k, false);
            enemy.crewMut(drone).fighting = true;
            tick(0.1f);
            RCHECK(!prof.hasAchievement("ACH_BOARDING_DRONE"));
            enemy.crewMut(v).alive = false;
            tick(0.1f);
        }
        RCHECK(prof.hasAchievement("ACH_BOARDING_DRONE"));
        RCHECK(!prof.hasAchievement("ACH_ROCK_FIRE"));  // a drone isn't "your crew"
        // Own crew kills an enemy standing in fire.
        while (enemy.crewCount() > 0) enemy.removeCrew(0);
        const int mine = add(0, 1, false), victim = add(1, 2, false);
        enemy.startFire(1);
        for (int k = 0; k < 4; ++k) {  // put both on the burning tile
            const int x = 2 + k % 2, y = k / 2;
            if (enemy.tile(x, y)->fire > 0) {
                enemy.crewMut(victim).tileX = x;
                enemy.crewMut(victim).tileY = y;
            }
        }
        enemy.crewMut(mine).fighting = true;
        tick(0.1f);
        enemy.crewMut(victim).alive = false;
        tick(0.1f);
        RCHECK(prof.hasAchievement("ACH_ROCK_FIRE"));
        // Beams on both rooms: 5 s apart doesn't count, 1 s apart does.
        static data::WeaponBlueprint beam;
        beam.kind = data::WeaponType::Beam;
        auto beamHit = [&](int room) {
            game::Battle::Event e{game::Battle::Event::HullHit, 1, room};
            e.bp = &beam;
            battle.events().push_back(e);
        };
        beamHit(0);
        tick(0.1f);
        beamHit(1);
        tick(5.0f);
        RCHECK(!prof.hasAchievement("ACH_SLICE_DICE"));
        beamHit(0);
        tick(1.0f);
        RCHECK(prof.hasAchievement("ACH_SLICE_DICE"));
        RCHECK(!prof.hasAchievement("ACH_ROCK_CRYSTAL") && !prof.hasAchievement("ACH_LANIUS_ADVANCED"));
    }
    {  // achievement tracker: Pre-Igniter one volley, Vengeance shard kill, Crystal lockdown, blind vision
        static data::Blueprints bps;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship, enemy;
        ship.init(bp, L);
        enemy.setSide(1);
        enemy.init(bp, L);
        ship.augments().push_back("WEAPON_PREIGNITE");
        game::Run run;
        run.start(bps, db, text, &ship, 5);
        game::Profile prof;
        game::AchTracker tr;
        tr.bind(&prof, nullptr);
        tr.reset();
        game::Battle battle;
        battle.start(&ship, &enemy, 1);
        auto tick = [&]() { tr.tick(0.1f, run, ship, &enemy, &battle, "TEST"); };
        // Own Crystal on the enemy ship with 4 of theirs: only once it has sealed the room.
        while (enemy.crewCount() > 0) enemy.removeCrew(0);
        auto add = [&](int owner, const char* race) {
            game::Crew c;
            c.race = race;
            c.traits = game::raceTraits(c.race);
            c.owner = owner;
            c.uid = 100 + enemy.crewCount();
            return enemy.addCrew(c, 0);
        };
        const int cry = add(0, "crystal");
        for (int k = 0; k < 4; ++k) add(1, "human");
        for (int k = 0; k < enemy.crewCount(); ++k) enemy.crewMut(k).room = 0;
        enemy.lockRoom(0, 12);  // sealed, but not by our Crystal
        tick();
        RCHECK(!prof.hasAchievement("ACH_CRYSTAL_LOCKDOWN"));
        RCHECK(enemy.crystalLockdown(cry));
        tick();
        RCHECK(prof.hasAchievement("ACH_CRYSTAL_LOCKDOWN"));
        // Win with one volley and a shard.
        auto& st = const_cast<game::Battle::SideStats&>(battle.stats(0));
        st.weaponShots = 1;
        st.volley(0);
        st.shardKill = true;
        tick();
        RCHECK(!prof.hasAchievement("ACH_ONE_VOLLEY") && !prof.hasAchievement("ACH_CRYSTAL_SHARD"));
        enemy.damageHull(1000);
        battle.tick(0.01f);
        RCHECK(battle.result() == game::Battle::Result::EnemyDestroyed);
        tick();
        RCHECK(prof.hasAchievement("ACH_ONE_VOLLEY") && prof.hasAchievement("ACH_CRYSTAL_SHARD"));
        RCHECK(!prof.hasAchievement("ACH_SLUG_VISION"));
        tr.seesWholeEnemyBlind();
        RCHECK(prof.hasAchievement("ACH_SLUG_VISION"));
    }
    // Victory through Asphyxiation: only a ship with an oxygen system whose air we emptied.
    // Rules: docs/mechanics/unlocks.md "Asphyxiation".
    for (int airless = 1; airless >= 0; --airless) {
        static data::Blueprints bps;
        data::ShipBlueprint bp, ebp;
        data::ShipLayout L;
        makeShip(bp, L);
        ebp = bp;
        if (airless) {  // Lanius-style enemy: no oxygen system, anaerobic crew
            for (size_t i = 0; i < ebp.systems.size(); ++i)
                if (ebp.systems[i].id == data::SYS_OXYGEN) ebp.systems.erase(ebp.systems.begin() + long(i--));
        }
        const char* race = airless ? "anaerobic" : "human";
        ebp.crewClasses = {race, race};
        ebp.crewCount = 2;
        game::Ship ship, enemy;
        ship.init(bp, L);
        enemy.setSide(1);
        enemy.init(ebp, L);
        RCHECK(!enemy.automated() && enemy.nativeCount() == 2);
        RCHECK(airless ? enemy.roomOxygen(0) == 0.0f : enemy.roomOxygen(0) > 90.0f);
        game::Run run;
        run.start(bps, db, text, &ship, 5);
        game::Profile prof;
        game::AchTracker tr;
        tr.bind(&prof, nullptr);
        tr.reset();
        game::Battle battle;
        battle.start(&ship, &enemy, 1);
        auto tick = [&](float t) {
            for (float e = 0; e < t; e += 0.1f) {
                enemy.tick(0.1f);
                tr.tick(0.1f, run, ship, &enemy, &battle, "TEST");
                battle.events().clear();
            }
        };
        if (airless) {
            // Sitting at 0 % O2 the whole fight: no achievement; crew killed by weapons: still none.
            tick(10.0f);
            RCHECK(enemy.nativeCount() == 2);  // Lanius don't suffocate
            RCHECK(!prof.hasAchievement("ACH_SUFFOCATE"));
            for (int r = 0; r < L.roomCount; ++r) enemy.damageCrewInRoom(L.rooms[r].id, 1000);
            tick(0.5f);
            battle.tick(0.01f);
            tick(0.3f);
            RCHECK(battle.result() == game::Battle::Result::EnemyCrewDead);
            RCHECK(!prof.hasAchievement("ACH_SUFFOCATE"));
        } else {
            // Oxygen system destroyed, every room breached: air drains, the crew suffocates.
            tick(1.0f);
            RCHECK(!prof.hasAchievement("ACH_SUFFOCATE"));
            enemy.damageSystemInRoom(1, 10);
            for (int k = 0; k < 8; ++k) {
                enemy.breachRoom(0);
                enemy.breachRoom(1);
            }
            for (int k = 0; k < 600 && !prof.hasAchievement("ACH_SUFFOCATE"); ++k) tick(0.1f);
            RCHECK(prof.hasAchievement("ACH_SUFFOCATE"));
            RCHECK(enemy.roomOxygen(0) < 5.0f && enemy.roomOxygen(1) < 5.0f);
        }
    }
    {  // secretSector, reveal_map, upgrade previews, augment sold without a slot
        static data::EventDb db5, db6;  // db6: no CRYSTAL_HOME
        const char* events =
            "<FTL><event name=\"START_BEACON\"><text>Start.</text>"
            "<choice><text>Map</text><event><text>m</text><reveal_map/>"
            "<choice><text>Again</text><event><text>m2</text><reveal_map/></event></choice></event></choice>"
            "<choice><text>Secret</text><event><text>s</text><secretSector/>"
            "<status type=\"limit\" target=\"player\" system=\"shields\" amount=\"1\"/></event></choice>"
            "<choice><text>Sh</text><event><text>u</text><upgrade system=\"shields\" amount=\"10\"/></event></choice>"
            "<choice><text>Eng</text><event><text>u</text><upgrade system=\"engines\" amount=\"1\"/></event></choice>"
            "<choice><text>Re</text><event><text>u</text><upgrade system=\"reactor\" amount=\"100\"/></event></choice>"
            "<choice><text>Aug</text><event><text>g</text><augment name=\"TEST_AUG\"/></event></choice>"
            "</event>"
            "<event name=\"CRYSTAL_START\"><text>Crystals.</text></event>"
            "<sectorDescription name=\"CIVILIAN_SECTOR\"><startEvent>START_BEACON</startEvent></sectorDescription>";
        auto load = [](data::EventDb& d, const std::string& x) {
            core::XmlDoc doc;
            char* buf = static_cast<char*>(malloc(x.size()));
            memcpy(buf, x.data(), x.size());
            doc.parse(buf, x.size());
            d.addDocument(doc.ftl());
            d.link();
        };
        load(db5, std::string(events) +
                      "<sectorDescription name=\"CRYSTAL_HOME\"><startEvent>CRYSTAL_START</startEvent></sectorDescription></FTL>");
        load(db6, std::string(events) + "</FTL>");

        // Augments only come from a PAK: write a one-entry uncompressed one (docs/formats/pak.md).
        static data::Blueprints bps;
        {
            const char* xml = "<FTL><augBlueprint name=\"TEST_AUG\"><cost>50</cost></augBlueprint></FTL>";
            const char name[] = "data/blueprints.xml";
            const uint32_t len = uint32_t(strlen(xml));
            const uint32_t head[7] = {1, 1, 32, 32 + 24, uint32_t(sizeof name), 0, 0};
            const core::PakEntry e = {core::fnv1a32(name), 0, uint32_t(32 + 24 + sizeof name), len, len, core::PAK_DATA, 0};
            const char* path = "test_run_aug.pak";
            FILE* f = fopen(path, "wb");
            RCHECK(f != nullptr);
            if (f) {
                fwrite("FPAK", 1, 4, f);
                fwrite(head, sizeof head, 1, f);
                fwrite(&e, sizeof e, 1, f);
                fwrite(name, 1, sizeof name, f);
                fwrite(xml, 1, len, f);
                fclose(f);
            }
            core::Pak pak;
            RCHECK(pak.open(path));
            bps.load(pak);
            pak.close();
            remove(path);
        }
        RCHECK(bps.augment("TEST_AUG") && bps.augment("TEST_AUG")->cost == 50);
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        enum { MAP, SECRET, SH, ENG, REACTOR, AUG };

        {  // previews: only what can be applied
            game::Ship ship;
            ship.init(bp, L);
            game::Run run;
            run.start(bps, db5, text, &ship, 11);
            RCHECK(run.choices().size() == 6);
            const int sh = ship.systemMax(data::SYS_SHIELDS) - ship.system(data::SYS_SHIELDS)->capacity;
            char want[32];
            snprintf(want, sizeof want, "Shields +%d", sh);
            RCHECK(sh > 0 && sh < 10 && run.choices()[SH].preview == want);
            RCHECK(run.choices()[ENG].preview.empty());  // not installed
            snprintf(want, sizeof want, "Reactor +%d", 25 - ship.reactorBase());
            RCHECK(run.choices()[REACTOR].preview == want);
        }
        {  // previews at the caps: nothing
            game::Ship ship;
            ship.init(bp, L);
            while (ship.upgradeSystem(data::SYS_SHIELDS)) {}
            while (ship.reactorBase() < 25) ship.upgradeReactor(1);
            game::Run run;
            run.start(bps, db5, text, &ship, 11);
            RCHECK(run.choices()[SH].preview.empty() && run.choices()[REACTOR].preview.empty());
        }
        for (int have = 2; have <= 3; ++have) {  // augment: kept with a free slot, else one to discard
            game::Ship ship;
            ship.init(bp, L);
            for (int i = 0; i < have; ++i) ship.augments().push_back("OTHER");
            game::Run run;
            run.start(bps, db5, text, &ship, 11);
            const int scrap0 = run.scrap;
            run.choose(AUG);
            RCHECK(ship.augments().size() == 3);
            RCHECK(run.scrap == scrap0);
            RCHECK(run.eventSummary() == (have == 3 ? "Augment: TEST_AUG (no free slot)" : "Augment: TEST_AUG"));
        }
        {  // reveal_map: known beacons, saved, reset by the next sector
            game::Ship ship;
            ship.init(bp, L);
            game::Run run;
            run.shipName = "TEST";
            run.start(bps, db5, text, &ship, 11);
            auto rule = [&]() {  // visited / current / linked to a visited beacon
                bool ok = true;
                for (int i = 0; i < int(run.beacons().size()); ++i) {
                    const game::Beacon& b = run.beacons()[size_t(i)];
                    bool want = b.visited || i == run.current();
                    for (int l : b.links) want |= run.beacons()[size_t(l)].visited;
                    ok &= run.known(i) == want;
                }
                return ok;
            };
            auto allKnown = [](const game::Run& r) {
                bool ok = !r.beacons().empty();
                for (int i = 0; i < int(r.beacons().size()); ++i) ok &= r.known(i);
                return ok;
            };
            RCHECK(!run.mapRevealed() && rule() && !allKnown(run));
            RCHECK(!run.known(-1) && !run.known(int(run.beacons().size())));
            run.choose(MAP);
            RCHECK(run.mapRevealed() && allKnown(run) && run.eventSummary() == "Sector map revealed");
            run.choose(0);  // a second reveal says nothing
            RCHECK(run.mapRevealed() && run.eventSummary().empty());
            run.choose(0);
            RCHECK(run.phase() == game::Run::Phase::Map);
            run.snapshot();
            game::Ship ship2;
            ship2.init(bp, L);
            game::Run run2;
            RCHECK(run2.restore(run.saveBlob, bps, db5, text, &ship2));
            RCHECK(run2.mapRevealed() && allKnown(run2));
            run2.start(bps, db5, text, &ship2, 11);  // new sector map
            RCHECK(!run2.mapRevealed() && !allKnown(run2));
        }
        {  // secretSector: jump to CRYSTAL_HOME once the dialog ends
            game::Ship ship;
            ship.init(bp, L);
            game::Run run;
            run.shipName = "TEST";
            run.start(bps, db5, text, &ship, 11);
            run.choose(SECRET);
            RCHECK(run.eventSummary().find("  Course set for a hidden sector") != std::string::npos);
            RCHECK(run.sector == 1 && run.sectorName() == "CIVILIAN_SECTOR");  // not yet
            RCHECK(ship.powerLimit(data::SYS_SHIELDS) == 1);
            run.choose(0);
            RCHECK(run.sector == 2 && run.sectorName() == "CRYSTAL_HOME");
            RCHECK(run.phase() == game::Run::Phase::Event && run.eventText() == "Crystals.");
            RCHECK(ship.powerLimit(data::SYS_SHIELDS) == -1 && !run.mapRevealed() && run.saveReady);
            game::Ship ship2;
            ship2.init(bp, L);
            game::Run run2;
            RCHECK(run2.restore(run.saveBlob, bps, db5, text, &ship2));
            RCHECK(run2.sector == 2 && run2.sectorName() == "CRYSTAL_HOME" && run2.eventText() == "Crystals.");
            run.choose(0);  // jumps only once
            RCHECK(run.phase() == game::Run::Phase::Map && run.sector == 2);
        }
        for (int k = 0; k < 2; ++k) {  // not from sector 7, nor without the hidden sector's description
            game::Ship ship;
            ship.init(bp, L);
            game::Run run;
            run.start(bps, k ? db6 : db5, text, &ship, 11);
            const int sec = k ? 1 : 7;
            run.sector = sec;
            run.choose(SECRET);
            RCHECK(run.eventSummary().find("hidden sector") == std::string::npos);
            run.choose(0);
            RCHECK(run.phase() == game::Run::Phase::Map && run.sector == sec && run.sectorName() == "CIVILIAN_SECTOR");
        }
    }
}
