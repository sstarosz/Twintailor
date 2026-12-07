// Unit tests of Mesh.cpp: panels become triangles; sewn edges get particles that pair up.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Lines.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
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

    doc.set(seam, Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})}, .b = {SeamStretch::whole({skirt, skirtRect.top()})}});
    cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Vec2 twisted = cloth.find(skirt)->points[cloth.stitches.front().pointB];
    EXPECT((std::abs(twisted.x - 120.0) < 1e-9), "start to start, it meets the other end");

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

TEST_CASE("a band sewn to two edges has a particle where they meet, and its stitches walk both sides the same way")
{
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
    EXPECT((std::ranges::any_of(bottom->points, [&](uint32_t p) { return std::abs(bandMesh.points[p].x - 30.0) < 1e-9; })), "the band's bottom has a particle at its middle");
    bool walked = !cloth.stitches.empty();
    for (const Stitch& stitch : cloth.stitches) {
        const double onBand = cloth.panels[stitch.panelA].points[stitch.pointA].x, onOther = cloth.panels[stitch.panelB].points[stitch.pointB].x;
        const bool toFront = cloth.panels[stitch.panelB].panel == front;
        walked = walked && std::abs(onBand - (toFront ? onOther : onOther + 30.0)) < 1e-6;
    }
    EXPECT(walked, "its first half meets the front, its second half the back, place for place");
}

