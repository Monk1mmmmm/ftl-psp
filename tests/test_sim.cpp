// Ship simulation tests on a synthetic 3-room ship (no game data needed).
#include <math.h>
#include <stdio.h>

#include "game/ship_state.h"

extern int g_fail, g_pass;
#define SCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

// Rooms: A (0,0 2x2) - door - B (2,0 2x2) - door - C (4,0 1x1); airlock door on C's right edge.
void makeShip(data::ShipBlueprint& bp, data::ShipLayout& L) {
    L = data::ShipLayout{};
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{1, 2, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{2, 4, 0, 1, 1};
    L.doors[L.doorCount++] = data::Door{2, 0, 0, 1, true};   // A|B at x=2,y=0
    L.doors[L.doorCount++] = data::Door{4, 0, 1, 2, true};   // B|C
    L.doors[L.doorCount++] = data::Door{5, 0, 2, -1, true};  // C|space
    bp = data::ShipBlueprint{};
    bp.name = "TEST";
    bp.maxPower = 8;
    data::ShipSystemDef o2;
    o2.id = data::SYS_OXYGEN;
    o2.room = 1;
    o2.power = 2;
    o2.start = true;
    bp.systems.push_back(o2);
    data::ShipSystemDef sh;
    sh.id = data::SYS_SHIELDS;
    sh.room = 0;
    sh.power = 2;
    sh.start = true;
    bp.systems.push_back(sh);
    bp.crewClasses = {"human"};
    bp.crewCount = 1;
}

void run(game::Ship& s, float seconds) {
    for (int i = 0; i < int(seconds * 60); ++i) s.tick(1.0f / 60.0f);
}

}  // namespace

