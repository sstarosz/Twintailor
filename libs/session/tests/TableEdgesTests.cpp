// Unit tests of TableEdges.cpp: where the edges lie on the table, and which a
// click or a box takes.

#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Operations.h"
#include "twintailor/session/TableEdges.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// Two panels 20 wide and 10 high: the first one at the table's origin, the second at x = 40.
struct Two {
    Document doc;
    PanelId a, b;
    OpRef<Rect> first, second;
    Two() {
        a = doc.add(Panel{.name = "a"});
        first = doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
        b = doc.add(Panel{.name = "b", .at = {40, 0}});
        second = doc.add(b, Rect{.width = 20_cm, .height = 10_cm});
    }
    std::vector<TableEdge> edges() const { return tableEdges(doc, evaluate(doc)); }
};

} // namespace

TEST_CASE("every edge of every panel lies on the table where its panel is, named with its panel")
{
    Two two;
    const std::vector<TableEdge> edges = two.edges();
    REQUIRE(edges.size() == 8);
    const auto right = std::ranges::find(edges, PanelEdge{two.b, two.second.right()}, &TableEdge::side);
    REQUIRE((right != edges.end() && right->along.size() >= 2));
    for (const Vec2& point : right->along) EXPECT_NEAR(point.x, 60.0, 1e-9);

    two.doc.turn(two.b, 90.0);
    const std::vector<TableEdge> after = two.edges();
    const auto up = std::ranges::find(after, PanelEdge{two.b, two.second.right()}, &TableEdge::side);
    REQUIRE(up != after.end());
    for (const Vec2& point : up->along) EXPECT_NEAR(point.y, 20.0, 1e-9);
}

TEST_CASE("the closing slit of a whole ring is not an edge to take")
{
    Document doc;
    const PanelId ring = doc.add(Panel{.name = "ring"});
    doc.add(ring, RingSector{.innerLength = 60_cm, .sweep = 360_deg, .depth = 20_cm});
    const Result shapes = evaluate(doc);
    const auto slits = std::ranges::count_if(shapes[ring].edges, [](const Edge& edge) { return edge.seam; });
    REQUIRE(slits > 0);
    EXPECT(tableEdges(doc, shapes).size() == shapes[ring].edges.size() - static_cast<std::size_t>(slits), "only the edges of the cloth");
}

TEST_CASE("a click takes the nearest edge within reach")
{
    const Two two;
    const std::vector<TableEdge> edges = two.edges();
    EXPECT((edgeAt(edges, {20.4, 5.0}, 1.0) == PanelEdge{two.a, two.first.right()}), "beside an edge, from outside");
    EXPECT((edgeAt(edges, {39.5, 5.0}, 1.0) == PanelEdge{two.b, two.second.left()}), "of whichever panel");
    EXPECT((edgeAt(edges, {19.8, 9.5}, 1.0) == PanelEdge{two.a, two.first.right()}), "near a corner, the nearer of its two edges");
    EXPECT((!edgeAt(edges, {10.0, 5.0}, 1.0)), "inside a panel, away from its edges, nothing");
    EXPECT((!edgeAt(edges, {-3.0, 5.0}, 1.0)), "farther than the reach, nothing");
}

// #278
TEST_CASE("a box takes the edges it holds or crosses")
{
    const Two two;
    const std::vector<TableEdge> edges = two.edges();
    EXPECT((edgesIn(edges, {19, 4}, {21, 6}) == std::vector<PanelEdge>{{two.a, two.first.right()}}), "across the middle of an edge, that edge");
    const std::vector<PanelEdge> side = edgesIn(edges, {19, -1}, {21, 11});
    EXPECT((side.size() == 3 && std::ranges::contains(side, PanelEdge{two.a, two.first.top()})), "around a side, also the two edges that reach into the box");
    EXPECT(edgesIn(edges, {45, 11}, {-1, -1}).size() == 7, "all of the first panel and three of the second, from any two corners");
    EXPECT(edgesIn(edges, {2, 2}, {18, 8}).empty(), "inside a panel, away from its edges, nothing");
}
