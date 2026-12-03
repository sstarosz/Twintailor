// Unit tests of Mesh.cpp: panels become triangles; sewn edges get particles that pair up.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

TEST_CASE("a rectangle is covered by triangles")
{
    Document doc;
    PanelId panel = doc.add(Panel{.name = "panel"});
    OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    EXPECT((cloth.panels.size() == 1 && cloth.panels[0].problem.empty()), "one mesh, no problem");
    const PanelMesh& mesh = cloth.panels[0];
    EXPECT((std::abs(mesh.area() - 1200.0) < 1e-6), "the triangles cover exactly the rectangle");
    EXPECT((watertight(mesh)), "no side is shared by more than two triangles");
    EXPECT((mesh.along(rect.bottom()) && mesh.along(rect.bottom())->points.size() == 16), "30 cm at 2 cm apart is 15 pieces along the bottom");
    EXPECT((longestSide(mesh) < 2.0 * 2.0), "no triangle is much larger than asked");
    EXPECT((mesh.points.size() > 250 && mesh.points.size() < 450), "about one particle per 3.5 square cm");
    for (const auto& t : mesh.triangles) {
        const Vec2 a = mesh.points[t[0]], b = mesh.points[t[1]], c = mesh.points[t[2]];
        if ((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y) <= 0.0) {
            EXPECT((false), "every triangle is counter-clockwise");
            break;
        }
    }
    const ClothMesh fine = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    EXPECT((fine.panels[0].points.size() > 3 * mesh.points.size()), "half the distance is about four times the particles");
}

TEST_CASE("each panel is meshed as finely as its own particle distance says")
{
    Document doc;
    PanelId coarse = doc.add(Panel{.name = "coarse"});
    doc.add(coarse, Rect{.width = 30_cm, .height = 30_cm});
    PanelId fine = doc.add(Panel{.name = "fine", .particleDistance = 1.0});
    doc.add(fine, Rect{.width = 30_cm, .height = 30_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 3_cm});
    EXPECT((cloth.find(fine)->points.size() > 5 * cloth.find(coarse)->points.size()), "the panel with its own distance is finer than the default");

    doc.setParticleDistance(coarse, 1.0);
    const ClothMesh same = meshOf(doc, evaluate(doc), {.particleDistance = 3_cm});
    EXPECT((same.find(fine)->points.size() == same.find(coarse)->points.size()), "the same distance gives the same particles");
}

TEST_CASE("a seam between panels of different distances is cut as finely as the finer one")
{
    Document doc;
    PanelId a = doc.add(Panel{.name = "a", .particleDistance = 4.0});
    OpRef<Rect> ra = doc.add(a, Rect{.width = 20_cm, .height = 20_cm});
    PanelId b = doc.add(Panel{.name = "b", .particleDistance = 1.0});
    OpRef<Rect> rb = doc.add(b, Rect{.width = 20_cm, .height = 20_cm});
    doc.add(Seam::between({a, ra.right()}, {b, rb.left()}));
    const ClothMesh cloth = meshOf(doc, evaluate(doc));
    EXPECT((cloth.find(a)->along(ra.right())->points.size() == 21 && cloth.find(b)->along(rb.left())->points.size() == 21), "both sides have a particle every centimetre");
    EXPECT((cloth.stitches.size() == 21), "so they pair up one to one");
}

