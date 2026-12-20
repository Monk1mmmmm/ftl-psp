// Combat tests on synthetic ships (no game data needed): shields, missiles, ion, beams, flak,
// evasion, defense drones, boarding fights, hacking, battle determinism.
#include <math.h>
#include <stdio.h>

#include "core/serial.h"
#include "game/battle.h"

extern int g_fail, g_pass;
#define CCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

// Row of rooms: 0 shields(2x2) | 1 weapons(2x2) | 2 pilot(1x2) | 3 engines(1x2) | 4 hacking/teleporter (2x2)
void makeShip(data::ShipBlueprint& bp, data::ShipLayout& L, int shieldPower, int enginePower) {
    L = data::ShipLayout{};
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{1, 2, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{2, 4, 0, 1, 2};
    L.rooms[L.roomCount++] = data::Room{3, 5, 0, 1, 2};
    L.rooms[L.roomCount++] = data::Room{4, 6, 0, 2, 2};
    L.doors[L.doorCount++] = data::Door{2, 0, 0, 1, true};
    L.doors[L.doorCount++] = data::Door{4, 0, 1, 2, true};
    L.doors[L.doorCount++] = data::Door{5, 0, 2, 3, true};
    L.doors[L.doorCount++] = data::Door{6, 0, 3, 4, true};
    bp = data::ShipBlueprint{};
    bp.name = "TEST";
    bp.health = 20;
    bp.maxPower = 20;
    bp.missiles = 10;
    bp.droneParts = 5;
    auto add = [&](data::SystemId id, int room, int power) {
        data::ShipSystemDef d;
        d.id = id;
        d.room = room;
        d.power = power;
        d.start = true;
        bp.systems.push_back(d);
    };
    if (shieldPower) add(data::SYS_SHIELDS, 0, shieldPower);
    add(data::SYS_WEAPONS, 1, 8);
    add(data::SYS_PILOT, 2, 1);
    add(data::SYS_ENGINES, 3, enginePower > 0 ? enginePower : 1);
    add(data::SYS_DRONES, 4, 4);
    add(data::SYS_OXYGEN, 2, 1);  // ships without one are airless
    bp.crewClasses = {"human", "human", "human"};
    bp.crewCount = 3;
}

data::WeaponBlueprint weapon(data::WeaponType k, int dmg, float cd = 5) {
    data::WeaponBlueprint w;
    w.name = "W";
    w.kind = k;
    w.damage = dmg;
    w.cooldown = cd;
    w.power = 1;
    w.missiles = k == data::WeaponType::Missile ? 1 : 0;
    w.sp = k == data::WeaponType::Missile ? 5 : 0;  // as every missile blueprint in the game data
    w.length = 120;
    return w;
}

struct Fight {
    data::ShipBlueprint bpA, bpB;
    data::ShipLayout la, lb;
    game::Ship a, b;
    game::Battle battle;
    bool cloakB = false;  // B gets a level-1 cloaking system
    int ellW = 0, ellH = 0;  // target (B) shield ellipse semi-axes, 0 = none
    void init(int shieldsB, int enginesB = 0, uint64_t seed = 1) {
        makeShip(bpA, la, 2, 1);
        makeShip(bpB, lb, shieldsB, enginesB);
        if (cloakB) {
            data::ShipSystemDef d;
            d.id = data::SYS_CLOAKING;
            d.room = 4;
            d.power = 1;
            d.start = true;
            bpB.systems.push_back(d);
        }
        lb.ellipseW = ellW;
        lb.ellipseH = ellH;
        lb.imgX = 0, lb.imgY = 0, lb.imgW = 280, lb.imgH = 70;  // hull image centre (140, 35): the bubble centre
        a.setSide(0);
        a.init(bpA, la);
        b.setSide(1);
        b.init(bpB, lb);
        if (enginesB == 0) b.powerDown(data::SYS_ENGINES);  // 0 evasion: deterministic hits
        a.powerDown(data::SYS_ENGINES);
        battle.start(&a, &b, seed);
        battle.setAi(0, false);
        battle.setAi(1, false);
    }
    void run(float s) {
        for (int i = 0; i < int(s * 60); ++i) {
            a.tick(1.0f / 60);
            b.tick(1.0f / 60);
            battle.tick(1.0f / 60);
        }
    }
    void addWeapon(game::Ship& s, const data::WeaponBlueprint* w) {
        game::WeaponState ws;
        ws.bp = w;
        s.weaponsMut().push_back(ws);
        s.setWeaponPowered(int(s.weapons().size()) - 1, true);
    }
};

}  // namespace

