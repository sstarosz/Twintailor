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
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

TEST_CASE("a new panel's first place is where the table has it, standing in front of the body") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front", .at = {100, 50}, .angle = 30});
    doc.add(panel, Rect{.width = 40_cm, .height = 60_cm});
    const Result shapes = evaluate(doc);
    const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 4_cm});
    const Arrangement standing = arrangementOf(doc, cloth.panels[0]);
    const Arrangement first = firstPlace(doc.get(panel), shapes[panel]);
    EXPECT((first.placed), "it is a place of its own");
    EXPECT((std::abs(first.at.x - standing.at.x) < 1e-9 && std::abs(first.at.y - standing.at.y) < 1e-9 && first.at.z == standing.at.z &&
            first.roll == 30.0),
           "the same place the panel stood in before it had one: nothing jumps");
    EXPECT((!firstPlace(doc.get(panel), Pattern{}).placed), "an outline with no corners gets no place");
}

TEST_CASE("a panel's anchor moves with its sewn edges, so it grows away from them") {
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
    EXPECT((anchorAfterChange(doc, skirt, before, after, middle) == Vec2{15, 30}),
           "sides that grew longer do not hold it; the waist, which kept its length, does");
}

TEST_CASE("a sewn edge that a point, a dart or the foot of a dart inside the panel divides holds the anchor where it was") {
    for (const int divided : {0, 1, 2}) {
        INFO((divided == 0 ? "a point" : divided == 1 ? "a dart into the edge" : "a dart inside the panel"));
        Document doc;
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<Rect> rect = doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
        const PanelId facing = doc.add(Panel{.name = "facing"});
        const OpRef<Rect> strip = doc.add(facing, Rect{.width = 40_cm, .height = 4_cm});
        doc.add(Seam::between({back, rect.bottom()}, {facing, strip.top()}));
        const Pattern before = evaluate(doc)[back];
        if (divided == 0) {
            doc.add(back, AddPoint{.at = {rect.bottom(), 10_cm}, .measured = AddPoint::Measured::FromStart});
        }
        if (divided == 1) {
            doc.add(back, Dart{.at = {rect.bottom(), 10_cm}});
        }
        if (divided == 2) {
            doc.add(back, Dart{.at = {rect.bottom(), 10_cm}, .fromEdge = 20_cm});
        }
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        EXPECT((anchorAfterChange(doc, back, before, shapes[back], {20, 25}) == Vec2{20, 25}),
               "the hem is where it was from end to end: the panel does not move");
    }
}

// #596
TEST_CASE("a sewn edge divided in a panel holds the anchor of its mirrored copy and of its mirrored half too") {
    for (const bool copy : {true, false}) {
        INFO((copy ? "a mirrored copy" : "a half that is mirrored in the panel"));
        Document doc;
        const PanelId leg = doc.add(Panel{.name = "leg"});
        const OpRef<Rect> rect = doc.add(leg, Rect{.width = 30_cm, .height = 80_cm});
        PanelId other = leg;
        EdgeRef edge = rect.right();
        if (copy) {
            other = doc.add(Panel{.name = "other leg"});
            doc.add(other, Instance{.source = leg, .mirrored = true});
        } else {
            edge = doc.add(leg, Mirror{.across = rect.left()}).image(rect.right());
        }
        const PanelId facing = doc.add(Panel{.name = "facing"});
        const OpRef<Rect> strip = doc.add(facing, Rect{.width = 80_cm, .height = 4_cm});
        doc.add(Seam::between({other, edge}, {facing, strip.top()}));
        const Pattern before = evaluate(doc)[other];
        doc.add(leg, AddPoint{.at = {rect.right(), 8_cm}, .measured = AddPoint::Measured::FromStart});
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        const Vec2 anchor{-3, 40};
        EXPECT((length(anchorAfterChange(doc, other, before, shapes[other], anchor) - anchor) < 1e-9), "no outline changed, so it stays");
    }
}

TEST_CASE("a seam that sews a panel to itself alone, as a dart's legs, does not move its anchor when the dart changes") {
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
    const PanelId facing = doc.add(Panel{.name = "facing"});
    const OpRef<Rect> strip = doc.add(facing, Rect{.width = 40_cm, .height = 4_cm});
    doc.add(Seam::between({back, rect.left()}, {facing, strip.top()}));
    const OpRef<Dart> dart = doc.add(back, Dart{.at = {rect.top(), 20_cm}, .width = 2_cm, .height = 10_cm});
    doc.add(Seam::between({back, dart.firstLeg()}, {back, dart.secondLeg()}));
    const Pattern before = evaluate(doc)[back];
    doc.set(dart, &Dart::height, Expr(16_cm));
    const Pattern after = evaluate(doc)[back];
    EXPECT((anchorAfterChange(doc, back, before, after, {20, 25}) == Vec2{20, 25}),
           "the dart made deeper, its legs' middles move, and the panel stays where its side seam holds it");
}

