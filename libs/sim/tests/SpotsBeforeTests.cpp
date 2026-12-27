#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "Arranging.h"
#include "Expect.h"
#include "Lines.h"
#include "Locator.h"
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

std::vector<bool> sewnAlong(const PanelMesh& mesh,
                            const std::vector<EdgeRef>& edges) {
    std::vector<bool> sewn(mesh.points.size());
    for (const EdgeRef& edge : edges) {
        for (const uint32_t i : mesh.along(edge)->points) {
            sewn[i] = true;
        }
    }
    return sewn;
}

}  // namespace

TEST_CASE("a panel that is made wider keeps its sewn sides where they were, and all of it shares the new width") {
    Sheet sheet;
    const PanelMesh was = sheet.mesh();
    sheet.doc.set(sheet.rect, &Rect::width, 60_cm);
    const PanelMesh now = sheet.mesh();
    const std::vector<Spot> spots = spotsBefore(now, sewnAlong(now, {sheet.rect.left(), sheet.rect.right()}), was);
    const Vec2 shift = was.anchor - now.anchor;
    double off = 0.0;
    for (std::size_t i = 0; i < spots.size(); ++i) {
        const Vec2 own = now.points[i] + shift;
        off = std::max(off, length(spots[i].at - Vec2{was.anchor.x + (own.x - was.anchor.x) * 40.0 / 60.0, own.y}));
    }
    EXPECT((off < 0.01), "each point's spot is two thirds as far from the middle as it is");
}

TEST_CASE("a panel that is made longer keeps the spots it had, and grows at its free edge") {
    Sheet sheet;
    const PanelMesh was = sheet.mesh();
    sheet.doc.set(sheet.rect, &Rect::height, 45_cm);
    PanelMesh now = sheet.mesh();
    now.anchor =
        was.anchor + Vec2{0.0, now.points[now.along(sheet.rect.top())->points[0]].y - was.points[was.along(sheet.rect.top())->points[0]].y};
    const std::vector<Spot> spots = spotsBefore(now, sewnAlong(now, {sheet.rect.left(), sheet.rect.right(), sheet.rect.top()}), was);
    double off = 0.0;
    for (std::size_t i = 0; i < spots.size(); ++i) {
        off = std::max(off, length(spots[i].at - (now.points[i] + was.anchor - now.anchor)));
    }
    EXPECT((off < 1e-9), "every point has its own spot, those of the new cloth below the old hem");
}

TEST_CASE("a crease that moves in its panel keeps its place in the drape") {
    Sheet sheet;
    const Param at = sheet.doc.add(Parameter{.name = "at", .value = 20_cm});
    const LineOnEdges down = lineOnEdges(sheet.doc, sheet.panel, {sheet.rect.bottom(), at / 40}, {sheet.rect.top(), 1.0 - at / 40});
    sheet.doc.add(sheet.panel, Crease{.line = down.line.line(), .angle = 90_deg});
    const PanelMesh was = sheet.mesh();
    REQUIRE(was.creases.size() == 1);
    sheet.doc.set(at, Expr(28_cm));
    const PanelMesh now = sheet.mesh();
    const std::vector<Spot> spots = spotsBefore(now, std::vector<bool>(now.points.size()), was);
    REQUIRE(!now.hinges.empty());
    double off = 0.0;
    for (const Hinge& hinge : now.hinges) {
        for (const uint32_t i : {hinge.a, hinge.b}) {
            off = std::max(off, std::abs(spots[i].at.x - was.creases[0].start.x));
        }
    }
    EXPECT((off < 1e-6), "the crease's points take the places the crease had");
}

namespace {

// How far any point is from its own spot, the one it has on the flat panel.
double furthestFromItself(const PanelMesh& now,
                          const std::vector<EdgeRef>& sewn,
                          const PanelMesh& was) {
    const std::vector<Spot> spots = spotsBefore(now, sewnAlong(now, sewn), was);
    double off = 0.0;
    for (std::size_t i = 0; i < spots.size(); ++i) {
        off = std::max(off, length(spots[i].at - (now.points[i] + was.anchor - now.anchor)));
    }
    return off;
}

}  // namespace

