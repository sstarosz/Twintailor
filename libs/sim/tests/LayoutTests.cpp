// Unit tests of Layout.cpp: panels arranged in space.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <cstdio>
#include <numbers>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

TEST_CASE("a new panel's first place is where the table has it, standing in front of the body")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front", .at = {100, 50}, .angle = 30});
    doc.add(panel, Rect{.width = 40_cm, .height = 60_cm});
    const Result shapes = evaluate(doc);
    const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 4_cm});
    const Arrangement standing = arrangementOf(doc, cloth.panels[0]);
    const Arrangement first = firstPlace(doc.get(panel), shapes[panel]);
    EXPECT((first.placed), "it is a place of its own");
    EXPECT((std::abs(first.at.x - standing.at.x) < 1e-9 && std::abs(first.at.y - standing.at.y) < 1e-9 && first.at.z == standing.at.z && first.roll == 30.0),
           "the same place the panel stood in before it had one: nothing jumps");
    EXPECT((!firstPlace(doc.get(panel), Pattern{}).placed), "an outline with no corners gets no place");
}

TEST_CASE("a panel's anchor moves with its sewn edges, so it grows away from them")
{
    Document doc;
    const Param length = doc.add(Parameter{.name = "length", .value = 40});
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(skirt, Rect{.width = 30_cm, .height = length});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 30_cm, .height = 4_cm});
    const Pattern before = evaluate(doc)[skirt];
    doc.set(length, Expr(50));
    const Pattern after = evaluate(doc)[skirt];
    const Vec2 middle{15, 20};

    const Vec2 free = anchorAfterChange(doc, skirt, before, after, middle);
    EXPECT((free == Vec2{15, 25}), "sewn to nothing, it grows about the middle of its box");

    doc.add(Seam{.a = {SeamStretch::whole({skirt, rect.top()})}, .b = {SeamStretch::whole({band, bandRect.bottom()})}});
    const Vec2 waist = anchorAfterChange(doc, skirt, before, after, middle);
    EXPECT((waist == Vec2{15, 30}), "sewn at the top, the anchor moves up with the top: the skirt grows at the hem");

    doc.add(Seam::between({skirt, rect.left()}, {skirt, rect.right()}));
    EXPECT((anchorAfterChange(doc, skirt, before, after, middle) == Vec2{15, 30}), "sides that grew longer do not hold it; the waist, which kept its length, does");
}

TEST_CASE("a panel far out on the table wraps round to stand near the body")
{
    Document doc;
    const PanelId near = doc.add(Panel{.name = "near", .at = {-20, 80}});
    doc.add(near, Rect{.width = 40_cm, .height = 40_cm});
    const PanelId far = doc.add(Panel{.name = "far", .at = {380, 80}});  // two widths of the space to the right
    doc.add(far, Rect{.width = 40_cm, .height = 40_cm});
    const PanelId high = doc.add(Panel{.name = "high", .at = {-20, 480}});
    doc.add(high, Rect{.width = 40_cm, .height = 40_cm});
    const Result shapes = evaluate(doc);
    const Arrangement n = firstPlace(doc.get(near), shapes[near]);
    const Arrangement f = firstPlace(doc.get(far), shapes[far]);
    const Arrangement h = firstPlace(doc.get(high), shapes[high]);
    std::printf("      near %.0f, %.0f, %.0f; far %.0f, %.0f, %.0f; high %.0f, %.0f, %.0f\n", n.at.x, n.at.y, n.at.z, f.at.x, f.at.y, f.at.z, h.at.x, h.at.y, h.at.z);
    EXPECT((n.at.x == 0.0 && n.at.y == 100.0 && n.at.z == unarrangedDistance), "within reach of the body, it stands where the table has it");
    EXPECT((std::abs(f.at.x) <= standingAcross && f.at.y == 100.0), "far to the side, it wraps round to stand beside the body");
    EXPECT((f.at.z == unarrangedDistance + 2 * standingStepForward), "a step further forward for each time round, clear of the first panels");
    EXPECT((h.at.y >= standingLowest && h.at.y < standingHighest && h.at.z > unarrangedDistance), "far up the table, it wraps round in height too");
}