TEST_CASE("a panel far out on the table wraps round to stand near the body") {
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
    std::printf("      near %.0f, %.0f, %.0f; far %.0f, %.0f, %.0f; high %.0f, %.0f, %.0f\n", n.at.x, n.at.y, n.at.z, f.at.x, f.at.y,
                f.at.z, h.at.x, h.at.y, h.at.z);
    EXPECT((n.at.x == 0.0 && n.at.y == 100.0 && n.at.z == unarrangedDistance),
           "within reach of the body, it stands where the table has it");
    EXPECT((std::abs(f.at.x) <= standingAcross && f.at.y == 100.0), "far to the side, it wraps round to stand beside the body");
    EXPECT((f.at.z == unarrangedDistance + 2 * standingStepForward),
           "a step further forward for each time round, clear of the first panels");
    EXPECT((h.at.y >= standingLowest && h.at.y < standingHighest && h.at.z > unarrangedDistance),
           "far up the table, it wraps round in height too");
}

TEST_CASE("panels are arranged in space") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front", .at = {30, 50}});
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
        upright = upright && std::abs(p.x - (30 + flat.x)) < 1e-9 && std::abs(p.y - (50 + flat.y)) < 1e-9 &&
                  std::abs(p.z - unarrangedDistance) < 1e-9;
    }
    EXPECT((upright), "unarranged, it stands where the table has it");

    // Arranged: its centre goes where asked; a quarter turn puts its width along z.
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 110, 20}, .turn = 90});
    placed = arranged(doc, cloth);
    Vec3 low = placed[0][0];
    Vec3 high = placed[0][0];
    for (const Vec3& p : placed[0]) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    EXPECT((std::abs(high.x - low.x) < 1e-9 && std::abs((high.z - low.z) - 40.0) < 1e-9 && std::abs((high.y - low.y) - 60.0) < 1e-9),
           "turned a quarter, it is edge-on");
    EXPECT((std::abs((low.z + high.z) / 2 - 20.0) < 1e-9 && std::abs((low.y + high.y) / 2 - 110.0) < 1e-9), "centred where it was put");

    // Wrapped half way round: both side edges end up directly behind the middle, a diameter apart.
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 110, 20}, .wrap = 180});
    placed = arranged(doc, cloth);
    const double radius = 40.0 / pi;
    double deepest = 0.0;
    double widest = 0.0;
    for (const Vec3& p : placed[0]) {
        deepest = std::min(deepest, p.z - 20.0);
        widest = std::max(widest, std::abs(p.x));
    }
    EXPECT((std::abs(deepest + radius) < 1e-6 && std::abs(widest - radius) < 0.2),
           "wrapped half round, it is half a cylinder behind its middle");
    // Bending does not stretch: neighbours along a row stay the same distance apart along the arc.
    const EdgeParticles* bottom = cloth.panels[0].along(OpRef<Rect>(doc.operations(panel).front()).bottom());
    double arc = 0.0;
    for (std::size_t i = 1; i < bottom->points.size(); ++i) {
        arc += length(placed[0][bottom->points[i]] - placed[0][bottom->points[i - 1]]);
    }
    EXPECT((arc > 39.0 && arc <= 40.0 + 1e-9), "and its bottom edge is still 40 cm long");
}

