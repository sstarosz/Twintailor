// Unit tests of Mesh.cpp: panels become triangles; sewn edges get particles that pair up.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Lines.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

TEST_CASE("a rectangle is covered by triangles") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    EXPECT((cloth.panels.size() == 1 && cloth.panels[0].problem.empty()), "one mesh, no problem");
    const PanelMesh& mesh = cloth.panels[0];
    EXPECT((std::abs(mesh.area() - 1200.0) < 1e-6), "the triangles cover exactly the rectangle");
    EXPECT((watertight(mesh)), "no side is shared by more than two triangles");
    EXPECT((mesh.along(rect.bottom()) && mesh.along(rect.bottom())->points.size() == 16),
           "30 cm at 2 cm apart is 15 pieces along the bottom");
    EXPECT((longestSide(mesh) < 2.0 * 2.0), "no triangle is much larger than asked");
    EXPECT((mesh.points.size() > 250 && mesh.points.size() < 450), "about one particle per 3.5 square cm");
    for (const auto& t : mesh.triangles) {
        const Vec2 a = mesh.points[t[0]];
        const Vec2 b = mesh.points[t[1]];
        const Vec2 c = mesh.points[t[2]];
        if ((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y) <= 0.0) {
            EXPECT((false), "every triangle is counter-clockwise");
            break;
        }
    }
    const ClothMesh fine = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    EXPECT((fine.panels[0].points.size() > 3 * mesh.points.size()), "half the distance is about four times the particles");
}

TEST_CASE("each panel is meshed as finely as its own particle distance says") {
    Document doc;
    const PanelId coarse = doc.add(Panel{.name = "coarse"});
    doc.add(coarse, Rect{.width = 30_cm, .height = 30_cm});
    const PanelId fine = doc.add(Panel{.name = "fine", .particleDistance = 1.0});
    doc.add(fine, Rect{.width = 30_cm, .height = 30_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 3_cm});
    EXPECT((cloth.find(fine)->points.size() > 5 * cloth.find(coarse)->points.size()),
           "the panel with its own distance is finer than the default");

    doc.setParticleDistance(coarse, 1.0);
    const ClothMesh same = meshOf(doc, evaluate(doc), {.particleDistance = 3_cm});
    EXPECT((same.find(fine)->points.size() == same.find(coarse)->points.size()), "the same distance gives the same particles");
}

TEST_CASE("a seam between panels of different distances is cut as finely as the finer one") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a", .particleDistance = 4.0});
    const OpRef<Rect> ra = doc.add(a, Rect{.width = 20_cm, .height = 20_cm});
    const PanelId b = doc.add(Panel{.name = "b", .particleDistance = 1.0});
    const OpRef<Rect> rb = doc.add(b, Rect{.width = 20_cm, .height = 20_cm});
    doc.add(Seam::between({a, ra.right()}, {b, rb.left()}));
    const ClothMesh cloth = meshOf(doc, evaluate(doc));
    EXPECT((cloth.find(a)->along(ra.right())->points.size() == 21 && cloth.find(b)->along(rb.left())->points.size() == 21),
           "both sides have a particle every centimetre");
    EXPECT((cloth.stitches.size() == 21), "so they pair up one to one");
}

TEST_CASE("a seam switched off has no stitches, and its edges are cut into particles as when it is on") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a", .particleDistance = 4.0});
    const OpRef<Rect> ra = doc.add(a, Rect{.width = 20_cm, .height = 20_cm});
    const PanelId b = doc.add(Panel{.name = "b", .particleDistance = 1.0});
    const OpRef<Rect> rb = doc.add(b, Rect{.width = 20_cm, .height = 20_cm});
    const SeamId seam = doc.add(Seam::between({a, ra.right()}, {b, rb.left()}));
    const SeamId other = doc.add(Seam::between({a, ra.top()}, {b, rb.top()}));
    const ClothMesh sewn = meshOf(doc, evaluate(doc));

    Seam off = doc.get(seam);
    off.on = false;
    doc.set(seam, off);
    const ClothMesh cloth = meshOf(doc, evaluate(doc));
    EXPECT((std::ranges::none_of(cloth.stitches, [&](const Stitch& s) { return s.seam == seam; })), "no stitches for it");
    EXPECT((!cloth.stitches.empty() && std::ranges::all_of(cloth.stitches, [&](const Stitch& s) { return s.seam == other; })),
           "the other seam holds");
    REQUIRE(cloth.panels.size() == sewn.panels.size());
    for (std::size_t i = 0; i < cloth.panels.size(); ++i) {
        EXPECT((cloth.panels[i].points == sewn.panels[i].points), "the same particles, so that the drape carries over to them");
    }
}

TEST_CASE("curved and hollow panels mesh") {
    Document doc;
    const PanelId disc = doc.add(Panel{.name = "disc"});
    doc.add(disc, Circle{.radius = 20_cm});
    const PanelId ring = doc.add(Panel{.name = "ring"});
    doc.add(ring, RingSector{.innerLength = 70_cm, .sweep = 360_deg, .depth = 30_cm});
    const PanelId half = doc.add(Panel{.name = "half"});
    doc.add(half, RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 30_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    EXPECT((cloth.panels.size() == 3), "three meshes");
    for (const PanelMesh& mesh : cloth.panels) {
        EXPECT((mesh.problem.empty() && watertight(mesh)), "each meshes cleanly");
    }

    const double discArea = pi * 20 * 20;
    EXPECT((std::abs(cloth.find(disc)->area() - discArea) < 0.01 * discArea), "the disc within 1% of its area");
    const double inner = 70.0 / (2 * pi);
    const double outer = inner + 30;
    const double ringArea = pi * (outer * outer - inner * inner);
    EXPECT((std::abs(cloth.find(ring)->area() - ringArea) < 0.01 * ringArea), "the full ring within 1%: its hole is left open");
    EXPECT((cloth.find(ring)->edges.size() == 2), "a full ring has two edges; its slit is closed up");
    const double halfInner = 70.0 / pi;
    const double halfOuter = halfInner + 30;
    const double halfArea = pi / 2 * (halfOuter * halfOuter - halfInner * halfInner);
    EXPECT((std::abs(cloth.find(half)->area() - halfArea) < 0.01 * halfArea), "half a ring within 1%");
}

TEST_CASE("the particles inside a panel fill it, none nearer its outline than 0.6 of the particle distance") {
    Document doc;
    const PanelId half = doc.add(Panel{.name = "half ring"});
    doc.add(half, RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 30_cm});
    const PanelId slice = doc.add(Panel{.name = "slice"});
    doc.add(slice, Circle{.radius = 40_cm, .sweep = 25_deg});
    const PanelId curved = doc.add(Panel{.name = "curved"});
    const OpRef<Rect> rect = doc.add(curved, Rect{.width = 30_cm, .height = 50_cm});
    doc.add(curved, Bezier{.edge = rect.top(), .startHandle = {-8, -14}, .endHandle = {8, -14}});
    doc.add(curved, AdjustPoint{.corner = rect.bottomRight(), .dx = 11_cm, .dy = 7_cm});
    const double distance = 1.5;
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = distance});

    for (const PanelMesh& mesh : cloth.panels) {
        std::vector<bool> onOutline(mesh.points.size(), false);
        for (const EdgeParticles& edge : mesh.edges) {
            for (const auto point : edge.points) {
                onOutline[point] = true;
            }
        }
        double nearest = distance;
        for (std::size_t i = 0; i < mesh.points.size(); ++i) {
            for (const EdgeParticles& edge : mesh.edges) {
                for (std::size_t k = 1; !onOutline[i] && k < edge.points.size(); ++k) {
                    nearest =
                        std::min(nearest, distanceToSegment(mesh.points[i], mesh.points[edge.points[k - 1]], mesh.points[edge.points[k]]));
                }
            }
        }
        EXPECT((mesh.problem.empty() && nearest >= 0.6 * distance), "no particle inside is nearer the outline than that");
        EXPECT((longestSide(mesh) < 2.0 * distance), "and none is missing: no triangle is much larger than asked");
    }
}

