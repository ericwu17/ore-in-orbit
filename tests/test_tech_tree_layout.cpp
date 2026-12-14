// test_tech_tree_layout.cpp — headless tests for the Shop's tech tree
// layout (see tech_tree_layout.h): every card in its tier's column, none
// overlapping another, and every link an arrow from one card's right edge to
// the next one's left edge that never runs along another link or through a
// card. On the game's own tree, and on made-up ones.
#include "sim/deliveries.h"
#include "sim/tech_tree_layout.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

bool near(float a, float b) {
    return std::fabs(a - b) < 0.5f;
}

std::vector<std::vector<std::size_t>> game_tree() {
    std::vector<std::vector<std::size_t>> pre;
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        pre.push_back(tech_prerequisites(t));
    return pre;
}

// Whether the segment a..b (axis-aligned) passes through the inside of the
// box min..max.
bool through(TreePoint a, TreePoint b, TreePoint min, TreePoint max) {
    const float x0 = std::min(a.x, b.x), x1 = std::max(a.x, b.x);
    const float y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
    return x1 > min.x + 0.5f && x0 < max.x - 0.5f && y1 > min.y + 0.5f && y0 < max.y - 0.5f;
}

void check(const std::vector<std::vector<std::size_t>>& pre, const TechTreeMetrics& m) {
    const TechTreeLayout layout = layout_tech_tree(pre, m);
    const std::size_t n = pre.size();
    assert(layout.nodes.size() == n);
    // Each card in its tier's column, after every one it comes after.
    for (std::size_t t = 0; t < n; ++t) {
        int column = 0;
        for (const std::size_t p : pre[t])
            column = std::max(column, layout.nodes[p].column + 1);
        assert(layout.nodes[t].column == column);
        assert(near(layout.nodes[t].min.x, layout.column_x[static_cast<std::size_t>(column)]));
        assert(layout.nodes[t].min.y >= -0.5f && layout.nodes[t].min.y + m.node_h <= layout.height + 0.5f);
        assert(layout.nodes[t].min.x + m.node_w <= layout.width + 0.5f);
    }
    // No two cards overlap, with at least the gap between.
    for (std::size_t a = 0; a < n; ++a)
        for (std::size_t b = a + 1; b < n; ++b) {
            const TreePoint pa = layout.nodes[a].min, pb = layout.nodes[b].min;
            if (layout.nodes[a].column == layout.nodes[b].column)
                assert(std::fabs(pa.y - pb.y) >= m.node_h + m.node_gap - 1.0f);
        }
    // A link per "comes after", out of the right edge of the one and into
    // the left edge of the other, in axis-aligned steps.
    std::size_t links = 0;
    for (const auto& p : pre)
        links += p.size();
    assert(layout.edges.size() == links);
    for (const TechTreeLayout::Edge& e : layout.edges) {
        assert(e.points.size() >= 2);
        const TreePoint from = layout.nodes[e.from].min, to = layout.nodes[e.to].min;
        const TreePoint start = e.points.front(), end = e.points.back();
        assert(near(start.x, from.x + m.node_w));
        assert(start.y > from.y && start.y < from.y + m.node_h);
        assert(near(end.x, to.x));
        assert(end.y > to.y && end.y < to.y + m.node_h);
        assert(near(e.points[0].y, e.points[1].y));  // leaves level
        assert(near(e.points[e.points.size() - 2].y, end.y));  // comes in level
        for (std::size_t i = 0; i + 1 < e.points.size(); ++i) {
            const TreePoint a = e.points[i], b = e.points[i + 1];
            assert(near(a.x, b.x) || near(a.y, b.y));
            // Through no card (its own two only at their edges).
            for (std::size_t t = 0; t < n; ++t) {
                const TreePoint min = layout.nodes[t].min;
                assert(!through(a, b, min, {min.x + m.node_w, min.y + m.node_h}));
            }
        }
    }
    // No two links run along each other.
    const TechTreeCrossings c = count_crossings(layout);
    if (c.overlaps != 0)
        std::printf("  %d overlaps\n", c.overlaps);
    assert(c.overlaps == 0);
}

void test_game_tree() {
    const TechTreeMetrics m;
    check(game_tree(), m);
    const TechTreeLayout layout = layout_tech_tree(game_tree(), m);
    const TechTreeCrossings c = count_crossings(layout);
    std::printf("  the game's tree: %zu techs, %zu links, %d crossings, %.0f x %.0f\n", layout.nodes.size(),
                layout.edges.size(), c.crossings, static_cast<double>(layout.width),
                static_cast<double>(layout.height));
    // Tier by tier, left to right.
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        assert(layout.nodes[t].column == tech_tier(t) - 1);
    // Bigger and smaller cards too.
    TechTreeMetrics big = m;
    big.node_w = 260.0f;
    big.node_h = 80.0f;
    big.track_step = 14.0f;
    big.port_step = 14.0f;
    check(game_tree(), big);
}

void test_made_up_trees() {
    check({}, TechTreeMetrics{});
    check({{}}, TechTreeMetrics{});
    // A diamond, and a long skip.
    check({{}, {0}, {0}, {1, 2}, {0, 3}}, TechTreeMetrics{});
    // Random ones: each after a few of the ones before it.
    std::uint32_t seed = 12345;
    const auto next = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 8;
    };
    for (int round = 0; round < 60; ++round) {
        const std::size_t n = 2 + next() % 18;
        std::vector<std::vector<std::size_t>> pre(n);
        for (std::size_t t = 1; t < n; ++t) {
            const std::size_t k = next() % 3;
            for (std::size_t i = 0; i < k; ++i) {
                const std::size_t p = next() % t;
                if (std::find(pre[t].begin(), pre[t].end(), p) == pre[t].end())
                    pre[t].push_back(p);
            }
        }
        check(pre, TechTreeMetrics{});
    }
}

}  // namespace

int main() {
    test_game_tree();
    test_made_up_trees();
    std::printf("test_tech_tree_layout: all passed\n");
    return 0;
}