TEST_CASE("a seam switched off has no stitches, and its edges are cut into particles as when it is on")
{
    Document doc;
    PanelId a = doc.add(Panel{.name = "a", .particleDistance = 4.0});
    OpRef<Rect> ra = doc.add(a, Rect{.width = 20_cm, .height = 20_cm});
    PanelId b = doc.add(Panel{.name = "b", .particleDistance = 1.0});
    OpRef<Rect> rb = doc.add(b, Rect{.width = 20_cm, .height = 20_cm});
    const SeamId seam = doc.add(Seam::between({a, ra.right()}, {b, rb.left()}));
    const SeamId other = doc.add(Seam::between({a, ra.top()}, {b, rb.top()}));
    const ClothMesh sewn = meshOf(doc, evaluate(doc));

    Seam off = doc.get(seam);
    off.on = false;
    doc.set(seam, off);
    const ClothMesh cloth = meshOf(doc, evaluate(doc));
    EXPECT((std::ranges::none_of(cloth.stitches, [&](const Stitch& s) { return s.seam == seam; })), "no stitches for it");
    EXPECT((!cloth.stitches.empty() && std::ranges::all_of(cloth.stitches, [&](const Stitch& s) { return s.seam == other; })), "the other seam holds");
    REQUIRE(cloth.panels.size() == sewn.panels.size());
    for (std::size_t i = 0; i < cloth.panels.size(); ++i)
        EXPECT((cloth.panels[i].points == sewn.panels[i].points), "the same particles, so that the drape carries over to them");
}

TEST_CASE("curved and hollow panels mesh")
{
    Document doc;
    PanelId disc = doc.add(Panel{.name = "disc"});
    doc.add(disc, Circle{.radius = 20_cm});
    PanelId ring = doc.add(Panel{.name = "ring"});
    doc.add(ring, RingSector{.innerLength = 70_cm, .sweep = 360_deg, .depth = 30_cm});
    PanelId half = doc.add(Panel{.name = "half"});
    doc.add(half, RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 30_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    EXPECT((cloth.panels.size() == 3), "three meshes");
    for (const PanelMesh& mesh : cloth.panels) EXPECT((mesh.problem.empty() && watertight(mesh)), "each meshes cleanly");

    const double discArea = pi * 20 * 20;
    EXPECT((std::abs(cloth.find(disc)->area() - discArea) < 0.01 * discArea), "the disc within 1% of its area");
    const double inner = 70.0 / (2 * pi), outer = inner + 30;
    const double ringArea = pi * (outer * outer - inner * inner);
    EXPECT((std::abs(cloth.find(ring)->area() - ringArea) < 0.01 * ringArea), "the full ring within 1%: its hole is left open");
    EXPECT((cloth.find(ring)->edges.size() == 2), "a full ring has two edges; its slit is closed up");
    const double halfInner = 70.0 / pi, halfOuter = halfInner + 30;
    const double halfArea = pi / 2 * (halfOuter * halfOuter - halfInner * halfInner);
    EXPECT((std::abs(cloth.find(half)->area() - halfArea) < 0.01 * halfArea), "half a ring within 1%");
}

TEST_CASE("the particles inside a panel fill it, none nearer its outline than 0.6 of the particle distance")
{
    Document doc;
    PanelId half = doc.add(Panel{.name = "half ring"});
    doc.add(half, RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 30_cm});
    PanelId slice = doc.add(Panel{.name = "slice"});
    doc.add(slice, Circle{.radius = 40_cm, .sweep = 25_deg});
    PanelId curved = doc.add(Panel{.name = "curved"});
    const OpRef<Rect> rect = doc.add(curved, Rect{.width = 30_cm, .height = 50_cm});
    doc.add(curved, Bezier{.edge = rect.top(), .startHandle = {-8, -14}, .endHandle = {8, -14}});
    doc.add(curved, AdjustPoint{.corner = rect.bottomRight(), .dx = 11_cm, .dy = 7_cm});
    const double distance = 1.5;
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = distance});

    for (const PanelMesh& mesh : cloth.panels) {
        std::vector<bool> onOutline(mesh.points.size(), false);
        for (const EdgeParticles& edge : mesh.edges)
            for (const auto point : edge.points) onOutline[point] = true;
        double nearest = distance;
        for (std::size_t i = 0; i < mesh.points.size(); ++i)
            for (const EdgeParticles& edge : mesh.edges)
                for (std::size_t k = 1; !onOutline[i] && k < edge.points.size(); ++k)
                    nearest = std::min(nearest, distanceToSegment(mesh.points[i], mesh.points[edge.points[k - 1]], mesh.points[edge.points[k]]));
        EXPECT((mesh.problem.empty() && nearest >= 0.6 * distance), "no particle inside is nearer the outline than that");
        EXPECT((longestSide(mesh) < 2.0 * distance), "and none is missing: no triangle is much larger than asked");
    }
}

