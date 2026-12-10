// Room slots shared by crew and intruders, melee facing and anim flags (synthetic ship, no game data).
// Rules: docs/mechanics/crew.md "Room slots and melee".
#include <math.h>
#include <stdio.h>

#include "core/serial.h"
#include "game/ship_state.h"

extern int g_fail, g_pass;
#define CCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

// Rooms: A (0,0 2x2, shields) - door - B (2,0 2x2) - door - C (4,0 2x2). No starting crew.
void makeShip(data::ShipBlueprint& bp, data::ShipLayout& L) {
    L = data::ShipLayout{};
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{1, 2, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{2, 4, 0, 2, 2};
    L.doors[L.doorCount++] = data::Door{2, 0, 0, 1, true};
    L.doors[L.doorCount++] = data::Door{4, 1, 1, 2, true};
    bp = data::ShipBlueprint{};
    bp.name = "TEST";
    bp.maxPower = 8;
    data::ShipSystemDef sh;
    sh.id = data::SYS_SHIELDS;
    sh.room = 0;
    sh.power = 2;
    sh.start = true;
    bp.systems.push_back(sh);
}

void run(game::Ship& s, float seconds) {
    for (int i = 0; i < int(seconds * 60); ++i) s.tick(1.0f / 60.0f);
}

game::Crew member(int owner) {
    static int uid = 1000;
    game::Crew c;
    c.uid = ++uid;  // Battle hands out uids; addCrew keeps the one it gets
    c.race = "human";
    c.traits = game::raceTraits(c.race);
    c.hp = 1e6f;  // nobody dies during the checks
    c.traits.maxHp = 1e6f;
    c.owner = owner;
    return c;
}

// Counts living crew of `owner` standing in room `room`; true if their tiles are all different.
int countIn(const game::Ship& s, int room, int owner, bool& distinct) {
    int n = 0;
    distinct = true;
    for (int i = 0; i < s.crewCount(); ++i) {
        const game::Crew& a = s.crew(i);
        if (!a.alive || a.owner != owner || a.room != room) continue;
        ++n;
        for (int j = i + 1; j < s.crewCount(); ++j) {
            const game::Crew& b = s.crew(j);
            if (b.alive && b.owner == owner && b.room == room && b.destX == a.destX && b.destY == a.destY)
                distinct = false;
        }
    }
    return n;
}

// One ship side: `home` crew vs `other` intruders.
void slotsForSide(int side) {
    const int home = side, other = 1 - side;
    data::ShipBlueprint bp;
    data::ShipLayout L;
    makeShip(bp, L);

    {  // 4 crew + 4 intruders placed in one 2x2 room; a 5th of each side goes elsewhere
        game::Ship s;
        s.setSide(side);
        s.init(bp, L);
        for (int i = 0; i < 4; ++i) CCHECK(s.addCrew(member(home), 0) >= 0);
        for (int i = 0; i < 4; ++i) CCHECK(s.addCrew(member(other), 0) >= 0);
        bool d1 = false, d2 = false;
        CCHECK(countIn(s, 0, home, d1) == 4 && d1);
        CCHECK(countIn(s, 0, other, d2) == 4 && d2);
        int i5 = s.addCrew(member(other), 0);
        CCHECK(i5 >= 0 && s.crew(i5).room != 0);
        int h5 = s.addCrew(member(home), 0);
        CCHECK(h5 >= 0 && s.crew(h5).room != 0);
        CCHECK(!s.moveCrew(h5, 0));  // own side's 4 slots are taken
        CCHECK(s.intruderCount() == 5);
    }
    {  // crew walk into a room full of intruders and take their own slots; both sides fight there
        game::Ship s;
        s.setSide(side);
        s.init(bp, L);
        for (int i = 0; i < 4; ++i) s.addCrew(member(other), 0);
        for (int i = 0; i < 4; ++i) s.addCrew(member(home), 2);
        for (int i = 0; i < s.crewCount(); ++i)
            if (s.crew(i).owner == home) CCHECK(s.moveCrew(i, 0));
        run(s, 6);
        bool d1 = false, d2 = false;
        CCHECK(countIn(s, 0, home, d1) == 4 && d1);
        CCHECK(countIn(s, 0, other, d2) == 4 && d2);
        int shared = 0;
        for (int i = 0; i < s.crewCount(); ++i) {
            const game::Crew& c = s.crew(i);
            CCHECK(!c.moving && c.fighting && c.fightUid != 0);
            CCHECK(!c.punching);  // defenders present: no sabotage
            if (!s.sharesTile(i)) continue;
            ++shared;
            // Same tile: own side drawn left facing right, intruder drawn right facing left.
            const bool hostile = s.hostile(c);
            CCHECK(fabsf(s.crewDrawX(i) - c.x - (hostile ? game::kShareOffset : -game::kShareOffset)) < 0.01f);
            int t = s.crewIndexByUid(c.fightUid);
            CCHECK(t >= 0 && s.crew(t).tileX == c.tileX && s.crew(t).tileY == c.tileY);
            CCHECK(c.facing == (hostile ? game::Facing::Left : game::Facing::Right));
        }
        CCHECK(shared == 8);  // every tile holds one of each side
        CCHECK(s.system(data::SYS_SHIELDS)->damage == 0);
    }
    {  // lone intruder in a system room sabotages it (punch anim flag)
        game::Ship s;
        s.setSide(side);
        s.init(bp, L);
        int i = s.addCrew(member(other), 0);
        run(s, 0.5f);
        CCHECK(s.crew(i).punching && !s.crew(i).fighting);
        CCHECK(!s.sharesTile(i) && s.crewDrawX(i) == s.crew(i).x);
        // sabotage progress is flagged for the HUD bar while it runs
        const game::SystemState* sab = s.systemInRoom(0);
        CCHECK(sab && sab->sabotaged && sab->damageAcc > 0);
    }
    {  // intruders walk to the system room on their own; held (a person plays their side) they wait
       // for orders, still sabotage the system where they stand, and follow room orders
        for (int hold = 0; hold < 2; ++hold) {
            game::Ship s;
            s.setSide(side);
            s.init(bp, L);
            s.setHoldIntruders(hold != 0);
            const int i = s.addCrew(member(other), 2);
            run(s, 6);
            CCHECK(s.crew(i).room == (hold ? 2 : 0));
            if (!hold) continue;
            CCHECK(s.moveCrew(i, 0));
            run(s, 12);  // walk + one bar at 0.12 bars/s
            CCHECK(s.crew(i).room == 0 && s.crew(i).punching);
            CCHECK(s.system(data::SYS_SHIELDS)->damage > 0);
        }
    }
}

// Pilot room = room 2 (tiles (4,0) (5,0) (4,1) (5,1)), console on slot 3 = tile (5,1) facing right.
void addPilot(data::ShipBlueprint& bp) {
    data::ShipSystemDef p;
    p.id = data::SYS_PILOT;
    p.room = 2;
    p.power = 1;
    p.start = true;
    p.slot = 3;
    p.slotDir = 'r';
    bp.systems.push_back(p);
}

bool atConsole(const game::Ship& s, int i) {
    const game::Crew& c = s.crew(i);
    return c.alive && !c.moving && c.tileX == 5 && c.tileY == 1 && c.manning;
}

bool atTile(const game::Ship& s, int i, int tx, int ty) {
    const game::Crew& c = s.crew(i);
    return c.alive && !c.moving && c.tileX == tx && c.tileY == ty && !c.manning;
}

void autoManForSide(int side) {
    const int home = side, other = 1 - side;
    data::ShipBlueprint bp;
    data::ShipLayout L;
    makeShip(bp, L);
    addPilot(bp);

    {  // idle crew in a non-console slot walk to the free console; a second one stays in its slot;
       // when the console crew leaves or dies, the other takes over
        game::Ship s;
        s.setSide(side);
        s.init(bp, L);
        const int a = s.addCrew(member(home), 2);
        CCHECK(a >= 0 && s.crew(a).tileX == 4 && s.crew(a).tileY == 0);  // row-major: not the console
        run(s, 3);
        CCHECK(atConsole(s, a));
        const int b = s.addCrew(member(home), 2);
        run(s, 3);
        CCHECK(atConsole(s, a));
        CCHECK(atTile(s, b, 4, 0));
        CCHECK(s.moveCrew(a, 0));  // console crew leaves
        run(s, 4);
        CCHECK(atConsole(s, b));
        CCHECK(s.crew(a).room == 0);
        CCHECK(s.moveCrew(a, 2));  // comes back: console is taken, gets another slot
        run(s, 4);
        CCHECK(atConsole(s, b));
        CCHECK(s.crew(a).room == 2 && !s.crew(a).manning && !s.crew(a).moving);
        s.crewMut(b).hp = 0;  // console crew dies
        run(s, 3);
        CCHECK(!s.crew(b).alive);
        CCHECK(atConsole(s, a));
    }
    {  // repair first, then man the console
        game::Ship s;
        s.setSide(side);
        s.init(bp, L);
        const int a = s.addCrew(member(home), 2);
        s.damageSystemInRoom(2, 1);
        run(s, 0.5f);
        CCHECK(s.crew(a).working && s.crew(a).tileX == 4 && s.crew(a).tileY == 0);
        run(s, 15);
        CCHECK(s.system(data::SYS_PILOT)->damage == 0);
        CCHECK(atConsole(s, a));
    }
    {  // return to stations onto a non-console tile holds it; a room order lifts the hold
        game::Ship s;
        s.setSide(side);
        s.init(bp, L);
        const int a = s.addCrew(member(home), 2);
        run(s, 3);
        const int b = s.addCrew(member(home), 2);
        run(s, 1);
        s.crewMut(b).stationX = 4;  // saved station: where it stands
        s.crewMut(b).stationY = 0;
        s.crewMut(a).stationX = 5;
        s.crewMut(a).stationY = 1;
        s.returnToStations();
        CCHECK(s.crew(b).holdTile);
        CCHECK(s.moveCrew(a, 0));
        run(s, 4);
        CCHECK(atTile(s, b, 4, 0));
        CCHECK(s.moveCrew(b, 2));
        CCHECK(!s.crew(b).holdTile);
        run(s, 3);
        CCHECK(atConsole(s, b));
    }
    {  // intruders never man; mind-controlled crew man for their controller
        game::Ship s;
        s.setSide(side);
        s.init(bp, L);
        const int e = s.addCrew(member(other), 2);
        run(s, 2);
        CCHECK(!(s.crew(e).tileX == 5 && s.crew(e).tileY == 1) && !s.crew(e).manning);
        s.removeCrew(e);
        game::Crew m = member(home);  // an enemy turned to our side by mind control
        m.mind = true;
        m.mindOwner = other;
        const int mi = s.addCrew(m, 2);
        run(s, 3);
        CCHECK(atConsole(s, mi));
    }
}

// Ships without an oxygen system (AUTO_*): airless from the start, boarders suffocate, no fires.
// Rules: docs/mechanics/crew.md "Oxygen without an oxygen system".
void airlessShip() {
    data::ShipBlueprint bp;
    data::ShipLayout L;
    makeShip(bp, L);
    {
        game::Ship s;
        s.setSide(1);
        s.init(bp, L);
        for (int r = 0; r < 3; ++r) CCHECK(s.roomOxygen(r) == 0.0f);
        s.startFire(0);
        run(s, 1);
        bool anyFire = false;
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 2; ++x) anyFire |= s.tile(x, y)->fire > 0;
        CCHECK(!anyFire);
        game::Crew c = member(0);
        c.hp = c.traits.maxHp = 100;
        int i = s.addCrew(c, 2);
        run(s, 5);
        CCHECK(s.crew(i).hp < 100 - 5 * 6.0f);  // suffocating ~6.4 hp/s
        for (const char* race : {"engi", "energy", "rock", "mantis", "slug"}) {  // every race that breathes
            game::Crew e = member(0);
            e.race = race;
            e.traits = game::raceTraits(race);
            const int j = s.addCrew(e, 2);
            const float h0 = s.crew(j).hp;
            run(s, 2);
            CCHECK(s.crew(j).hp < h0 - 2 * 5.0f);
        }
        for (int r = 0; r < 3; ++r) CCHECK(s.roomOxygen(r) == 0.0f);
        s.resetForCombat();
        CCHECK(s.roomOxygen(1) == 0.0f);
    }
    {  // with an oxygen system the same ship starts full
        data::ShipSystemDef o;
        o.id = data::SYS_OXYGEN;
        o.room = 1;
        o.power = 1;
        o.start = true;
        bp.systems.push_back(o);
        game::Ship s;
        s.setSide(1);
        s.init(bp, L);
        CCHECK(s.roomOxygen(0) == 100.0f && s.roomOxygen(2) == 100.0f);
    }
}