TEST_CASE("the particles inside a panel are numbered along its longer side") {
    Document doc;
    const PanelId wide = doc.add(Panel{.name = "wide"});
    doc.add(wide, Rect{.width = 60_cm, .height = 30_cm});
    const PanelId high = doc.add(Panel{.name = "high"});
    doc.add(high, Rect{.width = 30_cm, .height = 60_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    // Those on the outline and in the rows beside it come first: less than half.
    const auto inOrder = [&](PanelId panel, double Vec2::* along) {
        const std::vector<Vec2>& points = cloth.find(panel)->points;
        return points.size() > 400 && std::ranges::is_sorted(points | std::views::drop(points.size() / 2), {}, along);
    };
    EXPECT((inOrder(wide, &Vec2::x) && inOrder(high, &Vec2::y)), "each lies beside the ones before and after it");
}

TEST_CASE("sewn edges pair up") {
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 80_cm, .height = 4_cm});
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> skirtRect = doc.add(skirt, Rect{.width = 120_cm, .height = 60_cm});
    const SeamId seam = doc.add(Seam::between({band, bandRect.bottom()}, {skirt, skirtRect.top()}));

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
    const Vec2 onBand = bandMesh.points[first.pointA];
    const Vec2 onSkirt = skirtMesh.points[first.pointB];
    EXPECT((std::abs(onBand.x) < 1e-9 && std::abs(onSkirt.x) < 1e-9), "the band's left end meets the skirt's left end");

    doc.set(seam, Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})}, .b = {SeamStretch::whole({skirt, skirtRect.top()})}});
    cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Vec2 twisted = cloth.find(skirt)->points[cloth.stitches.front().pointB];
    EXPECT((std::abs(twisted.x - 120.0) < 1e-9), "start to start, it meets the other end");

    // A construction panel is not cloth; a broken seam makes no stitches.
    doc.setConstruction(band, true);
    cloth = meshOf(doc, evaluate(doc));
    EXPECT((cloth.panels.size() == 1 && cloth.stitches.empty()), "a base panel is left out, with its stitches");
}

TEST_CASE("a tube sews to itself") {
    Document doc;
    const PanelId tube = doc.add(Panel{.name = "tube"});
    const OpRef<Rect> rect = doc.add(tube, Rect{.width = 30_cm, .height = 20_cm});
    doc.add(Seam::between({tube, rect.left()}, {tube, rect.right()}));
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    EXPECT((cloth.stitches.size() == 11), "the two sides pair up along their 10 pieces");
    bool level = true;
    for (const Stitch& s : cloth.stitches) {
        level = level && std::abs(cloth.panels[0].points[s.pointA].y - cloth.panels[0].points[s.pointB].y) < 1e-9;
    }
    EXPECT((level), "each stitch joins points at the same height");
}

TEST_CASE("bad outlines are reported, not thrown") {
    Document doc;
    const PanelId bow = doc.add(Panel{.name = "bow"});
    const OpRef<Rect> rect = doc.add(bow, Rect{.width = 20_cm, .height = 20_cm});
    const PanelId fine = doc.add(Panel{.name = "fine"});
    doc.add(fine, Rect{.width = 10_cm, .height = 10_cm});
    const ClothMesh cloth = meshOf(doc, testing::crossed(doc, bow, rect.topRight(), {-30, 0}));  // dragged across the opposite side
    EXPECT((cloth.panels.size() == 2), "both panels are listed");
    EXPECT((!cloth.find(bow)->problem.empty() && cloth.find(bow)->triangles.empty()), "the self-crossing one says why it has no triangles");
    EXPECT((cloth.find(fine)->problem.empty()), "the other is unaffected");
    const PanelId huge = doc.add(Panel{.name = "huge"});
    doc.add(huge, Rect{.width = 5000_cm, .height = 5000_cm});
    EXPECT((!meshOf(doc, evaluate(doc), {.particleDistance = 0.1_cm}).find(huge)->problem.empty()),
           "a mesh that would be enormous is refused");
}

// A mistyped width or parameter: nothing may be made for such a panel, or the memory runs out.
TEST_CASE("a panel of an absurd size is refused before anything is made for it") {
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
            EXPECT((mesh.problem.contains("this large")), "the panel says why it has no triangles");
            EXPECT((mesh.triangles.empty() && mesh.edges.empty() && mesh.points.size() <= 4), "and nothing was put along its edges");
        }
    }
}

TEST_CASE("a panel sewn to one of an absurd size is meshed as if it were alone") {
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
        EXPECT((cloth.find(fine)->problem.empty() && cloth.find(fine)->points.size() == alone.find(fine)->points.size()),
               "the small one is unharmed");
        EXPECT((cloth.stitches.empty()), "and nothing is sewn to cloth that is not there");
    }
}

TEST_CASE("a band sewn to two edges has a particle where they meet, and its stitches walk both sides the same way") {
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 60_cm, .height = 4_cm});
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 30_cm, .height = 50_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 30_cm, .height = 50_cm});
    // Both tops run right to left: walked backwards, each goes left to right, as the band's bottom does.
    doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                 .b = {SeamStretch::whole({front, frontRect.top()}, false), SeamStretch::whole({back, backRect.top()}, false)}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& bandMesh = *cloth.find(band);
    const EdgeParticles* bottom = bandMesh.along(bandRect.bottom());
    REQUIRE(bottom);
    EXPECT((std::ranges::any_of(bottom->points, [&](uint32_t p) { return std::abs(bandMesh.points[p].x - 30.0) < 1e-9; })),
           "the band's bottom has a particle at its middle");
    bool walked = !cloth.stitches.empty();
    for (const Stitch& stitch : cloth.stitches) {
        const double onBand = cloth.panels[stitch.panelA].points[stitch.pointA].x;
        const double onOther = cloth.panels[stitch.panelB].points[stitch.pointB].x;
        const bool toFront = cloth.panels[stitch.panelB].panel == front;
        walked = walked && std::abs(onBand - (toFront ? onOther : onOther + 30.0)) < 1e-6;
    }
    EXPECT(walked, "its first half meets the front, its second half the back, place for place");
}

TEST_CASE("a part of an edge has particles at its ends, and only it is sewn") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 10_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 20_cm, .height = 4_cm});
    doc.add(
        Seam{.a = {{panel, {rect.bottom(), 0.25}, {rect.bottom(), 0.75}, true}}, .b = {SeamStretch::whole({band, bandRect.top()}, false)}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& mesh = *cloth.find(panel);
    const EdgeParticles* bottom = mesh.along(rect.bottom());
    REQUIRE(bottom);
    const auto at = [&](double x) {
        return std::ranges::any_of(bottom->points, [&](uint32_t p) { return std::abs(mesh.points[p].x - x) < 1e-9; });
    };
    EXPECT((at(10.0) && at(30.0)), "a particle where the part starts and where it ends");
    EXPECT((cloth.stitches.size() == 11), "the part's 10 pieces are sewn to the band's 10");
    bool along = true;
    for (const Stitch& stitch : cloth.stitches) {
        along = along && std::abs(cloth.panels[stitch.panelA].points[stitch.pointA].x - 10.0 -
                                  cloth.panels[stitch.panelB].points[stitch.pointB].x) < 1e-6;
    }
    EXPECT(along, "from 10 cm to 30 cm along the edge, to the band from its left end to its right");
}

TEST_CASE(
    "a dart inside a panel is a hole in its mesh, with particles along its four legs that pair up when they are sewn; so too beside a crease") {
    for (const bool creased : {false, true}) {
        INFO((creased ? "with a crease" : "without a crease"));
        Document doc;
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<Rect> rect = doc.add(back, Rect{.width = 40_cm, .height = 30_cm});
        const OpRef<Dart> dart = doc.add(
            back, Dart{.at = {rect.bottom(), 20_cm}, .width = 4_cm, .height = 22_cm, .depth = 1_cm, .fromEdge = 14_cm, .tail = -1_cm});
        doc.add(Seam{.a = {SeamStretch::whole({back, dart.firstTailLeg()}), SeamStretch::whole({back, dart.firstLeg()})},
                     .b = {SeamStretch::whole({back, dart.secondTailLeg()}, false), SeamStretch::whole({back, dart.secondLeg()}, false)}});
        if (creased) {
            const OpRef<LineBetween> line = lineOnEdges(doc, back, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.top(), 0.75});
            doc.add(back, Crease{.line = line.line(), .angle = 90_deg});
        }
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
        REQUIRE((cloth.panels.size() == 1 && cloth.panels[0].problem.empty()));
        const PanelMesh& mesh = cloth.panels[0];
        // The diamond is 4 cm wide and 22 cm long: half of that is its area.
        EXPECT((std::abs(mesh.area() - (1200.0 - 44.0)) < 1e-6), "the triangles cover the rectangle but for the dart");
        EXPECT((watertight(mesh)), "no side is shared by more than two triangles");
        for (const auto& t : mesh.triangles) {
            const Vec2 middle = (mesh.points[t[0]] + mesh.points[t[1]] + mesh.points[t[2]]) * (1.0 / 3.0);
            EXPECT((encloses(shapes[back], middle)), "no triangle lies in the dart");
        }
        for (const EdgeRef& leg : {dart.firstLeg(), dart.secondLeg(), dart.firstTailLeg(), dart.secondTailLeg()}) {
            EXPECT((mesh.along(leg) && mesh.along(leg)->points.size() >= 10), "each leg has its particles");
        }
        EXPECT((!mesh.along(dart.wayIn()) && !mesh.along(dart.wayOut())), "the slits in and out have none: the cloth is whole there");
        EXPECT((mesh.along(dart.firstLeg())->points.back() == mesh.along(dart.secondLeg())->points.front()),
               "the two legs share the particle at the tip");
        EXPECT((mesh.along(dart.firstTailLeg())->points.front() == mesh.along(dart.secondTailLeg())->points.back()),
               "the two tail legs the one at the tail");
        EXPECT((mesh.along(dart.firstTailLeg())->points.back() == mesh.along(dart.firstLeg())->points.front()),
               "and a tail leg and its leg the one at the widest place");
        EXPECT((mesh.along(rect.bottom())->points.back() == mesh.along(dart.after(rect.bottom()))->points.front()),
               "the hem is one line of particles through the foot");
        double widest = 0.0;
        for (const Stitch& s : cloth.stitches) {
            const Vec2 a = mesh.points[s.pointA];
            const Vec2 b = mesh.points[s.pointB];
            EXPECT((std::abs(a.y - b.y) < 1e-6 && std::abs((a.x + b.x) / 2.0 - 20.0) < 1e-6), "each stitch goes straight across the dart");
            widest = std::max(widest, length(a - b));
        }
        EXPECT((cloth.stitches.size() >= 18), "the legs are stitched to each other from the tail to the tip");
        EXPECT_NEAR(widest, 4.0, "the longest stitch is as long as the dart is wide");
    }
}

