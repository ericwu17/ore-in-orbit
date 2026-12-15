// ui_shop.cpp — the Shop: a full-screen page in place of the game (which
// is paused while it's open), with the whole tech tree as a graph, tier by
// tier from left to right, each tech a card and each "comes after" an arrow
// (laid out by sim/tech_tree_layout.h, so no two arrows run along each
// other); under the tree, the two research lines as chains of levels; and
// on the right, the details of what's picked, with its Buy button. See
// ui_internal.h.
#include "ui/ui_internal.h"

#include "sim/tech_tree_layout.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>
#include <vector>

namespace ui {

namespace {

// Where everything in the tree goes, at the size it was laid out for (laid
// out again if the UI scale changes).
struct ShopGeometry {
    float fh = 0.0f;
    TechTreeLayout tree;
    float pad = 0.0f;    // inside a card
    float icon = 0.0f;   // a card's icon tile
    float level = 0.0f;  // a research level's box
    float level_gap = 0.0f;
};

const ShopGeometry& Geometry() {
    static ShopGeometry g;
    const float fh = ImGui::GetFrameHeight();
    if (g.fh == fh)
        return g;
    g.fh = fh;
    const float s = theme::PixelScale();
    g.pad = s * 4.0f;
    g.icon = std::round(fh * 1.75f);
    g.level = std::round(fh * 1.3f);
    g.level_gap = std::round(fh * 0.45f);
    float name_w = fh * 5.0f;
    for (const Tech& tech : all_techs())
        name_w = std::max(name_w, ImGui::CalcTextSize(tech.name).x);
    for (int r = 0; r < kResearchCount; ++r) {
        const ResearchLine& line = research_line(static_cast<Research>(r));
        name_w = std::max(name_w, ImGui::CalcTextSize(line.name).x);
        // "After <tech>", behind a padlock.
        name_w = std::max(name_w, ImGui::CalcTextSize((std::string("After ") + line.after).c_str()).x + s * 8.0f);
    }
    TechTreeMetrics m;
    m.node_w = std::round(g.pad * 2.0f + g.icon + fh * 0.4f + name_w + fh * 0.3f);
    m.node_h = std::round(g.icon + g.pad * 2.0f);
    m.node_gap = std::round(fh * 0.9f);
    m.pass_gap = std::round(fh * 0.5f);
    m.track_step = std::max(s * 4.0f, std::round(fh * 0.42f));
    m.port_step = m.track_step;
    m.gap_margin = std::round(fh * 0.7f);
    m.min_gap = std::round(fh * 1.6f);
    std::vector<std::vector<std::size_t>> before;
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        before.push_back(tech_prerequisites(t));
    g.tree = layout_tech_tree(before, m);
    return g;
}

// The ship layout tech `t` unlocks, if it's a hull.
const ShipLayout* HullOf(std::size_t t) {
    for (const ShipLayout& l : all_layouts())
        if (l.tech == t)
            return &l;
    return nullptr;
}

// A small picture of `layout` in the square `min`..`max`: its hull and
// bridge.
void DrawHull(ImDrawList* draw, const ShipLayout& layout, ImVec2 min, ImVec2 max, float alpha) {
    const GridSize bounds = layout_bounds(layout);
    const float w = max.x - min.x, h = max.y - min.y;
    const float cell = std::min(w / static_cast<float>(bounds.w + 2), h / static_cast<float>(bounds.h + 2));
    const ImVec2 origin(min.x + (w - cell * static_cast<float>(bounds.w)) * 0.5f,
                        min.y + (h - cell * static_cast<float>(bounds.h)) * 0.5f);
    const auto box = [&](GridPos at, GridSize sz, ImVec4 color) {
        const ImVec2 a(origin.x + static_cast<float>(at.x) * cell, origin.y + static_cast<float>(at.y) * cell);
        draw->AddRectFilled(a, ImVec2(a.x + static_cast<float>(sz.w) * cell, a.y + static_cast<float>(sz.h) * cell),
                            theme::U32(color, alpha));
    };
    for (const HullRect& r : layout.hull)
        box(r.at, r.size, theme::kTileHull);
    box(layout.bridge, {kBridgeSize, kBridgeSize}, theme::kTileBridge);
    for (const GridPos e : layout.engines)
        box(e, footprint_of(ItemKind::IonThruster), theme::kTileSystem);
}

// The icon for tech `t`: what it unlocks first, or its hull.
void DrawTechIcon(ImDrawList* draw, std::size_t t, ImVec2 min, float size, float alpha) {
    const Tech& tech = all_techs()[t];
    const ImVec2 max(min.x + size, min.y + size);
    theme::DrawFrame(draw, min, max, theme::Frame::Inset, alpha);
    const float in = theme::PixelScale() * 3.0f;
    const ImVec2 a(min.x + in, min.y + in), b(max.x - in, max.y - in);
    if (!tech.unlocks.empty())
        DrawIcon(draw, ItemIcon(tech.unlocks.front()), a, b, alpha);
    else if (const ShipLayout* hull = HullOf(t))
        DrawHull(draw, *hull, a, b, alpha);
}

// The icon for research line `r`.
ItemKind ResearchIcon(Research r) {
    return r == Research::Mining ? ItemKind::AsteroidCollector : ItemKind::FabricatorMk1;
}

// Every tech `t` comes after, however far back.
void AddAncestors(std::size_t t, std::set<std::size_t>& out) {
    for (const std::size_t p : tech_prerequisites(t))
        if (out.insert(p).second)
            AddAncestors(p, out);
}

// The techs that come after `t`.
std::vector<std::size_t> TechsAfter(std::size_t t) {
    std::vector<std::size_t> after;
    for (std::size_t n = 0; n < all_techs().size(); ++n) {
        const std::vector<std::size_t> before = tech_prerequisites(n);
        if (std::find(before.begin(), before.end(), t) != before.end())
            after.push_back(n);
    }
    return after;
}

void Select(std::optional<std::size_t> tech, std::optional<int> research = std::nullopt, int level = 0) {
    FleetUiState& f = g_fleet;
    f.shop_tech = tech;
    f.shop_research = research;
    f.shop_level = level;
}

// A tiny padlock, `h` tall, its top-left at `min`.
void DrawLock(ImDrawList* draw, ImVec2 min, float s, ImU32 color) {
    // 5 x 7 art pixels: a shackle over a body.
    draw->AddRectFilled(ImVec2(min.x + s, min.y), ImVec2(min.x + s * 4.0f, min.y + s), color);
    draw->AddRectFilled(ImVec2(min.x + s, min.y), ImVec2(min.x + s * 2.0f, min.y + s * 3.0f), color);
    draw->AddRectFilled(ImVec2(min.x + s * 3.0f, min.y), ImVec2(min.x + s * 4.0f, min.y + s * 3.0f), color);
    draw->AddRectFilled(ImVec2(min.x, min.y + s * 3.0f), ImVec2(min.x + s * 5.0f, min.y + s * 7.0f), color);
}

// A check mark, its top-left at `min`.
void DrawCheck(ImDrawList* draw, ImVec2 min, float s, ImU32 color) {
    // 7 x 5 art pixels.
    const int cells[][2] = {{0, 2}, {1, 3}, {2, 4}, {3, 3}, {4, 2}, {5, 1}, {6, 0}};
    for (const auto& c : cells)
        draw->AddRectFilled(ImVec2(min.x + s * static_cast<float>(c[0]), min.y + s * static_cast<float>(c[1])),
                            ImVec2(min.x + s * static_cast<float>(c[0] + 1), min.y + s * static_cast<float>(c[1] + 1)),
                            color);
}

// An axis-aligned line from `a` to `b`, `t` thick, solid or dashed, in
// whole pixels.
void DrawRun(ImDrawList* draw, ImVec2 a, ImVec2 b, float t, ImU32 color, bool dashed) {
    const ImVec2 lo(std::floor(std::min(a.x, b.x) - t * 0.5f), std::floor(std::min(a.y, b.y) - t * 0.5f));
    const ImVec2 hi(std::floor(std::max(a.x, b.x) - t * 0.5f) + t, std::floor(std::max(a.y, b.y) - t * 0.5f) + t);
    if (!dashed) {
        draw->AddRectFilled(lo, hi, color);
        return;
    }
    const float dash = t * 3.0f;
    const bool across = hi.x - lo.x > hi.y - lo.y;
    const float len = across ? hi.x - lo.x : hi.y - lo.y;
    for (float d = 0.0f; d < len; d += dash * 2.0f) {
        const float e = std::min(len, d + dash);
        if (across)
            draw->AddRectFilled(ImVec2(lo.x + d, lo.y), ImVec2(lo.x + e, hi.y), color);
        else
            draw->AddRectFilled(ImVec2(lo.x, lo.y + d), ImVec2(hi.x, lo.y + e), color);
    }
}

// How a link is drawn.
enum class LinkLook {
    Locked,    // neither end bought: dim and dashed
    Open,      // from a tech bought, to one not yet
    Owned,     // both ends bought
    Next,      // out of the tech picked: amber, dashed
    Path,      // on the way to the tech picked: amber, thick
};

void DrawLink(ImDrawList* draw, const TechTreeLayout::Edge& e, ImVec2 origin, LinkLook look) {
    const float s = theme::PixelScale();
    ImU32 color = theme::U32(theme::kFrameActive);
    float t = s;
    bool dashed = false;
    switch (look) {
    case LinkLook::Locked: color = theme::U32(theme::kFrameActive); dashed = true; break;
    case LinkLook::Open:   color = theme::U32(theme::kTextDim); break;
    case LinkLook::Owned:  color = theme::U32(theme::kGood, 0.75f); break;
    case LinkLook::Next:   color = theme::U32(theme::kAccent, 0.85f); dashed = true; break;
    case LinkLook::Path:   color = theme::U32(theme::kAccent); t = s * 2.0f; break;
    }
    const float head = s * 3.0f;
    std::vector<ImVec2> pts;
    for (const TreePoint& p : e.points)
        pts.push_back(ImVec2(origin.x + p.x, origin.y + p.y));
    // Stop short of the card for the arrowhead.
    const ImVec2 tip = pts.back();
    pts.back().x -= head;
    for (std::size_t i = 0; i + 1 < pts.size(); ++i)
        DrawRun(draw, pts[i], pts[i + 1], t, color, dashed);
    const float y = std::floor(tip.y - t * 0.5f) + t * 0.5f;
    draw->AddTriangleFilled(ImVec2(tip.x - head, y - head), ImVec2(tip.x, y), ImVec2(tip.x - head, y + head), color);
}

// Tech `t`'s card at `min`; hovered or picked as told.
void DrawTechCard(ImDrawList* draw, const Progress& progress, std::size_t t, ImVec2 min, bool hovered,
                  bool picked, bool on_path) {
    const ShopGeometry& g = Geometry();
    const TechTreeMetrics& m = g.tree.metrics;
    const Tech& tech = all_techs()[t];
    const float s = theme::PixelScale();
    const ImVec2 max(min.x + m.node_w, min.y + m.node_h);
    const bool owned = progress.bought(t);
    const bool for_sale = progress.for_sale(t);
    const bool locked = !owned && !for_sale;
    // Locked ones are grayed out, less so on the way to the one picked.
    const float fade = picked ? 1.0f : locked ? (on_path ? 0.75f : 0.45f) : 1.0f;
    const float text_fade = std::min(1.0f, fade + 0.2f);
    theme::DrawFrame(draw, min, max,
                     picked    ? theme::Frame::CardSelected
                     : hovered ? theme::Frame::CardHover
                               : theme::Frame::Card,
                     fade);
    if (owned)
        draw->AddRectFilled(ImVec2(min.x + s, min.y + s * 2.0f), ImVec2(min.x + s * 3.0f, max.y - s * 2.0f),
                            theme::U32(theme::kGood));
    const ImVec2 icon_min(min.x + g.pad, min.y + g.pad);
    DrawTechIcon(draw, t, icon_min, g.icon, locked ? fade * 0.8f : 1.0f);
    if (tech.unlocks.size() > 1) {
        const std::string more = "+" + std::to_string(tech.unlocks.size() - 1);
        theme::PushMono(theme::kFontSmall);
        const ImVec2 ts = ImGui::CalcTextSize(more.c_str());
        const ImVec2 at(icon_min.x + g.icon - ts.x + s, icon_min.y + g.icon - ts.y + s * 2.0f);
        theme::DrawHaloText(draw, at, theme::U32(theme::kText, fade), theme::U32(theme::kBevelDark, fade),
                            more.c_str());
        theme::PopMono();
    }
    const float tx = icon_min.x + g.icon + ImGui::GetFrameHeight() * 0.4f;
    const float line = ImGui::GetTextLineHeight();
    const float top = min.y + (m.node_h - line * 2.0f) * 0.5f - s;
    draw->AddText(ImVec2(tx, top), theme::U32(locked ? theme::kTextDim : theme::kText, locked ? text_fade : 1.0f),
                  tech.name);
    // Under the name: owned, or the price as it stands.
    const float y2 = top + line + s;
    const std::string cost = std::to_string(tech.cost);
    if (owned) {
        DrawCheck(draw, ImVec2(tx, y2 + (line - s * 5.0f) * 0.5f), s, theme::U32(theme::kGood));
        draw->AddText(ImVec2(tx + s * 10.0f, y2), theme::U32(theme::kGood), "Owned");
    } else if (progress.can_buy(t)) {
        // An amber chip with the price.
        const ImVec2 ts = ImGui::CalcTextSize(cost.c_str());
        const ImVec2 chip_min(tx, y2 - s), chip_max(tx + ts.x + s * 10.0f, y2 + line + s);
        theme::DrawFrame(draw, chip_min, chip_max, theme::Frame::Primary);
        draw->AddText(ImVec2(tx + s * 5.0f, y2), theme::U32(theme::kAccentText), cost.c_str());
        draw->AddText(ImVec2(chip_max.x + s * 3.0f, y2), theme::U32(theme::kTextDim), "to buy");
    } else if (for_sale) {
        theme::DrawPixelIcon(draw, ImVec2(tx - s, y2 + (line - s * 16.0f * 0.5f) * 0.5f), theme::PixelIcon::Coin,
                             s * 0.5f);
        draw->AddText(ImVec2(tx + s * 8.0f, y2), theme::U32(theme::kBad), cost.c_str());
    } else {
        DrawLock(draw, ImVec2(tx, y2 + (line - s * 7.0f) * 0.5f), s, theme::U32(theme::kTextDim, text_fade));
        draw->AddText(ImVec2(tx + s * 8.0f, y2), theme::U32(theme::kTextDim, text_fade), cost.c_str());
    }
}

// What drawing the tree hands back: what was clicked.
struct TreeClick {
    std::optional<std::size_t> tech;
    std::optional<int> research;
    int level = 0;
};

// The research chains' place under the tree: their top, and each row's
// height.
float ResearchTop() {
    const ShopGeometry& g = Geometry();
    return g.tree.height + g.fh * 2.6f;
}

// Research line `r`'s card and its chain of kResearchMaxLevel levels, the
// card's top-left at `min`.
void DrawResearchRow(ImDrawList* draw, const Progress& progress, Research r, ImVec2 min, TreeClick& click) {
    const ShopGeometry& g = Geometry();
    const TechTreeMetrics& m = g.tree.metrics;
    const FleetUiState& f = g_fleet;
    const ResearchLine& line = research_line(r);
    const int ri = static_cast<int>(r);
    const float s = theme::PixelScale();
    const int level = progress.research_level(r);
    const bool open = progress.bought(tech_index(line.after));
    const bool picked_line = f.shop_research == ri;
    // The card.
    ImGui::SetCursorScreenPos(min);
    ImGui::PushID(ri);
    if (ImGui::InvisibleButton("##line", ImVec2(m.node_w, m.node_h))) {
        click.research = ri;
        click.level = std::min(level + 1, kResearchMaxLevel);
    }
    const bool card_hovered = ImGui::IsItemHovered();
    const ImVec2 max(min.x + m.node_w, min.y + m.node_h);
    const float fade = open ? 1.0f : 0.45f;
    theme::DrawFrame(draw, min, max,
                     picked_line    ? theme::Frame::CardSelected
                     : card_hovered ? theme::Frame::CardHover
                                    : theme::Frame::Card,
                     picked_line ? 1.0f : fade);
    const ImVec2 icon_min(min.x + g.pad, min.y + g.pad);
    theme::DrawFrame(draw, icon_min, ImVec2(icon_min.x + g.icon, icon_min.y + g.icon), theme::Frame::Inset, fade);
    const float in = s * 3.0f;
    DrawIcon(draw, ItemIcon(ResearchIcon(r)), ImVec2(icon_min.x + in, icon_min.y + in),
             ImVec2(icon_min.x + g.icon - in, icon_min.y + g.icon - in), open ? 1.0f : 0.4f);
    const float tx = icon_min.x + g.icon + g.fh * 0.4f;
    const float lh = ImGui::GetTextLineHeight();
    const float top = min.y + (m.node_h - lh * 2.0f) * 0.5f - s;
    draw->AddText(ImVec2(tx, top), theme::U32(open ? theme::kText : theme::kTextDim), line.name);
    const std::string sub = open ? "Level " + std::to_string(level) + " / " + std::to_string(kResearchMaxLevel)
                                 : std::string("After ") + line.after;
    if (!open)
        DrawLock(draw, ImVec2(tx, top + lh + s + (lh - s * 7.0f) * 0.5f), s, theme::U32(theme::kTextDim, 0.65f));
    draw->AddText(ImVec2(tx + (open ? 0.0f : s * 8.0f), top + lh + s),
                  theme::U32(level > 0 ? theme::kGood : theme::kTextDim, open ? 1.0f : 0.65f), sub.c_str());

    // The levels, in a chain: bought ones green, the next one amber when
    // it can be bought, the rest dim.
    const float cy = min.y + m.node_h * 0.5f;
    float x = max.x + g.level_gap;
    theme::PushMono(theme::kFontSmall);
    for (int lv = 1; lv <= kResearchMaxLevel; ++lv) {
        const ImVec2 a(x, std::round(cy - g.level * 0.5f)), b(x + g.level, std::round(cy - g.level * 0.5f) + g.level);
        // The link from what's before it.
        const bool done = lv <= level;
        DrawRun(draw, ImVec2(x - g.level_gap, cy), ImVec2(x, cy), s,
                theme::U32(done ? theme::kGood : open && lv == level + 1 ? theme::kTextDim : theme::kFrameActive,
                           done ? 0.75f : 1.0f),
                !open || lv > level + 1);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(lv);
        if (ImGui::InvisibleButton("##level", ImVec2(g.level, g.level))) {
            click.research = ri;
            click.level = lv;
        }
        const bool hovered = ImGui::IsItemHovered();
        if (hovered)
            ImGui::SetTooltip("%s, level %d: %d %s, +%d%% in all", line.name, lv, research_cost(r, lv), kPointsShort,
                              lv * kResearchStepPercent);
        ImGui::PopID();
        const bool next = open && lv == level + 1;
        const bool buyable = next && progress.can_research(r);
        const bool picked = picked_line && f.shop_level == lv;
        theme::Frame frame = theme::Frame::Card;
        if (buyable)
            frame = hovered ? theme::Frame::PrimaryHover : theme::Frame::Primary;
        else if (hovered)
            frame = theme::Frame::CardHover;
        const float alpha = done || next ? 1.0f : 0.45f;
        theme::DrawFrame(draw, a, b, frame, alpha);
        if (done)
            draw->AddRectFilled(ImVec2(a.x + s * 2.0f, a.y + s * 2.0f), ImVec2(b.x - s * 2.0f, b.y - s * 2.0f),
                                theme::U32(theme::kGood, 0.3f));
        const std::string num = std::to_string(lv);
        const ImVec2 ts = ImGui::CalcTextSize(num.c_str());
        const ImU32 col = buyable ? theme::U32(theme::kAccentText)
                          : done  ? theme::U32(theme::kGood)
                          : next  ? theme::U32(theme::kText)
                                  : theme::U32(theme::kTextDim, 0.7f);
        draw->AddText(ImVec2(std::round((a.x + b.x - ts.x) * 0.5f), std::round((a.y + b.y - ts.y) * 0.5f)), col,
                      num.c_str());
        if (picked) {
            // An amber outline, drawn by hand (the selected card frame
            // would cover the number).
            const ImU32 amber = theme::U32(theme::kAccent);
            draw->AddRectFilled(ImVec2(a.x - s, a.y - s), ImVec2(b.x + s, a.y + s), amber);
            draw->AddRectFilled(ImVec2(a.x - s, b.y - s), ImVec2(b.x + s, b.y + s), amber);
            draw->AddRectFilled(ImVec2(a.x - s, a.y - s), ImVec2(a.x + s, b.y + s), amber);
            draw->AddRectFilled(ImVec2(b.x - s, a.y - s), ImVec2(b.x + s, b.y + s), amber);
        }
        x += g.level + g.level_gap;
    }
    theme::PopMono();
    ImGui::PopID();
}

// The tree (and the research chains under it), in a child window that
// scrolls when it doesn't fit.
TreeClick DrawTree(const Progress& progress, ImVec2 size) {
    const ShopGeometry& g = Geometry();
    const TechTreeLayout& tree = g.tree;
    const TechTreeMetrics& m = tree.metrics;
    const FleetUiState& f = g_fleet;
    TreeClick click;
    // Sunk into the page; its frame drawn behind it (a framed child would
    // cover its scrollbars).
    const ImVec2 at = ImGui::GetCursorScreenPos();
    theme::DrawFrame(ImGui::GetWindowDrawList(), at, ImVec2(at.x + size.x, at.y + size.y), theme::Frame::Inset);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::BeginChild("##tech_tree", size, ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleColor();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float s = theme::PixelScale();
    const float header = g.fh * 1.3f;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const ImVec2 origin(start.x, start.y + header);
    const float research_top = ResearchTop();
    const float row_w = m.node_w + static_cast<float>(kResearchMaxLevel) * (g.level + g.level_gap);
    const float total_w = std::max(tree.width, row_w);
    const float total_h = research_top + static_cast<float>(kResearchCount) * (m.node_h + m.node_gap);

    // The tiers: a band behind each column, its number over it.
    theme::PushMono(theme::kFontSmall);
    for (std::size_t c = 0; c < tree.column_x.size(); ++c) {
        const float x = origin.x + tree.column_x[c];
        if (c % 2 == 0)
            draw->AddRectFilled(ImVec2(x - g.fh * 0.3f, start.y), ImVec2(x + m.node_w + g.fh * 0.3f, origin.y + tree.height + g.fh * 0.6f),
                                theme::U32(theme::kFrame, 0.35f));
        const std::string label = "TIER " + std::to_string(c + 1);
        const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        draw->AddText(ImVec2(std::round(x + (m.node_w - ts.x) * 0.5f), start.y + (header - ts.y) * 0.5f - s),
                      theme::U32(theme::kTextDim), label.c_str());
    }
    theme::PopMono();

    // The cards, as buttons first (so what's hovered is known before
    // drawing).
    const std::size_t n = all_techs().size();
    std::vector<bool> hovered(n, false);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    for (std::size_t t = 0; t < n; ++t) {
        const TreePoint p = tree.nodes[t].min;
        ImGui::SetCursorScreenPos(ImVec2(origin.x + p.x, origin.y + p.y));
        ImGui::PushID(static_cast<int>(t));
        if (ImGui::InvisibleButton("##tech", ImVec2(m.node_w, m.node_h)))
            click.tech = t;
        TutorialAnchor({.kind = AnchorId::Kind::ShopTech, .index = static_cast<int>(t)});
        hovered[t] = ImGui::IsItemHovered();
        ImGui::PopID();
    }

    // The links: dim ones first, the way to what's picked on top.
    std::set<std::size_t> path;
    if (f.shop_tech) {
        AddAncestors(*f.shop_tech, path);
        path.insert(*f.shop_tech);
    }
    std::vector<std::pair<LinkLook, const TechTreeLayout::Edge*>> links;
    for (const TechTreeLayout::Edge& e : tree.edges) {
        LinkLook look = LinkLook::Locked;
        if (path.count(e.from) && path.count(e.to))
            look = LinkLook::Path;
        else if (f.shop_tech == e.from)
            look = LinkLook::Next;
        else if (progress.bought(e.from) && progress.bought(e.to))
            look = LinkLook::Owned;
        else if (progress.bought(e.from))
            look = LinkLook::Open;
        links.push_back({look, &e});
    }
    std::stable_sort(links.begin(), links.end(),
                     [](const auto& a, const auto& b) { return static_cast<int>(a.first) < static_cast<int>(b.first); });
    for (const auto& [look, e] : links)
        DrawLink(draw, *e, origin, look);
    for (std::size_t t = 0; t < n; ++t) {
        const TreePoint p = tree.nodes[t].min;
        DrawTechCard(draw, progress, t, ImVec2(origin.x + p.x, origin.y + p.y), hovered[t], f.shop_tech == t,
                     path.count(t) > 0);
    }

    // Under the tree, apart from the tiers: the research lines.
    const float rule_y = origin.y + research_top - g.fh * 1.6f;
    theme::PushMono(theme::kFontSmall);
    const char* title = "RESEARCH";
    const ImVec2 tts = ImGui::CalcTextSize(title);
    draw->AddRectFilled(ImVec2(origin.x, rule_y - s), ImVec2(origin.x + s * 2.0f, rule_y + s), theme::U32(theme::kAccent));
    draw->AddText(ImVec2(origin.x + s * 5.0f, rule_y - tts.y * 0.5f), theme::U32(theme::kText), title);
    theme::PopMono();
    const char* blurb = "Bought level by level, each better than the last";
    const ImVec2 bts = ImGui::CalcTextSize(blurb);
    const float bx = origin.x + s * 5.0f + tts.x + g.fh * 0.6f;
    draw->AddText(ImVec2(bx, rule_y - bts.y * 0.5f), theme::U32(theme::kTextDim), blurb);
    for (float x = bx + bts.x + g.fh * 0.5f; x < origin.x + total_w; x += s * 4.0f)
        draw->AddRectFilled(ImVec2(std::floor(x), rule_y), ImVec2(std::floor(x) + s * 3.0f, rule_y + s),
                            theme::U32(theme::kFrameHover));
    for (int r = 0; r < kResearchCount; ++r)
        DrawResearchRow(draw, progress, static_cast<Research>(r),
                        ImVec2(origin.x, origin.y + research_top + static_cast<float>(r) * (m.node_h + m.node_gap)),
                        click);
    ImGui::PopItemFlag();

    // The extent to scroll over.
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy(ImVec2(total_w, header + total_h));
    // Dragging the background scrolls, as on the star map.
    static bool panning = false;
    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
        panning = true;
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        panning = false;
    if (panning) {
        const ImVec2 d = ImGui::GetIO().MouseDelta;
        ImGui::SetScrollX(ImGui::GetScrollX() - d.x);
        ImGui::SetScrollY(ImGui::GetScrollY() - d.y);
    }
    ImGui::EndChild();
    return click;
}

// A tech in a list in the details: its state, then its name as a link that
// picks it.
void TechLine(const Progress& progress, std::size_t t, const std::string& note = "") {
    const float s = theme::PixelScale();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float lh = ImGui::GetTextLineHeight();
    const float mark = s * 9.0f;
    ImGui::Dummy(ImVec2(mark, lh));
    if (progress.bought(t))
        DrawCheck(draw, ImVec2(at.x, at.y + (lh - s * 5.0f) * 0.5f), s, theme::U32(theme::kGood));
    else if (!progress.for_sale(t))
        DrawLock(draw, ImVec2(at.x + s, at.y + (lh - s * 7.0f) * 0.5f), s, theme::U32(theme::kTextDim));
    else
        draw->AddRectFilled(ImVec2(at.x + s, at.y + lh * 0.5f - s * 2.0f), ImVec2(at.x + s * 5.0f, at.y + lh * 0.5f + s * 2.0f),
                            theme::U32(progress.can_buy(t) ? theme::kAccent : theme::kTextDim));
    ImGui::SameLine();
    ImGui::PushID(static_cast<int>(t));
    if (ImGui::TextLink(all_techs()[t].name))
        Select(t);
    ImGui::PopID();
    ImGui::SameLine();
    if (progress.bought(t))
        ImGui::TextColored(theme::kTextDim, "owned");
    else
        ImGui::TextColored(theme::kTextDim, "%d %s", all_techs()[t].cost, kPointsShort);
    if (!note.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(theme::kTextDim, "%s", note.c_str());
    }
}

// The big Buy button, full width, and what to say under it.
bool BuyButton(const char* label, bool can) {
    const ImVec2 size(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.6f);
    ImGui::BeginDisabled(!can);
    const bool pressed = can ? theme::PrimaryButton(label, size) : theme::Button(label, size);
    ImGui::EndDisabled();
    return pressed;
}

void DrawTechDetails(Progress& progress, std::size_t t) {
    const Tech& tech = all_techs()[t];
    const float fh = ImGui::GetFrameHeight();
    // The header: its icon, its name, where it stands.
    const ImVec2 icon_min = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(fh * 3.0f, fh * 3.0f));
    DrawTechIcon(ImGui::GetWindowDrawList(), t, icon_min, fh * 3.0f, 1.0f);
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::PushFont(nullptr, theme::kFontTitle);
    ImGui::TextUnformatted(tech.name);
    ImGui::PopFont();
    ImGui::TextColored(theme::kTextDim, "Tier %d tech", tech_tier(t));
    if (progress.bought(t))
        ImGui::TextColored(theme::kGood, "Owned");
    else if (progress.can_buy(t))
        ImGui::TextColored(theme::kAccent, "For sale");
    else if (progress.for_sale(t))
        ImGui::TextColored(theme::kWarnText, "For sale: not enough %s", kPointsName);
    else
        ImGui::TextColored(theme::kTextDim, "Locked");
    ImGui::EndGroup();
    ImGui::Spacing();
    ImGui::TextWrapped("%s.", tech.blurb);
    ImGui::Spacing();

    // Buying it.
    const std::string cost = std::to_string(tech.cost) + " " + kPointsShort;
    if (progress.bought(t)) {
        BuyButton("Owned", false);
    } else if (progress.for_sale(t)) {
        const std::string label = "Buy for " + cost + "##buy";
        if (BuyButton(label.c_str(), progress.can_buy(t))) {
            progress.buy(t);
            PlayUi(audio::Sound::UiConfirm);
        }
        TutorialAnchor({.kind = AnchorId::Kind::ShopBuy, .index = static_cast<int>(t)});
        if (progress.can_buy(t)) {
            theme::KeyCap("Enter");
            ImGui::SameLine();
            ImGui::TextColored(theme::kTextDim, "buys it too: %d %s left after", progress.points() - tech.cost,
                               kPointsShort);
        } else {
            ImGui::TextColored(theme::kWarnText, "%d more %s needed (you have %d)", tech.cost - progress.points(),
                               kPointsName, progress.points());
        }
    } else {
        const std::string label = "Locked: " + cost + "##buy";
        BuyButton(label.c_str(), false);
        std::set<std::size_t> before;
        AddAncestors(t, before);
        int missing = 0, total = tech.cost;
        for (const std::size_t p : before)
            if (!progress.bought(p)) {
                ++missing;
                total += all_techs()[p].cost;
            }
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kWarnText);
        ImGui::TextWrapped("%d %s to buy before it, the way to it in amber in the tree: %d %s in all, this one included",
                           missing, missing == 1 ? "tech" : "techs", total, kPointsShort);
        ImGui::PopStyleColor();
    }