TEST_CASE(
    "a panel worn over another starts outside it, two layer gaps out, its shape kept; one next to the body stays where it is arranged") {
    Document doc;
    const PanelId shirt = doc.add(Panel{.name = "shirt front"});
    doc.add(shirt, Rect{.width = 40_cm, .height = 60_cm});
    const PanelId jacket = doc.add(Panel{.name = "jacket front"});
    doc.add(jacket, Rect{.width = 36_cm, .height = 40_cm});
    // The jacket arranged 9 cm behind the shirt, inside it, as an artist may put it.
    doc.arrange(shirt, Arrangement{.placed = true, .at = {0, 110, 28}});
    doc.arrange(jacket, Arrangement{.placed = true, .at = {0, 115, 19}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const auto zOf = [](const std::vector<Vec3>& points) {
        double low = points.front().z;
        double high = low;
        for (const Vec3& p : points) {
            low = std::min(low, p.z);
            high = std::max(high, p.z);
        }
        return std::pair{low, high};
    };

    const Placement both = arranged(doc, cloth);
    EXPECT((zOf(both[1]).first == 19.0 && zOf(both[1]).second == 19.0),
           "with one wear order the jacket stays where it is arranged, inside the shirt");

    doc.setWearOrder(jacket, 1);
    const Placement worn = arranged(doc, cloth);
    const double gap = 2.0 * cloth.panels[1].layerGap;
    EXPECT((zOf(worn[0]).first == 28.0 && zOf(worn[0]).second == 28.0), "the shirt is next to the body: it stays");
    EXPECT((std::abs(zOf(worn[1]).first - (28.0 + gap)) < 1e-6 && std::abs(zOf(worn[1]).second - (28.0 + gap)) < 1e-6),
           "the jacket starts outside the shirt, two layer gaps out");
    EXPECT((worstStretch(cloth, worn) < 1e-9), "moved straight out, its shape kept");
    EXPECT((doc.get(jacket).arrangement.at.z == 19.0), "its arrangement stays as it is");

    doc.arrange(jacket, Arrangement{.placed = true, .at = {0, 115, 35}});
    EXPECT((zOf(arranged(doc, cloth)[1]).first == 35.0), "a jacket arranged outside the shirt already stays where it is");
    doc.arrange(jacket, Arrangement{.placed = true, .at = {60, 115, 19}});
    EXPECT((zOf(arranged(doc, cloth)[1]).first == 19.0), "and so does one beside it, over no cloth of the shirt");
}

TEST_CASE("a sleeve worn over a sleeve, arranged turned and tilted in the same place, starts about two layer gaps out, not tens of cm") {
    // A sleeve arranged turned to the side and tilted well up, as a raised arm's: moving it straight out from
    // the body moves it far less out of the cloth under it than it goes.
    Document doc;
    const PanelId shirt = doc.add(Panel{.name = "shirt sleeve"});
    doc.add(shirt, Rect{.width = 30_cm, .height = 40_cm});
    const PanelId jacket = doc.add(Panel{.name = "jacket sleeve"});
    doc.add(jacket, Rect{.width = 26_cm, .height = 36_cm});
    const Arrangement sleeve{.placed = true, .at = {35, 104, -1}, .turn = 96, .tilt = -70, .roll = -3};
    doc.arrange(shirt, sleeve);
    doc.arrange(jacket, sleeve);
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement alone = arranged(doc, cloth);
    doc.setWearOrder(jacket, 1);
    const Placement worn = arranged(doc, cloth);
    const double gap = cloth.panels[1].layerGap;
    double least = 1e9;
    double most = 0.0;
    for (std::size_t k = 0; k < worn[1].size(); ++k) {
        const double moved = length(worn[1][k] - alone[1][k]);
        least = std::min(least, moved);
        most = std::max(most, moved);
    }
    INFO("moved from " << least << " to " << most << " cm; a layer gap is " << gap << " cm");
    EXPECT((least >= 1.9 * gap), "every particle of the jacket's sleeve is moved out of the shirt's, two layer gaps");
    EXPECT((most <= 2.5 * gap), "and none much further: the sleeve stays where it was arranged");
}

TEST_CASE("a wrapped panel worn over a wrapped one starts round outside it, every particle") {
    Document doc;
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    doc.add(skirt, Rect{.width = 60_cm, .height = 40_cm});
    const PanelId coat = doc.add(Panel{.name = "coat"});
    doc.add(coat, Rect{.width = 50_cm, .height = 30_cm});
    // Each half round the body's middle line: the coat at a smaller radius, inside the skirt.
    const double skirtRadius = 60.0 / pi;
    const double coatRadius = 50.0 / pi;
    doc.arrange(skirt, Arrangement{.placed = true, .at = {0, 80, skirtRadius}, .wrap = 180});
    doc.arrange(coat, Arrangement{.placed = true, .at = {0, 80, coatRadius}, .wrap = 180});
    doc.setWearOrder(coat, 1);
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement worn = arranged(doc, cloth);
    const auto radiusOf = [](Vec3 p) { return std::hypot(p.x, p.z); };
    double outermostSkirt = 0.0;
    double innermostCoat = 1e9;
    for (const Vec3& p : worn[0]) {
        outermostSkirt = std::max(outermostSkirt, radiusOf(p));
    }
    for (const Vec3& p : worn[1]) {
        innermostCoat = std::min(innermostCoat, radiusOf(p));
    }
    EXPECT((innermostCoat >= outermostSkirt + cloth.panels[1].layerGap),
           "every particle of the coat is outside the skirt, more than a layer gap out");
    EXPECT((innermostCoat < outermostSkirt + 3.0 * cloth.panels[1].layerGap), "and not much further");
}

TEST_CASE("a mirrored arrangement points every direction of the mirrored panel as in a mirror") {
    const Arrangement was{.placed = true, .at = {10, 120, 20}, .turn = 30, .tilt = 15, .roll = -40, .wrap = 90, .anchor = Vec2{4, 7}};
    const Arrangement image = mirrored(was);
    EXPECT((image.placed && image.at.x == -10.0 && image.at.y == 120.0 && image.at.z == 20.0 && image.wrap == 90.0 &&
            image.anchor == Vec2{-4, 7}),
           "across x = 0");
    // The panel's own x is the other way round in the mirrored outline, and so is x in space.
    for (const Vec3 own : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) {
        const Vec3 there = inSpace(was, own);
        EXPECT((length(inSpace(image, {-own.x, own.y, own.z}) - Vec3{-there.x, there.y, there.z}) < 1e-9),
               "each of its directions is the mirror image");
    }
    EXPECT((mirrored(image) == was), "mirrored twice, it is where it was");
}

TEST_CASE("an arrangement turned about any axis keeps its anchor and turns every point of the panel") {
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
        EXPECT((now.at.x == was.at.x && now.at.y == was.at.y && now.at.z == was.at.z && now.anchor == was.anchor),
               "the anchor stays where it stands");
        // Every direction of the panel turns by the same turn about the axis.
        const Vec3 k = normalized(axis);
        const double c = std::cos(37.0 * pi / 180.0);
        const double s = std::sin(37.0 * pi / 180.0);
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
        const Vec3 k = inSpace(lying, {1, 0, 0});
        const Vec3 v = inSpace(lying, own);
        EXPECT(near(inSpace(flat, own), v * 0.0 + cross(k, v) + k * dot(k, v)),
               "and each of its own axes points where the quarter turn takes it");
    }
}

TEST_CASE("a panel turned about a point away from its anchor keeps whatever is at that point where it is") {
    const Arrangement was{.placed = true, .at = {10, 120, 20}, .turn = 30, .tilt = 15, .roll = -40, .wrap = 90, .anchor = Vec2{4, 7}};
    const Vec3 through{18, 90, 35};
    const Vec3 axis{0.3, 1.0, -0.2};
    const Arrangement now = turnedAbout(was, axis, 70.0, through);
    const Motion motion{.before = was, .after = now};
    EXPECT((length(motion(through) - through) < 1e-9), "the point it is turned about stays");
    EXPECT((length(now.at - was.at) > 5.0), "so the anchor goes round it");
    const Arrangement atTheAnchor = turnedAbout(was, axis, 70.0);
    EXPECT((now.turn == atTheAnchor.turn && now.tilt == atTheAnchor.tilt && now.roll == atTheAnchor.roll && now.wrap == was.wrap &&
            now.anchor == was.anchor),
           "it is turned by as much as about its anchor");
    EXPECT((turnedAbout(was, axis, 70.0, was.at) == atTheAnchor), "about the anchor it is the same turn");
}

// #258
TEST_CASE("each height of a tapered panel is wrapped about a radius from its own width, so that its sides meet all the way down") {
    // 50 cm wide at the top, 24 at the bottom; then the same with one side straight, and off its anchor.
    for (const auto& [leftIn, rightIn, anchor] :
         {std::tuple{13.0, 13.0, 25.0}, std::tuple{26.0, 0.0, 25.0}, std::tuple{13.0, 13.0, 12.0}}) {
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
            const uint32_t across =
                *std::ranges::min_element(right->points, {}, [&](uint32_t j) { return std::abs(cloth.panels[0].points[j].y - flat.y); });
            const double apart = std::abs(cloth.panels[0].points[across].y - flat.y);
            widest = std::max(widest, length(at[i] - at[across]) - apart);
        }
        EXPECT(widest < 0.2, "and all the way between");
        // Its hem is as long as it was cut.
        const EdgeParticles* hem = cloth.panels[0].along(rect.bottom());
        double around = 0.0;
        for (std::size_t i = 1; i < hem->points.size(); ++i) {
            around += length(at[hem->points[i]] - at[hem->points[i - 1]]);
        }
        EXPECT((around > 0.98 * (50 - leftIn - rightIn) && around <= 50 - leftIn - rightIn + 1e-6), "the hem is not stretched");
    }
}