TEST_CASE("sewn edges pair up")
{
    Document doc;
    PanelId band = doc.add(Panel{.name = "band"});
    OpRef<Rect> bandRect = doc.add(band, Rect{.width = 80_cm, .height = 4_cm});
    PanelId skirt = doc.add(Panel{.name = "skirt"});
    OpRef<Rect> skirtRect = doc.add(skirt, Rect{.width = 120_cm, .height = 60_cm});
    SeamId seam = doc.add(Seam::between({band, bandRect.bottom()}, {skirt, skirtRect.top()}));

    ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& bandMesh = *cloth.find(band);
    const PanelMesh& skirtMesh = *cloth.find(skirt);
    const EdgeParticles* a = bandMesh.along(bandRect.bottom());
    const EdgeParticles* b = skirtMesh.along(skirtRect.top());
    EXPECT((a && b && a->points.size() == b->points.size() && a->points.size() == 61), "both edges get the longer one's 60 pieces");
    EXPECT((cloth.stitches.size() == 61), "one stitch per particle");
    EXPECT((bandMesh.problem.empty() && skirtMesh.problem.empty()), "both still mesh");
    // The band's bottom runs left to right, the skirt's top right to left: start meets end.
    const Stitch first = cloth.stitches.front();
    const Vec2 onBand = bandMesh.points[first.pointA], onSkirt = skirtMesh.points[first.pointB];
    EXPECT((std::abs(onBand.x) < 1e-9 && std::abs(onSkirt.x) < 1e-9), "the band's left end meets the skirt's left end");

    Seam reversed = doc.get(seam);
    reversed.reversed = true;
    doc.set(seam, reversed);
    cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Vec2 twisted = cloth.find(skirt)->points[cloth.stitches.front().pointB];
    EXPECT((std::abs(twisted.x - 120.0) < 1e-9), "reversed, it meets the other end");

    // A construction panel is not cloth; a broken seam makes no stitches.
    doc.setConstruction(band, true);
    cloth = meshOf(doc, evaluate(doc));
    EXPECT((cloth.panels.size() == 1 && cloth.stitches.empty()), "a base panel is left out, with its stitches");
}

TEST_CASE("a tube sews to itself")
{
    Document doc;
    PanelId tube = doc.add(Panel{.name = "tube"});
    OpRef<Rect> rect = doc.add(tube, Rect{.width = 30_cm, .height = 20_cm});
    doc.add(Seam::between({tube, rect.left()}, {tube, rect.right()}));
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    EXPECT((cloth.stitches.size() == 11), "the two sides pair up along their 10 pieces");
    bool level = true;
    for (const Stitch& s : cloth.stitches)
        level = level && std::abs(cloth.panels[0].points[s.pointA].y - cloth.panels[0].points[s.pointB].y) < 1e-9;
    EXPECT((level), "each stitch joins points at the same height");
}

TEST_CASE("bad outlines are reported, not thrown")
{
    Document doc;
    PanelId bow = doc.add(Panel{.name = "bow"});
    OpRef<Rect> rect = doc.add(bow, Rect{.width = 20_cm, .height = 20_cm});
    doc.add(bow, AdjustPoint{.corner = rect.topRight(), .dx = -30_cm, .dy = 0_cm});  // dragged across the opposite side
    PanelId fine = doc.add(Panel{.name = "fine"});
    doc.add(fine, Rect{.width = 10_cm, .height = 10_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc));
    EXPECT((cloth.panels.size() == 2), "both panels are listed");
    EXPECT((!cloth.find(bow)->problem.empty() && cloth.find(bow)->triangles.empty()), "the self-crossing one says why it has no triangles");
    EXPECT((cloth.find(fine)->problem.empty()), "the other is unaffected");
    PanelId huge = doc.add(Panel{.name = "huge"});
    doc.add(huge, Rect{.width = 5000_cm, .height = 5000_cm});
    EXPECT((!meshOf(doc, evaluate(doc), {.particleDistance = 0.1_cm}).find(huge)->problem.empty()), "a mesh that would be enormous is refused");
}