void testCombat() {
    {  // enemy AI cloaks right at the start of the fight, and again once recharged with a volley coming
        static data::WeaponBlueprint laser = weapon(data::WeaponType::Laser, 1, 4);
        Fight f;
        f.cloakB = true;
        f.init(0);
        f.battle.setAi(1, true);
        f.run(0.5f);
        CCHECK(f.b.cloaked());
        f.run(40);  // cloak (5 s) ended, recharged (20 s)
        CCHECK(!f.b.cloaked() && f.b.systemReady(data::SYS_CLOAKING));
        f.addWeapon(f.a, &laser);
        f.a.setWeaponTarget(0, 1);
        f.run(5);  // weapon charges, AI cloaks before the volley lands
        CCHECK(f.b.cloaked());
    }
    {  // fight start: powered weapons start empty and charge from the first tick; an enemy cloak
       // (used at once at the fight start, wiki "Cloaking") is the only thing that holds them
        static data::WeaponBlueprint laser = weapon(data::WeaponType::Laser, 1, 10);
        for (int cloak = 0; cloak < 2; ++cloak) {
            Fight f;
            f.cloakB = cloak != 0;
            f.init(0);
            f.addWeapon(f.a, &laser);
            f.run(3);  // charged before the fight (e.g. at the previous beacon)
            CCHECK(f.a.weapons()[0].charge > 2.5f);
            f.a.resetForCombat();  // no carry-over: the Pre-Igniter is what keeps weapons charged
            f.b.resetForCombat();
            f.battle.start(&f.a, &f.b, 7);
            f.battle.setAi(0, false);
            f.battle.setAi(1, true);
            CCHECK(f.a.weapons()[0].powered && f.a.weapons()[0].charge == 0);
            f.run(2.0f / 60);  // the AI cloaks in the first Battle::tick, the pause applies from the next
            CCHECK(f.a.chargePaused() == (cloak != 0));
            f.run(1);
            const float c1 = f.a.weapons()[0].charge;
            if (!cloak) CCHECK(c1 > 0.9f && c1 < 1.25f);  // charging from t=0 (manned bonus at most)
            else CCHECK(c1 < 0.05f && f.b.cloaked());   // level-1 cloak: 5 s
            f.run(5);
            CCHECK(!f.b.cloaked() && !f.a.chargePaused());
            if (cloak) CCHECK(f.a.weapons()[0].charge > 0.5f);  // resumes once the cloak ends
        }
    }
    {  // shields absorb a laser and recharge; missiles bypass shields
        static data::WeaponBlueprint laser = weapon(data::WeaponType::Laser, 1, 4);
        static data::WeaponBlueprint missile = weapon(data::WeaponType::Missile, 2, 6);
        Fight f;
        f.init(2);
        f.run(3);
        CCHECK(f.b.shieldLayers() == 1);
        f.addWeapon(f.a, &laser);
        f.a.setAutofire(true);
        f.a.setWeaponTarget(0, 1);
        f.run(5.5f);
        CCHECK(f.b.hull() == 20);  // absorbed
        CCHECK(f.b.shieldLayers() == 0 || f.b.shieldCharge() > 0);
        f.addWeapon(f.a, &missile);
        f.a.setWeaponPowered(0, false);
        f.a.setWeaponTarget(1, 1);
        int m0 = f.a.missiles();
        f.run(7.5f);
        CCHECK(f.b.hull() == 18);
        CCHECK(f.a.missiles() == m0 - 1);
        CCHECK(f.b.system(data::SYS_WEAPONS)->damage == 2);
    }
    {  // no missiles: a charged, aimed launcher holds fire (keeps its target) until ammo arrives
        static data::WeaponBlueprint missile = weapon(data::WeaponType::Missile, 2, 4);
        Fight f;
        f.init(0);
        f.addWeapon(f.a, &missile);
        f.a.addMissiles(-f.a.missiles());
        f.a.setWeaponTarget(0, 1);
        f.run(8);
        CCHECK(f.b.hull() == 20);
        CCHECK(f.a.weapons()[0].charged() && f.a.weapons()[0].targetRoom == 1);
        f.a.addMissiles(1);
        f.run(3);
        CCHECK(f.b.hull() == 18 && f.a.missiles() == 0);
    }
    {  // shots arrive from an angle and are stopped where their path meets the shield ellipse
        static data::WeaponBlueprint laser = weapon(data::WeaponType::Laser, 1, 4);
        Fight f;
        f.ellW = 200;
        f.ellH = 100;
        f.init(2);
        f.run(3);
        f.addWeapon(f.a, &laser);
        f.a.setWeaponTarget(0, 1);
        float shieldF = 1, inTime = 0, t = 0;
        bool sawShot = false, sawFired = false;
        game::Battle::Event hit{};
        bool gotHit = false;
        for (int i = 0; i < 60 * 8 && !gotHit; ++i) {
            f.a.tick(1.0f / 60);
            f.b.tick(1.0f / 60);
            f.battle.tick(1.0f / 60);
            for (const game::Projectile& p : f.battle.projectiles()) {
                sawShot = true;
                shieldF = p.shieldF;
                inTime = p.outTime + p.inTime;
                t = p.t;
            }
            for (const game::Battle::Event& e : f.battle.events()) {
                sawFired |= e.kind == game::Battle::Event::Fired && e.side == 0;
                if (e.kind == game::Battle::Event::ShieldHit) {
                    hit = e;
                    gotHit = true;
                }
            }
            f.battle.events().clear();
        }
        CCHECK(sawShot && sawFired);
        CCHECK(shieldF < 0.9f);
        CCHECK(t < inTime);  // blocked before reaching the room
        CCHECK(gotHit);
        if (gotHit) {
            const game::Battle::Event& e = hit;
            // Hull image 280x70: centre (140, 35).
            const float u = (e.gx - 140.0f) / 200.0f, v = (e.gy - 35.0f) / 100.0f;
            CCHECK(fabsf(u * u + v * v - 1.0f) < 0.02f);
        }
        CCHECK(f.b.hull() == 20);
    }
    {  // ion on shields: pops a layer and ionizes the shield system
        static data::WeaponBlueprint ion = weapon(data::WeaponType::Laser, 0, 4);
        ion.ion = 1;
        Fight f;
        f.init(2);
        f.run(3);
        f.addWeapon(f.a, &ion);
        f.a.setWeaponTarget(0, 1);
        f.run(5.5f);
        CCHECK(f.b.system(data::SYS_SHIELDS)->ion == 1);
        CCHECK(f.b.shieldMax() == 0);
        CCHECK(f.b.hull() == 20);
        f.run(8);
        CCHECK(f.b.system(data::SYS_SHIELDS)->ion == 0);  // wore off (no further shots: manual fire)
    }
    {  // weapons cut by ion come back when it wears off; ones the player turned off stay off
        static data::WeaponBlueprint big = weapon(data::WeaponType::Laser, 1, 10);
        big.power = 4;
        Fight f;
        f.init(0);
        f.addWeapon(f.a, &big);
        f.addWeapon(f.a, &big);
        CCHECK(f.a.setWeaponPowered(0, true) && f.a.setWeaponPowered(1, true));
        f.a.ionize(1, 1);  // weapons 8 -> 7 usable: slot 1 loses power
        f.run(0.1f);
        CCHECK(f.a.weapons()[0].powered && !f.a.weapons()[1].powered);
        f.run(6);
        CCHECK(f.a.weapons()[1].powered);
        CCHECK(f.a.setWeaponPowered(1, false));
        f.a.ionize(1, 1);
        f.run(6);
        CCHECK(f.a.weapons()[0].powered && !f.a.weapons()[1].powered);
    }
    {  // beam: damage minus shield layers, once per room crossed
        static data::WeaponBlueprint beam = weapon(data::WeaponType::Beam, 2, 4);
        beam.length = 60;  // room centers 70 px apart: start in room 0, end inside room 1
        Fight f;
        f.init(2);
        f.run(3);
        f.addWeapon(f.a, &beam);
        f.a.setWeaponTarget(0, 0, 1);  // sweep from shields room toward weapons room
        f.run(7);
        CCHECK(f.b.hull() == 20 - 2);  // two rooms x (2-1), shields fixed at first contact
        CCHECK(f.b.system(data::SYS_SHIELDS)->damage == 1);  // beams damage systems, don't pop layers
    }
    {  // aimed beam: rooms crossed by a segment, and a fired segment hits exactly those rooms
        static data::WeaponBlueprint beam = weapon(data::WeaponType::Beam, 2, 4);
        beam.length = 120;
        Fight f;
        f.init(0);
        float x0, y0, x1, y1, cx, cy;
        CCHECK(f.b.roomCenterPx(0, x0, y0) && f.b.roomCenterPx(1, cx, cy));
        game::Ship::beamEnd(x0, y0, cx, cy, 120.0f, x1, y1);  // toward room 1, 120 px long
        CCHECK(fabsf(sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)) - 120.0f) < 0.01f);
        int rooms[16];
        int n = f.b.beamRooms(x0, y0, x1, y1, rooms, 16);
        CCHECK(n >= 2 && rooms[0] == 0 && rooms[1] == 1);  // in order along the beam
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j) CCHECK(rooms[i] != rooms[j]);
        CCHECK(f.b.beamRooms(x0, y0, x0, y0, rooms, 16) == 1 && rooms[0] == 0);  // zero length: its room
        CCHECK(f.b.beamRooms(-500, -500, -400, -500, rooms, 16) == 0);           // off the ship
        float ex, ey;
        game::Ship::beamEnd(5, 5, 5, 5, 30.0f, ex, ey);  // coincident: still a beam of full length
        CCHECK(fabsf(ex - 35.0f) < 0.01f && fabsf(ey - 5.0f) < 0.01f);
        f.run(3);
        f.addWeapon(f.a, &beam);
        f.a.setBeamTarget(0, x0, y0, x1, y1, 0);
        CCHECK(f.a.weapons()[0].beam.set && f.a.weapons()[0].targetRoom == 0);
        f.run(7);
        CCHECK(f.b.hull() == 20 - 2 * n);  // 2 damage per crossed room, nothing else
        f.a.setWeaponTarget(0, 1);          // a plain room target drops the segment
        CCHECK(!f.a.weapons()[0].beam.set);
    }
    {  // flak: several pieces per shot, each blocked separately
        static data::WeaponBlueprint flak = weapon(data::WeaponType::Burst, 1, 4);
        flak.burstProjectiles = 3;
        flak.radius = 20;
        Fight f;
        f.init(0);
        f.addWeapon(f.a, &flak);
        f.a.setWeaponTarget(0, 1);
        bool sawThree = false;
        for (int i = 0; i < 6 * 60; ++i) {
            f.run(1.0f / 60);
            sawThree |= f.battle.projectiles().size() == 3;
        }
        CCHECK(sawThree);
        CCHECK(f.b.hull() < 20);
    }
    {  // flak spread: shard points within radius of the room centre, neighbours hit, empty space misses
        static data::WeaponBlueprint flak = weapon(data::WeaponType::Burst, 1, 4);
        flak.burstProjectiles = 7;
        flak.radius = 60;
        Fight f;
        f.init(0);
        f.addWeapon(f.a, &flak);
        float cx = 0, cy = 0;
        CCHECK(f.b.roomCenterPx(2, cx, cy));
        bool inside = true, sawNeighbour = false, sawOutside = false, sawOwn = false;
        int total = 0;
        for (int v = 0; v < 40; ++v) {
            Fight g;
            g.init(0, 0, uint64_t(v + 1));
            g.addWeapon(g.a, &flak);
            g.a.setWeaponTarget(0, 2);
            for (int i = 0; i < 6 * 60 && g.battle.projectiles().size() < 7; ++i) g.run(1.0f / 60);
            for (const auto& p : g.battle.projectiles()) {
                ++total;
                const float dx = p.tx - cx, dy = p.ty - cy;
                inside &= sqrtf(dx * dx + dy * dy) <= 60.01f;
                if (p.targetRoom == 2) sawOwn = true;
                else if (p.targetRoom >= 0) sawNeighbour = true;
                else sawOutside = true;
            }
        }
        CCHECK(total >= 40 * 7 / 2);
        CCHECK(inside);
        CCHECK(sawOwn && sawNeighbour && sawOutside);  // outside = empty space: such shards never hit
    }
    {  // fake flak: cosmetic pieces, same outcome as without them
        static data::WeaponBlueprint plain = weapon(data::WeaponType::Burst, 1, 4);
        plain.burstProjectiles = 5;
        plain.radius = 60;
        static data::WeaponBlueprint fakey = plain;
        fakey.fakeProjectiles = 6;
        int hullA = 0, hullB = 0, fakesSeen = 0, realA = 0, realB = 0;
        for (int v = 0; v < 12; ++v) {
            Fight a, b;
            a.init(1, 3, uint64_t(v + 1));
            b.init(1, 3, uint64_t(v + 1));
            a.addWeapon(a.a, &plain);
            b.addWeapon(b.a, &fakey);
            a.a.setWeaponTarget(0, 2);
            b.a.setWeaponTarget(0, 2);
            for (int i = 0; i < 14 * 60; ++i) {
                a.run(1.0f / 60);
                b.run(1.0f / 60);
                fakesSeen = std::max(fakesSeen, int(b.battle.fakeShots().size()));
                CCHECK(a.battle.fakeShots().empty());
                realA = std::max(realA, int(a.battle.projectiles().size()));
                realB = std::max(realB, int(b.battle.projectiles().size()));
            }
            hullA += a.b.hull();
            hullB += b.b.hull();
            CCHECK(a.b.hull() == b.b.hull() && a.b.shieldLayers() == b.b.shieldLayers());
            CCHECK(b.battle.fakeShots().empty());  // all finished
        }
        CCHECK(fakesSeen == 6);
        CCHECK(hullA == hullB && realA == realB && realA == 5);
    }
    {  // evasion table and pilot requirement
        Fight f;
        f.init(0, 2);
        f.run(0.1f);
        CCHECK(f.b.system(data::SYS_PILOT)->manned);
        CCHECK(f.b.evasion() == 10 + 5 + 5);  // engines 2 = 10 %, manned pilot +5, manned engines +5
        f.b.moveCrew(0, 4);  // pilot leaves; level-1 pilot has no autopilot
        f.run(3);
        CCHECK(f.b.evasion() == 0);
    }
    {  // a ship with powered engines and a manned pilot dodges about its evasion % of shots
        static data::WeaponBlueprint laser = weapon(data::WeaponType::Laser, 0, 1);  // 0 dmg: evasion stays put
        Fight f;
        f.init(0, 2, 77);
        f.run(0.1f);
        CCHECK(f.b.system(data::SYS_PILOT)->manned && f.b.system(data::SYS_ENGINES)->manned);
        CCHECK(f.b.evasion() == 20);
        for (int i = 0; i < 4; ++i) {
            f.addWeapon(f.a, &laser);
            f.a.setWeaponTarget(i, 4);
        }
        f.a.setAutofire(true);
        f.run(90);  // short: the test ship has no oxygen system
        const game::Battle::SideStats& st = f.battle.stats(1);
        CCHECK(st.evadeRolls >= 300);
        const float rate = st.evadeRolls ? float(st.evaded) / float(st.evadeRolls) : 0.0f;
        CCHECK(rate > 0.14f && rate < 0.26f);  // 20 % +- ~3 sigma
        CCHECK(f.b.evasion() == 20);
        CCHECK(f.battle.stats(0).evadeRolls == 0);  // nothing shot at A
    }
    {  // defense drone shoots down a missile
        static data::WeaponBlueprint missile = weapon(data::WeaponType::Missile, 3, 4);
        static data::DroneBlueprint def;
        def.name = "D";
        def.kind = data::DroneType::Defense;
        def.target = "MISSILES";
        def.power = 2;
        def.cooldown = 1;
        Fight f;
        f.init(0);
        game::DroneState ds;
        ds.bp = &def;
        f.b.dronesMut().push_back(ds);
        CCHECK(f.b.setDronePowered(0, true));
        CCHECK(f.b.droneParts() == 4);
        f.addWeapon(f.a, &missile);
        f.a.setWeaponTarget(0, 1);
        f.run(6);
        CCHECK(f.b.hull() == 20);
    }
    {  // 3-shot burst laser volley vs 1 shield layer + a defense drone: every shot has exactly one
       // outcome event (ShieldHit / HullHit / Miss / ShotDown). Mk I never touches lasers; one Mk II
       // (cooldown 0.88 s > the 0.5 s a volley spans) shoots down at most one shot of it.
        static data::WeaponBlueprint burst = weapon(data::WeaponType::Laser, 1, 12);
        burst.shots = 3;
        static data::DroneBlueprint def1, def2;
        def1.name = "DEFENSE_1";
        def1.kind = data::DroneType::Defense;
        def1.target = "MISSILES";
        def1.power = 2;
        def1.cooldown = 1.0f;
        def2 = def1;
        def2.name = "DEFENSE_2";
        def2.target = "LASERS";
        def2.cooldown = 0.88f;
        struct Count {
            int fired = 0, shield = 0, hull = 0, miss = 0, down = 0;
            float downX = 0, downY = 0, aimX = 0, aimY = 0;
            float downT[4] = {0, 0, 0, 0};  // sim time of each ShotDown
        };
        auto volley = [&](const data::DroneBlueprint* d, int drones, int engines, uint64_t seed, Count& c, int& hullLeft) {
            Fight f;
            f.ellW = 160, f.ellH = 60;  // shots meet the bubble on the way in
            f.init(2, engines, seed);   // 1 shield layer
            for (int i = 0; i < drones; ++i) {
                game::DroneState ds;
                ds.bp = d;
                f.b.dronesMut().push_back(ds);
                CCHECK(f.b.setDronePowered(i, true));
            }
            f.addWeapon(f.a, &burst);
            f.a.setWeaponTarget(0, 1);
            f.run(3);
            CCHECK(f.b.shieldLayers() == 1);
            f.b.roomCenterPx(1, c.aimX, c.aimY);
            f.battle.events().clear();
            for (int t = 0; t < 13 * 60; ++t) {  // charges at 12 s; the volley lands well before the next one
                f.run(1.0f / 60);
                for (const game::Battle::Event& e : f.battle.events()) {
                    if (e.kind == game::Battle::Event::Fired && e.side == 0) ++c.fired;
                    if (e.side != 1) continue;
                    if (e.kind == game::Battle::Event::ShieldHit) ++c.shield;
                    if (e.kind == game::Battle::Event::HullHit) ++c.hull;
                    if (e.kind == game::Battle::Event::Miss) ++c.miss;
                    if (e.kind == game::Battle::Event::ShotDown) {
                        if (c.down < 4) c.downT[c.down] = float(t) / 60;
                        ++c.down;
                        c.downX = e.gx;
                        c.downY = e.gy;
                    }
                }
                f.battle.events().clear();
            }
            CCHECK(f.battle.projectiles().empty());  // nothing left in flight or vanished unresolved
            hullLeft = f.b.hull();
        };
        {  // (a) Mk I, no evasion: 1 shield pop + 2 hull hits, nothing shot down
            Count c;
            int hull = 0;
            volley(&def1, 1, 0, 3, c, hull);
            CCHECK(c.fired == 3);
            CCHECK(c.shield == 1 && c.hull == 2 && c.miss == 0 && c.down == 0);
            CCHECK(hull == 18);
        }
        {  // (a') Mk I with evasion: misses show up as Miss events, still one outcome per shot
            int misses = 0;
            for (uint64_t seed = 1; seed <= 20; ++seed) {
                Count c;
                int hull = 0;
                volley(&def1, 1, 3, seed, c, hull);
                CCHECK(c.fired == 3 && c.down == 0);
                CCHECK(c.shield + c.hull + c.miss == 3);
                CCHECK(c.shield <= 1);
                CCHECK(hull == 20 - c.hull);
                misses += c.miss;
            }
            CCHECK(misses > 0);
        }
        {  // (b) Mk II, no evasion: one kill per cooldown at most (shots fly ~1.1 s, the volley spans
           // 0.5 s: two of three is possible, all three never), the rest accounted for
            int downs = 0;
            for (uint64_t seed = 1; seed <= 20; ++seed) {
                Count c;
                int hull = 0;
                volley(&def2, 1, 0, seed, c, hull);
                CCHECK(c.fired == 3);
                CCHECK(c.down <= 2);
                if (c.down == 2) CCHECK(c.downT[1] - c.downT[0] > 0.87f);
                CCHECK(c.shield + c.hull + c.down == 3 && c.miss == 0);
                CCHECK(c.shield == (c.down == 3 ? 0 : 1));
                CCHECK(hull == 20 - c.hull);
                if (c.down) {  // destroyed on the way in, short of the aim point (visible near the ship)
                    const float dx = c.downX - c.aimX, dy = c.downY - c.aimY;
                    CCHECK(dx * dx + dy * dy > 1.0f);
                }
                downs += c.down;
            }
            CCHECK(downs > 0 && downs < 30);  // 50 % per attempt
        }
        {  // (b') two Mk IIs: each still one kill per cooldown
            for (uint64_t seed = 1; seed <= 10; ++seed) {
                Count c;
                int hull = 0;
                volley(&def2, 2, 0, seed, c, hull);
                CCHECK(c.fired == 3);
                CCHECK(c.shield + c.hull + c.down == 3 && c.miss == 0);
                CCHECK(hull == 20 - c.hull);
            }
        }
    }
    {  // Crystal shards: MISSILES type with sp 1 pierce one layer only, not two
        static data::WeaponBlueprint shard = weapon(data::WeaponType::Missile, 2, 4);
        shard.sp = 1;
        shard.missiles = 0;
        Fight f;
        f.init(4);
        f.run(5);
        CCHECK(f.b.shieldLayers() == 2);
        f.addWeapon(f.a, &shard);
        f.a.setWeaponTarget(0, 1);
        f.run(5.5f);
        CCHECK(f.b.hull() == 20);  // stopped by the second layer
        Fight g;
        g.init(2);
        g.run(3);
        CCHECK(g.b.shieldLayers() == 1);
        g.addWeapon(g.a, &shard);
        g.a.setWeaponTarget(0, 1);
        g.run(5.5f);
        CCHECK(g.b.hull() == 18);  // through one layer
    }
    {  // achievement counters: Anti-Bio kills per shot, failed evasions with max engines
        static data::WeaponBlueprint bio = weapon(data::WeaponType::Beam, 0, 4);
        bio.name = "BEAM_BIO";
        bio.persDamage = 10;
        bio.length = 20;  // stays inside one room
        Fight f;
        f.init(0);
        for (int i = 0; i < f.b.crewCount(); ++i) {
            f.b.crewMut(i).room = 4;
            f.b.crewMut(i).moving = false;
        }
        f.addWeapon(f.a, &bio);
        f.a.setWeaponTarget(0, 4, 4);
        f.run(6);
        CCHECK(f.battle.stats(0).bioBeamKills == 3);
        static data::WeaponBlueprint laser = weapon(data::WeaponType::Laser, 0, 1);
        for (int engines = 7; engines <= 8; ++engines) {
            Fight g;
            g.init(0, engines);
            for (int i = 0; i < g.b.crewCount(); ++i) g.b.crewMut(i).room = 4;  // no pilot: evasion 0
            g.addWeapon(g.a, &laser);
            g.a.setAutofire(true);
            g.a.setWeaponTarget(0, 1);
            g.run(10);
            CCHECK(g.b.system(data::SYS_ENGINES)->power == engines);
            CCHECK(engines == 8 ? g.battle.stats(1).maxHitStreak >= 5 : g.battle.stats(1).maxHitStreak == 0);
        }
    }
    {  // achievement counters: a second volley, crew shut in by a lockdown bomb
        static data::WeaponBlueprint lock = weapon(data::WeaponType::Bomb, 0, 2);
        lock.lockdown = true;
        Fight f;
        f.init(0);
        for (int i = 0; i < f.b.crewCount(); ++i) f.b.crewMut(i).room = 4;
        f.addWeapon(f.a, &lock);
        f.a.setWeaponTarget(0, 4);
        f.run(3.5f);
        CCHECK(f.battle.stats(0).lockTrapped == 3);
        CCHECK(!f.battle.stats(0).refired);
        f.a.setWeaponTarget(0, 4);
        f.run(3);
        CCHECK(f.battle.stats(0).refired);
    }
    {  // beams: sp cancels layers (Federation artillery beam, sp 5)
        static data::WeaponBlueprint beam = weapon(data::WeaponType::Beam, 1, 4);
        beam.sp = 5;
        beam.length = 20;  // stays inside one room
        Fight f;
        f.init(4);
        f.run(5);
        f.addWeapon(f.a, &beam);
        f.a.setWeaponTarget(0, 1, 1);
        f.run(6);
        CCHECK(f.b.hull() == 19);
    }
    {  // charge weapons: aimed with one stored volley, they fire it instead of waiting for all 3
        static data::WeaponBlueprint cg = weapon(data::WeaponType::Laser, 1, 2);
        cg.chargeLevels = 3;
        Fight f;
        f.init(0);
        f.addWeapon(f.a, &cg);
        f.run(2.5f);
        CCHECK(f.a.weapons()[0].chargedLevels == 1);
        f.a.setWeaponTarget(0, 1);
        f.run(1.5f);
        CCHECK(f.b.hull() == 19);
        CCHECK(f.a.weapons()[0].chargedLevels == 0);
        // aimed while empty: waits for the full 3 volleys
        f.a.setWeaponTarget(0, 1);
        f.run(5);
        CCHECK(f.b.hull() == 19);
        f.run(2.5f);
        CCHECK(f.b.hull() == 16);
    }
    {  // Chain Ion: <boost><type>damage: +1 ion per volley in a row
        static data::WeaponBlueprint chain = weapon(data::WeaponType::Laser, 0, 2);
        chain.ion = 1;
        chain.boostDamage = 1;
        chain.boostCount = 3;
        Fight f;
        f.init(0);
        f.addWeapon(f.a, &chain);
        f.a.setAutofire(true);
        f.a.setWeaponTarget(0, 1);
        f.run(3.3f);  // fires at 2 s, ~1.1 s flight
        CCHECK(f.b.system(data::SYS_WEAPONS)->ion == 1);
        f.run(2.0f);
        CCHECK(f.b.system(data::SYS_WEAPONS)->ion == 1 + 2);
        CCHECK(f.a.weapons()[0].boost == 2);
    }
    {  // heal bomb: lands on the firing ship's own room, heals there, enemy untouched
        static data::WeaponBlueprint heal = weapon(data::WeaponType::Bomb, 0, 3);
        heal.persDamage = -10;
        heal.missiles = 1;
        CCHECK(heal.support());
        Fight f;
        f.init(0);
        f.run(0.5f);
        const int room = f.a.crew(0).room;
        f.a.damageCrewInRoom(room, 60);
        const float hp0 = f.a.crew(0).hp;
        f.b.damageCrewInRoom(f.b.crew(0).room, 60);
        const float ehp0 = f.b.crew(0).hp;
        f.addWeapon(f.a, &heal);
        f.a.setWeaponTarget(0, room, -1, true);
        f.run(4.5f);
        CCHECK(f.a.crew(0).hp > hp0 + 50);
        CCHECK(f.b.crew(0).hp <= ehp0);
        CCHECK(f.b.hull() == 20);
    }
    {  // anti-drone: shoots down a combat drone; it stays powered and relaunches for a drone part
        static data::DroneBlueprint anti, comb;
        anti.name = "AD";
        anti.kind = data::DroneType::Defense;
        anti.target = "DRONES";
        anti.cooldown = 30;
        comb.name = "C";
        comb.kind = data::DroneType::Combat;
        Fight f;
        f.init(0);
        game::DroneState ds;
        ds.bp = &anti;
        f.a.dronesMut().push_back(ds);
        ds.bp = &comb;
        f.b.dronesMut().push_back(ds);
        CCHECK(f.a.setDronePowered(0, true));
        CCHECK(f.b.setDronePowered(0, true));
        CCHECK(f.b.droneParts() == 4);
        f.run(0.5f);
        CCHECK(!f.b.drones()[0].deployed && f.b.drones()[0].powered);
        f.run(10);
        CCHECK(f.b.drones()[0].deployed && f.b.droneParts() == 3);
    }
    {  // boarding: teleported crew fight natives; sabotage when alone
        Fight f;
        f.init(0);
        game::Crew c = f.a.crew(0);
        f.a.removeCrew(0);
        int idx = f.b.addCrew(c, 4);
        CCHECK(idx >= 0 && f.b.intruderCount() == 1);
        f.run(25);
        const game::SystemState* d = f.b.system(data::SYS_DRONES);
        CCHECK(d->damage > 0);  // nobody defended the drone room
        // natives sent to the intruder room win 3 vs 1
        for (int i = 0; i < f.b.crewCount(); ++i)
            if (!f.b.hostile(f.b.crew(i))) f.b.moveCrew(i, f.b.crew(idx).room);
        f.run(40);
        CCHECK(f.b.intruderCount() == 0);
        CCHECK(f.b.nativeCount() >= 1);
    }
    {  // ion intruder: ionizes the system it stands in, deals no damage, ignores crew
        Fight f;
        f.init(0);
        game::Crew c;
        c.race = "drone_boarder_ion";
        c.traits = game::raceTraits(c.race);
        c.hp = c.traits.maxHp;
        c.owner = 0;
        c.uid = 4242;
        const int idx = f.b.addCrew(c, 4);
        CCHECK(idx >= 0);
        const float hp0 = f.b.crew(0).hp;
        f.run(10);
        const game::SystemState* d = f.b.system(data::SYS_DRONES);
        CCHECK(d->ion >= 3 && d->damage == 0);
        for (int i = 0; i < f.b.crewCount(); ++i)
            if (!f.b.hostile(f.b.crew(i))) f.b.moveCrew(i, 4);
        f.run(20);
        CCHECK(f.b.crew(0).hp >= hp0 - 1);  // natives took no hits from it
    }
    {  // clone bay: dead crew come back in its room; off = the queue is erased; jump heal
        Fight f;
        f.init(0);
        data::ShipSystemDef cb;
        cb.id = data::SYS_CLONEBAY;
        cb.room = 2;  // shares the pilot room: fine for the test
        CCHECK(f.a.installSystem(cb, 1));
        CCHECK(f.a.powerUp(data::SYS_CLONEBAY));
        const int n0 = f.a.nativeCount();
        const int victim = 0;
        f.a.crewMut(victim).hp = 0;  // dies on the next tick
        f.run(0.1f);
        CCHECK(f.a.nativeCount() == n0 - 1 && f.a.cloneCount() == 1);
        f.run(12.5f);  // level 1: 12 s
        CCHECK(f.a.nativeCount() == n0 && f.a.cloneCount() == 0);
        int clone = -1;
        for (int i = 0; i < f.a.crewCount(); ++i)
            if (f.a.crew(i).alive && f.a.crew(i).room == 2 && f.a.crew(i).hp == f.a.crew(i).traits.maxHp) clone = i;
        CCHECK(clone >= 0);
        // unpowered: the queued clone is lost after 3 s
        f.a.powerDown(data::SYS_CLONEBAY);
        f.a.crewMut(clone).hp = 0;
        f.run(0.1f);
        CCHECK(f.a.cloneCount() == 1);
        f.run(3.5f);
        CCHECK(f.a.cloneCount() == 0 && f.a.nativeCount() == n0 - 1);
        // jump heal 8 hp at level 1, no power needed
        int hurt = -1;
        for (int i = 0; i < f.a.crewCount() && hurt < 0; ++i)
            if (f.a.crew(i).alive) hurt = i;
        f.a.crewMut(hurt).hp = 50;
        f.a.onJump();
        CCHECK(f.a.crew(hurt).hp == 58);
        // our crew dying aboard the enemy ship are cloned at home
        Fight g;
        g.init(0);
        CCHECK(g.a.installSystem(cb, 1) && g.a.powerUp(data::SYS_CLONEBAY));
        game::Crew c = g.a.crew(0);
        g.a.removeCrew(0);
        const int bi = g.b.addCrew(c, 4);
        g.b.crewMut(bi).hp = 0;
        g.run(0.2f);
        CCHECK(g.a.cloneCount() == 1);
    }
    {  // doors: level 2+ blast doors stop boarders until broken; hacked doors lock our crew in;
       // no door control without a working door system
        auto walkTime = [](int doorLvl, bool hostileWalker, bool hack) {
            Fight f;
            f.init(0);
            data::ShipSystemDef dd;
            dd.id = data::SYS_DOORS;
            dd.room = 3;
            f.a.installSystem(dd, doorLvl);
            game::Crew c = f.a.crew(0);
            if (hostileWalker) {
                c.owner = 1;
                c.uid = 777;
                while (f.a.crewCount() > 0) f.a.removeCrew(0);  // no defenders to fight it
                f.a.addCrew(c, 0);
            }
            int ci = -1;
            for (int i = 0; i < f.a.crewCount(); ++i)
                if ((f.a.crew(i).owner == 1) == hostileWalker && f.a.crew(i).alive) ci = i;
            if (!hostileWalker) {  // start from room 0
                f.a.moveCrew(ci, 0);
                f.run(8);
            }
            if (hack) f.a.systemMut(data::SYS_DOORS)->hacked = 100;
            f.a.moveCrew(ci, 1);
            for (int t = 0; t < 60 * 30; ++t) {
                f.run(1.0f / 60);
                if (f.a.crew(ci).room == 1 && !f.a.crew(ci).moving) return float(t) / 60;
            }
            return 99.0f;
        };
        CCHECK(walkTime(1, true, false) < 3);   // level 1: boarders walk through
        const float t2 = walkTime(2, true, false);
        CCHECK(t2 > 8 && t2 < 12);              // level 2: break the door first (8 s)
        CCHECK(walkTime(2, false, false) < 3);  // our crew: doors open for them
        const float th = walkTime(2, false, true);
        CCHECK(th > 12 && th < 16);             // hacked: our crew break a level 3 door (12 s)
        Fight g;
        g.init(0);
        data::ShipSystemDef dd;
        dd.id = data::SYS_DOORS;
        dd.room = 3;
        g.a.installSystem(dd, 1);
        CCHECK(g.a.toggleDoor(0));
        g.a.systemMut(data::SYS_DOORS)->damage = 1;
        CCHECK(!g.a.toggleDoor(0) && !g.a.setAllDoors(false));
    }
    {  // lockdown bomb seals the room 10 s; Zoltan crew power their room's system for free
        static data::WeaponBlueprint lock = weapon(data::WeaponType::Bomb, 0, 3);
        lock.lockdown = true;
        lock.missiles = 1;
        Fight f;
        f.init(0);
        f.addWeapon(f.a, &lock);
        f.a.setWeaponTarget(0, 1);
        f.run(4.5f);
        CCHECK(f.b.roomLocked(1));
        int ci = -1;
        for (int i = 0; i < f.b.crewCount(); ++i)
            if (f.b.crew(i).alive && f.b.crew(i).room != 1) ci = i;
        f.b.moveCrew(ci, 1);
        f.run(3);
        CCHECK(f.b.crew(ci).room != 1);  // waits at the wall
        f.run(10);
        CCHECK(!f.b.roomLocked(1) && f.b.crew(ci).room == 1);
        // Zoltan power
        Fight z;
        z.init(0);
        z.a.powerUp(data::SYS_ENGINES);
        z.a.powerUp(data::SYS_ENGINES);
        z.a.powerUp(data::SYS_SHIELDS);  // 2 bars (one layer)
        const int free0 = z.a.reactorFree();
        const int z0 = z.a.system(data::SYS_ENGINES)->power;
        const int zi = z.a.addCrewMember("energy");
        CCHECK(zi >= 0);
        {  // unpowered system: the Zoltan bar adds power (nothing from the reactor)
            Fight u;
            u.init(0);
            const int uf = u.a.reactorFree(), ui = u.a.addCrewMember("energy");
            const int ur = u.a.system(data::SYS_ENGINES)->room;
            u.a.moveCrew(ui, ur);
            u.run(8);
            CCHECK(u.a.system(data::SYS_ENGINES)->power == 1 && u.a.system(data::SYS_ENGINES)->zoltan == 1 && u.a.reactorFree() == uf);
        }
        z.a.moveCrew(zi, 3);  // engines room
        z.run(8);
        CCHECK(z.a.system(data::SYS_ENGINES)->zoltan == 1);
        // the Zoltan bar replaces a reactor bar: same total power, reactor relieved by one
        CCHECK(z0 >= 1 && z.a.system(data::SYS_ENGINES)->power == z0 && z.a.reactorFree() == free0 + 1);
        z.a.moveCrew(zi, 0);
        z.run(8);
        CCHECK(z.a.system(data::SYS_ENGINES)->zoltan == 0 && z.a.reactorFree() >= 0);
        CCHECK(z.a.system(data::SYS_ENGINES)->power == z0);  // room 0 may hold a system the Zoltan now feeds
        // shields (pairs): one Zoltan at 2 power keeps 2 (1 reactor + 1 Zoltan), never jumps to 4
        Fight w;
        w.init(0);
        w.a.powerUp(data::SYS_SHIELDS);
        const game::SystemState* sh = w.a.system(data::SYS_SHIELDS);
        const int s0 = sh->power, sfree = w.a.reactorFree(), wi = w.a.addCrewMember("energy");
        CCHECK(s0 == 2 && wi >= 0);
        w.a.moveCrew(wi, sh->room);
        w.run(8);
        CCHECK(sh->zoltan == 1 && sh->power == 2 && w.a.reactorFree() == sfree + 1 && w.a.shieldMax() == 1);
        {  // weapons (user report): a Zoltan in an empty weapons room and 2 spare reactor bars still
           // power a 3-power weapon (2 reactor + 1 Zoltan); the Zoltan bar shows unused until then
            static data::WeaponBlueprint halberd = weapon(data::WeaponType::Beam, 1, 17);
            halberd.power = 3;
            Fight h;
            h.init(0);
            h.addWeapon(h.a, &halberd);
            CCHECK(h.a.setWeaponPowered(0, false));
            h.a.upgradeReactor(2 - h.a.reactorFree());
            const game::SystemState* ws = h.a.system(data::SYS_WEAPONS);
            CCHECK(h.a.reactorFree() == 2 && !h.a.setWeaponPowered(0, true));  // no Zoltan: 3 > 2
            const int hi = h.a.addCrewMember("energy");
            h.a.moveCrew(hi, ws->room);
            h.run(8);
            CCHECK(ws->zoltan == 1 && ws->power == 0 && h.a.reactorFree() == 2);
            CCHECK(h.a.setWeaponPowered(0, true));
            CCHECK(ws->power == 3 && h.a.reactorFree() == 0);
            h.run(1);
            CCHECK(h.a.weapons()[0].powered && h.a.reactorFree() == 0);
            CCHECK(h.a.setWeaponPowered(0, false) && h.a.reactorFree() == 2);
        }
        {  // ion (user report): two Zoltans in a 4-bar shield room keep one layer up when it is fully ionized
            Fight q;
            q.init(0);
            CCHECK(q.a.upgradeSystem(data::SYS_SHIELDS) && q.a.upgradeSystem(data::SYS_SHIELDS));
            q.a.powerUp(data::SYS_SHIELDS);
            q.a.powerUp(data::SYS_SHIELDS);
            const game::SystemState* sh = q.a.system(data::SYS_SHIELDS);
            CCHECK(sh->capacity == 4 && sh->power == 4);
            for (int k = 0; k < 2; ++k) {
                const int ci = q.a.addCrewMember("energy");
                CCHECK(ci >= 0);
                q.a.moveCrew(ci, sh->room);
            }
            q.run(8);
            CCHECK(sh->zoltan == 2 && sh->power == 4);
            const int free = q.a.reactorFree();
            q.a.ionize(sh->room, 4);
            q.run(0.5f);
            CCHECK(sh->ion > 0 && sh->zoltan == 2 && sh->power == 2 && q.a.shieldMax() == 1);
            CCHECK(q.a.reactorFree() == free + 2);  // the reactor's 2 bars are back in the reactor
        }
        // crystal: half suffocation damage
        CCHECK(game::raceTraits("crystal").suffocateMul == 0.5f);
    }
    {  // enemy hacking drone on a room with a Zoltan (user report): the Zoltan bar survives the hack and
       // is there after it; the fight ending (hacker destroyed) clears hacks, room lock and door lock
        auto hackedZoltan = [](Fight& f, int& zi) {
            f.init(0);
            data::ShipSystemDef hk, dd;
            hk.id = data::SYS_HACKING;
            hk.room = 2;
            CCHECK(f.b.installSystem(hk, 1) && f.b.powerUp(data::SYS_HACKING));
            dd.id = data::SYS_DOORS;
            dd.room = 3;  // with the engines: one pulse hacks both
            CCHECK(f.a.installSystem(dd, 1));
            zi = f.a.addCrewMember("energy");
            CCHECK(zi >= 0 && f.a.moveCrew(zi, 3));
            f.run(25);  // Zoltan in the engines room, the enemy's hacking charged
            CCHECK(f.a.system(data::SYS_ENGINES)->zoltan == 1 && f.a.system(data::SYS_ENGINES)->power == 1);
            CCHECK(f.battle.launchHack(1, 3));
            f.run(4);
            CCHECK(f.battle.hackAttached(1) && f.a.roomLocked(3) && f.a.system(data::SYS_ENGINES)->hackAttached);
            CCHECK(f.battle.hackPulse(1));
            f.run(0.5f);
            CCHECK(f.a.system(data::SYS_ENGINES)->hacked > 0 && f.a.system(data::SYS_DOORS)->hacked > 0);
            CCHECK(!f.a.toggleDoor(0));  // hacked door system
        };
        {  // (a) the hack ends (pulse over, the hacker's hacking system destroyed): Zoltan bar still there
            Fight f;
            int zi = -1;
            hackedZoltan(f, zi);
            f.a.moveCrew(zi, 0);  // ordered out: waits at the locked doors, still in the room
            f.run(1);
            CCHECK(f.a.crew(zi).room == 3 && f.a.system(data::SYS_ENGINES)->zoltan == 1);
            f.a.moveCrew(zi, 3);  // stays after all
            f.run(6);             // level-1 pulse (4 s) over
            f.b.systemMut(data::SYS_HACKING)->damage = 1;
            f.run(0.5f);
            const game::SystemState* e = f.a.system(data::SYS_ENGINES);
            CCHECK(!f.battle.hackAttached(1) && !f.a.roomLocked(3) && e->hacked <= 0 && !e->hackAttached);
            CCHECK(e->zoltan == 1 && e->power == 1);
        }
        {  // (b) the hacker is destroyed mid-pulse: everything is released at once
            Fight f;
            int zi = -1;
            hackedZoltan(f, zi);
            CCHECK(f.a.moveCrew(zi, 0));  // ordered out of the locked room: waits at the wall
            f.run(1);
            CCHECK(f.a.crew(zi).room == 3 && f.a.crew(zi).moving);
            f.b.damageHull(100);
            f.run(1.0f / 60);
            CCHECK(f.battle.result() == game::Battle::Result::EnemyDestroyed);
            const game::SystemState* e = f.a.system(data::SYS_ENGINES);
            const game::SystemState* d = f.a.system(data::SYS_DOORS);
            CCHECK(!f.battle.hackAttached(1) && !f.a.roomLocked(3));
            CCHECK(e->hacked <= 0 && !e->hackAttached && d->hacked <= 0 && !d->hackAttached);
            CCHECK(e->zoltan == 1 && e->power == 1);
            CCHECK(f.a.toggleDoor(0));  // door system usable again
            f.a.toggleDoor(0);
            f.run(8);  // the ships tick on after the fight (battle idle)
            CCHECK(f.a.crew(zi).room == 0 && !f.a.crew(zi).moving);  // the room let it out
            CCHECK(f.a.system(data::SYS_ENGINES)->zoltan == 0 && f.a.system(data::SYS_SHIELDS)->zoltan == 1);
        }
        {  // the reverse: the player's drone on the enemy is gone when the enemy loses its crew/hull
            Fight f;
            f.init(0);
            data::ShipSystemDef hk;
            hk.id = data::SYS_HACKING;
            hk.room = 2;
            CCHECK(f.a.installSystem(hk, 1) && f.a.powerUp(data::SYS_HACKING));
            f.run(25);
            CCHECK(f.battle.launchHack(0, 3));
            f.run(4);
            CCHECK(f.battle.hackPulse(0));
            f.run(0.5f);
            CCHECK(f.b.roomLocked(3) && f.b.system(data::SYS_ENGINES)->hacked > 0);
            f.b.damageHull(100);
            f.run(1.0f / 60);
            CCHECK(!f.battle.hackAttached(0) && !f.b.roomLocked(3) && f.b.system(data::SYS_ENGINES)->hacked <= 0);
        }
    }
    {  // Crystal lockdown power: seals the own room for 12 s, 50 s recharge, recharged by a jump
        Fight f;
        f.init(0);
        const int ci = f.a.addCrewMember("crystal");
        CCHECK(ci >= 0);
        CCHECK(!f.a.crystalLockdown(0));  // human
        const int room = f.a.crew(ci).room;
        CCHECK(f.a.crystalLockdown(ci));
        CCHECK(f.a.roomLocked(room) && f.a.roomLockdown(room) == game::kCrystalLockTime);
        CCHECK(!f.a.crystalLockdown(ci));  // recharging
        f.run(13);
        CCHECK(!f.a.roomLocked(room) && !f.a.crystalLockdown(ci));
        f.run(38);
        CCHECK(f.a.crystalLockdown(ci));
        f.a.onJump();
        CCHECK(f.a.crew(ci).lockdownCd == 0);
        // AI: an enemy Crystal facing two intruders seals the room
        Fight g;
        g.init(0);
        const int ei = g.b.addCrewMember("crystal");
        const int er = g.b.crew(ei).room;
        for (int k = 0; k < 2; ++k) {
            game::Crew in = g.a.crew(k);
            in.uid = 900 + k;
            CCHECK(g.b.addCrew(in, er) >= 0);
        }
        g.battle.setAi(1, true);
        g.run(1);
        CCHECK(g.b.roomLocked(er));
    }
    {  // augments: pre-igniter, replicator, drones lost on a jump (+ recovery arm), backup DNA,
       // O2 masks, armor rolls
        static data::WeaponBlueprint laser = weapon(data::WeaponType::Laser, 1, 10);
        Fight f;
        f.init(0);
        f.addWeapon(f.a, &laser);
        CCHECK(f.a.setWeaponPowered(0, true));
        f.a.augments().push_back("WEAPON_PREIGNITE");
        f.a.resetForCombat();
        CCHECK(f.a.weapons()[0].charged());
        // Explosive Replicator keeps about half the missiles
        static data::WeaponBlueprint ms = weapon(data::WeaponType::Missile, 1, 0.5f);
        Fight m;
        m.init(0);
        m.a.addMissiles(100);
        const int m0 = m.a.missiles();
        m.a.augments().push_back("EXPLOSIVE_REPLICATOR");
        m.addWeapon(m.a, &ms);
        CCHECK(m.a.setWeaponPowered(0, true));
        m.a.setAutofire(true);
        m.a.setWeaponTarget(0, 1);
        m.run(30);
        const int used = m0 - m.a.missiles();
        int shots = m.battle.stats(0).missileShots;
        CCHECK(shots > 20 && used > shots / 4 && used < shots * 3 / 4);
        // drones: a jump retracts and switches off deployed drones; nothing relaunches (or spends a part)
        // until the player powers one on again
        static data::DroneBlueprint def;
        def.name = "D";
        def.kind = data::DroneType::Defense;
        Fight d;
        d.init(0);
        game::DroneState dst;
        dst.bp = &def;
        d.a.dronesMut().push_back(dst);
        CCHECK(d.a.setDronePowered(0, true));
        const int p0 = d.a.droneParts();
        d.a.onJump();
        CCHECK(!d.a.drones()[0].deployed && !d.a.drones()[0].powered && d.a.droneParts() == p0);
        d.battle.start(&d.a, &d.b, 3);
        CCHECK(!d.a.drones()[0].deployed && d.a.droneParts() == p0);  // not auto-spent
        CCHECK(d.a.setDronePowered(0, true) && d.a.drones()[0].deployed && d.a.droneParts() == p0 - 1);
        d.a.augments().push_back("DRONE_RECOVERY");
        d.a.onJump();
        CCHECK(d.a.droneParts() == p0);
        // Backup DNA: an unpowered clone bay keeps its clones
        Fight c;
        c.init(0);
        data::ShipSystemDef cb;
        cb.id = data::SYS_CLONEBAY;
        cb.room = 2;
        CCHECK(c.a.installSystem(cb, 1));
        c.a.augments().push_back("BACKUP_DNA");
        c.a.crewMut(0).hp = 0;
        c.run(5);
        CCHECK(c.a.cloneCount() == 1);
        {  // the queue survives a save (taken at a jump)
            core::SaveWriter w;
            c.a.saveState(w);
            game::Ship c2;
            c2.init(c.bpA, c.la);
            core::SaveReader r(w.str());
            static data::Blueprints noBps;
            CCHECK(c2.loadState(r, noBps) && c2.cloneCount() == 1);
        }
    }
    {  // internal repair drone walks from the drone bay first; DRONE_SPEED gets there sooner
        static data::DroneBlueprint rep;
        rep.name = "R";
        rep.kind = data::DroneType::Repair;
        auto firstFix = [](bool fast) {
            Fight f;
            f.init(0);
            game::DroneState ds;
            ds.bp = &rep;
            f.a.dronesMut().push_back(ds);
            if (fast) f.a.augments().push_back("DRONE_SPEED");
            // keep crew away from the weapons room (room 1); drone bay is room 4
            for (int i = 0; i < f.a.crewCount(); ++i) f.a.crewMut(i).alive = false;
            f.a.systemMut(data::SYS_WEAPONS)->damage = 1;
            f.a.setDronePowered(0, true);
            for (int t = 0; t < 600; ++t) {
                f.a.tick(1.0f / 60);
                if (f.a.system(data::SYS_WEAPONS)->repairProgress > 0) return t;
            }
            return 9999;
        };
        const int slow = firstFix(false), fast = firstFix(true);
        CCHECK(slow > 30 && slow < 600 && fast < slow);
    }
    {  // shields power in pairs: never odd, damage to an odd usable drops the spare bar
        Fight f;
        f.init(0);
        game::SystemState* sh = f.a.systemMut(data::SYS_SHIELDS);
        while (f.a.powerDown(data::SYS_SHIELDS)) {}
        CCHECK(sh->power == 0);
        f.a.powerUp(data::SYS_SHIELDS);
        CCHECK(sh->power == 2 || sh->power == 0);
        while (f.a.powerUp(data::SYS_SHIELDS)) {}
        CCHECK(sh->power % 2 == 0);
        const int full = sh->power;
        if (full >= 2) {
            f.a.damageSystemInRoom(sh->room, 1);
            f.a.tick(1.0f / 60);
            CCHECK(sh->power % 2 == 0 && sh->power <= full);
            f.a.powerDown(data::SYS_SHIELDS);
            CCHECK(sh->power % 2 == 0);
        }
    }
    {  // battle AI vs AI is deterministic and ends
        static data::WeaponBlueprint laser = weapon(data::WeaponType::Laser, 1, 4);
        static data::WeaponBlueprint missile = weapon(data::WeaponType::Missile, 2, 8);
        int hullA[2], hullB[2];
        game::Battle::Result res[2];
        for (int k = 0; k < 2; ++k) {
            Fight f;
            f.init(2, 2, 42);
            for (game::Ship* s : {&f.a, &f.b}) {
                game::WeaponState w1, w2;
                w1.bp = &laser;
                w2.bp = &missile;
                s->weaponsMut().push_back(w1);
                s->weaponsMut().push_back(w2);
            }
            f.battle.setAi(0, true);
            f.battle.setAi(1, true);
            f.run(240);
            hullA[k] = f.a.hull();
            hullB[k] = f.b.hull();
            res[k] = f.battle.result();
        }
        CCHECK(hullA[0] == hullA[1] && hullB[0] == hullB[1] && res[0] == res[1]);
        CCHECK(hullA[0] < 20 || hullB[0] < 20);
    }
    {  // mind control: level 3 = 28 s, +30 hp; Zoltan shield blocks; the player frees own crew
        using M = game::Battle::MindResult;
        data::ShipBlueprint bpA, bpB;
        data::ShipLayout la, lb;
        makeShip(bpA, la, 2, 1);
        makeShip(bpB, lb, 0, 0);
        for (data::ShipBlueprint* bp : {&bpA, &bpB})
            for (data::ShipSystemDef& d : bp->systems)
                if (d.id == data::SYS_DRONES) {
                    d.id = data::SYS_MIND;
                    d.power = 3;
                }
        game::Ship a, b;
        a.setSide(0);
        a.init(bpA, la);
        b.setSide(1);
        b.init(bpB, lb);
        game::Battle battle;
        battle.start(&a, &b, 3);
        battle.setAi(0, false);
        battle.setAi(1, false);
        auto run = [&](float s) {
            for (int i = 0; i < int(s * 60); ++i) {
                a.tick(1.0f / 60);
                b.tick(1.0f / 60);
                battle.tick(1.0f / 60);
            }
        };
        auto controlled = [](const game::Ship& s) {
            for (int i = 0; i < s.crewCount(); ++i)
                if (s.crew(i).mind) return i;
            return -1;
        };
        const int rb = b.crew(0).room;
        CCHECK(a.system(data::SYS_MIND) && a.system(data::SYS_MIND)->power == 3);
        CCHECK(battle.mindControl(0, 1, rb) == M::NotReady);
        run(21);
        CCHECK(battle.mindControl(0, 1, 99) == M::NoTarget);
        b.setSuperShield(5, 5);
        CCHECK(battle.mindControl(0, 1, rb) == M::Shielded);
        b.setSuperShield(0, 0);
        CCHECK(battle.mindControl(0, 1, rb) == M::Ok);
        int ci = controlled(b);
        CCHECK(ci >= 0 && b.crew(ci).owner == 0 && b.hostile(b.crew(ci)) && b.crew(ci).traits.maxHp == 130.0f);
        CCHECK(b.nativeCount() == 3 && battle.result() == game::Battle::Result::None);  // still counts as theirs
        run(27);
        CCHECK(controlled(b) == ci);
        run(1.5f);
        CCHECK(controlled(b) < 0 && b.crew(ci).owner == 1 && b.crew(ci).traits.maxHp == 100.0f && b.crew(ci).hp <= 100.0f);
        // The enemy takes one of ours; we free it (any level works); the enemy can't free its own.
        run(21);  // our system recharges (no charging while it held its target)
        const int ra = a.crew(0).room;
        CCHECK(battle.mindControl(1, 0, ra) == M::Ok);
        ci = controlled(a);
        CCHECK(ci >= 0 && a.hostile(a.crew(ci)) && a.nativeCount() == 3);
        CCHECK(battle.mindControl(1, 1, b.crew(0).room) != M::Freed);
        CCHECK(battle.mindControl(0, 0, a.crew(ci).room) == M::Freed);
        CCHECK(controlled(a) < 0 && !a.hostile(a.crew(ci)));
        // depowering the controller's system ends it early
        run(21);
        int live = 0;
        while (live < b.crewCount() - 1 && !b.crew(live).alive) ++live;
        const M mr = battle.mindControl(0, 1, b.crew(live).room);
        if (mr != M::Ok)
            fprintf(stderr, "mind: %d charge %.2f active %.1f power %d alive %d\n", int(mr), a.system(data::SYS_MIND)->charge,
                    a.system(data::SYS_MIND)->active, a.system(data::SYS_MIND)->power, int(b.crew(1).alive));
        CCHECK(mr == M::Ok && controlled(b) >= 0);
        while (a.powerDown(data::SYS_MIND)) {}
        run(0.5f);
        CCHECK(controlled(b) < 0);
        battle.stop();
    }

    // Zoltan super shield (wiki "Zoltan Shield").
    {  // points taken per hit; drone beams are not doubled
        using B = game::Battle;
        data::WeaponBlueprint beam = weapon(data::WeaponType::Beam, 1);
        CCHECK(B::superShieldHit(beam, 0, false) == 2);  // Artillery Beam too
        beam.damage = 3;
        CCHECK(B::superShieldHit(beam, 0, false) == 6);
        beam.damage = 0;
        beam.persDamage = 4;  // Anti-Bio
        CCHECK(B::superShieldHit(beam, 0, false) == 2);
        beam.persDamage = 0;  // Fire Beam
        CCHECK(B::superShieldHit(beam, 0, false) == 2);
        beam.name = "DRONE_FIREBEAM";
        CCHECK(B::superShieldHit(beam, 0, true) == 1);
        beam.damage = 1;
        beam.name = "DRONE_BEAM";
        CCHECK(B::superShieldHit(beam, 0, true) == 1);
        beam.name = "DRONE_BEAM2";
        CCHECK(B::superShieldHit(beam, 0, true) == 2);
        data::WeaponBlueprint bomb = weapon(data::WeaponType::Bomb, 0);
        bomb.persDamage = -10;  // Healing / Repair Burst
        CCHECK(B::superShieldHit(bomb, 0, false) == 0);
        bomb.persDamage = 2;  // Small Bomb: no hull damage, 2 system damage
        bomb.sysDamage = 2;
        CCHECK(B::superShieldHit(bomb, 0, false) == 0);  // stopped, shield unharmed (as boarding drones)
    }
    {  // beams have no flight: the beam is out (sweeping) on the tick it fires, with its launch sound
        static data::WeaponBlueprint beam = weapon(data::WeaponType::Beam, 1, 3);
        Fight f;
        f.init(0);
        f.addWeapon(f.a, &beam);
        f.a.setWeaponTarget(0, 0, 1);
        bool fired = false;
        for (int i = 0; i < 60 * 5 && !fired; ++i) {
            f.run(1.0f / 60);
            for (const game::Battle::Event& e : f.battle.events()) fired = fired || e.kind == game::Battle::Event::Fired;
            f.battle.events().clear();
        }
        CCHECK(fired && f.battle.projectiles().size() == 1 && f.battle.projectiles()[0].resolved);
    }
    {  // Small Bomb vs Zoltan shield: caught on the bubble, no room damage, shield unharmed
        static data::WeaponBlueprint bomb = weapon(data::WeaponType::Bomb, 0, 3);
        bomb.sysDamage = 2;
        bomb.persDamage = 2;
        bomb.missiles = 1;
        Fight f;
        f.ellW = 200;
        f.ellH = 100;
        f.init(2);
        f.run(5);
        f.b.setSuperShield(5, 5);
        f.a.addMissiles(10);
        f.addWeapon(f.a, &bomb);
        f.a.setWeaponTarget(0, 1);
        int hull = 0, caught = 0;
        bool onRim = true;
        for (int i = 0; i < 60 * 5; ++i) {
            f.run(1.0f / 60);
            for (const game::Battle::Event& e : f.battle.events()) {
                hull += e.kind == game::Battle::Event::HullHit;
                if (e.kind == game::Battle::Event::ShieldHit) {
                    ++caught;
                    const float u = (e.gx - 140.0f) / 200.0f, v = (e.gy - 35.0f) / 100.0f;
                    onRim = onRim && fabsf(u * u + v * v - 1.0f) < 0.01f;
                }
            }
            f.battle.events().clear();
        }
        int dmg = 0;
        for (const game::SystemState& s : f.b.systems()) dmg += s.damage;
        CCHECK(caught == 1 && hull == 0 && dmg == 0 && onRim && f.b.superShield() == 5);
    }
    {  // a shield layer that comes up while a shot is already inside the bubble stops it there
        static data::WeaponBlueprint laser = weapon(data::WeaponType::Laser, 1, 4);
        int blockedLate = 0;
        for (int k = 0; k <= 30; ++k) {
            const float off = 1.6f + 0.05f * float(k);  // layer back 2 s after the pop
            Fight f;
            f.ellW = 200;
            f.ellH = 100;
            f.init(2);
            f.addWeapon(f.a, &laser);
            f.a.setWeaponTarget(0, 1);
            f.a.setAutofire(true);
            float t = 0, fired = -1;
            bool popped = false, done = false;
            for (int i = 0; i < 60 * 7 && !done; ++i) {
                if (!popped && t >= off) popped = f.b.popShield() || true;
                f.run(1.0f / 60);
                t += 1.0f / 60;
                for (const game::Battle::Event& e : f.battle.events()) {
                    if (e.kind == game::Battle::Event::Fired && fired < 0) fired = t;
                    if (fired < 0 || done) continue;
                    if (e.kind == game::Battle::Event::HullHit) {
                        CCHECK(f.b.shieldLayers() == 0);  // never through an up layer
                        done = true;
                    } else if (e.kind == game::Battle::Event::ShieldHit) {
                        const float u = (e.gx - 140.0f) / 200.0f, v = (e.gy - 35.0f) / 100.0f;
                        blockedLate += u * u + v * v < 0.98f;  // stopped inside the bubble
                        done = true;
                    }
                }
                f.battle.events().clear();
            }
            CCHECK(done);
        }
        CCHECK(blockedLate > 0);
    }
    {  // beam: damage once per swipe; once the shield breaks the swipe goes on (that room is spared)
        static data::WeaponBlueprint beam = weapon(data::WeaponType::Beam, 1, 3);
        auto swipe = [](int super, int shields, int& left) {
            Fight f;
            f.init(shields);
            f.run(5);
            f.b.setSuperShield(super, 5);
            f.addWeapon(f.a, &beam);
            f.a.setWeaponTarget(0, 0, 1);  // 120 px from room 0 towards room 1: rooms 0, 1, 2
            f.run(6);
            left = f.b.superShield();
            return 20 - f.b.hull();
        };
        int left = -1;
        CCHECK(swipe(5, 0, left) == 0 && left == 3);
        const int bare = swipe(0, 0, left);
        CCHECK(bare >= 2);
        CCHECK(swipe(2, 0, left) == bare - 1 && left == 0);
        CCHECK(swipe(1, 0, left) == bare - 1 && left == 0);
        CCHECK(swipe(1, 2, left) == 0 && left == 0);  // regular layer stops the rest
    }
    {  // Reverse Ion Field: 2 copies protect the super shield; resisted shots pass if no bubble is up
        static data::WeaponBlueprint ion = weapon(data::WeaponType::Laser, 0, 3);
        ion.ion = 1;
        for (int shields : {0, 2}) {
            Fight f;
            f.ellW = 200;
            f.ellH = 100;
            f.init(shields);
            f.run(5);
            f.b.setSuperShield(5, 5);
            f.b.augments().push_back("ION_ARMOR");
            f.b.augments().push_back("ION_ARMOR");
            f.addWeapon(f.a, &ion);
            f.a.setAutofire(true);
            f.a.setWeaponTarget(0, 1);
            int ionized = 0, hits = 0;
            for (int i = 0; i < 60 * 40; ++i) {
                f.run(1.0f / 60);
                if (f.b.system(data::SYS_WEAPONS)->ion > ionized) ionized = f.b.system(data::SYS_WEAPONS)->ion;
                for (const game::Battle::Event& e : f.battle.events()) hits += e.kind == game::Battle::Event::HullHit;
                f.battle.events().clear();
            }
            CCHECK(f.b.superShield() == 5);
            if (shields) CCHECK(hits == 0 && ionized == 0);
            else CCHECK(hits > 0 && ionized > 0);
        }
        Fight f;
        f.init(0);
        CCHECK(!f.b.superShieldResistsIon());
        f.b.augments().push_back("ION_ARMOR");
        int n = 0;
        for (int i = 0; i < 1000; ++i) n += f.b.superShieldResistsIon();
        CCHECK(n > 400 && n < 600);
    }
    {  // pulsar: the super shield takes 3-4 and protects all systems; not without a Shields system
        auto pulse = [](int shields, int super, int copies, int& left) {
            Fight f;
            f.init(shields);
            f.b.setSuperShield(super, 5);
            for (int i = 0; i < copies; ++i) f.b.augments().push_back("ION_ARMOR");
            f.battle.setEnvironment("pulsar", "");
            f.run(6.2f);
            left = f.b.superShield();
            int ion = 0;
            for (const game::SystemState& s : f.b.systems()) ion += s.ion;
            return ion;
        };
        int left = -1;
        CCHECK(pulse(2, 5, 0, left) == 0 && (left == 1 || left == 2));
        CCHECK(pulse(2, 1, 0, left) == 0 && left == 0);
        CCHECK(pulse(2, 5, 2, left) == 0 && left == 5);
        CCHECK(pulse(0, 5, 0, left) > 0 && left == 5);  // game bug
    }
    {  // solar flare: 1-2 fires with any shield up (super adds nothing to regular), 3-6 without
        int most[3] = {0, 0, 0}, least[3] = {99, 99, 99};
        for (uint64_t seed = 1; seed <= 20; ++seed)
            for (int k = 0; k < 3; ++k) {  // none, super only, both
                Fight f;
                f.init(2, 0, seed);
                if (k < 2) f.b.powerDown(data::SYS_SHIELDS), f.b.powerDown(data::SYS_SHIELDS);
                if (k > 0) f.b.setSuperShield(5, 5);
                f.battle.setEnvironment("sun", "");
                int n = 0;
                for (int i = 0; i < 60 * 7 && n == 0; ++i) {
                    f.run(1.0f / 60);
                    for (int y = 0; y < 2; ++y)
                        for (int x = 0; x < 8; ++x) n += f.b.tile(x, y) && f.b.tile(x, y)->fire > 0;
                }
                if (n > most[k]) most[k] = n;
                if (n < least[k]) least[k] = n;
                if (k > 0) CCHECK(f.b.superShield() == 5);
            }
        CCHECK(most[0] > 2);
        for (int k = 1; k < 3; ++k) CCHECK(least[k] >= 1 && most[k] <= 2);
    }
    {  // recharged by a jump, not by a new fight at the same beacon; a rebuilt enemy is full again
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L, 2, 1);
        bp.augments.push_back("ENERGY_SHIELD");
        game::Ship s;
        s.init(bp, L);
        CCHECK(s.superShield() == 5 && s.superShieldMax() == 5);
        s.setSuperShield(1, 5);
        s.resetForCombat();
        CCHECK(s.superShield() == 1);
        s.onJump();
        CCHECK(s.superShield() == 5);
        s.setSuperShield(0, 5);
        s.init(bp, L);
        CCHECK(s.superShield() == 5);
        s.augments().clear();
        s.setSuperShield(3, 5);  // overcharger points without the augment
        s.onJump();
        CCHECK(s.superShield() == 0 && s.superShieldMax() == 0);
        s.augments().push_back("ENERGY_SHIELD");  // gained mid-run
        s.resetForCombat();
        CCHECK(s.superShield() == 5);
    }
    {  // Shield Overcharger: 8 / 10 / 13 / 16 / 20 s per point, up to 5; depowering resets the timer
        static data::DroneBlueprint over;
        over.name = "DRONE_SHIELD";
        over.kind = data::DroneType::Shield;
        over.cooldown = 15;
        Fight f;
        f.init(0);
        game::DroneState d;
        d.bp = &over;
        f.a.dronesMut().push_back(d);
        CCHECK(f.a.setDronePowered(0, true));
        f.run(7);
        CCHECK(f.a.superShield() == 0);
        CCHECK(f.a.setDronePowered(0, false));
        f.run(1);
        CCHECK(f.a.setDronePowered(0, true));
        f.run(7);
        CCHECK(f.a.superShield() == 0);
        f.run(1.2f);
        CCHECK(f.a.superShield() == 1);
        const float next[4] = {10, 13, 16, 20};
        for (int i = 0; i < 4; ++i) {
            f.run(next[i] - 0.5f);
            CCHECK(f.a.superShield() == i + 1);
            f.run(0.5f);
            CCHECK(f.a.superShield() == i + 2);
        }
        f.run(30);
        CCHECK(f.a.superShield() == 5);
    }
    {  // blocks teleporting (bypass lets it through), hacking and boarding drones, unharmed by drones
        static data::DroneBlueprint boarder;
        boarder.name = "BOARDER";
        boarder.kind = data::DroneType::Boarder;
        Fight f;
        f.init(0);
        data::ShipSystemDef tp, hk;
        tp.id = data::SYS_TELEPORTER;
        tp.room = 3;
        hk.id = data::SYS_HACKING;
        hk.room = 2;
        CCHECK(f.a.installSystem(tp, 1) && f.a.powerUp(data::SYS_TELEPORTER));
        CCHECK(f.a.installSystem(hk, 1) && f.a.powerUp(data::SYS_HACKING));
        CCHECK(f.a.moveCrew(0, 3));
        f.run(25);
        f.b.setSuperShield(5, 5);
        CCHECK(f.battle.teleportSend(0, 1) == 0);
        CCHECK(f.battle.launchHack(0, 1));
        game::DroneState d;
        d.bp = &boarder;
        f.a.dronesMut().push_back(d);
        CCHECK(f.a.setDronePowered(0, true));
        const int crewB = f.b.crewCount();
        f.run(5);
        CCHECK(!f.battle.hackAttached(0) && !f.battle.hackInFlight(0));
        CCHECK(f.b.crewCount() == crewB && !f.a.drones()[0].powered && !f.a.drones()[0].deployed);
        CCHECK(f.b.superShield() == 5);
        f.a.augments().push_back("ZOLTAN_BYPASS");
        CCHECK(f.battle.teleportSend(0, 1) >= 1);  // everyone standing in the teleporter room
    }
    {  // recall works with the teleporter room full: the returning crew land in the nearest free room
        Fight f;
        f.init(0);
        data::ShipSystemDef tp;
        tp.id = data::SYS_TELEPORTER;
        tp.room = 3;  // 1x2: two crew fill it
        CCHECK(f.a.installSystem(tp, 1) && f.a.powerUp(data::SYS_TELEPORTER));
        CCHECK(f.a.moveCrew(0, 3));
        f.run(25);
        const int sent = f.battle.teleportSend(0, 1);
        CCHECK(sent >= 1 && f.battle.crewAway(0) == sent);
        while (f.a.crewCount() < 2) f.a.addCrewMember("human");
        CCHECK(f.a.moveCrew(0, 3) && f.a.moveCrew(1, 3));
        const int uid = f.b.crew(f.b.crewCount() - 1).uid;  // one of ours aboard the enemy
        f.run(25);  // recharged, both standing in the teleporter room
        int inTp = 0;
        for (int i = 0; i < f.a.crewCount(); ++i) inTp += f.a.crew(i).alive && f.a.crew(i).room == 3;
        CCHECK(inTp == 2);
        CCHECK(f.battle.teleportRecall(0) == sent);
        CCHECK(f.battle.crewAway(0) == 0);
        const int back = f.a.crewIndexByUid(uid);
        CCHECK(back >= 0 && (f.a.crew(back).room == 2 || f.a.crew(back).room == 4));  // next door, not room 0
    }
    {  // hazards continue without an enemy (wiki "Environmental Hazards"): rocks hit only your ship, flares light it, storm halves power
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L, 0, 0);
        auto soloShip = [&](game::Ship& a) {
            a.setSide(0);
            a.init(bp, L);
            a.powerDown(data::SYS_ENGINES);
        };
        {
            game::Ship a;
            soloShip(a);
            game::Battle bt;
            bt.startHazard(&a, 5, "asteroid", "");
            CCHECK(bt.hazardOnly() && !bt.active());
            int hullEvents = 0, miss = 0, shield = 0, sawProj = 0;
            for (int i = 0; i < 60 * 60; ++i) {
                a.tick(1.0f / 60);
                bt.tickHazard(1.0f / 60);
                sawProj += !bt.projectiles().empty();
                for (const game::Battle::Event& e : bt.events()) {
                    hullEvents += e.kind == game::Battle::Event::HullHit && e.side == 0;
                    miss += e.kind == game::Battle::Event::Miss;
                    shield += e.kind == game::Battle::Event::ShieldHit;
                    CCHECK(e.side == 0);
                }
                bt.events().clear();
            }
            CCHECK(sawProj > 0);
            CCHECK(hullEvents + miss + shield >= 6);  // one rock every 4-8 s for a minute
            CCHECK(hullEvents > 0 && a.hull() < bp.health);
            bt.stop();
            CCHECK(!bt.hazardOnly());
            const int h = a.hull();
            for (int i = 0; i < 600; ++i) bt.tickHazard(1.0f / 60);  // stopped: nothing more
            CCHECK(a.hull() == h);
        }
        {
            game::Ship a;
            soloShip(a);
            a.powerDown(data::SYS_SHIELDS), a.powerDown(data::SYS_SHIELDS);
            game::Battle bt;
            bt.startHazard(&a, 5, "sun", "");
            int n = 0;
            for (int i = 0; i < 60 * 40; ++i) {
                a.tick(1.0f / 60);
                bt.tickHazard(1.0f / 60);
            }
            for (int y = 0; y < 2; ++y)
                for (int x = 0; x < 8; ++x) n += a.tile(x, y) && a.tile(x, y)->fire > 0;
            CCHECK(n > 0);
        }
        {
            game::Ship a;
            soloShip(a);
            const int before = a.reactorMax();
            game::Battle bt;
            bt.startHazard(&a, 5, "storm", "");
            CCHECK(a.reactorMax() < before);
            bt.start(&a, nullptr, 1);  // a fight (or stop) ends the hazard-only mode
            CCHECK(!bt.hazardOnly());
        }
        {  // anti-ship battery aimed at the enemy has nothing to shoot at in hazard-only mode: it shoots you
            game::Ship a;
            soloShip(a);
            game::Battle bt;
            bt.startHazard(&a, 5, "PDS", "enemy");
            int ev = 0;
            for (int i = 0; i < 60 * 45; ++i) {
                bt.tickHazard(1.0f / 60);
                for (const game::Battle::Event& e : bt.events()) {
                    CCHECK(e.side == 0);
                    ++ev;
                }
                bt.events().clear();
            }
            CCHECK(ev > 0);
        }
        {  // anti-ship battery cycle: lock-on 15-20 s in, real shot 5-10 s later (+1 s flight): 3 damage, always a
           // breach, passes a Zoltan shield and shield layers without touching them (docs/mechanics/asb.md)
            for (int seed = 1; seed <= 6; ++seed) {
                game::Ship a;
                soloShip(a);
                a.setSuperShield(5, 5);
                game::Battle bt;
                bt.startHazard(&a, uint64_t(seed), "PDS", "player");
                const int hull0 = a.hull();
                float lockAt = -1, hitAt = -1;
                for (int i = 0; i < 60 * 40 && hitAt < 0; ++i) {
                    const float t = float(i) / 60.0f;
                    bt.tickHazard(1.0f / 60);
                    for (const game::Battle::Event& e : bt.events())
                        if (e.kind == game::Battle::Event::AsbLock && lockAt < 0) lockAt = t;
                    bt.events().clear();
                    if (a.hull() < hull0) hitAt = t;
                    CCHECK(lockAt >= 0 || a.hull() == hull0);  // no real shot before the warning
                }
                CCHECK(lockAt >= 14.9f && lockAt <= 20.1f);
                CCHECK(hitAt - lockAt >= 5.9f && hitAt - lockAt <= 11.1f);
                CCHECK(hull0 - a.hull() == 3);
                CCHECK(a.breachCount() >= 1);
                CCHECK(a.superShield() == 5);
            }
        }
        {  // the lock-on warning ends with the beacon: stop() (jump / flee / leaving the hazard) clears it
            game::Ship a;
            soloShip(a);
            game::Battle bt;
            bt.startHazard(&a, 2, "PDS", "player");
            for (int i = 0; i < 60 * 21 && !bt.asbLocked(); ++i) {
                bt.tickHazard(1.0f / 60);
                bt.events().clear();
            }
            CCHECK(bt.asbLocked());
            bt.stop();
            CCHECK(!bt.asbLocked());
            CCHECK(bt.environment().empty());
            CCHECK(bt.fakeShots().empty());
            bt.startHazard(&a, 3, "asteroid", "");  // next beacon has another hazard: still no ASB warning
            CCHECK(!bt.asbLocked());
        }
        {  // friendly battery (target "enemy") with a real enemy: the shot goes to the enemy ship, never the player
            data::ShipBlueprint bp2;
            data::ShipLayout L2;
            makeShip(bp2, L2, 0, 0);
            game::Ship a, b;
            a.setSide(0);
            a.init(bp2, L2);
            b.setSide(1);
            b.init(bp2, L2);
            game::Battle bt;
            bt.start(&a, &b, 3);
            bt.setAi(1, false);
            bt.setEnvironment("PDS", "enemy");
            CCHECK(bt.asbFriendly());
            const int ah = a.hull(), bh = b.hull();
            for (int i = 0; i < 60 * 40; ++i) {
                bt.tick(1.0f / 60);
                for (const game::Battle::Event& e : bt.events()) CCHECK(e.kind != game::Battle::Event::AsbLock || e.side == 1);
                bt.events().clear();
            }
            CCHECK(a.hull() == ah);
            CCHECK(b.hull() < bh);
        }
        {  // fires and breaches are not cleared by a new fight setup or by the end of a fight
            game::Ship a;
            soloShip(a);
            a.startFire(0);
            a.breachRoom(1);
            a.resetForCombat();
            int fires = 0, breaches = 0;
            for (int y = 0; y < 2; ++y)
                for (int x = 0; x < 8; ++x) {
                    fires += a.tile(x, y) && a.tile(x, y)->fire > 0;
                    breaches += a.tile(x, y) && a.tile(x, y)->breach > 0;
                }
            CCHECK(fires > 0 && breaches > 0);
        }
    }
}
