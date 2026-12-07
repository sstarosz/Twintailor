// Unit tests of Layout.cpp: panels arranged in space.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Cloth.h"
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
        doc.add(panel, Pleats{.edge = rect.top(), .count = 12, .depth = 53_cm / 24, .hipDown = 14_cm, .hipWidth = 55_cm});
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
            if (mesh.covered(t)) continue;
            for (int i = 0; i < 3; ++i) {
                const uint32_t a = t[i], b = t[(i + 1) % 3];
                worst = std::max(worst, length(placed[a] - placed[b]) / length(mesh.points[a] - mesh.points[b]) - 1.0);
            }
        }
        return worst;
    };
    const double uncut = worstFace(false), cut = worstFace(true);
    std::printf("      faces at the start stretched at most %.0f%% uncut, %.0f%% cut\n", uncut * 100, cut * 100);
    EXPECT(cut < uncut + 0.02, "cut on a slant after its pleats, no face is stretched more than in the uncut panel");
}

TEST_CASE("every pleat is laid pressed all the way down, with no hip line too")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt", .at = {30, 50}});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& mesh = cloth.panels[0];
    const Placement placed = arranged(doc, cloth);
    // How wide the panel is at a height of the flat panel.
    const auto across = [&](double y) {
        double low = 1e9, high = -1e9;
        for (std::size_t i = 0; i < placed[0].size(); ++i)
            if (std::abs(mesh.points[i].y - y) < 1e-9) low = std::min(low, placed[0][i].x), high = std::max(high, placed[0][i].x);
        return high - low;
    };
    bool behind = true, faces = true;
    for (std::size_t i = 0; i < placed[0].size(); ++i) {
        const Vec2 flat = mesh.points[i];
        const bool hidden = (flat.x > 12.0 + 1e-9 && flat.x < 18.0 - 1e-9) || (flat.x > -6.0 + 1e-9 && flat.x < 0.0 - 1e-9);
        if (hidden) behind = behind && placed[0][i].z < unarrangedDistance - 1e-6;
        if (!hidden) faces = faces && std::abs(placed[0][i].z - unarrangedDistance) < 1e-9;
    }
    EXPECT_NEAR((across(20.0)), (24.0), "at the pleated edge 36 cm of cloth with two pleats 3 cm deep is 24 cm wide, as worn");
    EXPECT_NEAR((across(0.0)), (24.0), "and as wide at the side across");
    EXPECT(behind, "each pleat's cloth is behind the face all the way down");
    EXPECT(faces, "the faces between the pleats are where the panel stands");
}

// #232
TEST_CASE("pleats fitted to the hips by a hip line are laid pressed all the way, as deep as they are at each height")
{
    // 24 cm at the top with two pleats 3 cm deep at the top, so 36 cm of cloth; 8 cm down, 30 cm wide: each pleat hides 3 cm
    // there and down to the side across.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt", .at = {30, 50}});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 1.5_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& mesh = cloth.panels[0];
    const Placement placed = arranged(doc, cloth);
    // How wide the panel is at a height of the flat panel, and whether some of it is behind the face there.
    const auto across = [&](double y) {
        double low = 1e9, high = -1e9;
        bool behind = false;
        for (std::size_t i = 0; i < placed[0].size(); ++i)
            if (std::abs(mesh.points[i].y - y) < 1e-9) {
                low = std::min(low, placed[0][i].x);
                high = std::max(high, placed[0][i].x);
                behind = behind || placed[0][i].z < unarrangedDistance - 1e-6;
            }
        return std::pair{high - low, behind};
    };
    const auto [top, pressedAtTop] = across(20.0);
    const auto [hip, pressedAtHip] = across(12.0);
    const auto [bottom, pressedAtBottom] = across(0.0);
    EXPECT_NEAR((top), (24.0), "at the pleated edge it is 24 cm wide, as worn");
    EXPECT_NEAR((hip), (30.0), "at the hip line as wide as the hips are given");
    EXPECT_NEAR((bottom), (30.0), "and so down to the side across");
    EXPECT((pressedAtTop && pressedAtHip && pressedAtBottom), "the pleats' cloth is behind the face all the way down");
    EXPECT_NEAR((across(16.0).first), (27.0), "halfway to the hip line, halfway between");
}

