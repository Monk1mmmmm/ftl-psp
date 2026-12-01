// Progression by sector / difficulty: enemy generator rules and reward tables
// (docs/mechanics/difficulty.md, docs/mechanics/power.md). Synthetic blueprints only.
#include <stdio.h>

#include "core/rng.h"
#include "data/blueprints.h"
#include "game/enemy_gen.h"
#include "game/run.h"

extern int g_fail, g_pass;
#define PCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

void testScrapTables() {
    // Mike Hopley's tables, [difficulty][sector-1][tier] = {lo, hi}.
    static const int kT[3][8][3][2] = {
        {{{10, 14}, {16, 27}, {27, 32}}, {{13, 18}, {21, 35}, {35, 41}}, {{16, 23}, {26, 42}, {42, 51}},
         {{19, 27}, {31, 50}, {50, 60}}, {{22, 31}, {36, 58}, {58, 69}}, {{25, 35}, {40, 66}, {66, 79}},
         {{28, 39}, {45, 74}, {74, 88}}, {{31, 44}, {50, 81}, {81, 97}}},
        {{{7, 10}, {12, 19}, {19, 23}}, {{10, 14}, {16, 27}, {27, 32}}, {{13, 18}, {21, 35}, {35, 41}},
         {{16, 23}, {26, 42}, {42, 51}}, {{19, 27}, {31, 50}, {50, 60}}, {{22, 31}, {36, 58}, {58, 69}},
         {{25, 35}, {40, 66}, {66, 79}}, {{28, 39}, {45, 74}, {74, 88}}},
        {{{7, 10}, {12, 19}, {19, 23}}, {{7, 10}, {12, 19}, {19, 23}}, {{10, 14}, {16, 27}, {27, 32}},
         {{13, 18}, {21, 35}, {35, 41}}, {{16, 23}, {26, 42}, {42, 51}}, {{19, 27}, {31, 50}, {50, 60}},
         {{22, 31}, {36, 58}, {58, 69}}, {{25, 35}, {40, 66}, {66, 79}}},
    };
    bool ok = true;
    for (int d = 0; d < 3; ++d)
        for (int s = 1; s <= 8; ++s)
            for (int t = 0; t < 3; ++t) {
                int lo = -1, hi = -1;
                game::Run::scrapRange(s, d, t, lo, hi);
                if (lo != kT[d][s - 1][t][0] || hi != kT[d][s - 1][t][1]) {
                    ok = false;
                    fprintf(stderr, "scrap d%d s%d t%d: %d-%d\n", d, s, t, lo, hi);
                }
            }
    PCHECK(ok);
}

void testReactorCost() {
    PCHECK(game::Run::reactorCostAt(4) == 30);   // reaching 5
    PCHECK(game::Run::reactorCostAt(5) == 20);   // reaching 6
    PCHECK(game::Run::reactorCostAt(9) == 20);   // reaching 10
    PCHECK(game::Run::reactorCostAt(10) == 25);  // reaching 11
    PCHECK(game::Run::reactorCostAt(19) == 30);
    PCHECK(game::Run::reactorCostAt(20) == 35);
    PCHECK(game::Run::reactorCostAt(24) == 35);
    PCHECK(game::Run::reactorCostAt(25) == -1);
    int total = 0;
    for (int r = 8; r < 25; ++r) total += game::Run::reactorCostAt(r);
    PCHECK(total == 490);  // wiki: 8 -> 25 bars
}

void testBudgets() {
    // Normal totals 4 6 8 11 13 15 18 20; Easy = Normal one sector earlier; Hard = Normal + 1 general.
    static const int kNormalTotal[8] = {4, 6, 8, 11, 13, 15, 18, 20};
    bool ok = true;
    for (int s = 1; s <= 8; ++s) {
        game::EnemyBudget n = game::enemyBudget(s, 1), h = game::enemyBudget(s, 2);
        ok &= n.offensive + n.defensive + n.general == kNormalTotal[s - 1];
        ok &= h.offensive == n.offensive && h.defensive == n.defensive && h.general == n.general + 1;
        if (s > 1) {
            game::EnemyBudget e = game::enemyBudget(s, 0), p = game::enemyBudget(s - 1, 1);
            ok &= e.offensive == p.offensive && e.defensive == p.defensive && e.general == p.general;
        }
    }
    PCHECK(ok);
    game::EnemyBudget e1 = game::enemyBudget(1, 0), n8 = game::enemyBudget(8, 1), h4 = game::enemyBudget(4, 2);
    PCHECK(e1.offensive == 1 && e1.defensive == 1 && e1.general == 1);
    PCHECK(n8.offensive == 8 && n8.defensive == 9 && n8.general == 3);
    PCHECK(h4.offensive == 4 && h4.defensive == 5 && h4.general == 3);
    PCHECK(game::enemySystemDefensive(data::SYS_SHIELDS) && game::enemySystemDefensive(data::SYS_CLOAKING) &&
           !game::enemySystemDefensive(data::SYS_PILOT));
    PCHECK(game::enemySystemOffensive(data::SYS_WEAPONS) && game::enemySystemOffensive(data::SYS_DRONES) &&
           !game::enemySystemOffensive(data::SYS_SHIELDS) && !game::enemySystemOffensive(data::SYS_MEDBAY));
    PCHECK(game::enemySystemOffensive(data::SYS_TELEPORTER) && game::enemySystemOffensive(data::SYS_ARTILLERY) &&
           !game::enemySystemOffensive(data::SYS_HACKING) && !game::enemySystemOffensive(data::SYS_MIND));
}