TEST_CASE("a part of an edge has particles at its ends, and only it is sewn")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 10_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 20_cm, .height = 4_cm});
    doc.add(Seam{.a = {{panel, {rect.bottom(), 0.25}, {rect.bottom(), 0.75}, true}}, .b = {SeamStretch::whole({band, bandRect.top()}, false)}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& mesh = *cloth.find(panel);
    const EdgeParticles* bottom = mesh.along(rect.bottom());
    REQUIRE(bottom);
    const auto at = [&](double x) { return std::ranges::any_of(bottom->points, [&](uint32_t p) { return std::abs(mesh.points[p].x - x) < 1e-9; }); };
    EXPECT((at(10.0) && at(30.0)), "a particle where the part starts and where it ends");
    EXPECT((cloth.stitches.size() == 11), "the part's 10 pieces are sewn to the band's 10");
    bool along = true;
    for (const Stitch& stitch : cloth.stitches)
        along = along && std::abs(cloth.panels[stitch.panelA].points[stitch.pointA].x - 10.0 - cloth.panels[stitch.panelB].points[stitch.pointB].x) < 1e-6;
    EXPECT(along, "from 10 cm to 30 cm along the edge, to the band from its left end to its right");
}

TEST_CASE("a cut is passed on through a seam: an edge sewn whole to one and in half to another")
{
    Document doc;
    const PanelId middle = doc.add(Panel{.name = "middle"});
    const OpRef<Rect> middleRect = doc.add(middle, Rect{.width = 40_cm, .height = 10_cm});
    const PanelId whole = doc.add(Panel{.name = "whole"});
    const OpRef<Rect> wholeRect = doc.add(whole, Rect{.width = 40_cm, .height = 10_cm});
    const PanelId half = doc.add(Panel{.name = "half"});
    const OpRef<Rect> halfRect = doc.add(half, Rect{.width = 20_cm, .height = 10_cm});
    const SeamId layer = doc.add(Seam::between({middle, middleRect.bottom()}, {whole, wholeRect.top()}));
    doc.add(Seam{.a = {{middle, {middleRect.bottom(), 0.0}, {middleRect.bottom(), 0.5}, true}}, .b = {SeamStretch::whole({half, halfRect.top()}, false)}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 3_cm});
    const PanelMesh& wholeMesh = *cloth.find(whole);
    const EdgeParticles* top = wholeMesh.along(wholeRect.top());
    REQUIRE(top);
    EXPECT((std::ranges::any_of(top->points, [&](uint32_t p) { return std::abs(wholeMesh.points[p].x - 20.0) < 1e-9; })),
           "the edge sewn whole gets a particle where the other seam ends on the edge it is sewn to");
    bool level = true;
    for (const Stitch& stitch : cloth.stitches)
        if (stitch.seam == layer) level = level && std::abs(cloth.panels[stitch.panelA].points[stitch.pointA].x - cloth.panels[stitch.panelB].points[stitch.pointB].x) < 1e-6;
    EXPECT(level, "and the whole seam still pairs place for place");
}

TEST_CASE("a stitch says whether its seam sews start to start")
{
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

TEST_CASE("a pleat's lines are sides of triangles, with particles where they meet the edges, and a band is sewn to what shows")
{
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
    EXPECT((mesh.pleats.size() == 2 && mesh.layerGap > 0.0), "the mesh knows its pleats");

    // The pleats' lines stand at these places across the panel (the top runs from the right).
    const std::vector<double> lines{18.0, 15.0, 12.0, 0.0, -3.0, -6.0};
    const auto particleAt = [&](const EdgeRef& edge, double x) {
        const EdgeParticles* along = mesh.along(edge);
        return along && std::ranges::any_of(along->points, [&](uint32_t p) { return std::abs(mesh.points[p].x - x) < 1e-9; });
    };
    bool ends = true, across = false;
    for (const double x : lines) ends = ends && particleAt(rect.top(), x) && particleAt(rect.bottom(), x);
    EXPECT(ends, "a particle where each line meets the top and the bottom");
    for (const auto& t : mesh.triangles)
        for (const double x : lines) {
            const auto [low, high] = std::ranges::minmax({mesh.points[t[0]].x, mesh.points[t[1]].x, mesh.points[t[2]].x});
            across = across || (low < x - 1e-9 && high > x + 1e-9);
        }
    EXPECT((!across), "no triangle lies across a line of a pleat");

    // Where on the band the top's particle at `x` is sewn; nothing if it is not sewn.
    const std::size_t skirt = 0;
    const auto sewnTo = [&](double x) -> std::optional<Vec2> {
        for (const Stitch& stitch : cloth.stitches) {
            const bool onA = stitch.panelA == skirt;
            const uint32_t own = onA ? stitch.pointA : stitch.pointB, other = onA ? stitch.pointB : stitch.pointA;
            const PanelMesh& otherPanel = cloth.panels[onA ? stitch.panelB : stitch.panelA];
            if (std::abs(mesh.points[own].x - x) < 1e-9 && std::abs(mesh.points[own].y - 20.0) < 1e-9) return otherPanel.points[other];
        }
        return std::nullopt;
    };
    bool shown = !cloth.stitches.empty();
    for (const uint32_t p : mesh.along(rect.top())->points) {
        const double x = mesh.points[p].x;
        const bool hidden = (x > 12.0 + 1e-9 && x < 18.0 - 1e-9) || (x > -6.0 + 1e-9 && x < 0.0 - 1e-9);
        if (hidden) shown = shown && !sewnTo(x);
    }
    EXPECT(shown, "nothing a pleat folds away is sewn");
    const auto onePlace = [&](double a, double b) {
        const std::optional<Vec2> first = sewnTo(a), second = sewnTo(b);
        return first && second && length(*first - *second) < 1e-9;
    };
    EXPECT((onePlace(18.0, 12.0) && onePlace(0.0, -6.0)), "both ends of a folded-away stretch are sewn to one place of the band");
}

TEST_CASE("a pleated panel cut, curved or shortened after its pleats is meshed with its folds pressed: a particle where each line ends, no triangle across a line")
{
    // 24 cm wide and 20 cm high, two pleats 3 cm deep at the top fitted to 30 cm 8 cm down; each edit comes after the pleats.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1.5_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    const auto meshedWithItsFolds = [&] {
        const Result shapes = evaluate(doc);
        if (!shapes.ok()) return false;
        const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
        const PanelMesh& mesh = cloth.panels[0];
        if (!mesh.problem.empty() || !watertight(mesh) || mesh.pleats.size() != 2) return false;
        for (const Pleat& pleat : mesh.pleats) {
            const PleatLines lines = linesOf(pleat);
            for (const std::array<Vec2, 3>& line : {lines.fold, lines.inner, lines.laidOn}) {
                // The outline is meshed as drawn, to 0.01 cm of a curve.
                if (std::ranges::none_of(mesh.points, [&](Vec2 p) { return length(p - line[2]) < 0.02; })) return false;
                // Below the hip line the line runs straight down: no triangle lies across it there.
                for (const auto& t : mesh.triangles) {
                    const auto [left, right] = std::ranges::minmax({mesh.points[t[0]].x, mesh.points[t[1]].x, mesh.points[t[2]].x});
                    const auto [low, high] = std::ranges::minmax({mesh.points[t[0]].y, mesh.points[t[1]].y, mesh.points[t[2]].y});
                    if (left < line[1].x - 0.02 && right > line[1].x + 0.02 && high < line[1].y && low > line[2].y) return false;
                }
            }
            // Pressed down to the hem: cloth hidden in the pleat beside where its lines end.
            const Vec2 hem = (pleat.farStart + pleat.farEnd) * 0.5;
            bool hidden = false;
            for (std::size_t i = 0; i < mesh.points.size(); ++i) hidden = hidden || (mesh.pressedIn[i] && length(mesh.points[i] - hem) < 1.5);
            if (!hidden) return false;
        }
        return !mesh.inTheFolds.empty();
    };
    REQUIRE(meshedWithItsFolds());

    const LineOnEdges slant = lineOnEdges(doc, panel, {rect.left(), 0.75}, {rect.right(), 0.5});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = slant.line, .keep = Cut::Side::Left});
    EXPECT((meshedWithItsFolds()), "with the hem cut on a slant after the pleats");
    for (const OpId op : {OpId(cut), OpId(slant.line), OpId(slant.first), OpId(slant.second)}) doc.remove(op);

    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = rect.bottom(), .bulge = 3_cm});
    EXPECT((meshedWithItsFolds()), "with the hem curved out after the pleats");
    doc.set(curve, &Curve::bulge, Expr(-3_cm));
    EXPECT((meshedWithItsFolds()), "with the hem curved in after the pleats");
    doc.remove(curve);

    doc.add(panel, SetLength{.edge = rect.right(), .length = 15_cm, .keeping = SetLength::Keeping::End});
    EXPECT((meshedWithItsFolds()), "with a side made shorter from the hem after the pleats");
}