TEST_CASE("a panel that narrows by more than a centimetre in each centimetre, as at a peak or round a ring, is bent about one radius") {
    const auto offOneRadius = [](Document& doc, PanelId panel, double wrap) {
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 0}, .wrap = wrap, .anchor = Vec2{}});
        const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 3_cm});
        const std::vector<Vec3> at = arranged(doc, cloth)[0];
        const Bounds box = *bounds(cloth.panels[0].points);
        const double radius = (box.max.x - box.min.x) / radians(wrap);
        double off = 0.0;
        for (std::size_t i = 0; i < at.size(); ++i) {
            const Vec2 flat = cloth.panels[0].points[i];
            off = std::max(
                off, length(at[i] - Vec3{radius * std::sin(flat.x / radius), 80 + flat.y, radius * (std::cos(flat.x / radius) - 1.0)}));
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

TEST_CASE("a pleated panel whose hem is cut on a slant after its pleats is laid as the uncut one: no face is stretched at the start") {
    // The pleated skirt sample's front, its hem then cut from 5 cm up on the left to 30 cm under the top on the
    // right, curved 5 cm in. Laid about middles of their own, the heights the cut shortens were bent tighter
    // and pulled sideways: faces nine times their length.
    const auto worstFace = [](bool cut) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "front"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 45_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 12, .depth = 3_cm, .hipDown = 14_cm, .hipWidth = 55_cm});
        if (cut) {
            const OpRef<LineBetween> hem = doc.add(panel, LineBetween{.from = rect.bottomLeft(),
                                                                      .fromOffset = {0_cm, 5_cm},
                                                                      .to = rect.topRight(),
                                                                      .toOffset = {0_cm, -30_cm},
                                                                      .bulge = -5_cm});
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
                const uint32_t a = t[i];
                const uint32_t b = t[(i + 1) % 3];
                worst = std::max(worst, length(placed[a] - placed[b]) / length(mesh.points[a] - mesh.points[b]) - 1.0);
            }
        }
        return worst;
    };
    const double uncut = worstFace(false);
    const double cut = worstFace(true);
    std::printf("      faces at the start stretched at most %.0f%% uncut, %.0f%% cut\n", uncut * 100, cut * 100);
    EXPECT(cut < uncut + 0.1,
           "cut on a slant after its pleats, no face is stretched more than in the uncut panel, within a tenth of its length");
}