TEST_CASE("panels are arranged in space")
{
    Document doc;
    PanelId panel = doc.add(Panel{.name = "front", .at = {30, 50}});
    doc.add(panel, Rect{.width = 40_cm, .height = 60_cm});
    ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 4_cm});
    Placement placed = arranged(doc, cloth);
    EXPECT((placed.size() == 1 && placed[0].size() == cloth.panels[0].points.size()), "one position per particle");
    // Not arranged yet: where the table has it, upright, in front of the body.
    EXPECT((!arrangementOf(doc, cloth.panels[0]).placed), "it reports that it was not arranged");
    bool upright = true;
    for (std::size_t i = 0; i < placed[0].size(); ++i) {
        const Vec2 flat = cloth.panels[0].points[i];
        const Vec3 p = placed[0][i];
        upright = upright && std::abs(p.x - (30 + flat.x)) < 1e-9 && std::abs(p.y - (50 + flat.y)) < 1e-9 && std::abs(p.z - unarrangedDistance) < 1e-9;
    }
    EXPECT((upright), "unarranged, it stands where the table has it");

    // Arranged: its centre goes where asked; a quarter turn puts its width along z.
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 110, 20}, .turn = 90});
    placed = arranged(doc, cloth);
    Vec3 low = placed[0][0], high = placed[0][0];
    for (const Vec3& p : placed[0]) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    EXPECT((std::abs(high.x - low.x) < 1e-9 && std::abs((high.z - low.z) - 40.0) < 1e-9 && std::abs((high.y - low.y) - 60.0) < 1e-9), "turned a quarter, it is edge-on");
    EXPECT((std::abs((low.z + high.z) / 2 - 20.0) < 1e-9 && std::abs((low.y + high.y) / 2 - 110.0) < 1e-9), "centred where it was put");

    // Wrapped half way round: both side edges end up directly behind the middle, a diameter apart.
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 110, 20}, .wrap = 180});
    placed = arranged(doc, cloth);
    const double radius = 40.0 / pi;
    double deepest = 0.0, widest = 0.0;
    for (const Vec3& p : placed[0]) {
        deepest = std::min(deepest, p.z - 20.0);
        widest = std::max(widest, std::abs(p.x));
    }
    EXPECT((std::abs(deepest + radius) < 1e-6 && std::abs(widest - radius) < 0.2), "wrapped half round, it is half a cylinder behind its middle");
    // Bending does not stretch: neighbours along a row stay the same distance apart along the arc.
    const EdgeParticles* bottom = cloth.panels[0].along(OpRef<Rect>(doc.operations(panel).front()).bottom());
    double arc = 0.0;
    for (std::size_t i = 1; i < bottom->points.size(); ++i) arc += length(placed[0][bottom->points[i]] - placed[0][bottom->points[i - 1]]);
    EXPECT((arc > 39.0 && arc <= 40.0 + 1e-9), "and its bottom edge is still 40 cm long");
}

TEST_CASE("a mirrored arrangement points every direction of the mirrored panel as in a mirror")
{
    const Arrangement was{.placed = true, .at = {10, 120, 20}, .turn = 30, .tilt = 15, .roll = -40, .wrap = 90, .anchor = Vec2{4, 7}};
    const Arrangement image = mirrored(was);
    EXPECT((image.placed && image.at.x == -10.0 && image.at.y == 120.0 && image.at.z == 20.0 && image.wrap == 90.0 && image.anchor == Vec2{-4, 7}), "across x = 0");
    // The panel's own x is the other way round in the mirrored outline, and so is x in space.
    for (const Vec3 own : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) {
        const Vec3 there = inSpace(was, own);
        EXPECT((length(inSpace(image, {-own.x, own.y, own.z}) - Vec3{-there.x, there.y, there.z}) < 1e-9), "each of its directions is the mirror image");
    }
    EXPECT((mirrored(image) == was), "mirrored twice, it is where it was");
}

