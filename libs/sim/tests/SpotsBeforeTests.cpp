#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

#include "Expect.h"
#include "Lines.h"
#include "SpotsBefore.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;

namespace {

struct Sheet {
    Document doc;
    PanelId panel = doc.add(Panel{.name = "sheet"});
    OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});

    PanelMesh mesh() const { return meshOf(doc, evaluate(doc)).panels[0]; }
};

std::vector<bool> sewnAlong(const PanelMesh& mesh, const std::vector<EdgeRef>& edges) {
    std::vector<bool> sewn(mesh.points.size());
    for (const EdgeRef& edge : edges)
        for (const uint32_t i : mesh.along(edge)->points) sewn[i] = true;
    return sewn;
}

} // namespace

TEST_CASE("a panel that is made wider keeps its sewn sides where they were, and all of it shares the new width")
{
    Sheet sheet;
    const PanelMesh was = sheet.mesh();
    sheet.doc.set(sheet.rect, &Rect::width, 60_cm);
    const PanelMesh now = sheet.mesh();
    const std::vector<Vec2> spots = spotsBefore(now, sewnAlong(now, {sheet.rect.left(), sheet.rect.right()}), was);
    const Vec2 shift = was.anchor - now.anchor;
    double off = 0.0;
    for (std::size_t i = 0; i < spots.size(); ++i) {
        const Vec2 own = now.points[i] + shift;
        off = std::max(off, length(spots[i] - Vec2{was.anchor.x + (own.x - was.anchor.x) * 40.0 / 60.0, own.y}));
    }
    EXPECT((off < 0.01), "each point's spot is two thirds as far from the middle as it is");
}

TEST_CASE("a panel that is made longer keeps the spots it had, and grows at its free edge")
{
    Sheet sheet;
    const PanelMesh was = sheet.mesh();
    sheet.doc.set(sheet.rect, &Rect::height, 45_cm);
    PanelMesh now = sheet.mesh();
    now.anchor = was.anchor + Vec2{0.0, now.points[now.along(sheet.rect.top())->points[0]].y - was.points[was.along(sheet.rect.top())->points[0]].y};
    const std::vector<Vec2> spots = spotsBefore(now, sewnAlong(now, {sheet.rect.left(), sheet.rect.right(), sheet.rect.top()}), was);
    double off = 0.0;
    for (std::size_t i = 0; i < spots.size(); ++i) off = std::max(off, length(spots[i] - (now.points[i] + was.anchor - now.anchor)));
    EXPECT((off < 1e-9), "every point has its own spot, those of the new cloth below the old hem");
}

TEST_CASE("a crease that moves in its panel keeps its place in the drape")
{
    Sheet sheet;
    const Param at = sheet.doc.add(Parameter{.name = "at", .value = 20_cm});
    const LineOnEdges down = lineOnEdges(sheet.doc, sheet.panel, {sheet.rect.bottom(), at / 40}, {sheet.rect.top(), 1.0 - at / 40});
    sheet.doc.add(sheet.panel, Crease{.line = down.line.line(), .angle = 90_deg});
    const PanelMesh was = sheet.mesh();
    REQUIRE(was.creases.size() == 1);
    sheet.doc.set(at, Expr(28_cm));
    const PanelMesh now = sheet.mesh();
    const std::vector<Vec2> spots = spotsBefore(now, std::vector<bool>(now.points.size()), was);
    REQUIRE(!now.hinges.empty());
    double off = 0.0;
    for (const Hinge& hinge : now.hinges)
        for (const uint32_t i : {hinge.a, hinge.b}) off = std::max(off, std::abs(spots[i].x - was.creases[0].start.x));
    EXPECT((off < 1e-6), "the crease's points take the places the crease had");
}

namespace {

// How far any point is from its own spot, the one it has on the flat panel.
double furthestFromItself(const PanelMesh& now, const std::vector<EdgeRef>& sewn, const PanelMesh& was) {
    const std::vector<Vec2> spots = spotsBefore(now, sewnAlong(now, sewn), was);
    double off = 0.0;
    for (std::size_t i = 0; i < spots.size(); ++i) off = std::max(off, length(spots[i] - (now.points[i] + was.anchor - now.anchor)));
    return off;
}

} // namespace

// #596
TEST_CASE("a line drawn from one sewn side of a panel to the other moves nothing, and nor does taking it away")
{
    Sheet sheet;
    const PanelMesh whole = sheet.mesh();
    const LineOnEdges line = lineOnEdges(sheet.doc, sheet.panel, {sheet.rect.left(), 0.7}, {sheet.rect.right(), 0.3});
    const PanelMesh divided = sheet.mesh();
    const std::vector<EdgeRef> sides{sheet.rect.left(), sheet.rect.right(), sheet.rect.top()};
    std::vector<EdgeRef> parts = sides;
    parts.push_back(line.first.after(sheet.rect.left()));
    parts.push_back(line.second.after(sheet.rect.right()));
    REQUIRE(divided.along(parts[3]) != nullptr);
    EXPECT((furthestFromItself(divided, parts, whole) < 1e-6), "each point has its own spot, whichever part of the side it is on");
    EXPECT((furthestFromItself(whole, sides, divided) < 1e-6), "and so it has when the side is whole again");
}

TEST_CASE("a panel that is cut keeps the place of what is left of it")
{
    Sheet sheet;
    const PanelMesh was = sheet.mesh();
    const LineOnEdges line = lineOnEdges(sheet.doc, sheet.panel, {sheet.rect.left(), 0.7}, {sheet.rect.right(), 0.3});
    sheet.doc.add(sheet.panel, Cut{.along = line.line.line(), .keep = Cut::Side::Left});
    PanelMesh now = sheet.mesh();
    REQUIRE(now.along(sheet.rect.top()) != nullptr);
    now.anchor = was.anchor;  // as the session keeps it
    std::vector<EdgeRef> sewn;
    for (const EdgeParticles& edge : now.edges)
        if (was.along(edge.whole)) sewn.push_back(edge.edge);
    REQUIRE(sewn.size() == 3);
    EXPECT((furthestFromItself(now, sewn, was) < 1e-6), "the shorter sides are not spread over all of the sides there were");
}

TEST_CASE("a point pushed along a sewn side does not take the cloth along")
{
    Sheet sheet;
    const OpRef<AddPoint> point = sheet.doc.add(sheet.panel, AddPoint{.at = {sheet.rect.left(), 0.3}});
    const PanelMesh was = sheet.mesh();
    sheet.doc.set(point, &AddPoint::at, EdgePoint{sheet.rect.left(), 0.7});
    const PanelMesh now = sheet.mesh();
    EXPECT((furthestFromItself(now, {sheet.rect.left(), point.after(sheet.rect.left()), sheet.rect.top(), sheet.rect.right()}, was) < 1e-6), "the side is as it was");
}