TEST_CASE(
    "a panel pleated with no hip line is laid with its pleats folded right back from the pleated edge to the side across: as wide as its pleated edge all the way") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt", .at = {30, 50}});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& mesh = cloth.panels[0];
    const Placement placed = arranged(doc, cloth);
    // How wide the panel is at a height of the flat panel, and how far apart its nearest and furthest cloth there.
    const auto across = [&](double y) {
        double low = 1e9;
        double high = -1e9;
        double near = 1e9;
        double far = -1e9;
        for (std::size_t i = 0; i < placed[0].size(); ++i) {
            if (std::abs(mesh.points[i].y - y) < 1e-9) {
                low = std::min(low, placed[0][i].x), high = std::max(high, placed[0][i].x);
                near = std::min(near, placed[0][i].z), far = std::max(far, placed[0][i].z);
            }
        }
        return std::pair{high - low, far - near};
    };
    const auto [top, layersAtTheTop] = across(20.0);
    const auto [bottom, layersAtTheBottom] = across(0.0);
    EXPECT_NEAR((top), (24.0), "at the pleated edge 36 cm of cloth with two pleats 3 cm deep is 24 cm wide");
    EXPECT_NEAR((bottom), (24.0), "and at the side across too: the pleats are folded all the way");
    EXPECT((layersAtTheTop > 1e-6 && layersAtTheBottom > 1e-6), "the cloth lies in layers, one behind another, at both");
    std::printf("      layers %.3f cm from the nearest to the furthest at the pleated edge, %.3f cm at the side across\n", layersAtTheTop,
                layersAtTheBottom);
    EXPECT((layersAtTheTop < 2.0 && layersAtTheBottom < 2.0),
           "and they are close: three layers, less than 2 cm from the nearest to the furthest");
}

// #322
TEST_CASE("pleats pressed to any angle, hold and opening are laid as pleats folded flat are: shut, as they are sewn at their edge") {
    const auto placedWith = [](Expr angle, Expr hold, Expr opens) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt", .at = {30, 50}});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .angle = angle, .hold = hold, .opens = opens});
        const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        return arranged(doc, cloth)[0];
    };
    const std::vector<Vec3> flat = placedWith(180_deg, 1.0, 0_deg);
    const auto same = [&](const std::vector<Vec3>& other) {
        if (other.size() != flat.size()) {
            return false;
        }
        for (std::size_t i = 0; i < flat.size(); ++i) {
            if (length(other[i] - flat[i]) > 1e-9) {
                return false;
            }
        }
        return true;
    };
    EXPECT(same(placedWith(180_deg, 1.0, 120_deg)), "pleats that open towards the hem start shut");
    EXPECT(same(placedWith(120_deg, 1.0, 0_deg)), "pleats pressed to 120 degrees start shut");
    EXPECT(same(placedWith(180_deg, 0.0, 0_deg)), "pleats that hold nothing start shut");
    EXPECT(same(placedWith(0_deg, 1.0, 0_deg)), "and pleats not pressed at all, each fold the way its pleat turns it");
}

TEST_CASE(
    "a pleated piece of a ring is laid folded along its radii, also when it goes more than half way round: as far round its centre as the ring was before its pleats") {
    // 90 degrees of a ring, and 12 pleats 2 cm deep at a waist of 36 cm: 210 degrees of cloth.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<RingSector> ring = doc.add(panel, RingSector{.innerLength = 36_cm, .sweep = 90_deg, .depth = 30_cm});
    doc.add(panel, Pleats{.edge = ring.inner(), .count = 12, .depth = 2_cm});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR((shapes[panel].edge(ring.inner()).arc->sweep), (-210.0), "the cloth goes 210 degrees round");
    const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1.5_cm});
    const Placement placed = arranged(doc, cloth);
    // Standing flat in front of the body, the ring's centre is as far over the middle of the waist as the waist's radius.
    const double radius = 36.0 / radians(90.0);
    Vec3 middle{};
    double nearest = 1e9;
    for (std::size_t i = 0; i < placed[0].size(); ++i) {
        if (const double off = length(cloth.panels[0].points[i] - Vec2{0.0, -radius}); off < nearest) {
            nearest = off, middle = placed[0][i];
        }
    }
    const Vec3 centre = middle + Vec3{0.0, radius, 0.0};
    double low = 1e9;
    double high = -1e9;
    double layers = 0.0;
    for (const Vec3& p : placed[0]) {
        const double round = degrees(std::atan2(p.x - centre.x, centre.y - p.y));  // from straight down, to the right
        low = std::min(low, round), high = std::max(high, round);
        layers = std::max(layers, std::abs(p.z - middle.z));
        EXPECT((std::hypot(p.x - centre.x, p.y - centre.y) > radius - 0.5), "no cloth is folded over the ring's centre");
    }
    std::printf("      folded, the cloth goes from %.1f to %.1f degrees round the ring's centre, its layers within %.2f cm\n", low, high,
                layers);
    EXPECT((high - low > 89.0 && high - low < 96.0), "folded it goes 90 degrees round, and the width of a pleat's fold at most");
    EXPECT((layers < 4.5), "in three or four layers that lie on each other, 0.9 cm apart, not one higher with each of its 24 folds");
}