TEST_CASE("a cut is passed on through a seam: an edge sewn whole to one and in half to another") {
    Document doc;
    const PanelId middle = doc.add(Panel{.name = "middle"});
    const OpRef<Rect> middleRect = doc.add(middle, Rect{.width = 40_cm, .height = 10_cm});
    const PanelId whole = doc.add(Panel{.name = "whole"});
    const OpRef<Rect> wholeRect = doc.add(whole, Rect{.width = 40_cm, .height = 10_cm});
    const PanelId half = doc.add(Panel{.name = "half"});
    const OpRef<Rect> halfRect = doc.add(half, Rect{.width = 20_cm, .height = 10_cm});
    const SeamId layer = doc.add(Seam::between({middle, middleRect.bottom()}, {whole, wholeRect.top()}));
    doc.add(Seam{.a = {{middle, {middleRect.bottom(), 0.0}, {middleRect.bottom(), 0.5}, true}},
                 .b = {SeamStretch::whole({half, halfRect.top()}, false)}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 3_cm});
    const PanelMesh& wholeMesh = *cloth.find(whole);
    const EdgeParticles* top = wholeMesh.along(wholeRect.top());
    REQUIRE(top);
    EXPECT((std::ranges::any_of(top->points, [&](uint32_t p) { return std::abs(wholeMesh.points[p].x - 20.0) < 1e-9; })),
           "the edge sewn whole gets a particle where the other seam ends on the edge it is sewn to");
    bool level = true;
    for (const Stitch& stitch : cloth.stitches) {
        if (stitch.seam == layer) {
            level = level && std::abs(cloth.panels[stitch.panelA].points[stitch.pointA].x -
                                      cloth.panels[stitch.panelB].points[stitch.pointB].x) < 1e-6;
        }
    }
    EXPECT(level, "and the whole seam still pairs place for place");
}

TEST_CASE("a stitch says whether its seam sews start to start") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const OpRef<Rect> first = doc.add(a, Rect{.width = 10_cm, .height = 10_cm});
    const PanelId b = doc.add(Panel{.name = "b"});
    const OpRef<Rect> second = doc.add(b, Rect{.width = 10_cm, .height = 10_cm});
    const SeamId plain = doc.add(Seam::between({a, first.right()}, {b, second.left()}));
    doc.add(Seam{.a = {SeamStretch::whole({a, first.top()})}, .b = {SeamStretch::whole({b, second.top()})}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    REQUIRE(!mesh.stitches.empty());
    bool right = true;
    for (const Stitch& stitch : mesh.stitches) {
        right = right && stitch.reversed == !(stitch.seam == plain);
    }
    EXPECT(right, "as its seam has it");
}

// A closed edge gets at least three pieces, and so does what is sewn to it.
TEST_CASE("a seam to a very small circle sews it") {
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

TEST_CASE(
    "a pleat with no hip line is two creases to the cloth, folded right back: its fold and its inner fold are sides of triangles, and a band is sewn to what shows") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 4_cm});
    doc.add(Seam::between({band, bandRect.bottom()}, {panel, rect.top()}));
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& mesh = *cloth.find(panel);
    REQUIRE(mesh.problem.empty());
    EXPECT((std::abs(mesh.area() - 36.0 * 20.0) < 1e-6 && watertight(mesh)), "the triangles cover the widened panel");
    EXPECT((mesh.creases.size() == 4 && !mesh.hinges.empty()), "a crease for each of the two pleats' fold and inner fold");
    std::vector<double> lines;  // where the creases stand across the panel
    bool back = true;
    bool each = true;
    for (const CreaseLine& crease : mesh.creases) {
        lines.push_back(crease.start.x);
        back = back && std::abs(std::abs(crease.angle) - 180.0) < 1e-9 && crease.across;
        each = each && std::abs(crease.start.x - crease.end.x) < 1e-9;
    }
    EXPECT((back && each), "each folds the cloth right back, from the pleated edge straight to the side across");
    std::ranges::sort(lines);
    // The pleats' lines stand at 18, 15 and 12 and at 0, -3 and -6 across the panel (the top runs from the right).
    EXPECT((lines.size() == 4 && std::abs(lines[1] - lines[0]) < 3.0 + 1e-9 && std::abs(lines[1] - lines[0]) > 3.0 - 1e-9 &&
            std::abs(lines[3] - lines[2] - 3.0) < 1e-9),
           "a pleat's two creases are its depth apart, 3 cm");
    EXPECT((mesh.creases[0].angle * mesh.creases[1].angle < 0.0), "the fold that shows turns the cloth one way, the inner fold the other");
    const auto particleAt = [&](const EdgeRef& edge, double x) {
        const EdgeParticles* along = mesh.along(edge);
        return along && std::ranges::any_of(along->points, [&](uint32_t p) { return std::abs(mesh.points[p].x - x) < 1e-9; });
    };
    bool ends = true;
    bool across = false;
    for (const double x : lines) {
        ends = ends && particleAt(rect.top(), x) && particleAt(rect.bottom(), x);
    }
    EXPECT(ends, "a particle where each line meets the top and the bottom");
    for (const auto& t : mesh.triangles) {
        for (const double x : lines) {
            const auto [low, high] = std::ranges::minmax({mesh.points[t[0]].x, mesh.points[t[1]].x, mesh.points[t[2]].x});
            across = across || (low < x - 1e-9 && high > x + 1e-9);
        }
    }
    EXPECT((!across), "no triangle lies across a crease");

    // Where on the band the top's particle at `x` is sewn; nothing if it is not sewn.
    const std::size_t skirt = 0;
    const auto sewnTo = [&](double x) -> std::optional<Vec2> {
        for (const Stitch& stitch : cloth.stitches) {
            const bool onA = stitch.panelA == skirt;
            const uint32_t own = onA ? stitch.pointA : stitch.pointB;
            const uint32_t other = onA ? stitch.pointB : stitch.pointA;
            const PanelMesh& otherPanel = cloth.panels[onA ? stitch.panelB : stitch.panelA];
            if (std::abs(mesh.points[own].x - x) < 1e-9 && std::abs(mesh.points[own].y - 20.0) < 1e-9) {
                return otherPanel.points[other];
            }
        }
        return std::nullopt;
    };
    bool shown = !cloth.stitches.empty();
    for (const uint32_t p : mesh.along(rect.top())->points) {
        const double x = mesh.points[p].x;
        const bool hidden = (x > 12.0 + 1e-9 && x < 18.0 - 1e-9) || (x > -6.0 + 1e-9 && x < 0.0 - 1e-9);
        if (hidden) {
            shown = shown && !sewnTo(x);
        }
    }
    EXPECT(shown, "nothing a pleat folds away is sewn");
    const auto onePlace = [&](double a, double b) {
        const std::optional<Vec2> first = sewnTo(a);
        const std::optional<Vec2> second = sewnTo(b);
        return first && second && length(*first - *second) < 1e-9;
    };
    EXPECT((onePlace(18.0, 12.0) && onePlace(0.0, -6.0)), "both ends of a folded-away stretch are sewn to one place of the band");
    EXPECT((std::ranges::none_of(cloth.stitches, [](const Stitch& stitch) { return stitch.seam == SeamId{}; })),
           "with no hip line nothing stitches a pleat down: every stitch is the seam's");
}

