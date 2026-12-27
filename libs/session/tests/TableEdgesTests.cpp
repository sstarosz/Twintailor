#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Operations.h"
#include "twintailor/session/Samples.h"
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

}  // namespace

TEST_CASE("every edge of every panel lies on the table where its panel is, named with its panel") {
    Two two;
    const std::vector<TableEdge> edges = two.edges();
    REQUIRE(edges.size() == 8);
    const auto right = std::ranges::find(edges, PanelEdge{two.b, two.second.right()}, &TableEdge::side);
    REQUIRE((right != edges.end() && right->along.size() >= 2));
    for (const Vec2& point : right->along) {
        EXPECT_NEAR(point.x, 60.0, 1e-9);
    }

    two.doc.turn(two.b, 90.0);
    const std::vector<TableEdge> after = two.edges();
    const auto up = std::ranges::find(after, PanelEdge{two.b, two.second.right()}, &TableEdge::side);
    REQUIRE(up != after.end());
    for (const Vec2& point : up->along) {
        EXPECT_NEAR(point.y, 20.0, 1e-9);
    }
}

TEST_CASE("the closing slit of a whole ring is not an edge to take") {
    Document doc;
    const PanelId ring = doc.add(Panel{.name = "ring"});
    doc.add(ring, RingSector{.innerLength = 60_cm, .sweep = 360_deg, .depth = 20_cm});
    const Result shapes = evaluate(doc);
    const auto slits = std::ranges::count_if(shapes[ring].edges, [](const Edge& edge) { return edge.seam; });
    REQUIRE(slits > 0);
    EXPECT(tableEdges(doc, shapes).size() == shapes[ring].edges.size() - static_cast<std::size_t>(slits), "only the edges of the cloth");
}

TEST_CASE("a click takes the nearest edge within reach") {
    const Two two;
    const std::vector<TableEdge> edges = two.edges();
    EXPECT((edgeAt(edges, {20.4, 5.0}, 1.0) == PanelEdge{two.a, two.first.right()}), "beside an edge, from outside");
    EXPECT((edgeAt(edges, {39.5, 5.0}, 1.0) == PanelEdge{two.b, two.second.left()}), "of whichever panel");
    EXPECT((edgeAt(edges, {19.8, 9.5}, 1.0) == PanelEdge{two.a, two.first.right()}), "near a corner, the nearer of its two edges");
    EXPECT((!edgeAt(edges, {10.0, 5.0}, 1.0)), "inside a panel, away from its edges, nothing");
    EXPECT((!edgeAt(edges, {-3.0, 5.0}, 1.0)), "farther than the reach, nothing");
}

// #278
TEST_CASE("a box takes the edges it holds or crosses") {
    const Two two;
    const std::vector<TableEdge> edges = two.edges();
    EXPECT((edgesIn(edges, {19, 4}, {21, 6}) == std::vector<PanelEdge>{{two.a, two.first.right()}}),
           "across the middle of an edge, that edge");
    const std::vector<PanelEdge> side = edgesIn(edges, {19, -1}, {21, 11});
    EXPECT((side.size() == 3 && std::ranges::contains(side, PanelEdge{two.a, two.first.top()})),
           "around a side, also the two edges that reach into the box");
    EXPECT(edgesIn(edges, {45, 11}, {-1, -1}).size() == 7, "all of the first panel and three of the second, from any two corners");
    EXPECT(edgesIn(edges, {2, 2}, {18, 8}).empty(), "inside a panel, away from its edges, nothing");
}

TEST_CASE(
    "every line inside a panel lies on the table where its panel is, a pleat's two folds too; a click takes the nearest, a box those it reaches") {
    Two two;
    const OpRef<LineBetween> across = two.doc.add(
        two.b,
        LineBetween{.from = two.second.bottomLeft(), .fromOffset = {0_cm, 5_cm}, .to = two.second.bottomLeft(), .toOffset = {20_cm, 5_cm}});
    const OpRef<Pleats> pleats = two.doc.add(two.a, Pleats{.edge = two.first.top(), .count = 2, .depth = 1_cm});
    const std::vector<TableLine> lines = tableLines(two.doc, evaluate(two.doc));
    EXPECT(lines.size() == 5, "the line, and the two folds of each of the two pleats");
    const auto line = std::ranges::find(lines, PanelLine{two.b, across.line()}, &TableLine::line);
    REQUIRE((line != lines.end() && line->along.size() >= 2));
    EXPECT((length(line->along.front() - Vec2{40, 5}) < 1e-9 && length(line->along.back() - Vec2{60, 5}) < 1e-9),
           "the line across the second panel, where that panel is");
    const auto fold = std::ranges::find(lines, PanelLine{two.a, pleats.fold(1)}, &TableLine::line);
    REQUIRE((fold != lines.end() && fold->along.size() >= 2));
    const Vec2 onFold = (fold->along.front() + fold->along.back()) * 0.5;

    EXPECT((lineAt(lines, {50, 5.4}, 1.0) == PanelLine{two.b, across.line()}), "a click beside the line takes it");
    EXPECT((lineAt(lines, onFold, 0.4) == PanelLine{two.a, pleats.fold(1)}), "one on a pleat's fold takes that fold");
    EXPECT((!lineAt(lines, {50, 8}, 1.0)), "away from every line, nothing");
    EXPECT((linesIn(lines, {45, 0}, {46, 10}) == std::vector<PanelLine>{{two.b, across.line()}}), "a box across the line takes it");
    EXPECT(linesIn(lines, {45, 6}, {55, 9}).empty(), "a box beside it, nothing");
}

