// tech_tree_layout.cpp — see tech_tree_layout.h.
#include "sim/tech_tree_layout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace {

constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();

// One slot in a column: a tech's card, or a pass (a link going through).
struct Entry {
    std::size_t node = kNone;  // the tech, or kNone for a pass
    std::size_t column = 0;
    float h = 0.0f;
    float y = 0.0f;  // its middle
    std::size_t rank = 0;  // its place in its column, from the top
};

// A link between two slots in neighboring columns: part of a tech's link.
struct Hop {
    std::size_t edge = 0;  // the link it's part of
    std::size_t left = 0;  // entries
    std::size_t right = 0;
    float left_y = 0.0f;   // its ports' heights
    float right_y = 0.0f;
    float track_x = 0.0f;  // where it goes up or down, if it does
};

struct Seg {
    TreePoint a;
    TreePoint b;
};

constexpr float kSame = 0.5f;  // closer than this is the same height or place

bool same(float a, float b) {
    return std::fabs(a - b) < kSame;
}

// How two axis-aligned segments meet: run along each other (an overlap),
// cross, or not at all.
void meet(const Seg& s, const Seg& t, int& overlaps, int& crossings) {
    const bool s_h = same(s.a.y, s.b.y);
    const bool t_h = same(t.a.y, t.b.y);
    const float s_x0 = std::min(s.a.x, s.b.x), s_x1 = std::max(s.a.x, s.b.x);
    const float s_y0 = std::min(s.a.y, s.b.y), s_y1 = std::max(s.a.y, s.b.y);
    const float t_x0 = std::min(t.a.x, t.b.x), t_x1 = std::max(t.a.x, t.b.x);
    const float t_y0 = std::min(t.a.y, t.b.y), t_y1 = std::max(t.a.y, t.b.y);
    if (s_h && t_h) {
        if (same(s.a.y, t.a.y) && std::min(s_x1, t_x1) - std::max(s_x0, t_x0) > kSame)
            ++overlaps;
    } else if (!s_h && !t_h) {
        if (same(s.a.x, t.a.x) && std::min(s_y1, t_y1) - std::max(s_y0, t_y0) > kSame)
            ++overlaps;
    } else {
        const Seg& h = s_h ? s : t;
        const Seg& v = s_h ? t : s;
        const float hx0 = std::min(h.a.x, h.b.x), hx1 = std::max(h.a.x, h.b.x);
        const float vy0 = std::min(v.a.y, v.b.y), vy1 = std::max(v.a.y, v.b.y);
        const float x = v.a.x, y = h.a.y;
        const bool inside_h = x > hx0 + kSame && x < hx1 - kSame;
        const bool inside_v = y > vy0 + kSame && y < vy1 - kSame;
        if (inside_h && inside_v)
            ++crossings;
        else if ((inside_h || inside_v) && x >= hx0 - kSame && x <= hx1 + kSame && y >= vy0 - kSame &&
                 y <= vy1 + kSame)
            ++overlaps;  // one ends on the other: reads as a join
    }
}

// The segments of a hop through a gap from `x0` to `x1`.
std::vector<Seg> hop_segments(const Hop& h, float x0, float x1) {
    if (same(h.left_y, h.right_y))
        return {{{x0, h.left_y}, {x1, h.left_y}}};
    return {{{x0, h.left_y}, {h.track_x, h.left_y}},
            {{h.track_x, h.left_y}, {h.track_x, h.right_y}},
            {{h.track_x, h.right_y}, {x1, h.right_y}}};
}

// How badly the hops in one gap meet: overlaps weigh far more than
// crossings.
int gap_cost(const std::vector<Hop>& hops, float x0, float x1) {
    std::vector<std::vector<Seg>> segs;
    segs.reserve(hops.size());
    for (const Hop& h : hops)
        segs.push_back(hop_segments(h, x0, x1));
    int overlaps = 0, crossings = 0;
    for (std::size_t i = 0; i < segs.size(); ++i)
        for (std::size_t j = i + 1; j < segs.size(); ++j)
            for (const Seg& s : segs[i])
                for (const Seg& t : segs[j])
                    meet(s, t, overlaps, crossings);
    return overlaps * 1000 + crossings;
}