TEST_CASE(
    "a pleat's creases turn and hold the cloth as its Pleats layer says, a fold with a Crease of its own as that says, and all of them are laid shut") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats =
        doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .angle = 150_deg, .hold = 0.5, .opens = 60_deg});
    doc.add(panel, Crease{.line = pleats.fold(2), .angle = 90_deg});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
    const PanelMesh& mesh = *cloth.find(panel);
    REQUIRE(mesh.problem.empty());
    REQUIRE(mesh.creases.size() == 4);
    const double own = linesOf(shapes[panel].pleats[1]).fold[0].x;
    for (const CreaseLine& crease : mesh.creases) {
        // Each runs between the pleated edge, at y 20, and the side across.
        const double atEdge = crease.start.y > crease.end.y ? crease.angle : crease.endAngle;
        const double across = crease.start.y > crease.end.y ? crease.endAngle : crease.angle;
        if (std::abs(crease.start.x - own) < 1e-6) {
            EXPECT((std::abs(atEdge + 90.0) < 1e-9 && std::abs(across + 90.0) < 1e-9 && crease.hold == 1.0),
                   "the fold with a Crease of its own is a right angle all the way, held firmly");
        } else {
            EXPECT((std::abs(std::abs(atEdge) - 150.0) < 1e-9 && std::abs(std::abs(across) - 90.0) < 1e-9 && crease.hold == 0.5),
                   "the others turn 150 degrees at the pleated edge and 60 less at the side across, held half as firmly");
        }
        EXPECT((crease.laidShut && crease.across), "each is laid shut, folded right back, whatever it is pressed to");
    }

    doc.set(pleats, &Pleats::hold, Expr(0.0));
    doc.set(pleats, &Pleats::angle, Expr(0.0));
    doc.set(pleats, &Pleats::opens, Expr(0.0));
    const ClothMesh loose = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    EXPECT((std::ranges::all_of(loose.find(panel)->creases, [](const CreaseLine& crease) { return crease.laidShut && crease.across; })),
           "folds that are not pressed at all are laid shut too");
}

TEST_CASE("a pleat with a hip line that is not stitched is two creases bent at the hip line and nothing else: no stitch holds it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE((mesh.problem.empty() && watertight(mesh)));
    EXPECT(cloth.stitches.empty(), "the hip line shapes the pattern only: no stitch holds a pleat that is not stitched");
    EXPECT((mesh.creases.size() == 8), "each pleat's fold and inner fold in two pieces, to the hip line and from it");
    EXPECT((std::ranges::count(mesh.creases, true, &CreaseLine::across) == 4),
           "the arrangement lays the panel folded along the pieces under the hip line");
}

TEST_CASE(
    "a pleat is stitched down as far across from the pleated edge as it says: short of the hip line, past it, all the way, and with no hip line") {
    // 24 cm wide and 20 cm high, two pleats 3 cm deep; with a hip line they are fitted to 30 cm 8 cm down.
    // How far down the stitches reach, and whether each sews a particle of a fold to one as far down.
    struct Stitched {
        double reach = 0.0;
        std::size_t stitches = 0;
        bool level = true, meshed = false;
        std::size_t across = 0;
    };
    const auto stitched = [](double hipDown, double down) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
        doc.add(panel, Pleats{.edge = rect.top(),
                              .count = 2,
                              .depth = 3_cm,
                              .hipDown = Expr(hipDown),
                              .hipWidth = Expr(hipDown > 0.0 ? 30.0 : 0.0),
                              .stitchedDown = Expr(down)});
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        const double top = bounds(shapes.panels[0].pattern)->max.y;
        const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
        const PanelMesh& mesh = cloth.panels[0];
        Stitched found{.stitches = cloth.stitches.size(), .meshed = mesh.problem.empty() && watertight(mesh)};
        found.across = static_cast<std::size_t>(std::ranges::count(mesh.creases, true, &CreaseLine::across));
        for (const Stitch& stitch : cloth.stitches) {
            found.reach = std::max(found.reach, top - mesh.points[stitch.pointA].y);
            found.level = found.level && std::abs(mesh.points[stitch.pointA].y - mesh.points[stitch.pointB].y) < 1e-6 &&
                          stitch.pointA != stitch.pointB;
        }
        return found;
    };
    const Stitched none = stitched(8, 0);
    const Stitched half = stitched(8, 4);
    const Stitched toTheHip = stitched(8, 8);
    const Stitched past = stitched(8, 14);
    const Stitched all = stitched(8, 100);
    const Stitched noHip = stitched(0, 5);
    const Stitched noHipAll = stitched(0, 20);
    std::printf(
        "      stitched down: 4 of 8 cm reach %.2f (%zu stitches), 8: %.2f (%zu), 14: %.2f (%zu), all the way: %.2f (%zu); no hip line, 5 cm: %.2f (%zu)\n",
        half.reach, half.stitches, toTheHip.reach, toTheHip.stitches, past.reach, past.stitches, all.reach, all.stitches, noHip.reach,
        noHip.stitches);
    EXPECT((none.stitches == 0), "0 cm sews nothing");
    EXPECT((std::abs(half.reach - 4.0) < 1e-6 && std::abs(toTheHip.reach - 8.0) < 1e-6),
           "short of the hip line the stitches end there; at it, at the hip line");
    EXPECT((std::abs(past.reach - 14.0) < 1e-6 && std::abs(all.reach - 20.0) < 1e-6),
           "past the hip line they go on down the fold, and no further than the panel");
    EXPECT((std::abs(noHip.reach - 5.0) < 1e-6 && std::abs(noHipAll.reach - 20.0) < 1e-6), "with no hip line too");
    EXPECT((half.stitches < toTheHip.stitches && toTheHip.stitches < past.stitches && past.stitches < all.stitches),
           "the further down, the more stitches");
    for (const Stitched& one : {half, toTheHip, past, all, noHip, noHipAll}) {
        EXPECT((one.meshed && one.level), "each stitch sews a particle of a fold to the one as far down the line it is laid on");
        EXPECT((one.across == 4), "and the arrangement still lays the panel folded along each fold once");
    }
}

TEST_CASE(
    "a pleat stitched down to its hip line is two creases bent at the hip line, stitched down from the pleated edge to the hip line: each particle of its fold is sewn to the one as far down the line it is laid on") {
    // 24 cm wide and 20 cm high, two pleats 3 cm deep fitted to 30 cm 8 cm down.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm, .stitchedDown = 8_cm});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE((mesh.problem.empty() && watertight(mesh)));
    EXPECT(
        (mesh.creases.size() == 10),
        "each pleat's fold and inner fold in two pieces, to the hip line and from it, and the line the fold is laid on down to the hip line");
    const auto has = [&](Vec2 from, Vec2 to) {
        return std::ranges::find_if(
            mesh.creases, [&](const CreaseLine& crease) { return length(crease.start - from) < 1e-6 && length(crease.end - to) < 1e-6; });
    };
    // How far a point is down a line from `from` to `to`, as a share of it; nothing for a point off the line.
    const auto downTheLine = [](Vec2 from, Vec2 to, Vec2 point) -> std::optional<double> {
        const Vec2 way = to - from;
        const double share = dot(point - from, way) / dot(way, way);
        if (share < -1e-6 || share > 1.0 + 1e-6 || length(from + way * share - point) > 1e-6) {
            return std::nullopt;
        }
        return share;
    };
    bool creased = true;
    bool hanging = true;
    bool laidOn = true;
    std::size_t stitched = 0;
    std::size_t onTheFolds = 0;
    for (const Pleat& pleat : shapes.panels[0].pattern.pleats) {
        const PleatLines lines = linesOf(pleat);
        for (const auto& [line, angle] : {std::pair{lines.fold, -180.0}, std::pair{lines.inner, 180.0}}) {
            const auto above = has(line[0], line[1]);
            const auto below = has(line[1], line[2]);
            creased = creased && above != mesh.creases.end() && below != mesh.creases.end() && above->angle == angle &&
                      below->angle == angle && above->hold == 1.0;
            hanging = hanging && creased && below->across && !above->across;
        }
        const auto on = has(lines.laidOn[0], lines.laidOn[1]);
        laidOn = laidOn && on != mesh.creases.end() && on->angle == 0.0 && on->hold == 0.0 && !on->across &&
                 has(lines.laidOn[1], lines.laidOn[2]) == mesh.creases.end();
        for (const Vec2 point : mesh.points) {
            onTheFolds += downTheLine(lines.fold[0], lines.fold[1], point) ? 1 : 0;
        }
        for (const Stitch& stitch : cloth.stitches) {
            const std::optional<double> fold = downTheLine(lines.fold[0], lines.fold[1], mesh.points[stitch.pointB]);
            const std::optional<double> under = downTheLine(lines.laidOn[0], lines.laidOn[1], mesh.points[stitch.pointA]);
            if (fold && under && std::abs(*fold - *under) < 1e-6 &&
                std::abs(stitch.under + 2.0 * apartWhenTouching(doc.get(FabricId{}).thickness, doc.get(FabricId{}).thickness)) < 1e-9) {
                ++stitched;
            }
        }
    }
    EXPECT(creased,
           "the fold turns the cloth right back towards its back, the inner fold towards its front, above the hip line and under it");
    EXPECT(hanging, "the arrangement lays the panel folded along the pieces under the hip line");
    EXPECT(laidOn, "the line the fold is laid on turns nothing, and ends at the hip line");
    EXPECT((std::ranges::all_of(cloth.stitches,
                                [](const Stitch& stitch) { return stitch.panelA == 0 && stitch.panelB == 0 && stitch.seam == SeamId{}; })),
           "the stitches are in the panel itself and are no seam's");
    EXPECT(
        (onTheFolds > 10 && stitched == onTheFolds && cloth.stitches.size() == stitched),
        "each particle of a fold above the hip line is sewn to the one as far down the line it is laid on, two layers in front of it, and nothing else");
}