// #304
TEST_CASE("a panel with upright creases is meshed in rows and columns, so that its folds run straight through the particles")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 30_cm});
    const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {5_cm, 0_cm}, .to = rect.topLeft(), .toOffset = {5_cm, 0_cm}});
    doc.add(panel, Crease{.line = line.line(), .angle = 90_deg});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE(mesh.problem.empty());
    std::set<long long> heights;
    for (const Vec2 point : mesh.points) heights.insert(std::llround(point.y * 1e6));
    EXPECT(heights.size() == 16, "every particle is on one of the rows 2 cm apart up the 30 cm, along the creases and between them alike");
    double tallest = 0.0;
    for (const auto& t : mesh.triangles) {
        const auto [low, high] = std::minmax({mesh.points[t[0]].y, mesh.points[t[1]].y, mesh.points[t[2]].y});
        tallest = std::max(tallest, high - low);
    }
    EXPECT_NEAR(tallest, 2.0, "each triangle lies between one row and the next");
}

// #304
TEST_CASE("pleats with no hip line are meshed in rows and columns, no coarser than 1.2 cm unless the panel has a particle distance of its own")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 30_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm});
    const auto rows = [&] {
        const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        std::set<long long> heights;
        for (const Vec2 point : cloth.panels[0].points) heights.insert(std::llround(point.y * 1e6));
        return heights.size();
    };
    EXPECT(rows() == 26, "30 cm in rows 1.2 cm apart");

    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> strip = doc.add(band, Rect{.width = 12_cm, .height = 12_cm});
    const auto ofTheBand = [&] { return meshOf(doc, evaluate(doc), {.particleDistance = 2_cm}).find(band)->points.size(); };
    const std::size_t alone = ofTheBand();
    doc.add(Seam::between({band, strip.bottom()}, {panel, rect.top()}));
    EXPECT(ofTheBand() > 2 * alone, "a band sewn to the pleats is as fine as they are");
    doc.setParticleDistance(panel, 2.0);
    EXPECT(rows() == 16, "and 2 cm apart when the panel says so");
}

// #304
TEST_CASE("pleats stay pleats, with no hinges, and only what they hide where they are sewn shut stands in its fold, whichever edge they are on")
{
    // Sewn shut 3 cm down from the pleated edge, which is at the top or at the bottom of a 30 cm panel.
    const auto folded = [](const PanelMesh& mesh, double edge) {
        std::size_t sewn = 0, below = 0;
        for (std::size_t i = 0; i < mesh.pressedIn.size(); ++i)
            if (mesh.pressedIn[i]) ++(std::abs(mesh.points[i].y - edge) < 3.0 + 1e-4 ? sewn : below);
        return sewn > 0 && below > sewn && mesh.inTheFolds.size() == sewn &&
               std::ranges::all_of(mesh.inTheFolds, [&](const PanelMesh::InTheFold& in) { return std::abs(mesh.points[in.point].y - edge) < 3.0 + 1e-4; });
    };
    for (const bool onTheBottom : {false, true}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 30_cm});
        doc.add(panel, Pleats{.edge = onTheBottom ? rect.bottom() : rect.top(), .count = 4, .depth = 3_cm});
        const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        const PanelMesh& mesh = cloth.panels[0];
        EXPECT((mesh.pleats.size() == 4 && mesh.creases.empty() && mesh.hinges.empty()), "four pleats, and no crease or hinge made of them");
        EXPECT((folded(mesh, onTheBottom ? 0.0 : 30.0)), "every particle hidden where a pleat is sewn shut stands in its fold, and none below");
    }

    // Cut half way down after the pleats, and split between two of them.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "short skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 30_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm});
    Document split = doc;
    const LineOnEdges hem = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
    doc.add(panel, Cut{.along = hem.line.line(), .keep = Cut::Side::Left});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh cut = meshOf(doc, shapes, {.particleDistance = 2_cm});
    const bool kept = std::ranges::all_of(cut.panels[0].points, [](Vec2 p) { return p.y > 15.0 - 1e-6; });
    REQUIRE(kept);
    EXPECT((folded(cut.panels[0], 30.0)), "the cut skirt's pleats are folded where they are sewn");

    // 36 cm of cloth: the second pleat ends at 16.5 cm and the third starts at 19.5.
    const LineOnEdges down = lineOnEdges(split, panel, {rect.top(), 0.5}, {rect.bottom(), 0.5});
    const OpRef<Cut> through = split.add(panel, Cut{.along = down.line, .keep = Cut::Side::Left});
    const PanelId piece = split.add(Panel{.name = "piece"});
    split.add(piece, Offcut{.of = through});
    const Result pieces = evaluate(split);
    REQUIRE(pieces.ok());
    const ClothMesh both = meshOf(split, pieces, {.particleDistance = 2_cm});
    REQUIRE(both.panels.size() == 2);
    EXPECT((both.panels[0].problem.empty() && both.panels[1].problem.empty() && folded(both.panels[0], 30.0) && folded(both.panels[1], 30.0)),
           "split between two pleats, each piece has its own two folded");
}

