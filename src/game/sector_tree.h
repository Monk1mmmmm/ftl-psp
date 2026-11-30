// The run's sector map (docs/mechanics/sector-map.md): a left-to-right tree of 8 columns,
// generated once per run from the run seed. Column 0 is the starting Civilian sector, columns
// 1..6 hold 2-4 sectors, column 7 is the Last Stand. Each node links to 1-3 nodes of the next
// column without crossing lines (a "staircase" between neighbouring columns).
#pragma once
#include <stdint.h>

#include <string>
#include <vector>

#include "core/rng.h"
#include "core/serial.h"

namespace data { class EventDb; }

namespace game {

struct SectorNode {
    enum Kind : uint8_t { Civilian = 0, Hostile = 1, Nebula = 2, Final = 3 };
    int col = 0;
    float y = 0.5f;  // 0..1, top to bottom within the map
    Kind kind = Civilian;
    bool visited = false;
    std::string name;      // sectorDescription name
    std::vector<int> next;  // node indices in column col + 1, top to bottom
};

class SectorTree {
public:
    static constexpr int kCols = 8;
    static constexpr int kMaxLinks = 3;

    // Deterministic for (ev, seed). `ev` may lack sector types (fallback STANDARD_SPACE).
    void generate(const data::EventDb& ev, uint64_t seed);
    bool empty() const { return nodes_.empty(); }
    const std::vector<SectorNode>& nodes() const { return nodes_; }
    int current() const { return cur_; }
    int column(int col, std::vector<int>& out) const;  // node indices of a column, top to bottom
    // Nodes of column `col` reachable from the current node (empty if col is not ahead of it).
    std::vector<int> reachable(int col) const;
    // Move to node n (marks it visited).
    void enter(int n);
    // Old saves / special jumps: put the current node in column `col` with the given sector name
    // (reuses a node of that name if the column has one, else renames the first reachable one).
    void place(int col, const std::string& name, const data::EventDb& ev);
    // Sector type of a sector name (lists CIVILIAN / OVERRIDE_HOSTILE / HOSTILE / NEBULA).
    static SectorNode::Kind kindOf(const data::EventDb& ev, const std::string& name);

    void save(core::SaveWriter& w) const;
    // Reads one record if it belongs to the tree ("stree_*"); returns true when consumed.
    bool load(core::SaveReader& r);
    bool valid() const;  // after load: structure sane (else regenerate)
    void clear() {
        nodes_.clear();
        cur_ = -1;
    }

private:
    std::vector<SectorNode> nodes_;
    int cur_ = -1;
};

}  // namespace game