void testCaps() {
    // min 2 max 8: 2, 2.75, 3.5, ... floored; bounds at E <= 1 and E = 9.
    static const int kCap[9] = {2, 2, 2, 3, 4, 5, 5, 6, 7};  // E = 0..8
    bool ok = true;
    for (int e = 0; e <= 8; ++e) ok &= game::enemyLevelCapBase(2, 8, e) == kCap[e];
    PCHECK(ok);
    PCHECK(game::enemyLevelCapBase(2, 8, 9) == 8);
    PCHECK(game::enemyLevelCapBase(3, 3, 8) == 3 && game::enemyLevelCapBase(4, 2, 5) == 4);
    PCHECK(game::enemyLevelCapBase(1, 3, 4) == 1 && game::enemyLevelCapBase(2, 5, 4) == 3);  // Calculated FTL example
    PCHECK(game::enemyLevelBonusMax(1, 0) == 0 && game::enemyLevelBonusMax(2, 0) == 1 && game::enemyLevelBonusMax(8, 0) == 1);
    PCHECK(game::enemyLevelBonusMax(2, 1) == 1 && game::enemyLevelBonusMax(3, 1) == 2 && game::enemyLevelBonusMax(2, 2) == 1 &&
           game::enemyLevelBonusMax(3, 2) == 2);
    PCHECK(game::enemyCrewCount(3, 6, 8) == 5 && game::enemyCrewCount(3, 6, 1) == 3 && game::enemyCrewCount(3, 6, 0) == 3 &&
           game::enemyCrewCount(3, 6, 4) == 4 && game::enemyCrewCount(2, 2, 8) == 2);
    PCHECK(game::enemyOptionalChance(1, 0) == 10 && game::enemyOptionalChance(1, 1) == 30 &&
           game::enemyOptionalChance(1, 2) == 40 && game::enemyOptionalChance(8, 1) == 100 &&
           game::enemyOptionalChance(5, 0) == 50);
}

void testGenerator() {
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
    sys(data::SYS_SHIELDS, 2, 8, true);   // 0
    sys(data::SYS_WEAPONS, 2, 8, true);   // 1
    sys(data::SYS_ENGINES, 2, 5, true);   // 2
    sys(data::SYS_PILOT, 1, 3, true);     // 3
    sys(data::SYS_MEDBAY, 1, 2, false);   // 4
    sys(data::SYS_OXYGEN, 1, 3, true);    // 5
    const int N = 2000;
    bool capsOk = true, budgetOk = true;
    for (int d = 0; d < 3; ++d)
        for (int s = 1; s <= 8; ++s) {
            core::Rng r(uint64_t(100 + s), uint64_t(d + 1));
            const int eff = game::progressionSector(s, d);
            const int bonus = game::enemyLevelBonusMax(s, d);
            const game::EnemyBudget bud = game::enemyBudget(s, d);
            int installed = 0;
            for (int k = 0; k < N; ++k) {
                data::ShipBlueprint g = game::generateEnemy(e, bps, s, r, d);
                int spent = 0;
                for (size_t i = 0; i < g.systems.size(); ++i) {
                    const data::ShipSystemDef& a = g.systems[i];
                    const data::ShipSystemDef& o = e.systems[i];
                    if (!a.start) continue;
                    int cap = game::enemyLevelCapBase(o.power, o.maxPower, eff) + bonus;
                    if (cap > o.maxPower) cap = o.maxPower;
                    capsOk &= a.power >= o.power && a.power <= cap;
                    spent += a.power - o.power;
                }
                budgetOk &= spent <= bud.offensive + bud.defensive + bud.general;
                installed += g.systems[4].start ? 1 : 0;
            }
            // Optional system rate within a few points of the rule.
            const int want = game::enemyOptionalChance(s, d);
            const int got = installed * 100 / N;
            if (got < want - 4 || got > want + 4) {
                fprintf(stderr, "optional d%d s%d: %d%% (want %d%%)\n", d, s, got, want);
                PCHECK(false);
            }
        }
    PCHECK(capsOk);
    PCHECK(budgetOk);

    // Regular enemies: at most one shield layer (3 bars) in sector 1 on every difficulty.
    bool s1 = true;
    core::Rng r(9, 9);
    for (int d = 0; d < 3; ++d)
        for (int k = 0; k < 500; ++k) s1 &= game::generateEnemy(e, bps, 1, r, d).systems[0].power <= 3;
    PCHECK(s1);
    // Normal sector 8: the whole budget fits under the caps, so 20 bars are spent.
    data::ShipBlueprint g = game::generateEnemy(e, bps, 8, r, 1);
    int spent = 0;
    for (size_t i = 0; i < g.systems.size(); ++i)
        if (g.systems[i].start) spent += g.systems[i].power - e.systems[i].power;
    PCHECK(spent <= 20 && spent >= 12);
}

}  // namespace

void testProgression() {
    testScrapTables();
    testReactorCost();
    testBudgets();
    testCaps();
    testGenerator();
}