TEST_CASE("cloth hidden in a pressed pleat knows its pleat, and the triangles at it are covered, with a hip line or without")
{
    // 24 cm at the top with two pleats 3 cm deep at the top: at the top their cloth runs from 12 to 18 cm and from -6 to 0 cm.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats = doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1.5_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE(mesh.pressedIn.size() == mesh.points.size());
    bool known = true;
    for (const uint32_t p : mesh.along(rect.top())->points) {
        const double x = mesh.points[p].x;
        const bool inFirst = x > 12.0 + 1e-9 && x < 18.0 - 1e-9, inSecond = x > -6.0 + 1e-9 && x < 0.0 - 1e-9;
        known = known && (inFirst || inSecond ? mesh.pressedIn[p].has_value() : !mesh.pressedIn[p].has_value());
        if (inFirst && inSecond) known = false;
    }
    EXPECT(known, "a particle of the top is hidden between a pleat's visible fold and where it is laid on, and not on those lines");
    std::size_t covered = 0;
    bool rightly = true;
    for (const auto& t : mesh.triangles) {
        const bool hidden = std::ranges::any_of(t, [&](uint32_t corner) { return mesh.pressedIn[corner].has_value(); });
        rightly = rightly && mesh.covered(t) == hidden;
        covered += mesh.covered(t) ? 1 : 0;
    }
    EXPECT((rightly && covered > 0 && covered < mesh.triangles.size()), "a triangle with a hidden corner is covered, and the face is not");

    doc.set(pleats, &Pleats::hipDown, Expr(0_cm));
    const ClothMesh open = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    EXPECT((std::ranges::any_of(open.panels[0].pressedIn, [](const std::optional<uint32_t>& in) { return in.has_value(); }) &&
            std::ranges::any_of(open.panels[0].triangles, [&](const auto& t) { return open.panels[0].covered(t); })),
           "without a hip line their cloth is hidden and covered too");
}