TEST_CASE(
    "a pleat a split goes through is stitched down from one piece to the other, and a seam along the pleated edge is sewn through its layers in both, where the pieces are sewn to each other") {
    // 12 cm at the band, two pleats 3 cm deep stitched 8 cm down, split down the inner fold of the first pleat
    // from the right: its fold is in the piece cut off, the line it is laid on in the rest.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .stitchedDown = 8_cm});
    const OpRef<AddPoint> top = doc.add(panel, AddPoint{.at = {rect.top(), Expr(0.25)}});
    const OpRef<Line> down = doc.add(panel, Line{.from = top.corner(), .angle = 270_deg});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = down.line(), .keep = Cut::Side::Right});
    const PanelId piece = doc.add(Panel{.name = "piece"});
    doc.add(piece, Offcut{.of = cut});
    const SeamId split =
        doc.add(Seam{.a = {SeamStretch::whole({piece, cut.edge()})}, .b = {SeamStretch::whole({panel, cut.edge()}, false)}, .fold = 180});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 12_cm, .height = 4_cm});
    const SeamId waist =
        doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                     .b = {SeamStretch::whole({panel, top.after(rect.top())}, false), SeamStretch::whole({piece, rect.top()}, false)}});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const Pleat* through = nullptr;  // the pleat the split goes through, as the piece has it
    for (const Pleat& pleat : shapes[piece].pleats) {
        if (const PleatLines lines = linesOf(pleat); lines.inPanel[0] && !lines.inPanel[2]) {
            through = &pleat;
        }
    }
    REQUIRE(through != nullptr);
    const PleatLines lines = linesOf(*through);
    const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
    const PanelMesh& rest = *cloth.find(panel);
    const PanelMesh& cutOff = *cloth.find(piece);
    REQUIRE((rest.problem.empty() && cutOff.problem.empty()));
    const auto restIs = static_cast<uint32_t>(&rest - cloth.panels.data());
    const auto pieceIs = static_cast<uint32_t>(&cutOff - cloth.panels.data());
    std::size_t down8 = 0;
    std::size_t layers = 0;
    bool asFarDown = true;
    bool inPlace = true;
    for (const Stitch& stitch : cloth.stitches) {
        // A stitch that holds the fold down goes from the line it is laid on, in the rest, to the fold, in the piece.
        if (stitch.seam == SeamId{} && stitch.panelA == restIs && stitch.panelB == pieceIs) {
            const Vec2 on = cutOff.points[stitch.pointB];
            const Vec2 under = rest.points[stitch.pointA];
            ++down8;
            asFarDown =
                asFarDown && std::abs(on.x - lines.fold[0].x) < 1e-6 && std::abs(under.x - lines.laidOn[0].x) < 1e-6 &&
                std::abs(on.y - under.y) < 1e-6 && on.y > 12.0 - 1e-6 &&
                std::abs(stitch.under + 2.0 * apartWhenTouching(doc.get(FabricId{}).thickness, doc.get(FabricId{}).thickness)) < 1e-9;
            continue;
        }
        if (stitch.panelA != pieceIs || stitch.panelB != restIs) {
            continue;
        }
        const Vec2 on = cutOff.points[stitch.pointA];
        const Vec2 under = rest.points[stitch.pointB];
        if (stitch.seam == waist && stitch.under != 0.0) {
            ++layers;
            // The layer in the rest lies two layers under the piece's face, as far from the fold as from the line it is laid on.
            inPlace =
                inPlace &&
                std::abs(stitch.under - 2.0 * apartWhenTouching(doc.get(FabricId{}).thickness, doc.get(FabricId{}).thickness)) < 1e-9 &&
                std::abs(std::abs(on.x - lines.fold[0].x) - std::abs(under.x - lines.laidOn[0].x)) < 1e-6;
        }
    }
    std::printf(
        "      split pleat: %zu stitches hold it down across the two pieces, %zu sew the layer in the other piece to the band's seam\n",
        down8, layers);
    EXPECT(
        (down8 >= 8 && asFarDown),
        "each particle of the fold in the one piece is sewn to the one as far down the line in the other, 8 cm down, and held two layers in front of it");
    EXPECT((layers >= 3 && inPlace),
           "the band's seam sews the layer in the other piece two layers under the face of the piece with the fold");
    const auto acrossWith = [&](const Document& changed) {
        const ClothMesh mesh = meshOf(changed, evaluate(changed), {.particleDistance = 1_cm});
        return std::ranges::count_if(mesh.stitches,
                                     [](const Stitch& stitch) { return stitch.seam == SeamId{} && stitch.panelA != stitch.panelB; });
    };
    Document apart = doc;
    Seam off = apart.get(split);
    off.on = false;
    apart.set(split, off);
    EXPECT((acrossWith(apart) == 0), "with the seam between the pieces off, nothing stitches the one to the other");
}

TEST_CASE(
    "a pleated panel cut, curved or shortened after its pleats is meshed with its folds creased: a particle where each line ends, no triangle across a line") {
    // 24 cm wide and 20 cm high, two pleats 3 cm deep fitted to 30 cm 8 cm down and stitched; each edit comes after the pleats.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm, .stitchedDown = 8_cm});
    const auto meshedWithItsFolds = [&] {
        const Result shapes = evaluate(doc);
        if (!shapes.ok()) {
            return false;
        }
        const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
        const PanelMesh& mesh = cloth.panels[0];
        if (!mesh.problem.empty() || !watertight(mesh) || shapes.panels[0].pattern.pleats.size() != 2 || mesh.creases.size() != 10) {
            return false;
        }
        for (const Pleat& pleat : shapes.panels[0].pattern.pleats) {
            const PleatLines lines = linesOf(pleat);
            for (const std::array<Vec2, 3>& line : {lines.fold, lines.inner}) {
                // The outline is meshed as drawn, to 0.01 cm of a curve.
                if (std::ranges::none_of(mesh.points, [&](Vec2 p) { return length(p - line[2]) < 0.02; })) {
                    return false;
                }
                // Below the hip line the line runs straight down: no triangle lies across it there.
                for (const auto& t : mesh.triangles) {
                    const auto [left, right] = std::ranges::minmax({mesh.points[t[0]].x, mesh.points[t[1]].x, mesh.points[t[2]].x});
                    const auto [low, high] = std::ranges::minmax({mesh.points[t[0]].y, mesh.points[t[1]].y, mesh.points[t[2]].y});
                    if (left < line[1].x - 0.02 && right > line[1].x + 0.02 && high < line[1].y && low > line[2].y) {
                        return false;
                    }
                }
            }
        }
        return !cloth.stitches.empty();
    };
    REQUIRE(meshedWithItsFolds());

    const LineOnEdges slant = lineOnEdges(doc, panel, {rect.left(), 0.75}, {rect.right(), 0.5});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = slant.line.line(), .keep = Cut::Side::Left});
    EXPECT((meshedWithItsFolds()), "with the hem cut on a slant after the pleats");
    for (const OpId op : {OpId(cut), OpId(slant.line), OpId(slant.first), OpId(slant.second)}) {
        doc.remove(op);
    }

    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = rect.bottom(), .bulge = 3_cm});
    EXPECT((meshedWithItsFolds()), "with the hem curved out after the pleats");
    doc.set(curve, &Curve::bulge, Expr(-3_cm));
    EXPECT((meshedWithItsFolds()), "with the hem curved in after the pleats");
    doc.remove(curve);

    doc.add(panel, SetLength{.edge = rect.right(), .length = 15_cm, .keeping = SetLength::Keeping::End});
    EXPECT((meshedWithItsFolds()), "with a side made shorter from the hem after the pleats");
}