// Fire fighting: everyone in the room works the same fire (wiki "Fires") but from their own tile, facing
// it; repair progress is lost when the crew leaves. Rules: docs/mechanics/fire.md, crew.md.
void fireFightersSpread() {
    data::ShipBlueprint bp;
    data::ShipLayout L;
    makeShip(bp, L);
    addPilot(bp);
    data::ShipSystemDef o;
    o.id = data::SYS_OXYGEN;
    o.room = 0;
    o.power = 1;
    o.start = true;
    bp.systems.push_back(o);
    {
        game::Ship s;
        s.setSide(0);
        s.init(bp, L);
        for (int k = 0; k < 3; ++k) s.addCrew(member(0), 1);
        s.startFire(1);
        int fx = -1, fy = -1;
        for (int y = 0; y < 2; ++y)
            for (int x = 2; x < 4; ++x)
                if (s.tile(x, y)->fire > 0) {
                    fx = x;
                    fy = y;
                }
        CCHECK(fx >= 0);
        run(s, 0.5f);
        int onFire = 0;
        bool distinct = true, working = true, facing = true;
        for (int i = 0; i < s.crewCount(); ++i) {
            const game::Crew& a = s.crew(i);
            working &= a.working && a.workKind == 1;
            onFire += a.workX == fx && a.workY == fy;
            for (int j = i + 1; j < s.crewCount(); ++j)
                distinct &= !(a.workX == s.crew(j).workX && a.workY == s.crew(j).workY);
        }
        CCHECK(working && distinct && onFire == 0);  // three crew, three different tiles, none on the flames
        run(s, 2);
        for (int i = 0; i < s.crewCount(); ++i) {
            const game::Crew& a = s.crew(i);
            const int dx = fx - a.tileX, dy = fy - a.tileY;
            const game::Facing want = fabsf(float(dx)) >= fabsf(float(dy)) && dx ? (dx > 0 ? game::Facing::Right : game::Facing::Left)
                                                                          : (dy > 0 ? game::Facing::Down : game::Facing::Up);
            facing &= !a.working || a.tileX == fx || a.facing == want;
        }
        CCHECK(facing);
        // 3 x 9.6 hp/s: out well inside 5 s (alone it takes 10.4 s)
        run(s, 2.5f);
        CCHECK(s.roomFires(1) == 0);
    }
    {  // repair progress does not persist when the crew leaves the room
        game::Ship s;
        s.setSide(0);
        s.init(bp, L);
        const int a = s.addCrew(member(0), 2);
        s.damageSystemInRoom(2, 1);
        run(s, 3);
        CCHECK(s.system(data::SYS_PILOT)->repairProgress > 0.1f && s.system(data::SYS_PILOT)->damage == 1);
        CCHECK(s.moveCrew(a, 1));
        run(s, 1);
        CCHECK(s.system(data::SYS_PILOT)->repairProgress == 0.0f && s.system(data::SYS_PILOT)->damage == 1);
    }
}

