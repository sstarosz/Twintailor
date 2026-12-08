// Unit tests of Mesh.cpp: panels become triangles; sewn edges get particles that pair up.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <optional>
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

TEST_CASE("pleats with round folds have a line of particles more to either side of each fold, from the fold's particle two pieces below the pleated edge to the side across")
{
    const auto meshed = [](double round) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .foldRound = Expr(round)});
        return std::pair(meshOf(doc, evaluate(doc), {.particleDistance = 1_cm}).panels[0], rect);
    };
    EXPECT(meshed(0.0).first.roundFolds.empty(), "with sharp folds there are none");

    const auto [mesh, rect] = meshed(0.3);
    REQUIRE(mesh.problem.empty());
    EXPECT((std::abs(mesh.area() - 36.0 * 20.0) < 1e-6 && watertight(mesh)), "the triangles cover the panel as they did");
    // The folds stand at these places across the panel, and where each pleat's fold is laid at those.
    const std::vector<double> folds{18.0, 15.0, 0.0, -3.0}, laidOn{12.0, -6.0};
    const auto particleAt = [&](const EdgeRef& edge, double x) {
        const EdgeParticles* along = mesh.along(edge);
        return along && std::ranges::any_of(along->points, [&](uint32_t p) { return std::abs(mesh.points[p].x - x) < 1e-9; });
    };
    bool atTheFarSide = true, notAtTheEdge = true, notWhereLaid = true;
    for (const double x : folds)
        for (const double out : {-0.3, 0.3}) {
            atTheFarSide = atTheFarSide && particleAt(rect.bottom(), x + out);
            notAtTheEdge = notAtTheEdge && !particleAt(rect.top(), x + out);
        }
    for (const double x : laidOn)
        for (const double out : {-0.3, 0.3}) notWhereLaid = notWhereLaid && !particleAt(rect.bottom(), x + out);
    EXPECT(atTheFarSide, "a particle 0.3 cm to either side of where each fold meets the side across");
    EXPECT(notAtTheEdge, "none at the pleated edge: near it the fold is sharp");
    EXPECT(notWhereLaid, "and none beside the line a fold is laid on, which is no fold");

    REQUIRE(!mesh.roundFolds.empty());
    bool sides = true, beside = true, named = true;
    std::array<std::size_t, 4> perFold{};
    for (const Hinge& side : mesh.roundFolds) {
        sides = sides && std::ranges::any_of(mesh.triangles, [&](const auto& t) { return std::ranges::contains(t, side.a) && std::ranges::contains(t, side.b); });
        named = named && side.crease < 4;
        if (side.crease >= 4) continue;
        ++perFold[side.crease];
        const double fold = folds[side.crease];
        for (const uint32_t p : {side.a, side.b}) {
            const double off = std::abs(mesh.points[p].x - fold);
            beside = beside && (off < 1e-9 || std::abs(off - 0.3) < 1e-9) && mesh.points[p].y < 20.0 - 3.0 + 1e-9;
        }
    }
    EXPECT(sides, "each piece of those lines is a side of a triangle");
    EXPECT(named, "and says which fold of which pleat it runs beside");
    EXPECT(beside, "the fold is round from three pieces below the pleated edge on: its own line there, and the two 0.3 cm beside it");
    EXPECT((std::ranges::all_of(perFold, [](std::size_t n) { return n == 3 * 17; })), "three lines of 17 pieces at every fold, down to the side across");

    // Folds asked rounder than the pleat has room for: a quarter of the way to its next line.
    const PanelMesh wide = meshed(2.0).first;
    bool aQuarter = !wide.roundFolds.empty();
    for (const Hinge& side : wide.roundFolds)
        for (const uint32_t p : {side.a, side.b}) aQuarter = aQuarter && std::abs(wide.points[p].x - folds[side.crease % 4]) < 0.75 + 1e-9;
    EXPECT(aQuarter, "no further from a fold than a quarter of the way to the pleat's next line");

    // Folds asked less round than the cloth can keep are as round as the least it can.
    const PanelMesh fine = meshed(0.1).first;
    bool theLeast = !fine.roundFolds.empty();
    for (const Hinge& side : fine.roundFolds)
        for (const uint32_t p : {side.a, side.b}) {
            const double off = std::abs(fine.points[p].x - folds[side.crease % 4]);
            theLeast = theLeast && (off < 1e-9 || std::abs(off - 0.25) < 1e-9);
        }
    EXPECT(theLeast, "a round under 0.25 cm is 0.25 cm");
}

TEST_CASE("a pleated panel cut, curved or shortened after its pleats is meshed with its folds pressed: a particle where each line ends, no triangle across a line")
{
    // 24 cm wide and 20 cm high, two pleats 3 cm deep fitted to 30 cm 8 cm down; each edit comes after the pleats.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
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
            for (std::size_t i = 0; i < mesh.points.size(); ++i) hidden = hidden || (pleatOf(mesh, i).has_value() && length(mesh.points[i] - hem) < 1.5);
            if (!hidden) return false;
        }
        return true;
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