// #322
TEST_CASE(
    "a pleated piece of a ring that is wrapped is laid as a cone round an upright axis: its waist level and as far from the axis all round, its hem level and further out") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<RingSector> ring = doc.add(panel, RingSector{.innerLength = 36_cm, .sweep = 60_deg, .depth = 40_cm});
    doc.add(panel, Pleats{.edge = ring.inner(), .count = 12, .depth = 2_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .wrap = 180});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const ClothMesh cloth = meshOf(doc, shapes, {.particleDistance = 1.5_cm});
    const PanelMesh& mesh = cloth.panels[0];
    const Placement placed = arranged(doc, cloth);
    // Half way round with 36 cm at the waist: a ring of 72 cm, its axis that far behind the front of the waist.
    const double waistRadius = 36.0 / std::numbers::pi;
    const double flatRadius = 36.0 / radians(60.0);
    const Vec3 axis{0.0, 0.0, -waistRadius};
    const auto along = [&](const EdgeRef& edge) {
        const EdgeParticles& particles = *std::ranges::find(mesh.edges, edge, &EdgeParticles::edge);
        double lowest = 1e9;
        double highest = -1e9;
        double nearest = 1e9;
        double furthest = -1e9;
        double behind = 1e9;
        for (const uint32_t i : particles.points) {
            const Vec3 p = placed[0][i];
            lowest = std::min(lowest, p.y), highest = std::max(highest, p.y);
            const double out = std::hypot(p.x - axis.x, p.z - axis.z);
            nearest = std::min(nearest, out), furthest = std::max(furthest, out);
            behind = std::min(behind, p.z - axis.z);
        }
        return std::array{lowest, highest, nearest, furthest, behind};
    };
    const auto waist = along(ring.inner());
    const auto hem = along(ring.outer());
    std::printf(
        "      the waist at %.2f to %.2f cm high and %.2f to %.2f cm from the axis; the hem at %.2f to %.2f cm and %.2f to %.2f cm\n",
        waist[0], waist[1], waist[2], waist[3], hem[0], hem[1], hem[2], hem[3]);
    EXPECT((std::abs(waist[0] - 100.0) < 0.3 && std::abs(waist[1] - 100.0) < 0.3),
           "the waist is level, at the height of the arrangement's place");
    EXPECT((waist[2] > waistRadius - 1.5 && waist[3] < waistRadius + 4.5),
           "and a ring of 72 cm about the axis, the layers of its pleats on it, each 0.9 cm outside the last");
    EXPECT((waist[4] > -1.0), "half way round: none of it behind the axis by more than its layers");
    const double slant = std::sqrt(1.0 - 1.0 / 9.0);  // 60 degrees of a ring over 180: the cone's side is asin(1/3) off its axis
    EXPECT((std::abs(hem[0] - (100.0 - 40.0 * slant)) < 0.3 && std::abs(hem[1] - hem[0]) < 0.6),
           "the hem is level too, 40 cm down the cone's side");
    EXPECT(
        (hem[2] > (flatRadius + 40.0) / 3.0 - 1.5 && hem[3] < (flatRadius + 40.0) / 3.0 + 4.5),
        "and a third as far from the axis as from the ring's centre on the flat: the cloth is as long round the cone as it is on the table");
}