// Crew skills: thresholds, XP for finishing a repair, effect on repair speed, save round trip.
void crewSkills() {
    game::Crew h = member(0), e = member(0);
    e.race = "engi";
    CCHECK(game::skillStep("human", game::SK_REPAIR) == 16 && game::skillStep("engi", game::SK_REPAIR) == 18);
    CCHECK(h.skillLevel(game::SK_REPAIR) == 0);
    h.addXp(game::SK_REPAIR, 16);
    CCHECK(h.skillLevel(game::SK_REPAIR) == 1 && h.repairSkillMul() > 1.09f && h.repairSkillMul() < 1.11f);
    h.addXp(game::SK_REPAIR, 16);
    CCHECK(h.skillLevel(game::SK_REPAIR) == 2);
    game::Crew enemy = member(1);
    enemy.addXp(game::SK_COMBAT, 50);  // enemy crew never train
    CCHECK(enemy.skillXp[game::SK_COMBAT] == 0);

    data::ShipBlueprint bp;
    data::ShipLayout L;
    makeShip(bp, L);
    addPilot(bp);
    game::Ship s;
    s.setSide(0);
    s.init(bp, L);
    const int a = s.addCrew(member(0), 2);
    s.damageSystemInRoom(2, 1);
    run(s, 15);
    CCHECK(s.system(data::SYS_PILOT)->damage == 0 && s.crew(a).skillXp[game::SK_REPAIR] == 1);
    run(s, 3);
    CCHECK(s.system(data::SYS_PILOT)->manned && s.manner(data::SYS_PILOT) == &s.crew(a));
    s.crewMut(a).skillXp[game::SK_PILOT] = 13;  // human: level 1 at 13
    CCHECK(s.crew(a).skillLevel(game::SK_PILOT) == 1);
    core::SaveWriter w;
    s.saveState(w);
    game::Ship s2;
    s2.setSide(0);
    s2.init(bp, L);
    core::SaveReader r(w.str());
    static data::Blueprints bps;
    CCHECK(s2.loadState(r, bps));
    CCHECK(s2.crewCount() == 1 && s2.crew(0).skillXp[game::SK_PILOT] == 13 && s2.crew(0).skillXp[game::SK_REPAIR] == 1);
}

}  // namespace

void testCrewSlots() {
    crewSkills();
    fireFightersSpread();
    airlessShip();
    slotsForSide(0);  // player ship: enemy boarders
    slotsForSide(1);  // enemy ship: player boarders
    autoManForSide(0);
    autoManForSide(1);
}