TEST_CASE("an arrangement turned about any axis keeps its anchor and turns every point of the panel")
{
    const auto near = [](Vec3 a, Vec3 b) { return length(a - b) < 1e-9; };
    const Arrangement was{.placed = true, .at = {10, 120, 20}, .turn = 30, .tilt = 15, .roll = -40};
    EXPECT(near(inSpace(Arrangement{}, {1, 0, 0}), {1, 0, 0}), "unarranged, the panel's own x is x in space");
    EXPECT(near(inSpace(Arrangement{.turn = 90}, {1, 0, 0}), {0, 0, -1}), "a quarter turn points it along -z");

    const Arrangement upright = turnedAbout(Arrangement{.placed = true}, {0, 1, 0}, 25.0);
    EXPECT_NEAR((upright.turn), (25.0), "about y, an upright panel turns");
    EXPECT_NEAR((upright.tilt + std::abs(upright.roll)), (0.0), "and neither tilts nor rolls");
    EXPECT_NEAR((turnedAbout(Arrangement{.placed = true}, {0, 0, 1}, -20.0).roll), (-20.0), "about z, a panel facing +z rolls");

    for (const Vec3 axis : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}, Vec3{1, 2, -0.5}}) {
        const Arrangement now = turnedAbout(was, axis, 37.0);
        EXPECT((now.at.x == was.at.x && now.at.y == was.at.y && now.at.z == was.at.z && now.anchor == was.anchor), "the anchor stays where it stands");
        // Every direction of the panel turns by the same turn about the axis.
        const Vec3 k = normalized(axis);
        const double c = std::cos(37.0 * pi / 180.0), s = std::sin(37.0 * pi / 180.0);
        for (const Vec3 own : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) {
            const Vec3 v = inSpace(was, own);
            const Vec3 expected = v * c + cross(k, v) * s + k * (dot(k, v) * (1.0 - c));
            EXPECT(near(inSpace(now, own), expected), "the panel's own axes are turned by 37° about the axis");
        }
    }
    // Tilted to lie flat, turn and roll are one motion; the orientation is still right.
    const Arrangement lying{.placed = true, .turn = 20};
    const Arrangement flat = turnedAbout(lying, inSpace(lying, {1, 0, 0}), 90.0);
    EXPECT_NEAR((flat.tilt), (90.0), "about its own x by a quarter turn, the panel lies flat");
    for (const Vec3 own : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) {
        const Vec3 k = inSpace(lying, {1, 0, 0}), v = inSpace(lying, own);
        EXPECT(near(inSpace(flat, own), v * 0.0 + cross(k, v) + k * dot(k, v)), "and each of its own axes points where the quarter turn takes it");
    }
}

TEST_CASE("a panel turned about a point away from its anchor keeps whatever is at that point where it is")
{
    const Arrangement was{.placed = true, .at = {10, 120, 20}, .turn = 30, .tilt = 15, .roll = -40, .wrap = 90, .anchor = Vec2{4, 7}};
    const Vec3 through{18, 90, 35}, axis{0.3, 1.0, -0.2};
    const Arrangement now = turnedAbout(was, axis, 70.0, through);
    const Motion motion{.before = was, .after = now};
    EXPECT((length(motion(through) - through) < 1e-9), "the point it is turned about stays");
    EXPECT((length(now.at - was.at) > 5.0), "so the anchor goes round it");
    const Arrangement atTheAnchor = turnedAbout(was, axis, 70.0);
    EXPECT((now.turn == atTheAnchor.turn && now.tilt == atTheAnchor.tilt && now.roll == atTheAnchor.roll && now.wrap == was.wrap && now.anchor == was.anchor),
           "it is turned by as much as about its anchor");
    EXPECT((turnedAbout(was, axis, 70.0, was.at) == atTheAnchor), "about the anchor it is the same turn");
}