// #596
TEST_CASE("a line drawn from one sewn side of a panel to the other moves nothing, and nor does taking it away") {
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

TEST_CASE("a panel that is as it was stays where it is, also when only a piece of an edge is sewn") {
    Sheet sheet;
    const OpRef<AddPoint> point = sheet.doc.add(sheet.panel, AddPoint{.at = {sheet.rect.left(), 0.7}});
    const PanelMesh mesh = sheet.mesh();
    EXPECT((furthestFromItself(mesh, {point.after(sheet.rect.left())}, mesh) < 1e-9), "the piece past a point keeps its place on the side");
    EXPECT((furthestFromItself(mesh, {sheet.rect.left()}, mesh) < 1e-9), "and so does the piece before it");
}

TEST_CASE("a pleated panel that is mirrored is not laid anew: its own half stays where it hung") {
    Sheet sheet;
    sheet.doc.add(sheet.panel, Pleats{.edge = sheet.rect.top(), .count = 2, .depth = 2_cm});
    const PanelMesh was = sheet.mesh();
    sheet.doc.add(sheet.panel, Mirror{.across = sheet.rect.right()});
    PanelMesh now = sheet.mesh();
    REQUIRE(now.creases.size() == 2 * was.creases.size());
    now.anchor = was.anchor;
    EXPECT((furthestFromItself(now, {sheet.rect.top()}, was) < 1e-6), "every point has its own spot");
}

TEST_CASE("a panel that is cut keeps the place of what is left of it") {
    Sheet sheet;
    const PanelMesh was = sheet.mesh();
    const LineOnEdges line = lineOnEdges(sheet.doc, sheet.panel, {sheet.rect.left(), 0.7}, {sheet.rect.right(), 0.3});
    sheet.doc.add(sheet.panel, Cut{.along = line.line.line(), .keep = Cut::Side::Left});
    PanelMesh now = sheet.mesh();
    REQUIRE(now.along(sheet.rect.top()) != nullptr);
    now.anchor = was.anchor;  // as the session keeps it
    std::vector<EdgeRef> sewn;
    for (const EdgeParticles& edge : now.edges) {
        if (was.along(edge.whole)) {
            sewn.push_back(edge.edge);
        }
    }
    REQUIRE(sewn.size() == 3);
    EXPECT((furthestFromItself(now, sewn, was) < 1e-6), "the shorter sides are not spread over all of the sides there were");
}

TEST_CASE("a point pushed along a sewn side does not take the cloth along") {
    Sheet sheet;
    const OpRef<AddPoint> point = sheet.doc.add(sheet.panel, AddPoint{.at = {sheet.rect.left(), 0.3}});
    const PanelMesh was = sheet.mesh();
    sheet.doc.set(point, &AddPoint::at, EdgePoint{sheet.rect.left(), 0.7});
    const PanelMesh now = sheet.mesh();
    EXPECT((furthestFromItself(now, {sheet.rect.left(), point.after(sheet.rect.left()), sheet.rect.top(), sheet.rect.right()}, was) < 1e-6),
           "the side is as it was");
}

TEST_CASE("pleats folded into a panel are laid over the cloth that hung there, layer on layer in front of it") {
    Sheet sheet;
    const PanelMesh was = sheet.mesh();
    sheet.doc.add(sheet.panel, Pleats{.edge = sheet.rect.top(), .count = 4, .depth = 2_cm});
    const PanelMesh now = sheet.mesh();
    REQUIRE(now.creases.size() == 8);
    const std::vector<Spot> spots = spotsBefore(now, sewnAlong(now, {sheet.rect.top()}), was);
    // Across the panel the cloth goes on, back at a pleat's first fold, and on again at its second.
    double furthest = 0.0;
    double lowest = 1e9;
    double highest = -1e9;
    double past = 0.0;
    for (const Spot& spot : spots) {
        lowest = std::min(lowest, spot.above);
        highest = std::max(highest, spot.above);
        past = std::max({past, std::abs(spot.at.x - was.anchor.x) - 20.0, std::abs(spot.at.y - was.anchor.y) - 15.0});
    }
    const EdgeParticles& top = *now.along(sheet.rect.top());
    int turns = 0;
    for (std::size_t k = 2; k < top.points.size(); ++k) {
        const double before = spots[top.points[k - 1]].at.x - spots[top.points[k - 2]].at.x;
        const double after = spots[top.points[k]].at.x - spots[top.points[k - 1]].at.x;
        if (before * after < 0.0) {
            ++turns;
        }
    }
    for (const Hinge& hinge : now.hinges) {
        furthest = std::max(furthest, std::abs(spots[hinge.a].at.x - spots[hinge.b].at.x));
    }
    std::printf("      pleats laid over a drape: %d turns, %.2f to %.2f cm above it, %.3f cm past it, folds lean %.3f cm\n", turns, lowest,
                highest, past, furthest);
    EXPECT((turns == 8), "the pleated edge turns back at each fold");
    EXPECT((lowest > -0.1 && highest > 0.2 && highest < 0.5), "the layers lie in front of the cloth, two of them over the lowest");
    EXPECT((past < 1e-6), "all of it lies where there was cloth");
    EXPECT((furthest < 0.1), "and the folds hang straight");
}

TEST_CASE("pleats taken out of a panel leave the cloth where their faces were") {
    Sheet sheet;
    const PanelMesh plain = sheet.mesh();
    sheet.doc.add(sheet.panel, Pleats{.edge = sheet.rect.top(), .count = 4, .depth = 2_cm});
    const PanelMesh pleated = sheet.mesh();
    const std::vector<Spot> spots =
        spotsBefore(plain, sewnAlong(plain, {sheet.rect.top(), sheet.rect.left(), sheet.rect.right()}), pleated);
    // Seen from the front there are the faces between the pleats, and none of the 16 cm folded away under them.
    const Folded folded = foldedAlong(pleated, pleated.creases, std::nullopt, true);
    PanelMesh laid = pleated;
    laid.points = folded.at;
    const Locator in(pleated);
    double under = 0.0;
    double step = 0.0;
    for (const Spot& spot : spots) {
        under = std::max(under, std::abs(spot.above));
    }
    const EdgeParticles& top = *plain.along(sheet.rect.top());
    for (std::size_t k = 1; k < top.points.size(); ++k) {
        const Vec2 a = in.find(spots[top.points[k - 1]].at).blend(laid.points.data());
        const Vec2 b = in.find(spots[top.points[k]].at).blend(laid.points.data());
        step = std::max(step, std::abs(length(b - a) - 40.0 / static_cast<double>(top.points.size() - 1)));
    }
    std::printf("      pleats taken out: %.3f cm off the faces, a step along the edge %.3f cm off even\n", under, step);
    EXPECT((under < 0.5), "the cloth lies among the layers that hung there");
    EXPECT((step < 0.05), "and goes evenly along what was the pleated edge");
}