// A mistyped width or parameter: nothing may be made for such a panel, or the memory runs out.
TEST_CASE("a panel of an absurd size is refused before anything is made for it")
{
    for (const double size : {1e9, 1e12, 1e300}) {
        INFO(size << " cm");
        Document doc;
        const PanelId huge = doc.add(Panel{.name = "huge"});
        doc.add(huge, Rect{.width = size, .height = size});
        const PanelId disc = doc.add(Panel{.name = "disc"});
        doc.add(disc, Circle{.radius = size});
        const PanelId strip = doc.add(Panel{.name = "strip"});
        doc.add(strip, Rect{.width = size, .height = 1e-3});  // large along one side only
        const Result shapes = evaluate(doc);

        const auto began = std::chrono::steady_clock::now();
        const ClothMesh cloth = meshOf(doc, shapes);
        EXPECT((std::chrono::steady_clock::now() - began < std::chrono::seconds(2)), "at once");
        for (const PanelId panel : {huge, disc, strip}) {
            const PanelMesh& mesh = *cloth.find(panel);
            EXPECT((mesh.problem.find("this large") != std::string::npos), "the panel says why it has no triangles");
            EXPECT((mesh.triangles.empty() && mesh.edges.empty() && mesh.points.size() <= 4), "and nothing was put along its edges");
        }
    }
}

TEST_CASE("a panel sewn to one of an absurd size is meshed as if it were alone")
{
    for (const double size : {1e9, 1e12}) {
        INFO(size << " cm");
        Document doc;
        const PanelId huge = doc.add(Panel{.name = "huge"});
        const OpRef<Rect> large = doc.add(huge, Rect{.width = size, .height = size});
        const PanelId fine = doc.add(Panel{.name = "fine"});
        const OpRef<Rect> small = doc.add(fine, Rect{.width = 20_cm, .height = 20_cm});
        const ClothMesh alone = meshOf(doc, evaluate(doc));
        doc.add(Seam::between({huge, large.right()}, {fine, small.left()}));
        const Result shapes = evaluate(doc);

        const auto began = std::chrono::steady_clock::now();
        const ClothMesh cloth = meshOf(doc, shapes);
        EXPECT((std::chrono::steady_clock::now() - began < std::chrono::seconds(2)), "at once");
        EXPECT((!cloth.find(huge)->problem.empty() && cloth.find(huge)->edges.empty()), "the large one is refused");
        EXPECT((cloth.find(fine)->problem.empty() && cloth.find(fine)->points.size() == alone.find(fine)->points.size()), "the small one is unharmed");
        EXPECT((cloth.stitches.empty()), "and nothing is sewn to cloth that is not there");
    }
}

TEST_CASE("a stitch says whether its seam is reversed")
{
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const OpRef<Rect> first = doc.add(a, Rect{.width = 10_cm, .height = 10_cm});
    const PanelId b = doc.add(Panel{.name = "b"});
    const OpRef<Rect> second = doc.add(b, Rect{.width = 10_cm, .height = 10_cm});
    const SeamId plain = doc.add(Seam::between({a, first.right()}, {b, second.left()}));
    doc.add(Seam::between({a, first.top()}, {b, second.top()}, true));
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    REQUIRE(!mesh.stitches.empty());
    bool right = true;
    for (const Stitch& stitch : mesh.stitches) right = right && stitch.reversed == !(stitch.seam == plain);
    EXPECT(right, "as its seam has it");
}