TEST_CASE(
    "a piece of a ring with no pleats that is wrapped is laid as a cone too: its waist level and round the axis, its hem level and further out") {
    // The circle skirt sample's halves, from a quarter to two thirds of a circle in all: each wrapped not quite half way
    // round, and sewn to the other at the sides and to a waistband, which moves the particles of its edges off the true
    // outline a little.
    for (const double sweep : {45.0, 90.0, 110.0}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<RingSector> ring = doc.add(panel, RingSector{.innerLength = 35_cm, .sweep = Expr(sweep), .depth = 60_cm});
        const PanelCopy other = doc.copy(panel, Panel{.name = "other half"});
        doc.add(Seam::between({panel, ring.endSide()}, {other, other[ring].startSide()}));
        doc.add(Seam::between({other, other[ring].endSide()}, {panel, ring.startSide()}));
        const PanelId band = doc.add(Panel{.name = "waistband"});
        const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 70_cm, .height = 4_cm});
        doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                     .b = {SeamStretch::whole({panel, ring.inner()}, false), SeamStretch::whole({other, other[ring].inner()}, false)}});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .wrap = 179});
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        const ClothMesh cloth = meshOf(doc, shapes);
        const PanelMesh& mesh = cloth.panels[0];
        const Placement placed = arranged(doc, cloth);
        const double waistRadius = 35.0 / radians(179.0);
        const double flatRadius = 35.0 / radians(sweep);
        const double sine = sweep / 179.0;
        const Vec3 axis{0.0, 0.0, -waistRadius};
        const auto along = [&](const EdgeRef& edge) {
            const EdgeParticles& particles = *std::ranges::find(mesh.edges, edge, &EdgeParticles::edge);
            double lowest = 1e9;
            double highest = -1e9;
            double nearest = 1e9;
            double furthest = -1e9;
            for (const uint32_t i : particles.points) {
                const Vec3 p = placed[0][i];
                lowest = std::min(lowest, p.y), highest = std::max(highest, p.y);
                const double out = std::hypot(p.x - axis.x, p.z - axis.z);
                nearest = std::min(nearest, out), furthest = std::max(furthest, out);
            }
            return std::array{lowest, highest, nearest, furthest};
        };
        const auto waist = along(ring.inner());
        const auto hem = along(ring.outer());
        INFO(sweep << " degrees: the waist at " << waist[0] << " to " << waist[1] << " cm high and " << waist[2] << " to " << waist[3]
                   << " cm from the axis; the hem at " << hem[0] << " to " << hem[1] << " cm and " << hem[2] << " to " << hem[3] << " cm");
        EXPECT((std::abs(waist[0] - 100.0) < 0.1 && std::abs(waist[1] - 100.0) < 0.1),
               "the waist is level, at the height of the arrangement's place");
        EXPECT((std::abs(waist[2] - waistRadius) < 0.1 && std::abs(waist[3] - waistRadius) < 0.1), "and a ring about the axis");
        EXPECT((std::abs(hem[0] - (100.0 - 60.0 * std::sqrt(1.0 - sine * sine))) < 0.1 && std::abs(hem[1] - hem[0]) < 0.1),
               "the hem is level too, 60 cm down the cone's side");
        EXPECT((std::abs(hem[2] - (flatRadius + 60.0) * sine) < 0.1 && std::abs(hem[3] - hem[2]) < 0.1),
               "and as long round the cone as it is on the table");
    }
}

TEST_CASE(
    "a panel whose pleats have a hip line is laid folded along their creases as they hang from the hip line: as wide as the hips all the way") {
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
        double low = 1e9;
        double high = -1e9;
        double near = 1e9;
        double far = -1e9;
        for (std::size_t i = 0; i < placed[0].size(); ++i) {
            if (std::abs(mesh.points[i].y - y) < 1e-9) {
                low = std::min(low, placed[0][i].x), high = std::max(high, placed[0][i].x);
                near = std::min(near, placed[0][i].z), far = std::max(far, placed[0][i].z);
            }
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
TEST_CASE(
    "a panel with many knife pleats of creases is laid with its layers a few layers deep, not climbing with every pleat, and wrapped round it closes") {
    // 24 pleats 3 cm deep (a crease at 9 k + 3 and 9 k + 6) lay 144 cm of a 216 cm panel over itself: 72 cm show.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 216_cm, .height = 20_cm});
    for (int k = 0; k < 24; ++k) {
        for (const auto& [at, angle] : {std::pair{9.0 * k + 3.0, -180.0}, std::pair{9.0 * k + 6.0, 180.0}}) {
            const OpRef<LineBetween> line = doc.add(
                panel,
                LineBetween{.from = rect.bottomLeft(), .fromOffset = {Expr(at), 0_cm}, .to = rect.topLeft(), .toOffset = {Expr(at), 0_cm}});
            doc.add(panel, Crease{.line = line.line(), .angle = angle});
        }
    }
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 72.0 / (2 * std::numbers::pi)}, .wrap = 360});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE(mesh.problem.empty());
    const std::vector<Vec3> at = arranged(doc, cloth)[0];
    double nearest = 1e9;
    double farthest = -1e9;
    for (const Vec3& p : at) {
        const double radius = std::hypot(p.x, p.z);
        nearest = std::min(nearest, radius), farthest = std::max(farthest, radius);
    }
    EXPECT((farthest - nearest < 8.0 * mesh.layerGap),
           "every layer of the ring lies within a few layers of the others, however many pleats: 43 cm of climbing before");
    // The left side and the right side of the panel meet, as a seam between them would sew them.
    double gap = 0.0;
    for (std::size_t i = 0; i < at.size(); ++i) {
        if (mesh.points[i].x < 1e-6) {
            for (std::size_t j = 0; j < at.size(); ++j) {
                if (mesh.points[j].x > 216.0 - 1e-6 && std::abs(mesh.points[j].y - mesh.points[i].y) < 1e-6) {
                    gap = std::max(gap, length(at[i] - at[j]));
                }
            }
        }
    }
    EXPECT((gap < 6.0 * mesh.layerGap), "and the two sides of the panel meet round the ring");
}