// #316
TEST_CASE("a pressed pleat 2 cm deep is meshed with rows of particles between its lines, across both its turns, down to the hem; a band sewn to its top gets none")
{
    // 24 cm at the top with two pleats 2 cm deep, fitted to 24 cm 8 cm down: 2 cm deep all the way, in a wool 5 mm thick.
    const auto meshed = [](bool banded) {
        Document doc;
        doc.set(Fabric{.thickness = 0.5_cm});
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 2_cm, .hipDown = 8_cm, .hipWidth = 24_cm});
        if (banded) {
            const PanelId band = doc.add(Panel{.name = "band"});
            const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 4_cm});
            doc.add(Seam::between({band, bandRect.bottom()}, {panel, rect.top()}));
        }
        return std::pair{meshOf(doc, evaluate(doc)), rect};
    };
    const auto [cloth, rect] = meshed(false);
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE(mesh.problem.empty());
    EXPECT(watertight(mesh), "the triangles cover the panel once");
    // At the hem, the particles of each pleat between its fold and where the cloth comes out: all hidden in it.
    std::size_t fewest = 1000;
    bool hidden = true, across = false;
    for (std::size_t k = 0; k < mesh.pleats.size(); ++k) {
        const PleatLines lines = linesOf(mesh.pleats[k]);
        const auto [low, high] = std::minmax(lines.fold[2].x, lines.laidOn[2].x);
        std::size_t between = 0;
        for (const uint32_t p : mesh.along(rect.bottom())->points)
            if (mesh.points[p].x > low + 1e-6 && mesh.points[p].x < high - 1e-6) {
                ++between;
                hidden = hidden && mesh.pressedIn[p] == k;
            }
        fewest = std::min(fewest, between);
        for (const auto& t : mesh.triangles)
            for (const auto* line : {&lines.fold, &lines.inner, &lines.laidOn}) {
                const auto [left, right] = std::ranges::minmax({mesh.points[t[0]].x, mesh.points[t[1]].x, mesh.points[t[2]].x});
                across = across || (left < (*line)[2].x - 1e-6 && right > (*line)[2].x + 1e-6);
            }
    }
    std::printf("      a pleat 2 cm deep in 5 mm wool: %zu particles across it at the hem, between its fold and where the cloth comes out\n", fewest);
    EXPECT(fewest >= 5, "at the hem, rows of particles lie between a pleat's lines, in both its turns");
    EXPECT(hidden, "each is hidden in the pleat");
    EXPECT(!across, "no triangle lies across a line of a pleat");

    // On the top, the particles within a centimetre of a fold, on its hidden side, where the rows of its turn meet the top.
    const auto inTheTurns = [](const PanelMesh& top, const OpRef<Rect>& edge) {
        std::size_t count = 0;
        for (const Pleat& pleat : top.pleats) {
            const PleatLines lines = linesOf(pleat);
            const double inward = lines.inner[0].x > lines.fold[0].x ? 1.0 : -1.0;
            for (const uint32_t p : top.along(edge.top())->points)
                if (const double from = (top.points[p].x - lines.fold[0].x) * inward; from > 1e-6 && from < 1.0) ++count;
        }
        return count;
    };
    const auto [sewn, sewnRect] = meshed(true);
    REQUIRE((sewn.panels.size() == 2 && sewn.panels[0].problem.empty()));
    EXPECT(inTheTurns(mesh, rect) > 0, "the rows end on a top that is not sewn, each at a particle of its own");
    EXPECT(inTheTurns(sewn.panels[0], sewnRect) == 0, "on a top sewn to a band they end where the pleat's lines do: the seam gets no more particles for them");
}

TEST_CASE("each of twelve pleats has the rows across its turns ending on a hem cut on a slant, each at a particle of its own")
{
    // As the Pleated skirt sample's front: 36 cm at the top, twelve pleats 3 cm deep at the top, fitted 14 cm down to 55 cm, the hem
    // cut on a slant. The pleats' lines divide the cut hem, and a row ends near where two of its parts meet: on the
    // part it lies on, not on the line's end.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 42.5_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 12, .depth = 53_cm / 24, .hipDown = 14_cm, .hipWidth = 55_cm});
    const OpRef<LineBetween> hem = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {0_cm, 5_cm}, .to = rect.bottomRight(), .toOffset = {0_cm, 0_cm}});
    doc.add(panel, Cut{.along = hem.line(), .keep = Cut::Side::Left});
    const ClothMesh cloth = meshOf(doc, evaluate(doc));
    REQUIRE((cloth.panels.size() == 1 && cloth.panels[0].problem.empty()));
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE(mesh.pleats.size() == 12);
    // For each pleat, the particles of the outline within 1 cm of where its fold meets the hem, on its hidden side.
    std::size_t without = 0;
    for (const Pleat& pleat : mesh.pleats) {
        const PleatLines lines = linesOf(pleat);
        const Vec2 end = lines.fold[2];
        const double inward = lines.inner[2].x > end.x ? 1.0 : -1.0;
        std::size_t inTheTurn = 0;
        for (const EdgeParticles& along : mesh.edges)
            for (const uint32_t p : along.points)
                if (const double from = (mesh.points[p].x - end.x) * inward; from > 1e-6 && from < 1.0 && std::abs(mesh.points[p].y - end.y) < 0.5) ++inTheTurn;
        if (inTheTurn == 0) ++without;
    }
    std::printf("      pleats whose rows do not end on the hem at particles of their own: %zu of 12\n", without);
    EXPECT(without == 0, "every pleat's rows end on the hem cut on a slant, each at a particle of its own");
}