    // What it unlocks.
    if (!tech.unlocks.empty()) {
        theme::SubHeading("Unlocks");
        const float icon = fh * 1.4f;
        for (const ItemKind kind : tech.unlocks) {
            ImGui::PushID(static_cast<int>(kind));
            if (IconButton("##item", ItemIcon(kind), icon, false))
                OpenEncyclopedia(kind);
            ImGui::SetItemTooltip("Look up %s in the encyclopedia", item_name(kind));
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextUnformatted(item_name(kind));
            if (const Recipe* recipe = recipe_for(kind)) {
                std::string from;
                for (const ItemStack& in : recipe->inputs)
                    from += (from.empty() ? "" : ", ") + std::to_string(in.count) + " " + item_name(in.kind);
                ImGui::TextColored(theme::kTextDim, "From %s", from.c_str());
            }
            ImGui::EndGroup();
            ImGui::PopID();
        }
    }
    if (const ShipLayout* hull = HullOf(t)) {
        theme::SubHeading("Unlocks a hull");
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float pic = fh * 3.5f;
        ImGui::Dummy(ImVec2(pic, pic));
        ImDrawList* draw = ImGui::GetWindowDrawList();
        theme::DrawFrame(draw, at, ImVec2(at.x + pic, at.y + pic), theme::Frame::Inset);
        DrawHull(draw, *hull, at, ImVec2(at.x + pic, at.y + pic), 1.0f);
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::TextUnformatted(hull->name);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(theme::kTextDim, "%s", hull->description);
        std::string cost_line;
        for (const ItemStack& c : hull->cost)
            cost_line += (cost_line.empty() ? "" : ", ") + std::to_string(c.count) + " " + item_name(c.kind);
        ImGui::TextColored(theme::kTextDim, "To build one: %s", cost_line.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
    }
    for (int r = 0; r < kResearchCount; ++r)
        if (tech_index(research_line(static_cast<Research>(r)).after) == t) {
            theme::SubHeading("Opens research");
            ImGui::PushID(1000 + r);
            if (ImGui::TextLink(research_line(static_cast<Research>(r)).name))
                Select(std::nullopt, r, progress.research_level(static_cast<Research>(r)) + 1);
            ImGui::PopID();
            ImGui::SameLine();
            ImGui::TextColored(theme::kTextDim, "%d levels", kResearchMaxLevel);
        }

    // Where it stands in the tree.
    theme::SubHeading("Needs");
    const std::vector<std::size_t> before = tech_prerequisites(t);
    if (before.empty())
        ImGui::TextColored(theme::kTextDim, "Nothing: for sale from the start");
    for (const std::size_t p : before)
        TechLine(progress, p);
    const std::vector<std::size_t> after = TechsAfter(t);
    if (!after.empty()) {
        theme::SubHeading("Leads to");
        for (const std::size_t n : after) {
            std::string also;
            for (const std::size_t p : tech_prerequisites(n))
                if (p != t && !progress.bought(p))
                    also += (also.empty() ? "also needs " : ", ") + std::string(all_techs()[p].name);
            TechLine(progress, n, also);
        }
    }

    // The deliveries waiting on it: a reason to pick it.
    const std::vector<std::size_t> opens = progress.deliveries_opened_by(t);
    if (!opens.empty() && !progress.bought(t)) {
        theme::SubHeading("Deliveries waiting on it");
        for (const std::size_t d : opens) {
            ImGui::TextUnformatted(progress.delivery(d).name.c_str());
            ImGui::SameLine();
            ImGui::TextColored(theme::kGood, "+%d %s", progress.delivery(d).points, kPointsShort);
        }
    }
    ImGui::Spacing();
    if (theme::SmallButton("Look it up in the encyclopedia"))
        OpenEncyclopediaTech(t);
}

void DrawResearchDetails(Progress& progress, Research r, int picked_level) {
    const ResearchLine& line = research_line(r);
    const float fh = ImGui::GetFrameHeight();
    const int level = progress.research_level(r);
    const bool open = progress.bought(tech_index(line.after));
    IconTile(ItemIcon(ResearchIcon(r)), fh * 3.0f);
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::PushFont(nullptr, theme::kFontTitle);
    ImGui::TextUnformatted(line.name);
    ImGui::PopFont();
    ImGui::TextColored(theme::kTextDim, "Research: level %d of %d", level, kResearchMaxLevel);
    if (!open)
        ImGui::TextColored(theme::kTextDim, "Locked");
    else if (level > 0)
        ImGui::TextColored(theme::kGood, "+%d%% now", progress.research_bonus(r));
    else
        ImGui::TextColored(theme::kAccent, "Open");
    ImGui::EndGroup();
    ImGui::Spacing();
    ImGui::TextWrapped("%s: +%d%% a level, %d levels in all.", line.blurb, kResearchStepPercent, kResearchMaxLevel);
    ImGui::Spacing();
    if (level >= kResearchMaxLevel) {
        BuyButton("Every level bought", false);
    } else if (!open) {
        const std::string label = "Level 1: " + std::to_string(research_cost(r, 1)) + " " + kPointsShort + "##buy";
        BuyButton(label.c_str(), false);
        ImGui::TextColored(theme::kWarnText, "Opens with the tech");
        ImGui::SameLine();
        if (ImGui::TextLink(line.after))
            Select(tech_index(line.after));
    } else {
        const int cost = progress.next_research_cost(r);
        const std::string label = "Buy level " + std::to_string(level + 1) + " for " + std::to_string(cost) + " " +
                                  kPointsShort + "##buy";
        if (BuyButton(label.c_str(), progress.can_research(r))) {
            progress.research(r);
            Select(std::nullopt, static_cast<int>(r), std::min(level + 2, kResearchMaxLevel));
            PlayUi(audio::Sound::UiConfirm);
        }
        if (progress.can_research(r)) {
            theme::KeyCap("Enter");
            ImGui::SameLine();
            ImGui::TextColored(theme::kTextDim, "buys it too: %d %s left after", progress.points() - cost,
                               kPointsShort);
        } else {
            ImGui::TextColored(theme::kWarnText, "%d more %s needed (you have %d)", cost - progress.points(),
                               kPointsName, progress.points());
        }
    }
    // The level picked in the chain, if it's one still to come.
    if (picked_level > level + 1 && picked_level <= kResearchMaxLevel) {
        theme::SubHeading(("Level " + std::to_string(picked_level)).c_str());
        int total = 0;
        for (int lv = level + 1; lv <= picked_level; ++lv)
            total += research_cost(r, lv);
        ImGui::TextWrapped("Costs %d %s, after the %d levels before it: %d %s in all, for +%d%%.",
                           research_cost(r, picked_level), kPointsShort, picked_level - level - 1, total,
                           kPointsShort, picked_level * kResearchStepPercent);
    }
    theme::SubHeading("Levels");
    // Every level's price, two to a row, the bought ones green.
    if (ImGui::BeginTable("##levels", 4, ImGuiTableFlags_SizingFixedFit)) {
        for (int c = 0; c < 4; ++c)
            ImGui::TableSetupColumn(c % 2 == 0 ? "##level" : "##cost", ImGuiTableColumnFlags_WidthFixed,
                                    fh * (c % 2 == 0 ? 1.2f : 5.0f));
        for (int lv = 1; lv <= kResearchMaxLevel; ++lv) {
            ImGui::TableNextColumn();
            ImGui::TextColored(lv <= level ? theme::kGood : theme::kTextDim, "%d", lv);
            ImGui::TableNextColumn();
            ImGui::TextColored(lv <= level ? theme::kGood : lv == level + 1 && open ? theme::kText : theme::kTextDim,
                               "%d %s", research_cost(r, lv), kPointsShort);
        }
        ImGui::EndTable();
    }
}

void DrawNothingPicked(const Progress& progress) {
    ImGui::PushFont(nullptr, theme::kFontTitle);
    ImGui::TextUnformatted("The tech tree");
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::TextWrapped("Click a tech to see what it unlocks and buy it. Each comes after the ones with arrows into "
                       "it; the grayed out ones wait on those.");
    ImGui::Spacing();
    ImGui::TextWrapped("Deliveries earn %s.", kPointsName);
    theme::SubHeading("For sale now");
    bool any = false;
    for (std::size_t t = 0; t < all_techs().size(); ++t)
        if (progress.for_sale(t)) {
            TechLine(progress, t);
            any = true;
        }
    if (!any)
        ImGui::TextColored(theme::kTextDim, "Nothing: every tech is owned");
}

// A key and what it does, on the hint line.
void Hint(const char* key, const char* does) {
    theme::KeyCap(key);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
    ImGui::TextColored(theme::kTextDim, "%s", does);
    ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);
}

// Buys what's picked, if it can: the tech, or the research line's next
// level.
void BuyPicked(Progress& progress) {
    const FleetUiState& f = g_fleet;
    if (f.shop_tech && progress.can_buy(*f.shop_tech)) {
        progress.buy(*f.shop_tech);
        PlayUi(audio::Sound::UiConfirm);
    } else if (f.shop_research) {
        const auto r = static_cast<Research>(*f.shop_research);
        if (progress.can_research(r)) {
            progress.research(r);
            Select(std::nullopt, *f.shop_research, std::min(progress.research_level(r) + 1, kResearchMaxLevel));
            PlayUi(audio::Sound::UiConfirm);
        }
    }
}

}  // namespace