// #316
TEST_CASE("a pressed pleat in 5 mm wool is laid in flat layers a thickness apart, 5 mm and 10 mm behind the face, and turns round between them")
{
    // 24 cm at the top with two pleats 2 cm deep, fitted to 24 cm 8 cm down: 2 cm deep all the way, its lines straight down.
    Document doc;
    doc.set(Fabric{.thickness = 0.5_cm});
    const PanelId panel = doc.add(Panel{.name = "skirt", .at = {30, 50}});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 2_cm, .hipDown = 8_cm, .hipWidth = 24_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc));
    const PanelMesh& mesh = cloth.panels[0];
    const Placement placed = arranged(doc, cloth);
    // Each turn is half a circle 5 mm across: 7.85 mm of the cloth, 3.85 mm more than going straight across.
    constexpr double turn = 0.785;
    std::size_t first = 0, second = 0, rounding = 0;
    double worst = 0.0;
    for (uint32_t i = 0; i < mesh.points.size(); ++i) {
        if (!mesh.pressedIn[i]) continue;
        const PleatLines lines = linesOf(mesh.pleats[*mesh.pressedIn[i]]);
        const double fromFold = std::abs(mesh.points[i].x - lines.fold[2].x), behind = unarrangedDistance - placed[0][i].z;
        // The first layer from where the fold's round ends to the inner fold, the second from the inner fold's round on.
        if (fromFold > turn - 1e-3 && fromFold < 2.0 + 1e-3) {
            ++first;
            worst = std::max(worst, std::abs(behind - 0.5));
        } else if (fromFold > 2.0 + turn - 1e-3 && fromFold < 4.0 - 1e-3) {
            ++second;
            worst = std::max(worst, std::abs(behind - 1.0));
        } else if (fromFold > 1e-3 && fromFold < turn - 1e-3 && behind > 1e-3 && behind < 0.5 - 1e-3) {
            ++rounding;  // within the fold's round, between the face and the first layer
        }
    }
    std::printf("      a pleat 2 cm deep in 5 mm wool, laid: %zu particles in its first layer, %zu in its second, %zu in its fold's round; %.4f cm off their layers at the most\n", first, second, rounding, worst);
    EXPECT((first > 5 && second > 5), "each pleat has particles in both its layers");
    EXPECT(worst < 1e-6, "the first layer lies flat 5 mm behind the face, the second 10 mm: a thickness apart and parallel to it");
    EXPECT(rounding > 0, "between the face and the first layer the fold turns round, over more than one row of particles");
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
    // Shut, each pleat shows 3 cm along and its two steps of a layer across.
    EXPECT((std::abs(top - 4.0 * std::hypot(3.0, 2.0 * mesh.layerGap)) < 1.0), "where the folds are shut, 12 cm wide and a little for the layers' thickness");
    // At 90 degrees each pleat shows 6 cm along and 3 cm across: 6.7 cm.
    EXPECT((std::abs(bottom - 4.0 * std::hypot(6.0, 3.0)) < 1.5), "and as wide as the open folds leave it at the bottom");
}