// A closed edge gets at least three pieces, and so does what is sewn to it.
TEST_CASE("a seam to a very small circle sews it")
{
    Document doc;
    const PanelId dot = doc.add(Panel{.name = "dot"});
    const OpRef<Circle> circle = doc.add(dot, Circle{.radius = 0.5_cm});
    const PanelId strip = doc.add(Panel{.name = "strip"});
    const OpRef<Rect> rect = doc.add(strip, Rect{.width = 3_cm, .height = 3_cm});
    doc.add(Seam::between({dot, circle.arc()}, {strip, rect.top()}));
    const Result shapes = evaluate(doc);
    REQUIRE((shapes.seams.size() == 1 && shapes.seams[0].sewn()));
    const ClothMesh cloth = meshOf(doc, shapes);
    const EdgeParticles* round = cloth.find(dot)->along(circle.arc());
    const EdgeParticles* straight = cloth.find(strip)->along(rect.top());
    REQUIRE((round && straight));
    EXPECT((round->points.size() == straight->points.size()), "both sides have as many particles");
    EXPECT((cloth.stitches.size() == round->points.size()), "and they are sewn");
}

namespace {

// A band 40 cm wide above two panels, each as wide as `leftWidth` and `rightWidth`. The band's bottom is sewn
// along both tops: the walk of the second side starts at the right end of the right top and goes left.
struct BandOverTwo {
    Document doc;
    PanelId left, right, band;
    OpRef<Rect> leftRect, rightRect, bandRect;
    SeamId seam;
    BandOverTwo(double bandWidth, double leftWidth, double rightWidth) {
        left = doc.add(Panel{.name = "left"});
        leftRect = doc.add(left, Rect{.width = Expr(leftWidth), .height = 10_cm});
        right = doc.add(Panel{.name = "right"});
        rightRect = doc.add(right, Rect{.width = Expr(rightWidth), .height = 10_cm});
        band = doc.add(Panel{.name = "band"});
        bandRect = doc.add(band, Rect{.width = Expr(bandWidth), .height = 4_cm});
        Seam chain = Seam::between({band, bandRect.bottom()}, {right, rightRect.top()});
        chain.b.push_back(SeamEdge{{left, leftRect.top()}});
        seam = doc.add(chain);
    }
};

// The stitches of a seam between the band's edge and another panel's: the places along the band, in cm from its
// start, and along the other panel's edge from its left end.
std::vector<std::pair<double, double>> pairsOn(const ClothMesh& cloth, SeamId seam, PanelId band, EdgeRef bandEdge, PanelId other, EdgeRef otherEdge) {
    std::vector<std::pair<double, double>> pairs;
    const PanelMesh* const bandMesh = cloth.find(band);
    const PanelMesh* const otherMesh = cloth.find(other);
    for (const Stitch& stitch : cloth.stitches) {
        if (!(stitch.seam == seam) || cloth.panels[stitch.panelA].panel != band || cloth.panels[stitch.panelB].panel != other) continue;
        static_cast<void>(bandEdge);
        static_cast<void>(otherEdge);
        pairs.emplace_back(bandMesh->points[stitch.pointA].x, otherMesh->points[stitch.pointB].x);
    }
    return pairs;
}

} // namespace

TEST_CASE("an edge sewn to two edges is cut where they meet, and each stitch pairs the places that are the same far along the seam")
{
    BandOverTwo two(40.0, 20.0, 20.0);
    const ClothMesh cloth = meshOf(two.doc, evaluate(two.doc), {.particleDistance = 2_cm});
    EXPECT((cloth.find(two.band)->along(two.bandRect.bottom())->points.size() == 21), "the band's edge has a particle every 2 cm");
    EXPECT((cloth.find(two.left)->along(two.leftRect.top())->points.size() == 11 && cloth.find(two.right)->along(two.rightRect.top())->points.size() == 11), "and each top too");
    EXPECT((cloth.stitches.size() == 22), "each top is stitched particle to particle, and where they meet the band's one particle is stitched to both");

    // Along the seam the band goes from its start; the second side is walked from the right top's start, which
    // is the seam's end, so the band's first half is sewn to the left top, place for place.
    for (const auto& [onBand, onTop] : pairsOn(cloth, two.seam, two.band, two.bandRect.bottom(), two.left, two.leftRect.top())) EXPECT_NEAR(onBand, onTop, 1e-6);
    for (const auto& [onBand, onTop] : pairsOn(cloth, two.seam, two.band, two.bandRect.bottom(), two.right, two.rightRect.top())) EXPECT_NEAR(onBand - 20.0, onTop, 1e-6);
    EXPECT((pairsOn(cloth, two.seam, two.band, two.bandRect.bottom(), two.left, two.leftRect.top()).size() == 11), "eleven stitches to the left top");
    EXPECT((std::ranges::none_of(cloth.stitches, [](const Stitch& s) { return s.reversed; })), "and none of them twisted");
}

