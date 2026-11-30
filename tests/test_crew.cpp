// Room slots shared by crew and intruders, melee facing and anim flags (synthetic ship, no game data).
// Rules: docs/mechanics/crew.md "Room slots and melee".
#include <math.h>
#include <stdio.h>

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
    }
}

}  // namespace

void testCrewSlots() {
    slotsForSide(0);  // player ship: enemy boarders
    slotsForSide(1);  // enemy ship: player boarders
}