// #304
TEST_CASE(
    "a crease has a line of particles from one end to the other, its pieces sides of triangles; a line that is not creased has none") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.37}, {rect.right(), 0.63});
    const PanelMesh plain = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm}).panels[0];
    EXPECT((plain.hinges.empty() && plain.creases.empty()), "a line alone is no crease");

    doc.add(panel, Crease{.line = across.line.line(), .angle = 120_deg, .hold = 0.5});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE(mesh.problem.empty());
    REQUIRE(mesh.creases.size() == 1);
    EXPECT((mesh.creases[0].across && std::abs(mesh.creases[0].angle - 120.0) < 1e-9 && std::abs(mesh.creases[0].hold - 0.5) < 1e-9),
           "the crease is as the layer has it, across the panel");
    EXPECT((mesh.hinges.size() >= 14 && mesh.hinges.size() <= 16), "30 cm at about 2 cm apart is some 15 pieces");
    EXPECT((std::abs(mesh.area() - 1200.0) < 1e-6 && watertight(mesh)), "the triangles still cover the rectangle");
    // Every piece is the side of two triangles, on the line, one on either side of it.
    std::size_t shared = 0;
    for (const Hinge& hinge : mesh.hinges) {
        EXPECT((std::abs(mesh.points[hinge.a].y - 25.2) < 1e-6 && std::abs(mesh.points[hinge.b].y - 25.2) < 1e-6),
               "its particles lie on the line");
        std::size_t triangles = 0;
        for (const auto& t : mesh.triangles) {
            const bool hasA = t[0] == hinge.a || t[1] == hinge.a || t[2] == hinge.a;
            const bool hasB = t[0] == hinge.b || t[1] == hinge.b || t[2] == hinge.b;
            triangles += static_cast<std::size_t>(hasA && hasB);
        }
        shared += static_cast<std::size_t>(triangles == 2);
    }
    EXPECT((shared == mesh.hinges.size()), "no triangle lies across the line");
}

// #304
TEST_CASE("creases that cross each other give a panel no mesh, and say so") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    const LineOnEdges first = lineOnEdges(doc, panel, {rect.left(), 0.4}, {rect.right(), 0.6});
    const LineOnEdges second = lineOnEdges(doc, panel, {rect.top(), 0.4}, {rect.bottom(), 0.6});
    doc.add(panel, Crease{.line = first.line.line(), .angle = 90_deg});
    doc.add(panel, Crease{.line = second.line.line(), .angle = 90_deg});
    const PanelMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm}).panels[0];
    EXPECT((!mesh.problem.empty()), "two creases that cross cannot be meshed");
}

// #304
TEST_CASE("a crease that ends on an edge sewn to another panel gives the edge a particle there, and the sewn edges still pair up") {
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 30_cm});
    const LineOnEdges up = lineOnEdges(doc, left, {leftRect.bottom(), 0.31}, {leftRect.top(), 0.69});
    doc.add(left, Crease{.line = up.line.line()});
    const PanelId right = doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(Seam::between({left, leftRect.bottom()}, {right, rightRect.top()}));
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    REQUIRE((cloth.panels[0].problem.empty() && cloth.panels[1].problem.empty()));
    const PanelMesh& creased = cloth.panels[0];
    const EdgeParticles* bottom = creased.along(leftRect.bottom());
    REQUIRE(bottom != nullptr);
    const Vec2 end = creased.creases[0].start.y < 1e-6 ? creased.creases[0].start : creased.creases[0].end;
    EXPECT((std::ranges::any_of(bottom->points, [&](uint32_t i) { return length(creased.points[i] - end) < 1e-6; })),
           "the crease's end is a particle of the sewn edge");
    EXPECT((cloth.stitches.size() == bottom->points.size()), "every particle of the edge is sewn to one of the other");
}

TEST_CASE(
    "a seam along a pleated edge is sewn through the layers of each pleat: the two layers of cloth inside it are sewn to the cloth they lie under, a thickness and two under it") {
    // 12 cm at the band, two pleats 3 cm deep: 24 cm of cloth. A face is 6 cm wide, so a pleat's layers lie under the half of it beside the fold.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 12_cm, .height = 4_cm});
    const SeamId seam = doc.add(Seam::between({band, bandRect.bottom()}, {panel, rect.top()}));
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
    const PanelMesh& mesh = *cloth.find(panel);
    REQUIRE(mesh.problem.empty());
    const auto skirt = static_cast<uint32_t>(&mesh - cloth.panels.data());
    const double layer = apartWhenTouching(doc.get(FabricId{}).thickness, doc.get(FabricId{}).thickness);
    std::size_t through = 0;
    std::size_t hidden = 0;
    std::size_t sewn = 0;
    bool inPlace = true;
    for (const Pleat& pleat : shapes[panel].pleats) {
        const PleatLines lines = linesOf(pleat);
        const Vec2 fold = lines.fold[0];
        const Vec2 inner = lines.inner[0];
        const Vec2 laidOn = lines.laidOn[0];
        const double away = fold.x > inner.x ? 1.0 : -1.0;  // the cloth that shows lies on this side of the fold
        // The particles of the pleated edge inside the pleat: past the fold, up to the line it is laid on.
        for (uint32_t i = 0; i < mesh.points.size(); ++i) {
            const Vec2 at = mesh.points[i];
            if (std::abs(at.y - fold.y) > 1e-6 || (at.x - fold.x) * away > -1e-6 || (at.x - laidOn.x) * away < -1e-6) {
                continue;
            }
            ++hidden;
            sewn += std::ranges::any_of(
                        cloth.stitches,
                        [&](const Stitch& stitch) { return stitch.panelB == skirt && stitch.pointB == i && stitch.panelA == skirt; })
                        ? 1
                        : 0;
        }
        for (const Stitch& stitch : cloth.stitches) {
            if (stitch.under == 0.0 || stitch.panelA != skirt) {
                continue;
            }
            const Vec2 shows = mesh.points[stitch.pointA];
            const Vec2 under = mesh.points[stitch.pointB];
            const double along = (shows.x - fold.x) * away;
            if (along < -1e-6 || along > 3.0 + 1e-6 || (under.x - laidOn.x) * away < -1e-6 || (under.x - fold.x) * away > 1e-6) {
                continue;  // another pleat's
            }
            ++through;
            const bool middle = std::abs((fold.x - under.x) * away - along) < 1e-6 && std::abs(stitch.under - layer) < 1e-9;
            const bool bottom = std::abs((under.x - laidOn.x) * away - along) < 1e-6 && std::abs(stitch.under - 2.0 * layer) < 1e-9;
            inPlace = inPlace && stitch.panelB == skirt && stitch.seam == seam && std::abs(shows.y - fold.y) < 1e-6 &&
                      std::abs(under.y - fold.y) < 1e-6 && (middle || bottom);
        }
    }
    std::printf("      %zu stitches through the layers of two pleats; %zu of the %zu particles inside them are sewn\n", through, sewn,
                hidden);
    EXPECT((through >= 10), "each pleat's two layers are sewn, particle to particle, as far as the pleat is deep");
    EXPECT(
        inPlace,
        "each to the particle of the cloth that shows as far from the fold: the layer next to it a thickness under it, the other two, by the seam to the band");
    EXPECT((hidden >= 10 && sewn == hidden), "no particle of the pleated edge inside a pleat is left unsewn");
}