// #304
TEST_CASE("a skirt of pleats with no hip line is laid shut where it is sewn and wider towards the hem, the cloth that shows not stretched")
{
    // 72 x 45 cm with 24 pleats 3 cm deep, wrapped round a hem of about 150 cm.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 72_cm, .height = 45_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 24, .depth = 3_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 150.0 / (2 * std::numbers::pi)}, .wrap = 360});
    for (const double distance : {2.0, 1.0}) {
        const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        const PanelMesh& mesh = cloth.panels[0];
        REQUIRE(mesh.problem.empty());
        const std::vector<Vec3> at = arranged(doc, cloth)[0];
        double longest = 0.0, shortest = 1e9, sum = 0.0, laid = 0.0;
        for (const auto& t : mesh.triangles)
            for (std::size_t k = 0; k < 3 && !mesh.covered(t); ++k) {
                const uint32_t a = t[k], b = t[(k + 1) % 3];
                const double flat = length(mesh.points[b] - mesh.points[a]), now = length(at[b] - at[a]);
                longest = std::max(longest, now / flat), shortest = std::min(shortest, now / flat);
                sum += flat, laid += now;
            }
        std::printf("      pleats with no hip line, laid, particles %.0f cm apart: sides %.2f to %.2f of their length, all together %.3f\n", distance, shortest, longest, laid / sum);
        EXPECT((longest < 1.25 && shortest > 0.95), "no side of the cloth that shows starts much longer or shorter than it is: only the bend round the body");
        EXPECT(std::abs(laid / sum - 1.0) < 0.05, "and all together they are as long as the cloth");
    }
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

// #304
TEST_CASE("a pleated skirt sewn by its top to a band that goes round starts hung from it, the same however it was placed itself")
{
    // A 72 cm band 4 cm high round an upright axis, its bottom 98 cm up; a 72 cm skirt of 12 pleats fitted to 96 cm
    // hips 18 cm down, closed at the back and sewn to it.
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 72_cm, .height = 4_cm});
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(skirt, Rect{.width = 72_cm, .height = 40_cm});
    doc.add(skirt, Pleats{.edge = rect.top(), .count = 12, .depth = 2_cm, .hipDown = 18_cm, .hipWidth = 96_cm});
    doc.add(Seam::between({band, bandRect.left()}, {band, bandRect.right()}));
    doc.add(Seam::between({skirt, rect.left()}, {skirt, rect.right()}));
    const SeamId waist = doc.add(Seam::between({band, bandRect.bottom()}, {skirt, rect.top()}));
    const double radius = 72.0 / (2 * std::numbers::pi);
    const Arrangement goingRound{.placed = true, .at = {0, 100, radius}, .wrap = 360};
    doc.arrange(band, goingRound);

    const std::vector<Arrangement> places{{.placed = true, .at = {60, 20, 40}}, {.placed = true, .at = {0, 80, 16}, .turn = 90, .wrap = 180}, {}};
    const auto start = [&](const Arrangement& place) {
        doc.arrange(skirt, place);
        return arranged(doc, meshOf(doc, evaluate(doc), {.particleDistance = 2_cm}))[1];
    };
    const std::vector<Vec3> hung = start(places[0]);
    EXPECT((start(places[1]) == hung && start(places[2]) == hung), "flat and far off, half wrapped and turned, or never placed, it starts the same");

    const PanelMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm}).panels[1];
    double atTheTop = 0.0, atTheHip = 0.0, top = 0.0;
    for (std::size_t i = 0; i < mesh.points.size(); ++i) {
        const double out = std::hypot(hung[i].x, hung[i].z);
        if (std::abs(mesh.points[i].y - 40.0) < 1e-6) atTheTop = std::max(atTheTop, out), top = std::max(top, hung[i].y);
        if (std::abs(mesh.points[i].y - 22.0) < 1.0) atTheHip = std::max(atTheHip, out);
    }
    EXPECT((std::abs(atTheTop - radius) < 0.2 && std::abs(top - 98.0) < 0.2), "at the top it is as the band, at the band's edge");
    EXPECT(std::abs(atTheHip - 1.05 * 96.0 / (2 * std::numbers::pi)) < 0.2, "from the hip line down it goes round a little wider than the hips given");

    // Sewn to no band that goes round, it starts where it was placed.
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 100, radius}});
    EXPECT((start(places[0]) != start(places[1])), "a flat band hangs nothing");
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 100, radius}, .tilt = 90, .wrap = 360});
    EXPECT((start(places[0]) != start(places[1])), "nor does one lying on its side, as a cuff round an arm");
    doc.arrange(band, goingRound);
    doc.remove(waist);
    EXPECT((start(places[0]) != start(places[1])), "nor a band it is not sewn to");
}