// Fits `y` (in order down a column) as near to `want` as it can while
// keeping each at least `sep[i]` below the one before (pool adjacent
// violators, on y less the separations so far).
void fit_in_order(std::vector<float>& y, const std::vector<float>& want, const std::vector<float>& sep) {
    const std::size_t n = want.size();
    std::vector<float> offset(n, 0.0f);
    for (std::size_t i = 1; i < n; ++i)
        offset[i] = offset[i - 1] + sep[i];
    struct Block {
        float sum;
        float count;
        std::size_t first;
    };
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < n; ++i) {
        blocks.push_back({want[i] - offset[i], 1.0f, i});
        while (blocks.size() > 1 &&
               blocks[blocks.size() - 2].sum / blocks[blocks.size() - 2].count >
                   blocks.back().sum / blocks.back().count) {
            const Block last = blocks.back();
            blocks.pop_back();
            blocks.back().sum += last.sum;
            blocks.back().count += last.count;
        }
    }
    y.assign(n, 0.0f);
    for (std::size_t b = 0; b < blocks.size(); ++b) {
        const std::size_t end = b + 1 < blocks.size() ? blocks[b + 1].first : n;
        const float z = blocks[b].sum / blocks[b].count;
        for (std::size_t i = blocks[b].first; i < end; ++i)
            y[i] = z + offset[i];
    }
}

}  // namespace