TEST_CASE(
    "a pleat beside the end of its panel is sewn to the cloth of the next panel that it lies under, round the band's two ends only where they are sewn together") {
    // Pleats 3 cm deep whose faces are 3 cm wide: 1.5 cm of the last one's layers lies under its own panel, and 1.5 cm under the next.
    for (const bool closed : {true, false}) {
        Document doc;
        const PanelId left = doc.add(Panel{.name = "left"});
        const PanelId right = doc.add(Panel{.name = "right"});
        const PanelId band = doc.add(Panel{.name = "band"});
        const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 9_cm, .height = 20_cm});
        const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 9_cm, .height = 20_cm});
        const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 18_cm, .height = 4_cm});
        doc.add(left, Pleats{.edge = leftRect.top(), .count = 3, .depth = 3_cm});
        doc.add(right, Pleats{.edge = rightRect.top(), .count = 3, .depth = 3_cm});
        if (closed) {
            doc.add(Seam::between({band, bandRect.left()}, {band, bandRect.right()}));
        }
        const SeamId seam =
            doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                         .b = {SeamStretch::whole({left, leftRect.top()}, false), SeamStretch::whole({right, rightRect.top()}, false)}});
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
        const auto leftIndex = static_cast<uint32_t>(cloth.find(left) - cloth.panels.data());
        const auto rightIndex = static_cast<uint32_t>(cloth.find(right) - cloth.panels.data());
        const double layer = apartWhenTouching(doc.get(FabricId{}).thickness, doc.get(FabricId{}).thickness);
        const auto sewnUnder = [&](uint32_t shows, uint32_t under) {
            return std::ranges::count_if(cloth.stitches, [&](const Stitch& stitch) {
                return stitch.panelA == shows && stitch.panelB == under && stitch.seam == seam &&
                       (std::abs(stitch.under - layer) < 1e-9 || std::abs(stitch.under - 2.0 * layer) < 1e-9);
            });
        };
        const auto one = sewnUnder(leftIndex, rightIndex);
        const auto two = sewnUnder(rightIndex, leftIndex);
        std::printf("      pleats of two panels on a band %s: %td and %td stitches through layers go from one panel to the other\n",
                    closed ? "sewn round" : "that is open", one, two);
        EXPECT((std::max(one, two) >= 4),
               "the two layers of the pleat at the side seam are sewn to the next panel, at their inner fold and on the way to it");
        EXPECT((std::min(one, two) == (closed ? std::max(one, two) : 0)),
               "so are those where the ends of a closed band meet; with the band open nothing lies over them");
    }
}

TEST_CASE("a cut that one side of a seam has and the other is too near a cut of its own to take sews no particle to two places") {
    // The cloth that shows of each pleat is 3 cm wide and its layers 2.5 cm deep: they end half a centimetre
    // before the next pleat, a quarter of the particle distance, where an edge may or may not take a cut.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 4, .depth = 2.5_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 12_cm, .height = 4_cm});
    doc.add(Seam::between({band, bandRect.bottom()}, {panel, rect.top()}));
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& skirt = *cloth.find(panel);
    const auto bandIndex = static_cast<uint32_t>(cloth.find(band) - cloth.panels.data());
    // Where one pleat ends and the next begins, a particle of the band is sewn to both sides of the 5 cm of
    // cloth inside the pleat, give or take the quarter of the particle distance a cut may be off.
    std::size_t sewn = 0;
    std::size_t acrossAPleat = 0;
    std::size_t twoPlaces = 0;
    for (const Stitch& one : cloth.stitches) {
        for (const Stitch& other : cloth.stitches) {
            // The skirt's edge laps under the band's: those are the stitches edge to edge.
            if (one.lap == 0.0 || other.lap == 0.0 || one.panelA != bandIndex || other.panelA != bandIndex || one.pointA != other.pointA) {
                continue;
            }
            ++sewn;
            const double apart = length(skirt.points[one.pointB] - skirt.points[other.pointB]);
            acrossAPleat += apart > 4.4 ? 1 : 0;
            twoPlaces += apart > 1e-6 && apart <= 4.4 ? 1 : 0;
        }
    }
    std::printf(
        "      %zu times a particle of the band is sewn to two places of the cloth that shows, %zu times to both sides of a pleat\n",
        twoPlaces, acrossAPleat);
    EXPECT((sewn >= 5 && acrossAPleat >= 2), "the band is sewn to the skirt, over its pleats");
    EXPECT((twoPlaces == 0), "each particle of the band is sewn to one place of the cloth that shows beside a fold");
}

TEST_CASE("each panel's cloth is as thick as the fabric it is cut from") {
    Document doc;
    const PanelId thin = doc.add(Panel{.name = "thin"});
    const PanelId thick = doc.add(Panel{.name = "thick", .fabric = doc.add(Fabric{.thickness = 0.4})});
    for (const PanelId panel : {thin, thick}) {
        doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
    }
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    EXPECT((cloth.find(thin)->thickness == 0.1 && cloth.find(thick)->thickness == 0.4), "1 mm and 4 mm");
}

TEST_CASE(
    "the edge of a pleated piece laps under what its seam sews it to: every stitch of that seam holds it in from the other edge, a layer under it; a seam with no pleats is sewn edge to edge") {
    Document doc;
    doc.set(FabricId{}, Fabric{.thickness = 0.1});
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 4_cm});
    // The skirt is the seam's first side: which side laps under is told by the pleats, not by the order.
    const SeamId pleated = doc.add(Seam::between({panel, rect.top()}, {band, bandRect.bottom()}));
    const PanelId plain = doc.add(Panel{.name = "plain"});
    const OpRef<Rect> plainRect = doc.add(plain, Rect{.width = 24_cm, .height = 4_cm});
    const SeamId flat = doc.add(Seam::between({band, bandRect.top()}, {plain, plainRect.bottom()}));
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    const auto bandIndex = static_cast<uint32_t>(cloth.find(band) - cloth.panels.data());
    const auto skirtIndex = static_cast<uint32_t>(cloth.find(panel) - cloth.panels.data());
    std::size_t lapped = 0;
    std::size_t edgeToEdge = 0;
    std::size_t throughLayers = 0;
    std::size_t plainStitches = 0;
    bool underTheBand = true;
    for (const Stitch& stitch : cloth.stitches) {
        if (stitch.seam == flat) {
            ++plainStitches;
            edgeToEdge += stitch.lap == 0.0 && stitch.under == 0.0 ? 1 : 0;
        }
        if (stitch.seam != pleated) {
            continue;
        }
        if (stitch.panelA == skirtIndex && stitch.panelB == skirtIndex) {
            throughLayers += stitch.lap == 0.0 && stitch.under > 0.0 ? 1 : 0;
            continue;
        }
        ++lapped;
        underTheBand = underTheBand && stitch.panelA == bandIndex && stitch.panelB == skirtIndex && std::abs(stitch.lap - 0.3) < 1e-9 &&
                       std::abs(stitch.under - apartWhenTouching(0.1, 0.1)) < 1e-9;
    }
    std::printf(
        "      %zu stitches lap the skirt under the band, %zu go through the layers, %zu of %zu of the plain seam are edge to edge\n",
        lapped, throughLayers, edgeToEdge, plainStitches);
    EXPECT((lapped >= 8 && underTheBand),
           "every stitch from the band to the skirt holds the skirt 3 mm in from the band's edge, a layer under it");
    EXPECT((throughLayers >= 8), "the layers of the pleats are sewn to the cloth that shows as before, not lapped");
    EXPECT((plainStitches >= 8 && edgeToEdge == plainStitches), "a seam with no pleats is sewn edge to edge");
}

TEST_CASE("an edge with pleats that no seam is sewn to has no stitch through their layers") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    EXPECT(cloth.stitches.empty(), "the pleats are free at an edge that is not sewn");
}

TEST_CASE("a seam's fold that opens gives its stitches less and less fold towards the seam's lower end, and less hold where it fades out") {
    // Two panels side by side, sewn along their sides of 30 cm: folded right back at the top, opening to nothing.
    const auto sewn = [](double fold, double opens, double hold) {
        Document doc;
        const PanelId a = doc.add(Panel{.name = "a"});
        const OpRef<Rect> first = doc.add(a, Rect{.width = 20_cm, .height = 30_cm});
        const PanelId b = doc.add(Panel{.name = "b", .at = {40, 0}});
        const OpRef<Rect> second = doc.add(b, Rect{.width = 20_cm, .height = 30_cm});
        Seam seam = Seam::between({a, first.right()}, {b, second.left()});
        seam.fold = fold, seam.opens = opens, seam.hold = hold;
        doc.add(seam);
        return meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    };
    const ClothMesh mesh = sewn(-180.0, 180.0, 0.5);
    REQUIRE(mesh.stitches.size() > 4);
    bool tapers = true;
    for (const Stitch& stitch : mesh.stitches) {
        const double up = mesh.panels[stitch.panelA].points[stitch.pointA].y;
        const double turned = 180.0 * up / 30.0;  // all of it at the top, nothing at the bottom
        tapers = tapers && std::abs(stitch.fold + turned) < 1e-6 && std::abs(stitch.hold - 0.5 * std::min(turned / 30.0, 1.0)) < 1e-6;
    }
    EXPECT(tapers,
           "each stitch folds as far as its place along the seam says, towards the back, and holds half as firmly, less under 30 degrees");
    const ClothMesh plain = sewn(0.0, 0.0, 1.0);
    EXPECT((std::ranges::all_of(plain.stitches, [](const Stitch& stitch) { return stitch.fold == 0.0 && stitch.hold == 1.0; })),
           "a seam with no fold has stitches that turn nothing");
}