TEST_CASE("a seam of several edges is cut by length when the sides are not the same length: no particle of either side is left without a stitch")
{
    BandOverTwo two(42.0, 25.0, 15.0);
    const ClothMesh cloth = meshOf(two.doc, evaluate(two.doc), {.particleDistance = 2_cm});
    const auto stitched = [&](PanelId panel, EdgeRef edge) {
        const PanelMesh* const mesh = cloth.find(panel);
        std::size_t unstitched = 0;
        for (const uint32_t point : mesh->along(edge)->points) {
            const auto index = static_cast<uint32_t>(mesh - cloth.panels.data());
            const bool has = std::ranges::any_of(cloth.stitches, [&](const Stitch& s) { return (s.panelA == index && s.pointA == point) || (s.panelB == index && s.pointB == point); });
            unstitched += has ? 0 : 1;
        }
        return unstitched;
    };
    EXPECT((stitched(two.band, two.bandRect.bottom()) == 0 && stitched(two.left, two.leftRect.top()) == 0 && stitched(two.right, two.rightRect.top()) == 0), "every particle on the three edges is stitched");
    // 42 cm of band to 40 cm of tops: the band's first 25/40 of the way is sewn to the left top, which is 25 cm.
    const auto toLeft = pairsOn(cloth, two.seam, two.band, two.bandRect.bottom(), two.left, two.leftRect.top());
    EXPECT((!toLeft.empty() && std::abs(toLeft.back().first - 42.0 * 25.0 / 40.0) < 1e-6 && std::abs(toLeft.back().second - 25.0) < 1e-6), "and the place where the two tops meet is the same far along the band, by length");
}

TEST_CASE("a seam of several edges that is twisted, or has an edge walked backwards, pairs the same places as one that is walked the other way round")
{
    BandOverTwo two(40.0, 20.0, 20.0);
    Seam twisted = Seam::between({two.band, two.bandRect.bottom()}, {two.left, two.leftRect.top()}, true);
    twisted.b.front().backwards = true;
    twisted.b.push_back(SeamEdge{{two.right, two.rightRect.top()}, true});
    two.doc.set(two.seam, twisted);
    const ClothMesh cloth = meshOf(two.doc, evaluate(two.doc), {.particleDistance = 2_cm});
    for (const auto& [onBand, onTop] : pairsOn(cloth, two.seam, two.band, two.bandRect.bottom(), two.left, two.leftRect.top())) EXPECT_NEAR(onBand, onTop, 1e-6);
    for (const auto& [onBand, onTop] : pairsOn(cloth, two.seam, two.band, two.bandRect.bottom(), two.right, two.rightRect.top())) EXPECT_NEAR(onBand - 20.0, onTop, 1e-6);
    EXPECT((std::ranges::none_of(cloth.stitches, [](const Stitch& s) { return s.reversed; })), "the edges run against each other all the same, so no stitch is twisted");
    EXPECT((cloth.stitches.size() == 22), "and the number of stitches is the same");

    Seam off = twisted;
    off.on = false;
    two.doc.set(two.seam, off);
    const ClothMesh held = meshOf(two.doc, evaluate(two.doc), {.particleDistance = 2_cm});
    EXPECT((held.stitches.empty() && held.find(two.band)->points == cloth.find(two.band)->points), "switched off it has no stitches, and the band has the same particles");
}