TEST_CASE(
    "a layer pointed at lights what it does on the table: the corner an Adjust point moves, the edge a Curve bends, a mirror's other half") {
    Two two;
    const OpId moved = two.doc.add(two.a, AdjustPoint{.corner = two.first.topRight(), .dx = 2_cm, .dy = 0_cm}).id;
    const OpId bent = two.doc.add(two.a, Curve{.edge = two.first.bottom(), .bulge = 3_cm}).id;
    const OpId mirror = two.doc.add(two.b, Mirror{.across = two.second.right()}).id;
    const OpId scaled = two.doc.add(two.a, Scale{.x = 1.1, .y = 1.0}).id;
    const Result shapes = evaluate(two.doc);

    const LitByLayer corner = litBy(two.doc, shapes, moved);
    EXPECT((corner.edges.empty() && corner.lines.empty() && corner.corners.size() == 1 &&
            corner.corners.front().corner == two.first.topRight()),
           "an Adjust point lights its corner and nothing else");

    const LitByLayer edge = litBy(two.doc, shapes, bent);
    EXPECT((edge.corners.empty() && edge.edges.size() == 1 && edge.edges.front().side == PanelEdge{two.a, two.first.bottom()}),
           "a Curve lights its edge");

    const LitByLayer half = litBy(two.doc, shapes, mirror);
    EXPECT((!half.edges.empty() && std::ranges::all_of(half.edges, [&](const TableEdge& e) { return e.side.panel == two.b; })),
           "a mirror lights edges of its own panel only");
    EXPECT((std::ranges::any_of(half.edges, [&](const TableEdge& e) { return std::ranges::contains(e.side.edge.via, mirror); })),
           "among them its other half");

    EXPECT((litBy(two.doc, shapes, scaled).edges.size() == 4), "Scale names nothing: the whole panel is lit");
    EXPECT((litBy(two.doc, shapes, OpId{999}).edges.empty()), "an unknown layer lights nothing");
}

TEST_CASE("an Add point lights only its corner, not the two pieces of the edge it splits") {
    Two two;
    const OpRef<AddPoint> point = two.doc.add(two.a, AddPoint{.at = {two.first.top(), 0.5}});
    const LitByLayer lit = litBy(two.doc, evaluate(two.doc), point.id);
    EXPECT((lit.edges.empty() && lit.corners.size() == 1 && lit.corners.front().corner == point.corner()), "its corner alone");
}

TEST_CASE(
    "in every sample a curve of a piece of an edge lights that piece and its mirror image only, not the rest of the edge it was split from") {
    for (const Sample& sample : samples()) {
        const Document doc = sample.build();
        const Result shapes = evaluate(doc);
        for (const PanelId panel : doc.panels()) {
            for (const OpId op : doc.operations(panel)) {
                const auto* curve = std::get_if<Bezier>(&doc.get(op));
                if (!curve) {
                    continue;
                }
                const LitByLayer lit = litBy(doc, shapes, op);
                EXPECT((!lit.edges.empty() && lit.edges.size() <= 2), std::string(sample.name) + ": one piece, and its mirror image");
                for (const TableEdge& edge : lit.edges) {
                    EXPECT((edge.side.edge.op == curve->edge.op && edge.side.edge.role == curve->edge.role &&
                            std::ranges::equal(
                                curve->edge.via,
                                std::span(edge.side.edge.via).first(std::min(curve->edge.via.size(), edge.side.edge.via.size())))),
                           std::string(sample.name) + ": the piece the curve names");
                }
            }
        }
    }
}
