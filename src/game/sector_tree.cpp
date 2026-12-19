#include "game/sector_tree.h"

#include "data/events.h"

namespace game {

namespace {
// Share of each sector type on the map (FTL wiki "Sectors": 48 % green, 32 % red, 20 % purple).
constexpr int kWeight[3] = {48, 32, 20};
// Sector type lists. With AE content EventDb::sectorType gives OVERRIDE_HOSTILE for HOSTILE (it adds
// the Lanius sector).
const char* const kTypeLists[3][2] = {{"CIVILIAN", nullptr}, {"HOSTILE", nullptr}, {"NEBULA", nullptr}};
constexpr uint64_t kStream = 0x5ec7029a11ULL;  // own RNG stream: the run's RNG is untouched

const std::vector<core::Str>* typeList(const data::EventDb& ev, int kind) {
    for (const char* n : kTypeLists[kind])
        if (n)
            if (const std::vector<core::Str>* l = ev.sectorType(n))
                if (!l->empty()) return l;
    return nullptr;
}

// Layout (docs/mechanics/sector-map.md, UNVERIFIED: read off screenshots of the original):
// nodes sit on a lattice of half rows, p = -kMaxP..kMaxP (y = 0.5 + p * kHalf); a column's nodes
// are one row (2 half rows) apart. Between columns a node links one half row up / down when the
// next column is shifted by half a row (zigzag), else straight across plus, where a node would be
// left out, one row outward.
constexpr int kMaxP = 3;
constexpr float kHalf = SectorTree::kHalfRow;

// Column sizes: 1, 2, then mostly 2 with one or two columns of 3 (rarely one of 4), 1.
void columnSizes(core::Rng& rng, int* n) {
    for (int c = 0; c < SectorTree::kCols; ++c) n[c] = 2;
    n[0] = n[SectorTree::kCols - 1] = 1;
    const int threes = 1 + int(rng.below(2));
    int cols[5] = {2, 3, 4, 5, 6};
    for (int k = 4; k > 0; --k) std::swap(cols[k], cols[rng.below(uint32_t(k + 1))]);  // shuffle
    for (int k = 0; k < threes; ++k) n[cols[k]] = 3;
    if (rng.below(100) < 15) n[cols[0]] = 4;
}

typedef std::vector<std::pair<int, int>> Links;  // (index in A, index in B)

// Links between columns at lattice positions A and B (ascending). False if a node is left
// without a link, gets more than 2, or two links cross.
bool latticeLinks(const std::vector<int>& A, const std::vector<int>& B, Links& out) {
    out.clear();
    const int na = int(A.size()), nb = int(B.size());
    int outDeg[8] = {}, inDeg[8] = {};
    auto add = [&](int i, int j) {
        out.push_back({i, j});
        ++outDeg[i];
        ++inDeg[j];
    };
    for (int i = 0; i < na; ++i)
        for (int j = 0; j < nb; ++j) {
            const int d = B[size_t(j)] - A[size_t(i)];
            if ((d & 1) ? (d == 1 || d == -1) : d == 0) add(i, j);
        }
    // Straight columns: the outer nodes left without a link get one a row outward.
    for (int j = 0; j < nb; ++j) {
        if (inDeg[j]) continue;
        int best = -1;
        for (int i = 0; i < na; ++i)
            if ((B[size_t(j)] - A[size_t(i)] == 2 || B[size_t(j)] - A[size_t(i)] == -2) && (best < 0 || outDeg[i] < outDeg[best])) best = i;
        if (best >= 0) add(best, j);
    }
    for (int i = 0; i < na; ++i) {
        if (outDeg[i]) continue;
        int best = -1;
        for (int j = 0; j < nb; ++j)
            if ((B[size_t(j)] - A[size_t(i)] == 2 || B[size_t(j)] - A[size_t(i)] == -2) && (best < 0 || inDeg[j] < inDeg[best])) best = j;
        if (best >= 0) add(i, best);
    }
    for (int i = 0; i < na; ++i)
        if (outDeg[i] < 1 || outDeg[i] > 2) return false;
    for (int j = 0; j < nb; ++j)
        if (inDeg[j] < 1 || inDeg[j] > 2) return false;
    for (const auto& x : out)
        for (const auto& y : out)
            if (x.first < y.first && x.second > y.second) return false;  // crossing
    return true;
}

// Positions for a column of n nodes after `prev`: a random valid placement, preferring a half-row
// shift (zigzag) and a roughly centred column. Empty if none works.
std::vector<int> placeColumn(core::Rng& rng, const std::vector<int>& prev, int n) {
    std::vector<std::vector<int>> cand;
    std::vector<int> weight;
    Links tmp;
    for (int o = -kMaxP; o + 2 * (n - 1) <= kMaxP; ++o) {
        std::vector<int> pos;
        for (int k = 0; k < n; ++k) pos.push_back(o + 2 * k);
        if (!latticeLinks(prev, pos, tmp)) continue;
        const bool shift = ((pos[0] - prev[0]) & 1) != 0;
        const int mid2 = 2 * o + 2 * (n - 1);  // twice the column's centre
        cand.push_back(pos);
        const int off = mid2 < 0 ? -mid2 : mid2;  // the map stays compact around the middle
        weight.push_back((shift ? 6 : 1) * (off <= 2 ? 8 : off <= 4 ? 2 : 1));
    }
    if (cand.empty()) return std::vector<int>();
    int total = 0;
    for (int w : weight) total += w;
    int r = int(rng.below(uint32_t(total)));
    for (size_t k = 0; k < cand.size(); ++k) {
        if (r < weight[k]) return cand[k];
        r -= weight[k];
    }
    return cand.back();
}
}  // namespace

SectorNode::Kind SectorTree::kindOf(const data::EventDb& ev, const std::string& name) {
    if (name == "FINAL") return SectorNode::Final;
    for (int k = 0; k < 3; ++k)
        for (const char* n : kTypeLists[k])
            if (n)
                if (const std::vector<core::Str>* l = ev.sectorType(n))
                    for (const core::Str& s : *l)
                        if (s == name) return SectorNode::Kind(k);
    return SectorNode::Hostile;  // UNKNOWN list (STANDARD_SPACE, ABANDONED...): red, UNVERIFIED
}

void SectorTree::generate(const data::EventDb& ev, uint64_t seed) {
    core::Rng rng(seed, kStream);
    nodes_.clear();
    int size[kCols];
    std::vector<int> pos[kCols];
    // Sizes and placement; a draw whose columns don't fit the lattice is redrawn.
    for (int attempt = 0;; ++attempt) {
        columnSizes(rng, size);
        pos[0].assign(1, 0);
        pos[kCols - 1].assign(1, 0);
        bool ok = true;
        for (int c = 1; c < kCols - 1 && ok; ++c) {
            pos[c] = placeColumn(rng, pos[c - 1], size[c]);
            if (pos[c].empty() && attempt >= 31) pos[c] = placeColumn(rng, pos[c - 1], size[c] = 2);  // last resort
            ok = !pos[c].empty();
        }
        if (ok) break;
    }
    std::vector<std::string> used;  // unique sectors already on the map
    for (int c = 0; c < kCols; ++c) {
        std::vector<std::string> inCol;
        for (int k = 0; k < size[c]; ++k) {
            SectorNode n;
            n.col = c;
            n.y = 0.5f + float(pos[c][size_t(k)]) * kHalf;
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
                    const std::vector<core::Str>* l = typeList(ev, kk);
                    if (!l) continue;
                    std::vector<const core::Str*> ok;
                    for (const core::Str& s : *l) {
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
    // Links on the lattice; the Last Stand is linked from every node of the column before it.
    int base = 0;
    for (int c = 0; c + 1 < kCols; ++c) {
        const int a = size[c];
        Links links;
        if (c + 1 == kCols - 1) {
            for (int i = 0; i < a; ++i) links.push_back({i, 0});
        } else {
            latticeLinks(pos[c], pos[c + 1], links);  // valid: placeColumn checked it
        }
        for (const auto& l : links) nodes_[size_t(base + l.first)].next.push_back(base + a + l.second);
        base += a;
    }
    for (SectorNode& n : nodes_)  // top to bottom
        for (size_t i = 1; i < n.next.size(); ++i)
            for (size_t k = i; k > 0 && n.next[k] < n.next[k - 1]; --k) std::swap(n.next[k], n.next[k - 1]);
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