// #258
TEST_CASE("each height of a tapered panel is wrapped about a radius from its own width, so that its sides meet all the way down")
{
    // 50 cm wide at the top, 24 at the bottom; then the same with one side straight, and off its anchor.
    for (const auto& [leftIn, rightIn, anchor] : {std::tuple{13.0, 13.0, 25.0}, std::tuple{26.0, 0.0, 25.0}, std::tuple{13.0, 13.0, 12.0}}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "stocking"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 50_cm, .height = 60_cm});
        doc.add(panel, AdjustPoint{.corner = rect.bottomLeft(), .dx = Expr(leftIn), .dy = 0_cm});
        doc.add(panel, AdjustPoint{.corner = rect.bottomRight(), .dx = Expr(-rightIn), .dy = 0_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 40, 10}, .wrap = 360, .anchor = Vec2{anchor, 30}});
        const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        const std::vector<Vec3> at = arranged(doc, cloth)[0];
        const EdgeParticles* left = cloth.panels[0].along(rect.left());    // from the top down
        const EdgeParticles* right = cloth.panels[0].along(rect.right());  // from the bottom up
        INFO("in by " << leftIn << " and " << rightIn << ", anchored at " << anchor);
        const double top = length(at[left->points.front()] - at[right->points.back()]);
        const double bottom = length(at[left->points.back()] - at[right->points.front()]);
        EXPECT((top < 0.01 && bottom < 0.01), "the sides meet at the top and at the bottom");
        double widest = 0.0;
        for (const uint32_t i : left->points) {
            const Vec2 flat = cloth.panels[0].points[i];
            // The particle of the other side at the same height, or the nearest.
            const uint32_t across = *std::ranges::min_element(right->points, {}, [&](uint32_t j) { return std::abs(cloth.panels[0].points[j].y - flat.y); });
            const double apart = std::abs(cloth.panels[0].points[across].y - flat.y);
            widest = std::max(widest, length(at[i] - at[across]) - apart);
        }
        EXPECT(widest < 0.2, "and all the way between");
        // Its hem is as long as it was cut.
        const EdgeParticles* hem = cloth.panels[0].along(rect.bottom());
        double around = 0.0;
        for (std::size_t i = 1; i < hem->points.size(); ++i) around += length(at[hem->points[i]] - at[hem->points[i - 1]]);
        EXPECT((around > 0.98 * (50 - leftIn - rightIn) && around <= 50 - leftIn - rightIn + 1e-6), "the hem is not stretched");
    }
}

TEST_CASE("a panel that narrows by more than a centimetre in each centimetre, as at a peak or round a ring, is bent about one radius")
{
    const auto offOneRadius = [](Document& doc, PanelId panel, double wrap) {
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 0}, .wrap = wrap, .anchor = Vec2{}});
        const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 3_cm});
        const std::vector<Vec3> at = arranged(doc, cloth)[0];
        const Bounds box = *bounds(cloth.panels[0].points);
        const double radius = (box.max.x - box.min.x) / radians(wrap);
        double off = 0.0;
        for (std::size_t i = 0; i < at.size(); ++i) {
            const Vec2 flat = cloth.panels[0].points[i];
            off = std::max(off, length(at[i] - Vec3{radius * std::sin(flat.x / radius), 80 + flat.y, radius * (std::cos(flat.x / radius) - 1.0)}));
        }
        return off;
    };
    Document doc;
    const PanelId peaked = doc.add(Panel{.name = "peaked"});
    const OpRef<Rect> rect = doc.add(peaked, Rect{.width = 40_cm, .height = 40_cm});
    const OpRef<AddPoint> tip = doc.add(peaked, AddPoint{.at = {rect.top(), 0.5_cm / 1_cm}});
    doc.add(peaked, AdjustPoint{.corner = tip.corner(), .dx = 0_cm, .dy = 10_cm});  // narrows 40 cm in 10
    EXPECT(offOneRadius(doc, peaked, 360.0) < 1e-9, "a peaked top");

    Document skirt;
    const PanelId ring = skirt.add(Panel{.name = "ring"});
    skirt.add(ring, RingSector{.innerLength = 60_cm, .sweep = 180_deg, .depth = 40_cm});
    EXPECT(offOneRadius(skirt, ring, 180.0) < 1e-9, "a ring");
}