void OpenShop(std::optional<std::size_t> tech) {
    if (!g_fleet.show_shop)
        PlayUi(audio::Sound::UiPanelOpen);
    g_fleet.show_shop = true;
    if (tech)
        Select(tech);
}

void CloseShop() {
    if (g_fleet.show_shop)
        PlayUi(audio::Sound::UiPanelClose);
    g_fleet.show_shop = false;
}

void DrawShopScreen(World& world) {
    Progress& progress = world.get_fleet().get_progress();
    const float fh = ImGui::GetFrameHeight();
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);

    // The bar across the top: what it is, what there is to spend, the
    // encyclopedia, and the way back.
    const ImVec2 top = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    {
        // The title: the Shop's coin, and its name in the pixel font.
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float icon = 16.0f * theme::IconScale();
        ImGui::Dummy(ImVec2(icon, fh));
        theme::DrawPixelIcon(ImGui::GetWindowDrawList(), ImVec2(at.x, std::floor(at.y + (fh - icon) * 0.5f)),
                             theme::PixelIcon::Shop, theme::IconScale());
        ImGui::SameLine();
        theme::PushMono(theme::kFontTitle);
        const ImVec2 ts = ImGui::CalcTextSize("SHOP");
        const ImVec2 text_at(ImGui::GetCursorScreenPos().x, std::floor(at.y + (fh - ts.y) * 0.5f));
        ImGui::Dummy(ImVec2(ts.x, fh));
        ImGui::GetWindowDrawList()->AddText(text_at, theme::U32(theme::kText), "SHOP");
        theme::PopMono();
    }
    ImGui::SameLine(0.0f, style.ItemSpacing.x * 3.0f);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(theme::kAccent, "%d %s to spend", progress.points(), kPointsName);
    ImGui::SameLine(0.0f, style.ItemSpacing.x * 3.0f);
    ImGui::TextColored(theme::kTextDim, "Deliveries earn %s. The game is paused while you shop.", kPointsName);
    const char* back = "Back to the ship";
    const char* book = "Encyclopedia";
    const float back_w = ImGui::CalcTextSize(back).x + style.FramePadding.x * 2.0f;
    const float book_w = ImGui::CalcTextSize(book).x + style.FramePadding.x * 2.0f + 16.0f * theme::IconScale() +
                         style.ItemInnerSpacing.x;
    const float right = top.x + width;
    ImGui::SameLine();
    ImGui::SetCursorScreenPos(ImVec2(right - back_w - book_w - style.ItemSpacing.x, top.y));
    if (theme::IconButton(theme::PixelIcon::Encyclopedia, book, ImVec2(0.0f, 0.0f),
                          g_encyclopedia.shown ? theme::ButtonKind::Selected : theme::ButtonKind::Normal)) {
        if (g_fleet.shop_tech && !g_encyclopedia.shown)
            OpenEncyclopediaTech(*g_fleet.shop_tech);
        else
            ToggleEncyclopedia();
    }
    ImGui::SetItemTooltip("Look up any item, building, tech or ship (%s)", KeyName(Action::Encyclopedia));
    ImGui::SameLine();
    if (theme::Button(back))
        CloseShop();
    ImGui::SetItemTooltip("Close the Shop (%s)", KeyName(Action::Pause));
    ImGui::SetCursorScreenPos(ImVec2(top.x, top.y + fh + style.ItemSpacing.y));

    // The tree, and the details beside it, over the hint line.
    const ImVec2 body = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float panel_w = std::round(fh * 16.0f);
    const float gap = style.WindowPadding.x;
    const float body_h = std::max(fh * 4.0f, avail.y - fh - style.ItemSpacing.y);
    const TreeClick click = DrawTree(progress, ImVec2(std::max(fh * 8.0f, avail.x - panel_w - gap), body_h));
    if (click.tech) {
        Select(click.tech);
        PlayUi(audio::Sound::UiClick);
    } else if (click.research) {
        Select(std::nullopt, click.research, click.level);
        PlayUi(audio::Sound::UiClick);
    }
    ImGui::SetCursorScreenPos(ImVec2(body.x + avail.x - panel_w, body.y));
    theme::BeginFramedChild("##shop_details", ImVec2(panel_w, body_h), ImGuiChildFlags_AlwaysUseWindowPadding,
                            ImGuiWindowFlags_NoNav);
    ImGui::PushTextWrapPos(0.0f);
    const FleetUiState& f = g_fleet;
    if (f.shop_tech)
        DrawTechDetails(progress, *f.shop_tech);
    else if (f.shop_research)
        DrawResearchDetails(progress, static_cast<Research>(*f.shop_research), f.shop_level);
    else
        DrawNothingPicked(progress);
    ImGui::PopTextWrapPos();
    theme::EndFramedChild();

    // The keys.
    ImGui::SetCursorScreenPos(ImVec2(body.x, body.y + body_h + style.ItemSpacing.y));
    ImGui::BeginChild("##shop_hints", ImVec2(avail.x, fh), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
    ImGui::SetCursorPosY((fh - ImGui::GetTextLineHeight()) * 0.5f);
    Hint("LMB", "pick a tech or a level");
    Hint("Enter", "buy it");
    Hint("Drag", "scroll");
    Hint("Wheel", "scroll");
    Hint("Shift+Wheel", "scroll across");
    Hint(KeyName(Action::Encyclopedia), "look it up");
    Hint(KeyName(Action::Pause), "back to the ship");
    ImGui::EndChild();
    ImGui::PopItemFlag();

    // Enter buys what's picked; the encyclopedia key looks it up.
    if (ShortcutPressed(ImGuiKey_Enter) || ShortcutPressed(ImGuiKey_KeypadEnter))
        BuyPicked(progress);
    if (ActionPressed(Action::Encyclopedia)) {
        if (g_fleet.shop_tech && !g_encyclopedia.shown)
            OpenEncyclopediaTech(*g_fleet.shop_tech);
        else
            ToggleEncyclopedia();
    }
}

}  // namespace ui

bool ShopShowing() {
    return ui::g_fleet.show_shop;
}