TechTreeLayout layout_tech_tree(const std::vector<std::vector<std::size_t>>& prerequisites,
                                const TechTreeMetrics& m) {
    TechTreeLayout out;
    out.metrics = m;
    const std::size_t n = prerequisites.size();
    if (n == 0)
        return out;

    // Columns: one per tier.
    std::vector<std::size_t> column(n, 0);
    std::size_t columns = 1;
    for (std::size_t t = 0; t < n; ++t) {
        for (const std::size_t p : prerequisites[t])
            column[t] = std::max(column[t], column[p] + 1);
        columns = std::max(columns, column[t] + 1);
    }

    // The slots: a card per tech, and a pass per column a link skips.
    std::vector<Entry> entries;
    std::vector<std::size_t> entry_of(n);
    for (std::size_t t = 0; t < n; ++t) {
        entry_of[t] = entries.size();
        entries.push_back({t, column[t], m.node_h, 0.0f, 0});
    }
    struct Link {
        std::size_t from, to;
        std::vector<std::size_t> path;  // entries, left to right
    };
    std::vector<Link> links;
    for (std::size_t t = 0; t < n; ++t)
        for (const std::size_t p : prerequisites[t]) {
            Link link{p, t, {entry_of[p]}};
            for (std::size_t c = column[p] + 1; c < column[t]; ++c) {
                link.path.push_back(entries.size());
                entries.push_back({kNone, c, 0.0f, 0.0f, 0});
            }
            link.path.push_back(entry_of[t]);
            links.push_back(std::move(link));
        }
    std::vector<Hop> hops;
    for (std::size_t l = 0; l < links.size(); ++l)
        for (std::size_t i = 0; i + 1 < links[l].path.size(); ++i)
            hops.push_back({l, links[l].path[i], links[l].path[i + 1], 0.0f, 0.0f, 0.0f});
    std::vector<std::vector<std::size_t>> left_of(entries.size()), right_of(entries.size());  // hops
    for (std::size_t h = 0; h < hops.size(); ++h) {
        right_of[hops[h].left].push_back(h);
        left_of[hops[h].right].push_back(h);
    }

    // Order each column to cross few links: barycenter sweeps, keeping the
    // best order found.
    std::vector<std::vector<std::size_t>> cols(columns);
    for (std::size_t e = 0; e < entries.size(); ++e)
        cols[entries[e].column].push_back(e);
    const auto renumber = [&] {
        for (const auto& col : cols)
            for (std::size_t i = 0; i < col.size(); ++i)
                entries[col[i]].rank = i;
    };
    const auto crossings = [&] {
        long count = 0;
        for (std::size_t a = 0; a < hops.size(); ++a)
            for (std::size_t b = a + 1; b < hops.size(); ++b) {
                const Hop& p = hops[a];
                const Hop& q = hops[b];
                if (entries[p.left].column != entries[q.left].column || p.left == q.left || p.right == q.right)
                    continue;
                if ((entries[p.left].rank < entries[q.left].rank) != (entries[p.right].rank < entries[q.right].rank))
                    ++count;
            }
        return count;
    };
    const auto sweep = [&](bool forward) {
        for (std::size_t k = 1; k < columns; ++k) {
            const std::size_t c = forward ? k : columns - 1 - k;
            std::vector<std::pair<double, std::size_t>> keyed;
            for (const std::size_t e : cols[c]) {
                const std::vector<std::size_t>& from = forward ? left_of[e] : right_of[e];
                double key = static_cast<double>(entries[e].rank);
                if (!from.empty()) {
                    double sum = 0.0;
                    for (const std::size_t h : from)
                        sum += static_cast<double>(entries[forward ? hops[h].left : hops[h].right].rank);
                    key = sum / static_cast<double>(from.size());
                }
                keyed.push_back({key, e});
            }
            std::stable_sort(keyed.begin(), keyed.end(),
                             [](const auto& a, const auto& b) { return a.first < b.first; });
            for (std::size_t i = 0; i < keyed.size(); ++i)
                cols[c][i] = keyed[i].second;
            for (std::size_t i = 0; i < cols[c].size(); ++i)
                entries[cols[c][i]].rank = i;
        }
    };
    renumber();
    sweep(true);
    auto best = cols;
    long best_crossings = crossings();
    for (int round = 0; round < 12 && best_crossings > 0; ++round) {
        sweep(round % 2 == 1);
        const long now = crossings();
        if (now < best_crossings) {
            best_crossings = now;
            best = cols;
        }
    }
    cols = best;
    renumber();

    // Heights: stacked at first, then each pulled toward what it links to,
    // keeping its column's order and spacing.
    const auto sep = [&](std::size_t a, std::size_t b) {
        const bool cards = entries[a].node != kNone && entries[b].node != kNone;
        return (entries[a].h + entries[b].h) * 0.5f + (cards ? m.node_gap : m.pass_gap);
    };
    for (const auto& col : cols) {
        float y = 0.0f;
        for (std::size_t i = 0; i < col.size(); ++i) {
            if (i > 0)
                y += sep(col[i - 1], col[i]);
            entries[col[i]].y = y;
        }
    }
    for (int round = 0; round < 40; ++round) {
        const bool forward = round % 2 == 0;
        for (std::size_t k = 0; k < columns; ++k) {
            const std::size_t c = forward ? k : columns - 1 - k;
            const std::vector<std::size_t>& col = cols[c];
            std::vector<float> want, gaps(col.size(), 0.0f), y;
            for (std::size_t i = 0; i < col.size(); ++i) {
                const std::size_t e = col[i];
                float sum = 0.0f, count = 0.0f;
                for (const std::size_t h : left_of[e]) {
                    sum += entries[hops[h].left].y;
                    count += 1.0f;
                }
                for (const std::size_t h : right_of[e]) {
                    sum += entries[hops[h].right].y;
                    count += 1.0f;
                }
                // One linked to nothing packs up under the one above it.
                if (count > 0.0f)
                    want.push_back(sum / count);
                else
                    want.push_back(i > 0 ? entries[col[i - 1]].y + sep(col[i - 1], e) : entries[e].y);
                if (i > 0)
                    gaps[i] = sep(col[i - 1], e);
            }
            fit_in_order(y, want, gaps);
            for (std::size_t i = 0; i < col.size(); ++i)
                entries[col[i]].y = y[i];
        }
    }
    // Ports: a card's links leave its right edge (in the order of where
    // they're going) and come in its left edge (in the order of where
    // they're from), each at a height of its own.
    // With `fit`, each port goes as near level with the other end of its
    // link as the others leave room for, rather than evenly spread.
    const auto spread = [&](std::size_t e, std::vector<std::size_t> hs, bool right_edge, bool fit = false) {
        std::stable_sort(hs.begin(), hs.end(), [&](std::size_t a, std::size_t b) {
            const std::size_t ea = right_edge ? hops[a].right : hops[a].left;
            const std::size_t eb = right_edge ? hops[b].right : hops[b].left;
            if (!same(entries[ea].y, entries[eb].y))
                return entries[ea].y < entries[eb].y;
            return entries[ea].rank < entries[eb].rank;
        });
        const float k = static_cast<float>(hs.size());
        const float step = entries[e].node == kNone ? 0.0f : std::min(m.port_step, entries[e].h / (k + 1.0f));
        std::vector<float> ys;
        for (std::size_t i = 0; i < hs.size(); ++i)
            ys.push_back(std::round(entries[e].y + (static_cast<float>(i) - (k - 1.0f) * 0.5f) * step));
        if (fit && step > 0.0f) {
            const float margin = std::max(step * 0.6f, entries[e].h * 0.2f);
            const float lo = entries[e].y - entries[e].h * 0.5f + margin;
            const float hi = entries[e].y + entries[e].h * 0.5f - margin;
            std::vector<float> want, gaps(hs.size(), step), fitted;
            for (const std::size_t h : hs)
                want.push_back(std::clamp(right_edge ? hops[h].right_y : hops[h].left_y, lo, hi));
            fit_in_order(fitted, want, gaps);
            if (!fitted.empty() && fitted.back() - fitted.front() <= hi - lo) {
                const float shift = std::max(0.0f, lo - fitted.front()) - std::max(0.0f, fitted.back() - hi);
                for (std::size_t i = 0; i < hs.size(); ++i)
                    ys[i] = std::round(fitted[i] + shift);
            }
        }
        for (std::size_t i = 0; i < hs.size(); ++i)
            (right_edge ? hops[hs[i]].left_y : hops[hs[i]].right_y) = ys[i];
    };
    const auto spread_all = [&] {
        for (std::size_t e = 0; e < entries.size(); ++e) {
            spread(e, right_of[e], true);
            spread(e, left_of[e], false);
        }
    };
    for (Entry& e : entries)
        e.y = std::round(e.y);
    // Straighten small jogs: move a slot level with a link coming into it,
    // where its column has room (a link that steps less than a card's
    // height reads better straight).
    for (int round = 0; round < 2; ++round) {
        spread_all();
        for (std::size_t c = 1; c < columns; ++c) {
            const std::vector<std::size_t>& col = cols[c];
            for (std::size_t i = 0; i < col.size(); ++i) {
                const std::size_t e = col[i];
                std::vector<std::size_t> in = left_of[e];
                std::sort(in.begin(), in.end(), [&](std::size_t a, std::size_t b) {
                    return std::fabs(hops[a].left_y - hops[a].right_y) < std::fabs(hops[b].left_y - hops[b].right_y);
                });
                for (const std::size_t h : in) {
                    const float d = hops[h].left_y - hops[h].right_y;
                    if (same(d, 0.0f) || std::fabs(d) >= m.node_h)
                        break;
                    const float y = entries[e].y + d;
                    const bool fits_above = i == 0 || y - entries[col[i - 1]].y >= sep(col[i - 1], e) - kSame;
                    const bool fits_below = i + 1 == col.size() || entries[col[i + 1]].y - y >= sep(e, col[i + 1]) - kSame;
                    if (fits_above && fits_below) {
                        entries[e].y = y;
                        for (const std::size_t o : right_of[e])
                            hops[o].left_y += d;
                        for (const std::size_t o : left_of[e])
                            hops[o].right_y += d;
                        break;
                    }
                }
            }
        }
    }

    // Whole pixels, from 0.
    float top = std::numeric_limits<float>::max(), bottom = std::numeric_limits<float>::lowest();
    for (const Entry& e : entries) {
        top = std::min(top, e.y - e.h * 0.5f);
        bottom = std::max(bottom, e.y + e.h * 0.5f);
    }
    top = std::round(top);
    for (Entry& e : entries)
        e.y -= top;
    out.height = std::ceil(bottom - top);

    // Even ports first; then those leaving a card level with where they go,
    // and those coming in level with where they're from, as far as they can.
    spread_all();
    for (std::size_t e = 0; e < entries.size(); ++e)
        spread(e, right_of[e], true, true);
    for (std::size_t e = 0; e < entries.size(); ++e)
        spread(e, left_of[e], false, true);
    // A link coming into a card level with another leaving the column
    // before would run along it: move those ports back, then nudge them.
    for (int round = 0; round < 4; ++round) {
        bool clash = false;
        for (std::size_t a = 0; a < hops.size(); ++a)
            for (std::size_t b = 0; b < hops.size(); ++b) {
                if (a == b || entries[hops[a].left].column != entries[hops[b].left].column ||
                    !same(hops[a].left_y, hops[b].right_y))
                    continue;
                clash = true;
                const std::size_t e = hops[b].right;
                if (round == 0) {
                    spread(e, left_of[e], false);
                } else {
                    for (const std::size_t h : left_of[e])
                        hops[h].right_y += 3.0f;
                }
            }
        if (!clash)
            break;
    }

    // The gaps: each hop that goes up or down gets a track of its own, in
    // the order that crosses least; each gap is as wide as its tracks need.
    std::vector<float> gap_w(columns, 0.0f);
    std::vector<std::vector<std::size_t>> in_gap(columns);  // hops leaving each column
    for (std::size_t h = 0; h < hops.size(); ++h)
        in_gap[entries[hops[h].left].column].push_back(h);
    for (std::size_t c = 0; c + 1 < columns; ++c) {
        std::vector<std::size_t> bent;
        for (const std::size_t h : in_gap[c])
            if (!same(hops[h].left_y, hops[h].right_y))
                bent.push_back(h);
        const std::size_t k = bent.size();
        const float w = std::max(m.min_gap, m.gap_margin * 2.0f + static_cast<float>(k > 0 ? k - 1 : 0) * m.track_step);
        gap_w[c] = std::round(w);
        if (k == 0)
            continue;
        // Within the gap, from 0 to w.
        const float first = std::round((w - static_cast<float>(k - 1) * m.track_step) * 0.5f);
        std::vector<Hop> local;
        for (const std::size_t h : in_gap[c])
            local.push_back(hops[h]);
        std::vector<std::size_t> bent_local;  // indices into `local`
        for (std::size_t i = 0; i < local.size(); ++i)
            if (!same(local[i].left_y, local[i].right_y))
                bent_local.push_back(i);
        std::vector<std::size_t> order(k);
        std::iota(order.begin(), order.end(), 0);
        const auto place = [&](const std::vector<std::size_t>& o) {
            for (std::size_t t = 0; t < k; ++t)
                local[bent_local[o[t]]].track_x = first + static_cast<float>(t) * m.track_step;
            return gap_cost(local, 0.0f, w);
        };
        // A good start: going down, the higher ones further right; going up,
        // the lower ones.
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            const Hop& p = local[bent_local[a]];
            const Hop& q = local[bent_local[b]];
            const bool p_down = p.right_y > p.left_y, q_down = q.right_y > q.left_y;
            if (p_down != q_down)
                return !p_down;  // the ones going up on the left
            return p_down ? p.left_y > q.left_y : p.left_y < q.left_y;
        });
        std::vector<std::size_t> best_order = order;
        int best_cost = place(order);
        if (k <= 7) {
            std::sort(order.begin(), order.end());
            do {
                const int cost = place(order);
                if (cost < best_cost) {
                    best_cost = cost;
                    best_order = order;
                }
            } while (best_cost > 0 && std::next_permutation(order.begin(), order.end()));
        } else {
            // Too many to try every order: swap pairs while it helps.
            for (bool better = true; better && best_cost > 0;) {
                better = false;
                for (std::size_t a = 0; a < k; ++a)
                    for (std::size_t b = a + 1; b < k; ++b) {
                        order = best_order;
                        std::swap(order[a], order[b]);
                        const int cost = place(order);
                        if (cost < best_cost) {
                            best_cost = cost;
                            best_order = order;
                            better = true;
                        }
                    }
            }
        }
        place(best_order);
        for (std::size_t i = 0; i < local.size(); ++i)
            hops[in_gap[c][i]].track_x = local[i].track_x;
    }

    // Columns across: each card's column, then its gap.
    out.column_x.assign(columns, 0.0f);
    for (std::size_t c = 1; c < columns; ++c)
        out.column_x[c] = out.column_x[c - 1] + m.node_w + gap_w[c - 1];
    out.width = out.column_x[columns - 1] + m.node_w;

    out.nodes.resize(n);
    for (std::size_t t = 0; t < n; ++t) {
        const Entry& e = entries[entry_of[t]];
        out.nodes[t].min = {out.column_x[e.column], e.y - std::round(e.h * 0.5f)};
        out.nodes[t].column = static_cast<int>(e.column);
    }

    // Each link's path: out of its card, through each gap (on its track if
    // it bends) and each column it passes, into the next card.
    std::vector<std::vector<std::size_t>> hops_of(links.size());
    for (std::size_t h = 0; h < hops.size(); ++h)
        hops_of[hops[h].edge].push_back(h);
    for (std::size_t l = 0; l < links.size(); ++l) {
        TechTreeLayout::Edge edge;
        edge.from = links[l].from;
        edge.to = links[l].to;
        std::vector<TreePoint> pts;
        for (std::size_t i = 0; i < hops_of[l].size(); ++i) {
            const Hop& h = hops[hops_of[l][i]];
            const std::size_t c = entries[h.left].column;
            const float x0 = out.column_x[c] + (i == 0 ? m.node_w : 0.0f);
            const float gx = out.column_x[c] + m.node_w;
            pts.push_back({x0, h.left_y});
            if (!same(h.left_y, h.right_y)) {
                pts.push_back({gx + h.track_x, h.left_y});
                pts.push_back({gx + h.track_x, h.right_y});
            }
        }
        const Hop& last = hops[hops_of[l].back()];
        pts.push_back({out.column_x[entries[last.right].column], last.right_y});
        // Drop the points in the middle of a straight run.
        std::vector<TreePoint> simple;
        for (const TreePoint& p : pts) {
            if (simple.size() >= 2) {
                const TreePoint& a = simple[simple.size() - 2];
                const TreePoint& b = simple.back();
                if ((same(a.x, b.x) && same(b.x, p.x)) || (same(a.y, b.y) && same(b.y, p.y))) {
                    simple.back() = p;
                    continue;
                }
            }
            simple.push_back(p);
        }
        edge.points = std::move(simple);
        out.edges.push_back(std::move(edge));
    }
    return out;
}

TechTreeCrossings count_crossings(const TechTreeLayout& layout) {
    TechTreeCrossings result;
    std::vector<std::vector<Seg>> segs;
    for (const TechTreeLayout::Edge& e : layout.edges) {
        std::vector<Seg> s;
        for (std::size_t i = 0; i + 1 < e.points.size(); ++i)
            s.push_back({e.points[i], e.points[i + 1]});
        segs.push_back(std::move(s));
    }
    for (std::size_t i = 0; i < segs.size(); ++i)
        for (std::size_t j = i + 1; j < segs.size(); ++j)
            for (const Seg& s : segs[i])
                for (const Seg& t : segs[j])
                    meet(s, t, result.overlaps, result.crossings);
    return result;
}