TEST_CASE("a pleated panel whose hem is cut on a slant after its pleats is laid as the uncut one: no face is stretched at the start")
{
    // The pleated skirt sample's front, its hem then cut from 5 cm up on the left to 30 cm under the top on the
    // right, curved 5 cm in. Laid about middles of their own, the heights the cut shortens were bent tighter
    // and pulled sideways: faces nine times their length.
    const auto worstFace = [](bool cut) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "front"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 45_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 12, .depth = 3_cm, .hipDown = 14_cm, .hipWidth = 55_cm});
        if (cut) {
            const OpRef<LineBetween> hem = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {0_cm, 5_cm}, .to = rect.topRight(),
                                                                       .toOffset = {0_cm, -30_cm}, .bulge = -5_cm});
            doc.add(panel, Cut{.along = hem.line(), .keep = Cut::Side::Left});
        }
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 20}, .wrap = 160});
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1_cm});
        const PanelMesh& mesh = cloth.panels[0];
        const std::vector<Vec3> placed = arranged(doc, cloth)[0];
        double worst = 0.0;
        for (const auto& t : mesh.triangles) {
            for (int i = 0; i < 3; ++i) {
                const uint32_t a = t[i], b = t[(i + 1) % 3];
                worst = std::max(worst, length(placed[a] - placed[b]) / length(mesh.points[a] - mesh.points[b]) - 1.0);
            }
        }
        return worst;
    };
    const double uncut = worstFace(false), cut = worstFace(true);
    std::printf("      faces at the start stretched at most %.0f%% uncut, %.0f%% cut\n", uncut * 100, cut * 100);
    EXPECT(cut < uncut + 0.1, "cut on a slant after its pleats, no face is stretched more than in the uncut panel, within a tenth of its length");
}

TEST_CASE("a panel pleated with no hip line is laid with its pleats folded right back from the pleated edge to the side across: as wide as its pleated edge all the way")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt", .at = {30, 50}});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& mesh = cloth.panels[0];
    const Placement placed = arranged(doc, cloth);
    // How wide the panel is at a height of the flat panel, and how far apart its nearest and furthest cloth there.
    const auto across = [&](double y) {
        double low = 1e9, high = -1e9, near = 1e9, far = -1e9;
        for (std::size_t i = 0; i < placed[0].size(); ++i)
            if (std::abs(mesh.points[i].y - y) < 1e-9) {
                low = std::min(low, placed[0][i].x), high = std::max(high, placed[0][i].x);
                near = std::min(near, placed[0][i].z), far = std::max(far, placed[0][i].z);
            }
        return std::pair{high - low, far - near};
    };
    const auto [top, layersAtTheTop] = across(20.0);
    const auto [bottom, layersAtTheBottom] = across(0.0);
    EXPECT_NEAR((top), (24.0), "at the pleated edge 36 cm of cloth with two pleats 3 cm deep is 24 cm wide");
    EXPECT_NEAR((bottom), (24.0), "and at the side across too: the pleats are folded all the way");
    EXPECT((layersAtTheTop > 1e-6 && layersAtTheBottom > 1e-6), "the cloth lies in layers, one behind another, at both");
    std::printf("      layers %.3f cm from the nearest to the furthest at the pleated edge, %.3f cm at the side across\n", layersAtTheTop, layersAtTheBottom);
    EXPECT((layersAtTheTop < 2.0 && layersAtTheBottom < 2.0), "and they are close: three layers, less than 2 cm from the nearest to the furthest");
}

