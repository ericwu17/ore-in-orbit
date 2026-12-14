// tech_tree_layout.h — where the Shop draws the tech tree: each tech's card
// in its tier's column, and each "comes after" link as an arrow from the
// right edge of one card to the left edge of the next, routed so that no
// two arrows run along each other (they only ever cross), and none runs
// through a card.
//
// Pure geometry: it knows nothing of ImGui, so the tests can check it. The
// UI gives it the sizes in screen pixels and draws what it returns.
//
// How it works (a small layered graph drawing):
//   - Each tech goes in the column of its tier (tech_tier - 1).
//   - A link that skips columns passes through each column in between at a
//     "pass" slot of its own, between the cards there.
//   - Within each column the cards and passes are ordered to cross few
//     links, then spread out vertically near what they link to.
//   - Each card gives each link leaving it a port of its own down its right
//     edge, and each link coming in one down its left edge.
//   - In the gap between two columns a link that has to go up or down does
//     so on a vertical track of its own; the order of the tracks is picked
//     to cross the fewest links, never letting two run along each other.
#pragma once

#include <cstddef>
#include <vector>

struct TreePoint {
    float x = 0.0f;
    float y = 0.0f;
};

// The sizes to lay the tree out with, in screen pixels.
struct TechTreeMetrics {
    float node_w = 180.0f;     // a card
    float node_h = 56.0f;
    float node_gap = 20.0f;    // between two cards in a column
    float pass_gap = 12.0f;    // between a pass and what's next to it
    float track_step = 10.0f;  // between two vertical tracks in a gap
    float gap_margin = 18.0f;  // a gap's tracks from the cards each side
    float min_gap = 48.0f;     // the narrowest gap between two columns
    float port_step = 10.0f;   // between two ports on a card's edge
};

struct TechTreeLayout {
    struct Node {
        TreePoint min;  // the card's top-left corner
        int column = 0;
    };
    struct Edge {
        std::size_t from = 0;  // the tech it comes after
        std::size_t to = 0;    // the tech after it
        // From a port on `from`'s right edge to one on `to`'s left edge:
        // axis-aligned segments, alternating horizontal and vertical,
        // starting and ending horizontal.
        std::vector<TreePoint> points;
    };
    std::vector<Node> nodes;          // per tech
    std::vector<Edge> edges;          // every link, in the order of the techs they lead to
    std::vector<float> column_x;      // each column's left edge
    float width = 0.0f;               // the whole tree, from (0, 0)
    float height = 0.0f;
    TechTreeMetrics metrics;
};

// Lays out a tree of `prerequisites.size()` techs, each coming after the
// ones listed for it (indices, each before it in the list: tech_prerequisites
// order). See the top of the file.
TechTreeLayout layout_tech_tree(const std::vector<std::vector<std::size_t>>& prerequisites,
                                const TechTreeMetrics& metrics);

// For tests: how many times two of the layout's links run along each other
// (any overlap longer than a point), and how many times they cross.
struct TechTreeCrossings {
    int overlaps = 0;
    int crossings = 0;
};
TechTreeCrossings count_crossings(const TechTreeLayout& layout);