TEST_CASE("a point on the top 1 mm inside a pleat's turn leaves the rows across it ending on the top, each at a particle of its own")
{
    // As above: two pleats 2 cm deep in a wool 5 mm thick. The point divides the top between the inner fold and the
    // rows of its turn, so the two lines a row lies between end on different parts of the top: as where the Line tool
    // starts a line by hand a little off the inner fold.
    Document doc;
    doc.set(Fabric{.thickness = 0.5_cm});
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 2_cm, .hipDown = 8_cm, .hipWidth = 24_cm});
    const Result plain = evaluate(doc);
    REQUIRE(plain.ok());
    const Pattern& whole = plain.panels[0].pattern;
    const PleatLines lines = linesOf(whole.pleats[0]);
    const double inner = lines.inner[0].x, outward = lines.laidOn[0].x > inner ? 1.0 : -1.0;
    // The particles of the top, in all its parts, within 1 cm of the inner fold on the side the cloth comes out.
    const auto ends = [&](const PanelMesh& mesh) {
        std::size_t count = 0;
        for (const EdgeParticles& along : mesh.edges)
            if (along.edge.op == rect.top().op && along.edge.role == rect.top().role)
                for (const uint32_t p : along.points)
                    if (const double from = (mesh.points[p].x - inner) * outward; from > 0.1 + 1e-6 && from < 1.0) ++count;
        return count;
    };
    const std::size_t before = ends(meshOf(doc, plain).panels[0]);
    REQUIRE(before > 0);
    const Edge& top = whole.edge(rect.top());
    doc.add(panel, AddPoint{.at = {rect.top(), fractionAlong(whole, top, {inner + 0.1 * outward, whole.vertices[top.start].position.y})}});
    const Result pointed = evaluate(doc);
    REQUIRE(pointed.ok());
    const std::size_t after = ends(meshOf(doc, pointed).panels[0]);
    std::printf("      the inner fold's rows end on the top at %zu particles; %zu with a point 1 mm inside the turn\n", before, after);
    EXPECT(after == before, "with the point 1 mm inside the turn, the rows end on the top as before, each at a particle of its own");
}

TEST_CASE("a pleated panel split with a plain line through a pleat's turn keeps the rows across the turn in the piece that has them, so its fold is round; sewn back along a slant, too")
{
    // As above: 24 cm at the top with two pleats 2 cm deep all the way, in a wool 5 mm thick. The first pleat's first
    // turn, from its fold towards its inner fold, takes about 0.8 cm; a line runs through the pleat past it.
    Document doc;
    doc.set(Fabric{.thickness = 0.5_cm});
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 2_cm, .hipDown = 8_cm, .hipWidth = 24_cm});
    const Result uncut = evaluate(doc);
    REQUIRE(uncut.ok());
    const Pattern& whole = uncut.panels[0].pattern;
    const PleatLines lines = linesOf(whole.pleats[0]);
    const double fold = lines.fold[0].x, inward = lines.inner[0].x > fold ? 1.0 : -1.0, top = lines.fold[0].y, hem = lines.fold[2].y;
    // The particles inside the panel, off its outline, within 1 cm of the fold on its hidden side: those of the rows.
    const auto inTheTurn = [&](const PanelMesh& mesh) {
        std::vector<char> onTheOutline(mesh.points.size(), 0);
        for (const EdgeParticles& edge : mesh.edges)
            for (const uint32_t p : edge.points) onTheOutline[p] = 1;
        std::size_t count = 0;
        for (std::size_t i = 0; i < mesh.points.size(); ++i) {
            const Vec2 p = mesh.points[i];
            const double from = (p.x - fold) * inward;
            if (onTheOutline[i]) continue;
            if (from > 1e-6 && from < 1.0 && p.y < top - 1e-6 && p.y > hem + 1e-6) ++count;
        }
        return count;
    };
    const std::size_t rows = inTheTurn(meshOf(doc, uncut).panels[0]);
    REQUIRE(rows > 0);

    // Through the turn, 1.2 cm from the fold, from the top to the hem: the fold and its rows on one side.
    const auto along = [&](const EdgeRef& edge, double x) {
        const Edge& e = whole.edge(edge);
        return fractionAlong(whole, e, {x, whole.vertices[e.start].position.y});
    };
    const auto split = [&](double atTop, double atHem, bool sewn) {
        Document cut = doc;
        const LineOnEdges line = lineOnEdges(cut, panel, {rect.top(), along(rect.top(), fold + inward * atTop)}, {rect.bottom(), along(rect.bottom(), fold + inward * atHem)});
        const OpRef<Cut> through = cut.add(panel, Cut{.along = line.line, .keep = Cut::Side::Left});
        const PanelId piece = cut.add(Panel{.name = "piece"});
        cut.add(piece, Offcut{.of = through});
        if (sewn) cut.add(Seam::between({panel, through.edge()}, {piece, through.edge()}));
        const Result shapes = evaluate(cut);
        return std::pair{shapes.ok(), meshOf(cut, shapes)};
    };
    const auto [straightOk, straight] = split(1.2, 1.2, false);
    REQUIRE((straightOk && straight.panels.size() == 2));
    bool clean = true;
    std::size_t kept = 0;
    for (const PanelMesh& mesh : straight.panels) {
        clean = clean && mesh.problem.empty() && watertight(mesh);
        kept += inTheTurn(mesh);
    }
    std::printf("      rows across the first turn: %zu particles in the whole panel, %zu in its two pieces\n", rows, kept);
    EXPECT(clean, "both pieces mesh cleanly");
    EXPECT(kept == rows, "the piece with the fold has the rows across its turn, as the whole panel has them");

    // From 1.2 cm into the pleat at the top to 1 cm before the fold at the hem, the pieces sewn back together along it:
    // the cut crosses the rows, which end on it.
    const auto [slantOk, slant] = split(1.2, -1.0, true);
    REQUIRE((slantOk && slant.panels.size() == 2));
    clean = true;
    kept = 0;
    for (const PanelMesh& mesh : slant.panels) {
        clean = clean && mesh.problem.empty() && watertight(mesh);
        kept += inTheTurn(mesh);
    }
    std::printf("      with the pieces sewn back along a slant: %zu\n", kept);
    EXPECT(clean, "both pieces sewn along a slant mesh cleanly");
    EXPECT(4 * kept >= 3 * rows, "the rows are kept in each piece as far as the cut leaves them there");
}