TEST_CASE("a panel whose pleats have a hip line is laid folded along their creases as they hang from the hip line: as wide as the hips all the way")
{
    // 24 cm at the top with two pleats 3 cm deep, so 36 cm of cloth; 8 cm down, 30 cm wide: each pleat hides 3 cm
    // there and down to the side across. Above the hip line the stitches draw it in once the cloth is sewn.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt", .at = {30, 50}});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& mesh = cloth.panels[0];
    const Placement placed = arranged(doc, cloth);
    // How wide the panel is at a height of the flat panel, and how far apart its nearest and furthest cloth there.
    const auto across = [&](double y) {
        double low = 1e9, high = -1e9, near = 1e9, far = -1e9;
        for (std::size_t i = 0; i < placed[0].size(); ++i)
            if (std::abs(mesh.points[i].y - y) < 1e-9) {
                low = std::min(low, placed[0][i].x), high = std::max(high, placed[0][i].x);
                near = std::min(near, placed[0][i].z), far = std::max(far, placed[0][i].z);
            }
        return std::pair{high - low, far - near};
    };
    const auto [top, layersAtTheTop] = across(20.0);
    const auto [bottom, layersAtTheBottom] = across(0.0);
    EXPECT_NEAR((bottom), (30.0), "at the side across it is as wide as the hips are given, 30 cm");
    EXPECT_NEAR((top), (30.0), "and at the pleated edge too, until it is sewn");
    EXPECT((layersAtTheTop > 1e-6 && layersAtTheBottom > 1e-6), "the cloth lies in layers, one behind another, at both");
}

// #304
TEST_CASE("a panel with many knife pleats of creases is laid with its layers a few layers deep, not climbing with every pleat, and wrapped round it closes")
{
    // 24 pleats 3 cm deep (a crease at 9 k + 3 and 9 k + 6) lay 144 cm of a 216 cm panel over itself: 72 cm show.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 216_cm, .height = 20_cm});
    for (int k = 0; k < 24; ++k)
        for (const auto& [at, angle] : {std::pair{9.0 * k + 3.0, -180.0}, std::pair{9.0 * k + 6.0, 180.0}}) {
            const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {Expr(at), 0_cm}, .to = rect.topLeft(), .toOffset = {Expr(at), 0_cm}});
            doc.add(panel, Crease{.line = line.line(), .angle = angle});
        }
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 72.0 / (2 * std::numbers::pi)}, .wrap = 360});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE(mesh.problem.empty());
    const std::vector<Vec3> at = arranged(doc, cloth)[0];
    double nearest = 1e9, farthest = -1e9;
    for (const Vec3& p : at) {
        const double radius = std::hypot(p.x, p.z);
        nearest = std::min(nearest, radius), farthest = std::max(farthest, radius);
    }
    EXPECT((farthest - nearest < 8.0 * mesh.layerGap), "every layer of the ring lies within a few layers of the others, however many pleats: 43 cm of climbing before");
    // The left side and the right side of the panel meet, as a seam between them would sew them.
    double gap = 0.0;
    for (std::size_t i = 0; i < at.size(); ++i)
        if (mesh.points[i].x < 1e-6)
            for (std::size_t j = 0; j < at.size(); ++j)
                if (mesh.points[j].x > 216.0 - 1e-6 && std::abs(mesh.points[j].y - mesh.points[i].y) < 1e-6) gap = std::max(gap, length(at[i] - at[j]));
    EXPECT((gap < 6.0 * mesh.layerGap), "and the two sides of the panel meet round the ring");
}

