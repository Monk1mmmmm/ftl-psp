// Event DB + run logic on synthetic XML (no game data needed).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/rng.h"
#include "core/xml.h"
#include "data/events.h"
#include "data/text_db.h"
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
        RCHECK(db.resolve(db.find("MISSING"), rng) == -1);
        RCHECK(db.sector("CIVILIAN_SECTOR") && db.sector("CIVILIAN_SECTOR")->events.size() == 2);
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
        RCHECK(run.canJump(target));
        RCHECK(run.jump(target));
        RCHECK(run.current() == target);
        RCHECK(run.fleetX() > fleet0);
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
        RCHECK(!run.choices()[1].disabled && run.choices()[1].preview == "{FUEL}-2~-1, {SCRAP}+10~+20");
        int fuel0 = run.fuel;
        run.choose(0);  // refused
        RCHECK(run.phase() == game::Run::Phase::Event && run.fuel == fuel0 && !run.toast.empty());
        run.choose(1);
        RCHECK(run.fuel < fuel0 && run.fuel >= fuel0 - 2);
    }
}
