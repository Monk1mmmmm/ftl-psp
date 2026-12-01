// Sector map tree (game/sector_tree): structure, determinism, save round-trip, Run integration.
// Synthetic XML only.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "core/serial.h"
#include "core/xml.h"
#include "data/blueprints.h"
#include "data/events.h"
#include "data/text_db.h"
#include "game/run.h"
#include "game/sector_tree.h"

extern int g_fail, g_pass;
#define TCHECK(cond)                                                                                  \
    do {                                                                                              \
        if (cond) ++g_pass;                                                                           \
        else { ++g_fail; fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); } \
    } while (0)

namespace {

const char* kTreeXml =
    "<FTL>"
    "<event name=\"START_BEACON\"><text>Start here.</text></event>"
    "<event name=\"NOTHING\"><text>Empty space.</text></event>"
    "<event name=\"LAST_STAND_START\"><text>War room.</text></event>"
    "<event name=\"FEDERATION_BASE\"><text>Base.</text></event>"
    "<sectorDescription name=\"CIVILIAN_SECTOR\" minSector=\"0\"><startEvent>START_BEACON</startEvent>"
    "  <event name=\"NOTHING\" min=\"4\" max=\"6\"/></sectorDescription>"
    "<sectorDescription name=\"ENGI\" minSector=\"0\"><event name=\"NOTHING\" min=\"4\" max=\"6\"/></sectorDescription>"
    "<sectorDescription name=\"ENGI_HOME\" minSector=\"2\" unique=\"true\"><event name=\"NOTHING\" min=\"4\" max=\"6\"/></sectorDescription>"
    "<sectorDescription name=\"PIRATE\" minSector=\"0\"><event name=\"NOTHING\" min=\"4\" max=\"6\"/></sectorDescription>"
    "<sectorDescription name=\"REBEL\" minSector=\"1\"><event name=\"NOTHING\" min=\"4\" max=\"6\"/></sectorDescription>"
    "<sectorDescription name=\"MANTIS_HOME\" minSector=\"3\" unique=\"true\"><event name=\"NOTHING\" min=\"4\" max=\"6\"/></sectorDescription>"
    "<sectorDescription name=\"NEBULA_SECTOR\" minSector=\"0\"><event name=\"NOTHING\" min=\"4\" max=\"6\"/></sectorDescription>"
    "<sectorDescription name=\"SLUG_HOME\" minSector=\"4\" unique=\"true\"><event name=\"NOTHING\" min=\"4\" max=\"6\"/></sectorDescription>"
    "<sectorDescription name=\"STANDARD_SPACE\" minSector=\"0\"><event name=\"NOTHING\" min=\"4\" max=\"6\"/></sectorDescription>"
    "<sectorDescription name=\"FINAL\" minSector=\"7\" unique=\"true\"><startEvent>NOTHING</startEvent>"
    "  <event name=\"NOTHING\" min=\"7\" max=\"10\"/></sectorDescription>"
    "<sectorType name=\"CIVILIAN\"><sector>CIVILIAN_SECTOR</sector><sector>ENGI</sector><sector>ENGI_HOME</sector></sectorType>"
    "<sectorType name=\"OVERRIDE_HOSTILE\"><sector>PIRATE</sector><sector>REBEL</sector><sector>MANTIS_HOME</sector></sectorType>"
    "<sectorType name=\"NEBULA\"><sector>NEBULA_SECTOR</sector><sector>SLUG_HOME</sector></sectorType>"
    "</FTL>";

void loadXml(data::EventDb& db, const char* xml) {
    core::XmlDoc doc;
    const size_t n = strlen(xml);
    char* buf = static_cast<char*>(malloc(n));
    memcpy(buf, xml, n);
    doc.parse(buf, n);
    db.addDocument(doc.ftl());
    db.link();
}

// Structural checks of one tree; returns false on the first failure (and counts it).
void checkTree(const data::EventDb& db, const game::SectorTree& t, uint64_t seed) {
    using game::SectorTree;
    const auto& ns = t.nodes();
    bool ok = t.valid() && t.current() == 0 && ns[0].visited;
    std::vector<int> col[SectorTree::kCols];
    for (int c = 0; c < SectorTree::kCols; ++c) t.column(c, col[c]);
    ok &= col[0].size() == 1 && ns[size_t(col[0][0])].name == "CIVILIAN_SECTOR";
    ok &= col[7].size() == 1 && ns[size_t(col[7][0])].name == "FINAL" && ns[size_t(col[7][0])].kind == game::SectorNode::Final;
    // Column sizes: column 2 has 2; then mostly 2, one or two columns of 3 (at most one of 4).
    ok &= col[1].size() == 2;
    int big = 0, fours = 0;
    for (int c = 1; c < 7; ++c) {
        ok &= col[c].size() >= 2 && col[c].size() <= 4;
        big += col[c].size() >= 3;
        fours += col[c].size() == 4;
    }
    ok &= big >= 1 && big <= 2 && fours <= 1;
    // Lattice: y on half rows within +-3, a row (2 half rows) between nodes of a column.
    auto lat = [&](int i) {
        const float p = (ns[size_t(i)].y - 0.5f) / SectorTree::kHalfRow;
        return int(p + (p < 0 ? -0.5f : 0.5f));
    };
    for (int i = 0; i < int(ns.size()); ++i) {
        const float p = (ns[size_t(i)].y - 0.5f) / SectorTree::kHalfRow;
        ok &= p > float(lat(i)) - 0.01f && p < float(lat(i)) + 0.01f && lat(i) >= -3 && lat(i) <= 3;
    }
    ok &= lat(col[0][0]) == 0 && lat(col[7][0]) == 0;
    for (int c = 1; c < 7; ++c)
        for (size_t k = 1; k < col[c].size(); ++k) ok &= lat(col[c][k]) - lat(col[c][k - 1]) == 2;
    std::vector<int> inDeg(ns.size(), 0);
    std::vector<std::string> uniques;
    for (int i = 0; i < int(ns.size()); ++i) {
        const game::SectorNode& n = ns[size_t(i)];
        if (n.col < 7) ok &= !n.next.empty() && int(n.next.size()) <= SectorTree::kMaxLinks;
        else ok &= n.next.empty();
        for (int l : n.next) {
            ++inDeg[size_t(l)];
            const int d = lat(l) - lat(i);
            // Half a row up / down when the next column is shifted, else straight or one row.
            if (n.col < 6) ok &= (d & 1) ? (d == 1 || d == -1) : (d == 0 || d == 2 || d == -2);
        }
        if (n.col == 6) ok &= n.next.size() == 1 && n.next[0] == col[7][0];
        const data::SectorDesc* d = db.sector(n.name.c_str());
        ok &= d != nullptr && d->minSector <= n.col;
        if (d && d->unique) {
            for (const std::string& u : uniques) ok &= u != n.name;
            uniques.push_back(n.name);
        }
        if (n.col > 0 && n.col < 7) ok &= n.kind == SectorTree::kindOf(db, n.name);
    }
    for (int i = 1; i < int(ns.size()); ++i)
        ok &= inDeg[size_t(i)] >= 1 && (ns[size_t(i)].col == 7 || inDeg[size_t(i)] <= SectorTree::kMaxLinks);
    ok &= inDeg[size_t(col[7][0])] == int(col[6].size());  // the Last Stand from all of column 7
    // Every node reachable from the start; y increasing down a column; no crossing links.
    std::vector<char> seen(ns.size(), 0);
    std::vector<int> q{0};
    seen[0] = 1;
    for (size_t k = 0; k < q.size(); ++k)
        for (int l : ns[size_t(q[k])].next)
            if (!seen[size_t(l)]) {
                seen[size_t(l)] = 1;
                q.push_back(l);
            }
    ok &= q.size() == ns.size();
    for (int c = 0; c < SectorTree::kCols; ++c)
        for (size_t k = 1; k < col[c].size(); ++k) ok &= ns[size_t(col[c][k - 1])].y < ns[size_t(col[c][k])].y;
    for (int c = 0; c + 1 < SectorTree::kCols; ++c)
        for (int a : col[c])
            for (int b : col[c])
                for (int la : ns[size_t(a)].next)
                    for (int lb : ns[size_t(b)].next)
                        if (a < b) ok &= la <= lb;  // a above b: a's targets not below b's
    if (!ok) {
        fprintf(stderr, "sector tree seed %llu failed:", (unsigned long long)seed);
        for (int i = 0; i < int(ns.size()); ++i) {
            fprintf(stderr, " [c%d p%d ->", ns[size_t(i)].col, lat(i));
            for (int l : ns[size_t(i)].next) fprintf(stderr, " %d", l);
            fprintf(stderr, "]");
        }
        fprintf(stderr, "\n");
    }
    TCHECK(ok);
}

bool sameTree(const game::SectorTree& a, const game::SectorTree& b) {
    if (a.nodes().size() != b.nodes().size() || a.current() != b.current()) return false;
    for (size_t i = 0; i < a.nodes().size(); ++i) {
        const game::SectorNode &x = a.nodes()[i], &y = b.nodes()[i];
        if (x.col != y.col || x.y != y.y || x.kind != y.kind || x.visited != y.visited || x.name != y.name || x.next != y.next)
            return false;
    }
    return true;
}

void makeShip(data::ShipBlueprint& bp, data::ShipLayout& L) {
    L = data::ShipLayout{};
    L.rooms[L.roomCount++] = data::Room{0, 0, 0, 2, 2};
    L.rooms[L.roomCount++] = data::Room{1, 2, 0, 2, 2};
    L.doors[L.doorCount++] = data::Door{2, 0, 0, 1, true};
    bp = data::ShipBlueprint{};
    bp.name = "TEST";
    bp.health = 30;
    bp.maxPower = 8;
    bp.crewClasses = {"human"};
    bp.crewCount = 1;
}

// Shortest path's first hop toward the exit beacon.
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

bool reachExit(game::Run& run) {
    for (int step = 0; step < 80 && !run.atExit(); ++step) {
        while (run.phase() == game::Run::Phase::Event) run.choose(0);
        if (run.phase() != game::Run::Phase::Map) return false;
        run.fuel = 50;
        const int to = towardExit(run);
        if (to < 0 || !run.jump(to)) return false;
    }
    while (run.phase() == game::Run::Phase::Event) run.choose(0);
    return run.atExit() && run.phase() == game::Run::Phase::Map;
}

}  // namespace