// #304
TEST_CASE("a panel with creases that open is laid narrow where they are shut and wide where they are open")
{
    // Four knife pleats 3 cm deep on 36 cm: 12 cm show where the folds are shut.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 30_cm});
    for (int k = 0; k < 4; ++k)
        for (const auto& [at, angle] : {std::pair{9.0 * k + 3.0, -180.0}, std::pair{9.0 * k + 6.0, 180.0}}) {
            const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {Expr(at), 0_cm}, .to = rect.topLeft(), .toOffset = {Expr(at), 0_cm}});
            doc.add(panel, Crease{.line = line.line(), .angle = angle, .opens = 90_deg});
        }
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE(mesh.creases.size() == 8);
    EXPECT((std::abs(std::abs(mesh.creases[0].angle) - 90.0) < 1e-9 && std::abs(std::abs(mesh.creases[0].endAngle) - 180.0) < 1e-9),
           "the mesh knows how far the cloth is turned at each end of the line: 90 degrees at the bottom, 180 at the top");
    const std::vector<Vec3> at = arranged(doc, cloth)[0];
    const auto wideAt = [&](double y) {
        double low = 1e9, high = -1e9;
        for (std::size_t i = 0; i < at.size(); ++i)
            if (std::abs(mesh.points[i].y - y) < 1e-6) low = std::min(low, at[i].x), high = std::max(high, at[i].x);
        return high - low;
    };
    const double top = wideAt(30.0), bottom = wideAt(0.0);
    EXPECT((std::abs(top - 12.0) < 1.0), "12 cm wide where the folds are shut");
    // At 90 degrees each pleat shows 6 cm along and 3 cm across: 6.7 cm.
    EXPECT((std::abs(bottom - 4.0 * std::hypot(6.0, 3.0)) < 1.5), "and as wide as the open folds leave it at the bottom");
}

// #304
TEST_CASE("a panel with a crease of 180 degrees across it is laid folded: half as wide, its layers a layer apart, the fold on the line")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 20_cm});
    const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {20_cm, 0_cm}, .to = rect.topLeft(), .toOffset = {20_cm, 0_cm}});
    doc.add(panel, Crease{.line = line.line(), .angle = 180_deg});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& mesh = cloth.panels[0];
    const std::vector<Vec3> at = arranged(doc, cloth)[0];
    double least = 1e9, most = -1e9, front = -1e9, back = 1e9;
    for (std::size_t i = 0; i < at.size(); ++i) {
        least = std::min(least, at[i].x), most = std::max(most, at[i].x);
        if (mesh.points[i].x < 20.0 - 1e-6) back = std::min(back, std::abs(at[i].z));
        if (mesh.points[i].x > 20.0 + 1e-6) front = std::max(front, std::abs(at[i].z));
    }
    EXPECT_NEAR(most - least, 20.0, "the 10 cm beyond the line lies on the 20 cm before it: 20 cm wide");
    const double layer = mesh.layerGap;
    EXPECT((front > 0.8 * layer && front < 1.3 * layer), "the folded part lies a layer from the rest");
    // The line's own particles lie on the fold, half a layer out.
    for (std::size_t i = 0; i < at.size(); ++i)
        if (std::abs(mesh.points[i].x - 20.0) < 1e-6) EXPECT_NEAR(std::abs(at[i].z), layer / 2.0, "a particle of the line is half a layer from the rest");
    // A line that ends inside the panel is not laid folded: the cloth alone holds it.
    Document inside;
    const PanelId other = inside.add(Panel{.name = "sheet"});
    const OpRef<Rect> square = inside.add(other, Rect{.width = 30_cm, .height = 20_cm});
    const OpRef<LineBetween> partial = inside.add(other, LineBetween{.from = square.bottomLeft(), .fromOffset = {20_cm, 5_cm}, .to = square.topLeft(), .toOffset = {20_cm, 0_cm}});
    inside.add(other, Crease{.line = partial.line(), .angle = 180_deg});
    inside.arrange(other, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh partCloth = meshOf(inside, evaluate(inside), {.particleDistance = 2_cm});
    EXPECT((!partCloth.panels[0].creases.empty() && !partCloth.panels[0].creases[0].across), "a line that ends inside is not across the panel");
    double wide = 0.0, narrow = 1e9;
    for (const Vec3& p : arranged(inside, partCloth)[0]) wide = std::max(wide, p.x), narrow = std::min(narrow, p.x);
    EXPECT_NEAR(wide - narrow, 30.0, "so the panel is laid flat");
}

