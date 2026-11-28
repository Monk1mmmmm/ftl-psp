// Combat tests on synthetic ships (no game data needed): shields, missiles, ion, beams, flak,
// evasion, defense drones, boarding fights, hacking, battle determinism.
#include <math.h>
#include <stdio.h>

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
    w.length = 120;
    return w;
}

struct Fight {
    data::ShipBlueprint bpA, bpB;
    data::ShipLayout la, lb;
    game::Ship a, b;
    game::Battle battle;
    int ellW = 0, ellH = 0;  // target (B) shield ellipse semi-axes, 0 = none
    void init(int shieldsB, int enginesB = 0, uint64_t seed = 1) {
        makeShip(bpA, la, 2, 1);
        makeShip(bpB, lb, shieldsB, enginesB);
        lb.ellipseW = ellW;
        lb.ellipseH = ellH;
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
            // Room bounds 8x2 tiles: centre (140, 35).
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
}