TEST_CASE("a panel that keeps its particles has them whatever is done to the panels sewn to it, and is sewn at every one of them") {
    // A sleeve's cap sewn to two edges of different panels that meet at a shoulder, and a band sewn to both of those.
    Document doc;
    const PanelId sleeve = doc.add(Panel{.name = "sleeve"});
    const PanelId front = doc.add(Panel{.name = "front"});
    const PanelId back = doc.add(Panel{.name = "back"});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> cap = doc.add(sleeve, Rect{.width = 40_cm, .height = 20_cm});
    doc.add(sleeve, Curve{.edge = cap.top(), .bulge = 5_cm});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 40_cm, .height = 4_cm});
    doc.add(Seam{.a = {SeamStretch::whole({sleeve, cap.top()}, false)},
                 .b = {SeamStretch::whole({front, frontRect.bottom()}), SeamStretch::whole({back, backRect.bottom()})}});
    doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                 .b = {SeamStretch::whole({front, frontRect.top()}, false), SeamStretch::whole({back, backRect.top()}, false)}});
    const ClothMesh before = meshOf(doc, evaluate(doc));
    const PanelMesh& was = *before.find(sleeve);
    const std::vector<uint32_t>& capWas = was.along(cap.top())->points;

    const auto keeps = [&](const Document& changed, const char* what) {
        const Result shapes = evaluate(changed);
        const ClothMesh now = meshOf(changed, shapes, {.before = &before, .kept = {sleeve}});
        const PanelMesh& kept = *now.find(sleeve);
        INFO(what);
        EXPECT((kept.points == was.points && kept.triangles == was.triangles), "the same particles and triangles");
        EXPECT((meshOf(changed, shapes).find(sleeve)->points != was.points), "which it would not have been left with");
        const auto sleeveIndex = static_cast<uint32_t>(&kept - now.panels.data());
        EXPECT((std::ranges::all_of(capWas,
                                    [&](uint32_t point) {
                                        return std::ranges::any_of(now.stitches, [&](const Stitch& s) {
                                            return (s.panelA == sleeveIndex && s.pointA == point) ||
                                                   (s.panelB == sleeveIndex && s.pointB == point);
                                        });
                                    })),
               "each particle of its cap is sewn");
        // Every particle of the two edges is sewn to the cap, and the shoulder's corners to one place of it.
        for (const auto& [panel, edge] : {std::pair<PanelId, EdgeRef>{front, frontRect.bottom()}, {back, backRect.bottom()}}) {
            const auto index = static_cast<uint32_t>(now.find(panel) - now.panels.data());
            EXPECT((std::ranges::all_of(now.find(panel)->along(edge)->points,
                                        [&](uint32_t point) {
                                            return std::ranges::count_if(now.stitches, [&](const Stitch& s) {
                                                       return (s.panelA == sleeveIndex && s.panelB == index && s.pointB == point) ||
                                                              (s.panelB == sleeveIndex && s.panelA == index && s.pointA == point);
                                                   }) == 1;
                                        })),
                   "and each particle of what is sewn to it, once");
        }
        EXPECT((std::ranges::all_of(now.panels, [](const PanelMesh& mesh) { return mesh.problem.empty() && watertight(mesh); })),
               "all of them mesh");
    };
    const auto with = [&](const auto& change) {
        Document changed = doc;
        change(changed);
        return changed;
    };
    keeps(with([&](Document& d) { d.setParticleDistance(front, 0.7); }), "a finer front");
    keeps(with([&](Document& d) { d.set(frontRect, &Rect::width, 27_cm); }), "a wider front: the shoulder meets another place of the cap");
    keeps(with([&](Document& d) {
              d.set(frontRect, &Rect::width, 11.3_cm);
              d.set(backRect, &Rect::width, 90_cm);
          }),
          "a narrow front and a gathered back");
    keeps(with([&](Document& d) {
              d.setParticleDistance(front, 9.0);
              d.setParticleDistance(back, 9.0);
              d.set(frontRect, &Rect::width, 25_cm);
          }),
          "coarser ones");
}

TEST_CASE("a panel that keeps its particles is meshed anew once its own outline or particle distance is another") {
    Document doc;
    const PanelId kept = doc.add(Panel{.name = "kept"});
    const PanelId other = doc.add(Panel{.name = "other"});
    const OpRef<Rect> rect = doc.add(kept, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<Rect> otherRect = doc.add(other, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(Seam::between({kept, rect.right()}, {other, otherRect.left()}));
    const ClothMesh before = meshOf(doc, evaluate(doc));
    const auto asAnew = [&](const Document& changed) {
        const Result shapes = evaluate(changed);
        return meshOf(changed, shapes, {.before = &before, .kept = {kept}}).find(kept)->points ==
               meshOf(changed, shapes).find(kept)->points;
    };
    Document wider = doc;
    wider.set(rect, &Rect::width, 24_cm);
    EXPECT(asAnew(wider), "another outline");
    Document finer = doc;
    finer.setParticleDistance(kept, 1.0);
    EXPECT(asAnew(finer), "another distance");
    Document creased = doc;
    creased.add(kept, Crease{.line = creased.add(kept, Line{.from = rect.bottomLeft(), .angle = 80_deg}).line()});
    EXPECT(asAnew(creased), "a crease that ends on the outline where it has no particle");
}

TEST_CASE("a seam sewn anew to part of an edge that keeps its particles starts and ends at the nearest of them") {
    Document doc;
    const PanelId kept = doc.add(Panel{.name = "kept"});
    const PanelId pocket = doc.add(Panel{.name = "pocket"});
    const OpRef<Rect> rect = doc.add(kept, Rect{.width = 40_cm, .height = 20_cm});
    const OpRef<Rect> pocketRect = doc.add(pocket, Rect{.width = 15_cm, .height = 5_cm});
    const ClothMesh before = meshOf(doc, evaluate(doc));
    doc.add(Seam{.a = {{kept, {rect.bottom(), 0.27}, {rect.bottom(), 0.64}, true}},
                 .b = {SeamStretch::whole({pocket, pocketRect.top()}, false)}});
    const ClothMesh now = meshOf(doc, evaluate(doc), {.before = &before, .kept = {kept}});
    EXPECT((now.find(kept)->points == before.find(kept)->points), "it keeps them");
    // 10.8 cm to 25.6 cm, with a particle every 2 cm.
    double first = 1e9;
    double last = -1e9;
    for (const Stitch& stitch : now.stitches) {
        first = std::min(first, now.panels[stitch.panelA].points[stitch.pointA].x),
        last = std::max(last, now.panels[stitch.panelA].points[stitch.pointA].x);
    }
    EXPECT_NEAR(first, 10.0, 1e-6);
    EXPECT_NEAR(last, 26.0, 1e-6);
    EXPECT((now.stitches.size() == 9 && now.find(pocket)->along(pocketRect.top())->points.size() == 9),
           "and the whole of the other edge is sewn between");
}

TEST_CASE("cloth through the layer it is sewn under is counted where a seam laps, not where two edges meet or layers only touch") {
    // A triangle at the back of another, one corner sewn to it. `behind`: how far the corners not sewn lie behind it.
    const auto counted = [](double under, double lap, double behind) {
        ClothMesh mesh;
        for (int p = 0; p < 2; ++p) {
            mesh.panels.emplace_back().triangles = {{0, 1, 2}};
        }
        mesh.stitches.push_back({.panelA = 0, .pointA = 0, .panelB = 1, .pointB = 0, .seam = {}, .under = under, .lap = lap});
        const Placement now{{{0, 0, 0}, {4, 0, 0}, {0, 4, 0}}, {{1, 1, -0.3}, {2, 1, -behind}, {1, 2, -behind}}};
        REQUIRE(crossings(mesh, now) == 0);
        return crossingPairs(mesh, now, CrossingAt::Lap).size();
    };
    EXPECT(counted(0.3, 0.0, -0.3) == 1, "a layer held under another that comes out through it");
    EXPECT(counted(0.0, 1.0, -0.3) == 1, "and one that laps under it");
    EXPECT(counted(0.3, 1.0, 0.3) == 0, "a layer that lies under the other as it should goes through nothing");
    EXPECT(counted(0.3, 1.0, -0.005) == 0, "one that touches it does not either");
    EXPECT(counted(0.0, 0.0, -0.3) == 0, "two edges sewn to each other meet there");
}