TEST_CASE("a wrapped panel with pleats is laid round a body: shut where it goes round the body folded, its pleats opened where the body is wider, never wider than its cloth")
{
    // A body 24 cm wide and 16 deep up to 100 cm. A skirt 60 cm round with its ten pleats shut, 140 cm of
    // cloth, hangs from 130 cm down to 90: its top 30 cm are above the body, its last 10 round it.
    BodySurface box;
    const Vec3 low{-12, 0, -8}, high{12, 100, 8};
    for (int i = 0; i < 8; ++i) box.points.push_back({i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z});
    box.triangles = {{0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
    const Body body{.field = std::make_shared<const DistanceField>(box)};
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 60_cm, .height = 40_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 10, .depth = 4_cm});
    const double wrap = 350.0 * std::numbers::pi / 180.0;
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 110, 60.0 / wrap}, .wrap = 350});  // its upright axis through the body's middle
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& mesh = cloth.panels[0];
    const std::vector<Vec3> shut = arranged(doc, cloth)[0], round = arranged(doc, cloth, body)[0];
    // How far from the axis the cloth of a stretch of heights reaches, and how much longer than flat a side of a triangle is laid.
    const auto reach = [&](const std::vector<Vec3>& at, double from, double to) {
        double furthest = 0.0;
        for (std::size_t i = 0; i < at.size(); ++i)
            if (at[i].y >= from && at[i].y <= to) furthest = std::max(furthest, std::hypot(at[i].x, at[i].z));
        return furthest;
    };
    const auto stretched = [&](const std::vector<Vec3>& at) {
        double most = 0.0;
        for (const auto& t : mesh.triangles)
            for (int k = 0; k < 3; ++k) {
                const uint32_t a = t[k], b = t[(k + 1) % 3];
                most = std::max(most, length(at[b] - at[a]) / length(mesh.points[b] - mesh.points[a]) - 1.0);
            }
        return most;
    };
    std::size_t inside = 0, insideShut = 0;
    for (std::size_t i = 0; i < round.size(); ++i) inside += distanceTo(body, round[i]) < 0.0 ? 1 : 0, insideShut += distanceTo(body, shut[i]) < 0.0 ? 1 : 0;
    const double atTheTop = reach(round, 120, 130), roundTheBody = reach(round, 90, 98), laidOpen = 140.0 / wrap;
    std::printf("      shut it reaches %.1f cm from its axis and %zu particles are in the body; round the body %.1f cm at the top, %.1f cm at the body (the cloth laid open: %.1f), %zu in it; "
                "stretched %.0f%% shut, %.0f%% round the body\n",
                reach(shut, 90, 130), insideShut, atTheTop, roundTheBody, laidOpen, inside, 100 * stretched(shut), 100 * stretched(round));
    EXPECT((insideShut > 0), "laid shut, the skirt is narrower than the body and starts inside it");
    EXPECT((inside == 0), "laid round the body, no particle is inside it");
    EXPECT((std::abs(atTheTop - reach(shut, 120, 130)) < 0.5), "above the body its pleats are shut, as with no body");
    EXPECT((roundTheBody > std::hypot(12.0, 8.0) && roundTheBody < laidOpen + 0.5), "at the body it is as wide as the body's corners need, and not wider than its cloth");
    EXPECT((stretched(round) < stretched(shut) + 0.3), "opening the pleats stretches the cloth little more than its layers' gap does shut: it leans out gently above the body");
    EXPECT((arranged(doc, cloth, Body{})[0] == shut), "with no body every fold is laid shut");
}