// #304
TEST_CASE("a panel with creases that open is laid narrow where they are shut and wide where they are open") {
    // Four knife pleats 3 cm deep on 36 cm: 12 cm show where the folds are shut.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 30_cm});
    for (int k = 0; k < 4; ++k) {
        for (const auto& [at, angle] : {std::pair{9.0 * k + 3.0, -180.0}, std::pair{9.0 * k + 6.0, 180.0}}) {
            const OpRef<LineBetween> line = doc.add(
                panel,
                LineBetween{.from = rect.bottomLeft(), .fromOffset = {Expr(at), 0_cm}, .to = rect.topLeft(), .toOffset = {Expr(at), 0_cm}});
            doc.add(panel, Crease{.line = line.line(), .angle = angle, .opens = 90_deg});
        }
    }
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    const PanelMesh& mesh = cloth.panels[0];
    REQUIRE(mesh.creases.size() == 8);
    EXPECT((std::abs(std::abs(mesh.creases[0].angle) - 90.0) < 1e-9 && std::abs(std::abs(mesh.creases[0].endAngle) - 180.0) < 1e-9),
           "the mesh knows how far the cloth is turned at each end of the line: 90 degrees at the bottom, 180 at the top");
    const std::vector<Vec3> at = arranged(doc, cloth)[0];
    const auto wideAt = [&](double y) {
        double low = 1e9;
        double high = -1e9;
        for (std::size_t i = 0; i < at.size(); ++i) {
            if (std::abs(mesh.points[i].y - y) < 1e-6) {
                low = std::min(low, at[i].x), high = std::max(high, at[i].x);
            }
        }
        return high - low;
    };
    const double top = wideAt(30.0);
    const double bottom = wideAt(0.0);
    EXPECT((std::abs(top - 12.0) < 1.0), "12 cm wide where the folds are shut");
    // At 90 degrees each pleat shows 6 cm along and 3 cm across: 6.7 cm.
    EXPECT((std::abs(bottom - 4.0 * std::hypot(6.0, 3.0)) < 1.5), "and as wide as the open folds leave it at the bottom");
}

// #304
TEST_CASE("a panel with a crease of 180 degrees across it is laid folded: half as wide, its layers a layer apart, the fold on the line") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 20_cm});
    const OpRef<LineBetween> line = doc.add(
        panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {20_cm, 0_cm}, .to = rect.topLeft(), .toOffset = {20_cm, 0_cm}});
    doc.add(panel, Crease{.line = line.line(), .angle = 180_deg});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh cloth = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const PanelMesh& mesh = cloth.panels[0];
    const std::vector<Vec3> at = arranged(doc, cloth)[0];
    double least = 1e9;
    double most = -1e9;
    double front = -1e9;
    double back = 1e9;
    for (std::size_t i = 0; i < at.size(); ++i) {
        least = std::min(least, at[i].x), most = std::max(most, at[i].x);
        if (mesh.points[i].x < 20.0 - 1e-6) {
            back = std::min(back, std::abs(at[i].z));
        }
        if (mesh.points[i].x > 20.0 + 1e-6) {
            front = std::max(front, std::abs(at[i].z));
        }
    }
    EXPECT_NEAR(most - least, 20.0, "the 10 cm beyond the line lies on the 20 cm before it: 20 cm wide");
    const double layer = mesh.layerGap;
    EXPECT((front > 0.8 * layer && front < 1.3 * layer), "the folded part lies a layer from the rest");
    // The line's own particles lie on the fold, half a layer out.
    for (std::size_t i = 0; i < at.size(); ++i) {
        if (std::abs(mesh.points[i].x - 20.0) < 1e-6) {
            EXPECT_NEAR(std::abs(at[i].z), layer / 2.0, "a particle of the line is half a layer from the rest");
        }
    }
    // A line that ends inside the panel is not laid folded: the cloth alone holds it.
    Document inside;
    const PanelId other = inside.add(Panel{.name = "sheet"});
    const OpRef<Rect> square = inside.add(other, Rect{.width = 30_cm, .height = 20_cm});
    const OpRef<LineBetween> partial = inside.add(
        other, LineBetween{.from = square.bottomLeft(), .fromOffset = {20_cm, 5_cm}, .to = square.topLeft(), .toOffset = {20_cm, 0_cm}});
    inside.add(other, Crease{.line = partial.line(), .angle = 180_deg});
    inside.arrange(other, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh partCloth = meshOf(inside, evaluate(inside), {.particleDistance = 2_cm});
    EXPECT((!partCloth.panels[0].creases.empty() && !partCloth.panels[0].creases[0].across),
           "a line that ends inside is not across the panel");
    double wide = 0.0;
    double narrow = 1e9;
    const Placement laid = arranged(inside, partCloth);
    for (const Vec3& p : laid[0]) {
        wide = std::max(wide, p.x), narrow = std::min(narrow, p.x);
    }
    EXPECT_NEAR(wide - narrow, 30.0, "so the panel is laid flat");
}