TEST_CASE("cloth hidden where a pressed pleat is sewn shut stands in its fold, from the visible fold to where the cloth comes out, as far along as it lies in the pleat")
{
    // Drawn where the simulation has it, under the face, the hidden cloth was a cut between the folds; left out, a slit.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1.5_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& mesh = cloth.panels[0];
    std::size_t sewn = 0;  // hidden and no further than the hip line, 8 cm down
    for (std::size_t i = 0; i < mesh.points.size(); ++i) sewn += mesh.pressedIn[i] && mesh.points[i].y > 12.0 - 1e-3 ? 1 : 0;
    EXPECT((sewn > 0 && mesh.inTheFolds.size() == sewn), "every hidden point where the pleat is sewn shut stands in its fold");

    Placement flat(1);
    for (const Vec2 p : mesh.points) flat[0].push_back({p.x, p.y, 0.0});
    const Placement again = standInTheFolds(cloth, flat);
    bool inPlace = true;
    for (std::size_t i = 0; i < flat[0].size(); ++i) inPlace = inPlace && length(again[0][i] - flat[0][i]) < 1e-3;
    EXPECT(inPlace, "with the panel flat, each stands where the flat pleat has it: as far from the fold as it lies there");

    // The visible folds stand 4.5 mm out, as the cloth shows them over the cloth that comes out under them.
    Placement shown = flat;
    for (const PanelMesh::InTheFold& in : mesh.inTheFolds)
        for (const uint32_t fold : in.fold) shown[0][fold].z = 0.45;
    const Placement standing = standInTheFolds(cloth, shown);
    bool between = true;
    for (const PanelMesh::InTheFold& in : mesh.inTheFolds) {
        const double z = standing[0][in.point].z;
        between = between && in.deep > 0.0 && in.deep < 1.0 && std::abs(z - 0.45 * (1.0 - in.deep)) < 1e-9;
        between = between && !mesh.pressedIn[in.fold[0]] && !mesh.pressedIn[in.out[0]];
    }
    EXPECT(between, "from the fold down to the cloth under it, the deeper in the pleat the lower");
}

TEST_CASE("pressed pleats make a panel no finer than the cloth that shows asks: the cloth they hide follows it")
{
    // A skirt's front: 36 cm with 12 pleats 3 cm deep at the top; 18 cm down, 50 cm wide, where each pleat hides 58 / 12 cm.
    // Open, the narrowest strip is half a pleat there, 2.4 cm; pressed, a face between two pleats, 3 cm.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 45_cm});
    const OpRef<Pleats> pleats = doc.add(panel, Pleats{.edge = rect.top(), .count = 12, .depth = 29_cm / 12, .hipDown = 18_cm, .hipWidth = 50_cm});
    // Pressed, only the particles that move by themselves count: those hidden in a pleat follow the face.
    const PanelMesh pressedMesh = meshOf(doc, evaluate(doc)).panels[0];
    const auto pressed = static_cast<std::size_t>(std::ranges::count_if(pressedMesh.pressedIn, [](const std::optional<uint32_t>& in) { return !in; }));
    doc.set(pleats, &Pleats::hipDown, Expr(0_cm));
    const std::size_t open = meshOf(doc, evaluate(doc)).panels[0].points.size();
    std::printf("      pressed %zu particles that move by themselves, open %zu\n", pressed, open);
    EXPECT(pressed * 10 < open * 8, "pressed, the panel has a fifth fewer particles that move by themselves at least");
}