void testSectorTree() {
    static data::EventDb db;
    loadXml(db, kTreeXml);
    {  // structure over many seeds, type shares near the wiki's 48/32/20
        int kinds[3] = {}, total = 0, shifted = 0, steps = 0;
        for (uint64_t seed = 1; seed <= 400; ++seed) {
            game::SectorTree t;
            t.generate(db, seed);
            checkTree(db, t, seed);
            for (const game::SectorNode& n : t.nodes())  // zigzag (half-row) vs straight links
                if (n.col < 6)
                    for (int l : n.next) {
                        const float f = (t.nodes()[size_t(l)].y - n.y) / game::SectorTree::kHalfRow;
                        const int d = int(f + (f < 0 ? -0.5f : 0.5f));  // half rows
                        shifted += (d & 1) != 0;
                        ++steps;
                    }
            for (const game::SectorNode& n : t.nodes())
                if (n.col > 0 && n.col < 7) {
                    ++kinds[n.kind < 3 ? n.kind : 1];
                    ++total;
                }
        }
        TCHECK(shifted * 100 > steps * 60);  // mostly the zigzag
        // Unique sectors and minSector push some draws to other types: loose bounds.
        TCHECK(kinds[0] * 100 > total * 35 && kinds[0] * 100 < total * 60);
        TCHECK(kinds[1] * 100 > total * 22 && kinds[1] * 100 < total * 45);
        TCHECK(kinds[2] * 100 > total * 10 && kinds[2] * 100 < total * 30);
    }
    {  // deterministic per seed, different across seeds
        game::SectorTree a, b, c;
        a.generate(db, 99);
        b.generate(db, 99);
        c.generate(db, 100);
        TCHECK(sameTree(a, b));
        bool differ = false;
        for (uint64_t s = 100; s < 105 && !differ; ++s) {
            c.generate(db, s);
            differ = !sameTree(a, c);
        }
        TCHECK(differ);
    }
    {  // save round-trip, reachability
        game::SectorTree a;
        a.generate(db, 1234);
        std::vector<int> r1 = a.reachable(1);
        TCHECK(r1 == a.nodes()[0].next);
        a.enter(r1.back());
        std::vector<int> r2 = a.reachable(2);
        TCHECK(r2 == a.nodes()[size_t(r1.back())].next);
        TCHECK(a.reachable(1).empty());  // behind us
        core::SaveWriter w;
        w.key("other").i(1);
        a.save(w);
        w.key("end");
        game::SectorTree b;
        const std::string blob = w.str();
        core::SaveReader r(blob);
        int other = 0;
        while (r.next())
            if (!b.load(r)) ++other;
        TCHECK(other == 2);
        TCHECK(b.valid() && sameTree(a, b));
        game::SectorTree broken;  // not a tree: rejected
        const std::string bad = "stree_cur 0\nstree_node 0 0.5 0 1 X\nstree_next 5\n";
        core::SaveReader r3(bad);
        while (r3.next()) broken.load(r3);
        TCHECK(!broken.valid());
    }
    {  // missing sector types: still a full tree (fallback STANDARD_SPACE)
        static data::EventDb bare;
        loadXml(bare,
                "<FTL><event name=\"N\"><text>x</text></event>"
                "<sectorDescription name=\"STANDARD_SPACE\" minSector=\"0\"><event name=\"N\" min=\"4\" max=\"6\"/></sectorDescription>"
                "</FTL>");
        game::SectorTree t;
        t.generate(bare, 5);
        TCHECK(t.valid());
        TCHECK(t.nodes()[1].name == "STANDARD_SPACE");
    }
    {  // Run: sector choices follow the tree; saved with the run; old saves regenerate it
        static data::Blueprints bps;
        static data::TextDb text;
        data::ShipBlueprint bp;
        data::ShipLayout L;
        makeShip(bp, L);
        game::Ship ship;
        ship.init(bp, L);
        game::Run run;
        run.start(bps, db, text, &ship, 77);
        const game::SectorTree& t = run.sectorTree();
        TCHECK(t.valid() && t.current() == 0);
        game::SectorTree fresh;
        fresh.generate(db, 77);
        TCHECK(sameTree(fresh, t));  // from the run seed only
        for (int sec = 1; sec <= 7; ++sec) {
            if (!reachExit(run)) {
                TCHECK(false);
                break;
            }
            run.openSectorSelect();
            TCHECK(run.phase() == game::Run::Phase::SectorSelect);
            const int cur = t.current();
            TCHECK(run.nextNodes() == t.nodes()[size_t(cur)].next);
            for (size_t k = 0; k < run.nextNodes().size(); ++k)
                TCHECK(run.nextSectors()[k] == t.nodes()[size_t(run.nextNodes()[k])].name);
            const int pick = int(run.nextNodes().size()) - 1;
            const int node = run.nextNodes()[size_t(pick)];
            run.pickSector(pick);
            TCHECK(run.sector == sec + 1 && t.current() == node && t.nodes()[size_t(node)].visited);
            TCHECK(run.sectorName() == t.nodes()[size_t(node)].name);
            TCHECK(run.nodeLabel(node) == run.sectorLabel(t.nodes()[size_t(node)].name));
            if (sec == 3) {  // save / continue keeps the tree and the position
                run.snapshot(game::Run::Pending::None);
                game::Ship s2;
                s2.init(bp, L);
                game::Run r2;
                TCHECK(r2.restore(run.saveBlob, bps, db, text, &s2));
                TCHECK(sameTree(r2.sectorTree(), t));
                // A save from before the sector map: same tree, current node at this sector.
                std::string old;
                size_t pos = 0;
                const std::string& blob = run.saveBlob;
                while (pos < blob.size()) {
                    size_t e = blob.find('\n', pos);
                    if (e == std::string::npos) e = blob.size();
                    const std::string ln = blob.substr(pos, e - pos);
                    if (ln.compare(0, 6, "stree_") != 0) old += ln + "\n";
                    pos = e + 1;
                }
                game::Ship s3;
                s3.init(bp, L);
                game::Run r3;
                TCHECK(r3.restore(old, bps, db, text, &s3));
                const game::SectorTree& t3 = r3.sectorTree();
                TCHECK(t3.valid() && t3.current() >= 0);
                TCHECK(t3.nodes()[size_t(t3.current())].col == 3 && t3.nodes()[size_t(t3.current())].name == run.sectorName());
            }
            // Unvisited, unchosen nodes are unidentified.
            for (int i = 0; i < int(t.nodes().size()); ++i) {
                const game::SectorNode& n = t.nodes()[size_t(i)];
                if (n.visited || n.col != sec + 1 || n.kind == game::SectorNode::Final) continue;
                bool linked = false;
                for (int x : t.nodes()[size_t(t.current())].next) linked |= x == i;
                if (!linked) TCHECK(run.nodeLabel(i).compare(0, 12, "Unidentified") == 0);
            }
        }
        TCHECK(run.sector == 8 && run.finalSector());
        TCHECK(t.nodes()[size_t(t.current())].kind == game::SectorNode::Final);
    }
}
