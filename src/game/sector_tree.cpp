#include "game/sector_tree.h"

#include "data/events.h"

namespace game {

namespace {
// Share of each sector type on the map (FTL wiki "Sectors": 48 % green, 32 % red, 20 % purple).
constexpr int kWeight[3] = {48, 32, 20};
// Hostile list: the AE override first (AE is always on), the base list as a fallback.
const char* const kTypeLists[3][2] = {{"CIVILIAN", nullptr}, {"OVERRIDE_HOSTILE", "HOSTILE"}, {"NEBULA", nullptr}};
constexpr uint64_t kStream = 0x5ec7029a11ULL;  // own RNG stream: the run's RNG is untouched

const std::vector<std::string>* typeList(const data::EventDb& ev, int kind) {
    for (const char* n : kTypeLists[kind])
        if (n)
            if (const std::vector<std::string>* l = ev.sectorType(n))
                if (!l->empty()) return l;
    return nullptr;
}

// Column sizes: 1, 2-3, 2-4 x4, 2-3, 1 (2-3 next to the single nodes keeps every node at <= 3
// links). UNVERIFIED: observed maps; the original's exact counts are unknown.
void columnSizes(core::Rng& rng, int* n) {
    n[0] = 1;
    n[SectorTree::kCols - 1] = 1;
    for (int c = 1; c < SectorTree::kCols - 1; ++c) {
        const bool edge = c == 1 || c == SectorTree::kCols - 2;
        n[c] = edge ? rng.range(2, 3) : rng.range(2, 4);
    }
}

// Links between two neighbouring columns (sizes a, b): a monotone walk from (0,0) to (a-1,b-1)
// that steps down the left column, the right column, or both. Lines never cross, every node gets
// at least one link each way. Returns false if a node would get more than kMaxLinks.
bool linkColumns(core::Rng& rng, int a, int b, std::vector<std::pair<int, int>>& out) {
    out.clear();
    int outDeg[8] = {}, inDeg[8] = {};
    int i = 0, j = 0;
    out.push_back({0, 0});
    outDeg[0] = inDeg[0] = 1;
    while (i < a - 1 || j < b - 1) {
        const bool canI = i < a - 1, canJ = j < b - 1;
        // Keep the walk near the diagonal (relative positions), with some randomness.
        const float lag = (float(i) + 0.5f) / float(a) - (float(j) + 0.5f) / float(b);
        int step;  // 0 = i, 1 = j, 2 = both
        if (!canI) step = 1;
        else if (!canJ) step = 0;
        else {
            const uint32_t r = rng.below(100);
            if (lag < -0.12f) step = r < 75 ? 0 : 2;
            else if (lag > 0.12f) step = r < 75 ? 1 : 2;
            else step = r < 50 ? 2 : r < 75 ? 0 : 1;
        }
        if (step != 1) ++i;
        if (step != 0) ++j;
        out.push_back({i, j});
        if (++outDeg[i] > SectorTree::kMaxLinks || ++inDeg[j] > SectorTree::kMaxLinks) return false;
    }
    return true;
}
}  // namespace

SectorNode::Kind SectorTree::kindOf(const data::EventDb& ev, const std::string& name) {
    if (name == "FINAL") return SectorNode::Final;
    for (int k = 0; k < 3; ++k)
        for (const char* n : kTypeLists[k])
            if (n)
                if (const std::vector<std::string>* l = ev.sectorType(n))
                    for (const std::string& s : *l)
                        if (s == name) return SectorNode::Kind(k);
    return SectorNode::Hostile;  // UNKNOWN list (STANDARD_SPACE, ABANDONED...): red, UNVERIFIED
}

void SectorTree::generate(const data::EventDb& ev, uint64_t seed) {
    core::Rng rng(seed, kStream);
    nodes_.clear();
    int size[kCols];
    columnSizes(rng, size);
    std::vector<std::string> used;  // unique sectors already on the map
    for (int c = 0; c < kCols; ++c) {
        std::vector<std::string> inCol;
        for (int k = 0; k < size[c]; ++k) {
            SectorNode n;
            n.col = c;
            // Evenly spaced slots with a little jitter (order kept: links never cross).
            const float slot = 1.0f / float(size[c]);
            n.y = (float(k) + 0.5f) * slot + (float(rng.below(41)) / 100.0f - 0.2f) * slot * 0.6f;
            if (c == 0) {
                n.name = "CIVILIAN_SECTOR";
                n.kind = SectorNode::Civilian;
            } else if (c == kCols - 1) {
                n.name = "FINAL";
                n.kind = SectorNode::Final;
            } else {
                uint32_t r = rng.below(100);
                int kind = r < uint32_t(kWeight[0]) ? 0 : r < uint32_t(kWeight[0] + kWeight[1]) ? 1 : 2;
                std::string pick;
                // The drawn type first; if it has nothing left that may appear this early, the others.
                for (int t = 0; t < 3 && pick.empty(); ++t) {
                    const int kk = (kind + t) % 3;
                    const std::vector<std::string>* l = typeList(ev, kk);
                    if (!l) continue;
                    std::vector<const std::string*> ok;
                    for (const std::string& s : *l) {
                        const data::SectorDesc* d = ev.sector(s.c_str());
                        if (!d || d->minSector > c) continue;  // minSector: 0-based column
                        bool dup = false;
                        for (const std::string& x : inCol) dup |= x == s;
                        if (d->unique)
                            for (const std::string& x : used) dup |= x == s;
                        if (!dup) ok.push_back(&s);
                    }
                    if (ok.empty()) continue;
                    pick = *ok[rng.below(uint32_t(ok.size()))];
                    kind = kk;
                }
                if (pick.empty()) {
                    pick = "STANDARD_SPACE";
                    kind = kindOf(ev, pick);
                }
                const data::SectorDesc* d = ev.sector(pick.c_str());
                if (d && d->unique) used.push_back(pick);
                n.name = pick;
                n.kind = SectorNode::Kind(kind);
            }
            inCol.push_back(n.name);
            nodes_.push_back(n);
        }
    }
    // Links, column by column; a walk that breaks the link cap is redrawn (then a plain diagonal).
    int base = 0;
    for (int c = 0; c + 1 < kCols; ++c) {
        const int a = size[c], b = size[c + 1];
        std::vector<std::pair<int, int>> links;
        bool ok = false;
        for (int t = 0; t < 16 && !ok; ++t) ok = linkColumns(rng, a, b, links);
        if (!ok) {
            links.clear();
            for (int i = 0, j = 0;;) {
                links.push_back({i, j});
                if (i == a - 1 && j == b - 1) break;
                const float lag = (float(i) + 0.5f) / float(a) - (float(j) + 0.5f) / float(b);
                if (i < a - 1 && (j == b - 1 || lag <= 0)) ++i;
                else ++j;
            }
        }
        for (const auto& l : links) nodes_[size_t(base + l.first)].next.push_back(base + a + l.second);
        base += a;
    }
    cur_ = 0;
    nodes_[0].visited = true;
}

int SectorTree::column(int col, std::vector<int>& out) const {
    out.clear();
    for (int i = 0; i < int(nodes_.size()); ++i)
        if (nodes_[size_t(i)].col == col) out.push_back(i);
    return int(out.size());
}

std::vector<int> SectorTree::reachable(int col) const {
    std::vector<int> front;
    if (cur_ < 0 || cur_ >= int(nodes_.size()) || col <= nodes_[size_t(cur_)].col) return front;
    front.push_back(cur_);
    for (int c = nodes_[size_t(cur_)].col; c < col; ++c) {
        std::vector<int> nx;
        for (int f : front)
            for (int l : nodes_[size_t(f)].next) {
                bool dup = false;
                for (int x : nx) dup |= x == l;
                if (!dup) nx.push_back(l);
            }
        front.swap(nx);
    }
    // Top to bottom (indices within a column are already in that order).
    for (size_t i = 1; i < front.size(); ++i)
        for (size_t k = i; k > 0 && front[k] < front[k - 1]; --k) std::swap(front[k], front[k - 1]);
    return front;
}

void SectorTree::enter(int n) {
    if (n < 0 || n >= int(nodes_.size())) return;
    cur_ = n;
    nodes_[size_t(n)].visited = true;
}

void SectorTree::place(int col, const std::string& name, const data::EventDb& ev) {
    if (nodes_.empty() || col < 0 || col >= kCols) return;
    if (cur_ >= 0 && nodes_[size_t(cur_)].col == col && nodes_[size_t(cur_)].name == name) return;
    std::vector<int> cand = reachable(col);
    if (cand.empty()) column(col, cand);
    for (int n : cand)
        if (nodes_[size_t(n)].name == name) {
            enter(n);
            return;
        }
    std::vector<int> all;
    column(col, all);
    for (int n : all)
        if (nodes_[size_t(n)].name == name) {
            enter(n);
            return;
        }
    if (cand.empty()) return;
    SectorNode& nd = nodes_[size_t(cand[0])];
    nd.name = name;
    nd.kind = kindOf(ev, name);
    enter(cand[0]);
}

void SectorTree::save(core::SaveWriter& w) const {
    if (nodes_.empty()) return;
    w.key("stree_cur").i(cur_);
    for (const SectorNode& n : nodes_) {
        w.key("stree_node").i(n.col).f(n.y).i(n.kind).i(n.visited).s(n.name);
        w.key("stree_next");
        for (int l : n.next) w.i(l);
    }
}

bool SectorTree::load(core::SaveReader& r) {
    if (r.is("stree_cur")) {
        cur_ = int(r.i(0));
        return true;
    }
    if (r.is("stree_node")) {
        SectorNode n;
        n.col = int(r.i(0));
        n.y = r.f(1);
        const int k = int(r.i(2));
        n.kind = SectorNode::Kind(k >= 0 && k <= 3 ? k : 1);
        n.visited = r.i(3) != 0;
        n.name = r.s(4);
        nodes_.push_back(n);
        return true;
    }
    if (r.is("stree_next")) {
        if (!nodes_.empty())
            for (int k = 0; k < r.count(); ++k) nodes_.back().next.push_back(int(r.i(k)));
        return true;
    }
    return false;
}

bool SectorTree::valid() const {
    const int n = int(nodes_.size());
    if (n < kCols || cur_ < 0 || cur_ >= n) return false;
    int count[kCols] = {};
    for (const SectorNode& x : nodes_) {
        if (x.col < 0 || x.col >= kCols || x.name.empty()) return false;
        ++count[x.col];
        if (x.col < kCols - 1 && x.next.empty()) return false;
        for (int l : x.next)
            if (l < 0 || l >= n || nodes_[size_t(l)].col != x.col + 1) return false;
    }
    for (int c = 0; c < kCols; ++c)
        if (count[c] == 0) return false;
    return count[0] == 1 && count[kCols - 1] == 1;
}

}  // namespace game
