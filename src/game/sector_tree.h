// The run's sector map (docs/mechanics/sector-map.md): a left-to-right tree of 8 columns,
// generated once per run from the run seed. Column 0 is the starting Civilian sector, columns
// 1..6 hold mostly 2 sectors (one or two columns 3, rarely 4), column 7 is the Last Stand.
// Nodes sit on a half-row lattice; each links to 1-2 nodes of the next column (half a row up /
// down, or straight across) without crossing lines; the Last Stand is linked from all of column 6.
#pragma once
#include <stdint.h>

#include <string>
#include <utility>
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
    static constexpr int kMaxLinks = 2;  // per node, except into the Last Stand
    static constexpr float kHalfRow = 0.125f;  // y of one lattice half row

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
    // Sector type of a sector name (lists CIVILIAN / HOSTILE (AE: OVERRIDE_HOSTILE) / NEBULA).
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