// #351
TEST_CASE("every particle on a pleat's fold or on the line the cloth comes out on is on the face, down to a curved hem that cuts across the pleats: none is hidden in the pleat")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 140_cm, .height = 34.6_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 14, .depth = Expr(1.82 - 23.0 / 56.0), .hipDown = 15.93_cm, .hipWidth = 163_cm, .kind = Pleats::Kind::Box});
    const OpRef<AddPoint> left = doc.add(panel, AddPoint{.at = {rect.left(), 0.578}});
    const OpRef<AddPoint> right = doc.add(panel, AddPoint{.at = {rect.right(), 0.427}});
    const OpRef<LineBetween> hem = doc.add(panel, LineBetween{.from = left.corner(), .fromOffset = {0_cm, 4.99_cm}, .to = right.corner(), .toOffset = {0_cm, 4.84_cm}, .bulge = 15.35_cm});
    doc.add(panel, Cut{.along = hem.line(), .keep = Cut::Side::Left});
    const ClothMesh cloth = meshOf(doc, evaluate(doc));
    REQUIRE((cloth.panels.size() == 1 && cloth.panels[0].problem.empty()));
    const PanelMesh& mesh = cloth.panels[0];

    // How far a point is from the line that runs from `a` through `b` to `c`.
    const auto away = [](Vec2 point, Vec2 a, Vec2 b, Vec2 c) {
        const auto toSegment = [&](Vec2 from, Vec2 to) {
            const Vec2 along = to - from;
            const double share = std::clamp(dot(point - from, along) / std::max(dot(along, along), 1e-18), 0.0, 1.0);
            return length(point - (from + along * share));
        };
        return std::min(toSegment(a, b), toSegment(b, c));
    };
    std::size_t onLines = 0, hiddenOnALine = 0;
    for (const Pleat& pleat : mesh.pleats) {
        for (std::size_t i = 0; i < mesh.points.size(); ++i) {
            const bool onOne = away(mesh.points[i], pleat.start, pleat.hipStart, pleat.farStart) < 1e-3 || away(mesh.points[i], pleat.end, pleat.hipEnd, pleat.farEnd) < 1e-3;
            if (!onOne) continue;
            ++onLines;
            if (mesh.pressedIn[i]) ++hiddenOnALine;
        }
    }
    EXPECT((onLines > 28 * 8), "the lines of every pleat have particles on them, down to the hem");
    EXPECT((hiddenOnALine == 0), "none of them is hidden in a pleat: every pleat starts with its fold and the cloth that comes out under it on the face");
}

// #304
TEST_CASE("a crease has a line of particles from one end to the other, its pieces sides of triangles; a line that is not creased has none")
{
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
    EXPECT((mesh.creases[0].across && std::abs(mesh.creases[0].angle - 120.0) < 1e-9 && std::abs(mesh.creases[0].hold - 0.5) < 1e-9), "the crease is as the layer has it, across the panel");
    EXPECT((mesh.hinges.size() >= 14 && mesh.hinges.size() <= 16), "30 cm at about 2 cm apart is some 15 pieces");
    EXPECT((std::abs(mesh.area() - 1200.0) < 1e-6 && watertight(mesh)), "the triangles still cover the rectangle");
    // Every piece is the side of two triangles, on the line, one on either side of it.
    std::size_t shared = 0;
    for (const Hinge& hinge : mesh.hinges) {
        EXPECT((std::abs(mesh.points[hinge.a].y - 25.2) < 1e-6 && std::abs(mesh.points[hinge.b].y - 25.2) < 1e-6), "its particles lie on the line");
        std::size_t triangles = 0;
        for (const auto& t : mesh.triangles) {
            const bool hasA = t[0] == hinge.a || t[1] == hinge.a || t[2] == hinge.a, hasB = t[0] == hinge.b || t[1] == hinge.b || t[2] == hinge.b;
            triangles += hasA && hasB;
        }
        shared += triangles == 2;
    }
    EXPECT((shared == mesh.hinges.size()), "no triangle lies across the line");
}

// #304
TEST_CASE("creases that cross each other give a panel no mesh, and say so")
{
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
TEST_CASE("a crease that ends on an edge sewn to another panel gives the edge a particle there, and the sewn edges still pair up")
{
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
    EXPECT((std::ranges::any_of(bottom->points, [&](uint32_t i) { return length(creased.points[i] - end) < 1e-6; })), "the crease's end is a particle of the sewn edge");
    EXPECT((cloth.stitches.size() == bottom->points.size()), "every particle of the edge is sewn to one of the other");
}