void testSim() {
    data::ShipBlueprint bp;
    data::ShipLayout L;
    makeShip(bp, L);

    {  // power
        game::Ship s;
        s.init(bp, L);
        SCHECK(s.reactorFree() == 8 - 2 - 2);
        SCHECK(s.powerDown(data::SYS_SHIELDS));
        SCHECK(s.system(data::SYS_SHIELDS)->power == 0);  // shields step in pairs
        SCHECK(s.powerUp(data::SYS_SHIELDS));
        SCHECK(!s.powerUp(data::SYS_SHIELDS));  // at capacity
    }
    {  // pathing across two doors
        game::Ship s;
        s.init(bp, L);
        SCHECK(s.crewCount() == 1);
        SCHECK(s.moveCrew(0, 2));
        run(s, 10);
        SCHECK(s.crew(0).room == 2 && !s.crew(0).moving);
    }
    {  // breach drains O2 faster than refill; crew elsewhere so nobody fixes it
        game::Ship s;
        s.init(bp, L);
        s.moveCrew(0, 2);
        run(s, 6);
        s.breachRoom(0);
        run(s, 20);
        SCHECK(s.roomOxygen(0) < 60.0f);
    }
    {  // airlock venting
        game::Ship s;
        s.init(bp, L);
        s.toggleDoor(2);
        run(s, 15);
        SCHECK(s.roomOxygen(2) < 50.0f);
    }
    {  // airlock: the room it opens into empties instantly, connected rooms drain quickly (wiki "Oxygen")
        game::Ship s;
        s.init(bp, L);
        run(s, 2);
        SCHECK(s.roomOxygen(2) > 90.0f);
        s.toggleDoor(1);  // B|C open
        s.toggleDoor(2);
        run(s, 0.1f);
        SCHECK(s.roomOxygen(2) < 0.01f);
        run(s, 8);
        SCHECK(s.roomOxygen(1) < 20.0f);  // B, through the open door
        SCHECK(s.roomOxygen(2) < 0.01f);
        s.toggleDoor(2);  // closing the airlock lets the oxygen system refill
        run(s, 10);
        SCHECK(s.roomOxygen(2) > 5.0f);
    }
    {  // fire starves without oxygen
        game::Ship s;
        s.init(bp, L);
        s.moveCrew(0, 1);
        run(s, 6);
        s.powerDown(data::SYS_OXYGEN);
        s.powerDown(data::SYS_OXYGEN);
        s.toggleDoor(2);  // vent C
        s.startFire(2);
        run(s, 30);
        const game::TileState* t = s.tile(4, 0);
        SCHECK(t && t->fire == 0.0f);
    }
    {  // crew repairs damaged system in its room and puts out fire there
        game::Ship s;
        s.init(bp, L);
        s.moveCrew(0, 0);
        run(s, 6);
        s.damageSystemInRoom(0, 1);
        SCHECK(s.system(data::SYS_SHIELDS)->damage == 1);
        run(s, 12);
        SCHECK(s.system(data::SYS_SHIELDS)->damage == 0);
        s.startFire(0);
        run(s, 15);
        bool anyFire = false;
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 2; ++x) anyFire |= s.tile(x, y)->fire > 0;
        SCHECK(!anyFire);
        SCHECK(s.crew(0).alive);
    }
    // ---- Fire rules (wiki "Fires"; docs/mechanics/fire.md) ----
    auto burning = [](const game::Ship& s, int x, int y) {
        const game::TileState* t = s.tile(x, y);
        return t && t->fire > 0;
    };
    {  // a new fire has 100 health and keeps it (no growth, no decay) while it has air and nobody fights it
        game::Ship s;
        s.init(bp, L);
        s.moveCrew(0, 1);
        run(s, 6);
        s.startFire(2);  // C: 1x1, crew in B
        SCHECK(s.tile(4, 0)->fire == 100.0f);
        run(s, 5);
        SCHECK(s.tile(4, 0)->fire == 100.0f);
        SCHECK(s.roomFires(2) == 1);
    }
    // Crew put out a fire at 8 x repair x fire multiplier health/s: human 9.6 (10.4 s), engi 19.2,
    // rock 16 (and takes no damage), crystal 8. Crew in the room take 2.128 hp/s per fire.
    struct RaceCase {
        const char* race;
        float secs;
        bool immune;
    };
    for (const RaceCase& rc : {RaceCase{"human", 100 / 9.6f, false}, RaceCase{"engi", 100 / 19.2f, false},
                               RaceCase{"rock", 100 / 16.0f, true}, RaceCase{"crystal", 100 / 8.0f, false}}) {
        data::ShipBlueprint b2 = bp;
        b2.crewClasses = {rc.race};
        game::Ship s;
        s.init(b2, L);
        s.moveCrew(0, 2);  // C: one tile, so the crew already stands on the fire
        run(s, 8);
        SCHECK(s.crew(0).room == 2 && !s.crew(0).moving);
        const float hp0 = s.crew(0).hp;
        s.startFire(2);
        float t = 0;
        while (burning(s, 4, 0) && t < 30) {
            s.tick(1.0f / 60.0f);
            t += 1.0f / 60.0f;
        }
        SCHECK(fabsf(t - rc.secs) < 0.25f);
        const float lost = hp0 - s.crew(0).hp;
        SCHECK(rc.immune ? lost == 0.0f : fabsf(lost - 2.128f * rc.secs) < 1.0f);
        if (fabsf(t - rc.secs) >= 0.25f) fprintf(stderr, "  %s: fire out after %.2f s\n", rc.race, t);
    }
    {  // O2 starvation: a lone fire in a vented room lasts 5..14 / 2.4 s = 2.08..5.83 s
        game::Ship s;
        s.init(bp, L);
        s.moveCrew(0, 0);
        run(s, 6);
        s.startFire(2);
        SCHECK(burning(s, 4, 0));
        s.toggleDoor(2);  // airlock: C to 0 % at once
        run(s, 2.0f);
        SCHECK(burning(s, 4, 0));
        run(s, 4.0f);
        SCHECK(!burning(s, 4, 0));
        SCHECK(s.tile(4, 0)->fireStarve == 0.0f);  // timer resets once the fire is out
    }
    {  // spread: nothing before 10 / 1.6 = 6.25 s, then the whole 2x2 room; each burnt-out system costs 1 hull
        data::ShipBlueprint b2 = bp;
        b2.health = 30;
        game::Ship s;
        s.init(b2, L);
        s.moveCrew(0, 2);  // crew out of A (C: no fire there to fight)
        run(s, 6);
        const int hull0 = s.hull();
        s.startFire(0);
        SCHECK(s.roomFires(0) == 1);
        run(s, 6.0f);
        SCHECK(s.roomFires(0) == 1);
        int most = 0;
        for (int k = 0; k < 64; ++k) {
            run(s, 1.0f);
            if (s.roomFires(0) > most) most = s.roomFires(0);
        }
        SCHECK(most == 4);
        // 4 fires eat 3.84 % O2/s, more than 2 oxygen bars refill: A suffocates and its fires die out
        SCHECK(s.roomOxygen(0) < 10.0f && s.roomFires(0) == 0);
        int burnt = 0;  // shields in A; oxygen in B if the fire got through the door
        for (data::SystemId id : {data::SYS_SHIELDS, data::SYS_OXYGEN})
            burnt += s.system(id)->damage == s.system(id)->capacity;
        SCHECK(s.system(data::SYS_SHIELDS)->damage == s.system(data::SYS_SHIELDS)->capacity);
        SCHECK(s.hull() == hull0 - burnt);
    }
    {  // Fire Suppression: every fire fought at a Crystal's 8 health/s, no crew needed
        data::ShipBlueprint b2 = bp;
        b2.augments = {"FIRE_EXTINGUISHERS"};
        game::Ship s;
        s.init(b2, L);
        s.moveCrew(0, 0);
        run(s, 6);
        s.startFire(2);
        run(s, 12.0f);
        SCHECK(burning(s, 4, 0));
        run(s, 0.7f);
        SCHECK(!burning(s, 4, 0));
    }
    {  // no ignition in a room below 10 % O2
        game::Ship s;
        s.init(bp, L);
        s.toggleDoor(2);
        run(s, 0.5f);
        s.startFire(2);
        SCHECK(!burning(s, 4, 0));
    }
    {  // determinism: same inputs -> same state
        game::Ship a, b;
        a.init(bp, L);
        b.init(bp, L);
        for (game::Ship* s : {&a, &b}) {
            s->startFire(0);
            s->breachRoom(1);
            run(*s, 7);
        }
        SCHECK(fabsf(a.roomOxygen(0) - b.roomOxygen(0)) < 1e-6f && fabsf(a.crew(0).hp - b.crew(0).hp) < 1e-6f);
    }
}
