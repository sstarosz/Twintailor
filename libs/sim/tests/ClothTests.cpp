// Unit tests of Cloth.cpp: the hand, pins, panels left out and pressed pleats.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "Lines.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

TEST_CASE("a pinned cloth hangs")
{
    Document doc;
    PanelId panel = doc.add(Panel{.name = "flag"});
    OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 50_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 150, 0}, .tilt = 60});  // held out at an angle
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement start = arranged(doc, mesh);
    Cloth cloth(mesh, start);
    const EdgeParticles* top = mesh.panels[0].along(rect.top());
    for (uint32_t point : top->points) cloth.pin(0, point);
    run(cloth, Body{}, 8.0);
    const double pinnedHeight = start[0][top->points.front()].y;
    double lowest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) lowest = std::min(lowest, p.y);
    std::printf("      hanging: %.1f cm below its pins, fastest %.2f cm/s, stretch %.1f%%\n", pinnedHeight - lowest, cloth.fastest(), 100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((length(cloth.positions()[0][top->points.front()] - start[0][top->points.front()]) < 1e-12), "the pins have not moved");
    EXPECT((pinnedHeight - lowest > 49.0 && pinnedHeight - lowest < 51.5), "it hangs its full 50 cm, and no more than 3% longer");
    EXPECT((cloth.fastest() < 5.0), "and has nearly stopped swinging");
}

TEST_CASE("a held particle is led by the hand and the cloth follows it")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 5, 0}, .tilt = 90});  // lying flat, just above the floor
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body nobody;
    run(cloth, nobody, 1.0);
    const Vec3 start = cloth.positions()[0][0];
    const Vec3 up = start + Vec3{0, 40, 0};
    cloth.hold(0, 0, up);
    EXPECT((cloth.holding()), "it is held");
    run(cloth, nobody, 0.05);
    const double partWay = cloth.positions()[0][0].y - start.y;
    EXPECT((partWay > 5.0 && partWay < 40.0), "it goes towards the hand at the hand's pace, not at once");
    run(cloth, nobody, 1.5);
    double highest = 0.0;
    for (std::size_t i = 1; i < cloth.positions()[0].size(); ++i) highest = std::max(highest, cloth.positions()[0][i].y);
    std::printf("      held corner at %.1f cm up; the rest of the cloth reaches %.1f cm, stretch %.1f%%\n", cloth.positions()[0][0].y, highest,
                100 * worstStretch(mesh, cloth.positions()));
    EXPECT((length(cloth.positions()[0][0] - up) < 1e-9), "then it is where the hand is");
    EXPECT((highest > 30.0 && worstStretch(mesh, cloth.positions()) < 0.1), "and the cloth hangs from it, whole");
    cloth.letGo();
    run(cloth, nobody, 3.0);
    // It lands on the floor or on a fold of itself, whichever way it happens to fall:
    // a layer or two of cloth up, not more.
    std::printf("      let go, the corner lies %.1f cm up\n", cloth.positions()[0][0].y);
    EXPECT((!cloth.holding() && cloth.positions()[0][0].y < 5.0 && cloth.fastest() < 10.0), "let go, it falls back down and lies there");
    cloth.hold(0, 99999, up);
    EXPECT((!cloth.holding()), "a particle that is not there is not held");
}

TEST_CASE("a panel left out stays where it is and nothing touches it; taken back, it carries on")
{
    // Two sheets lying flat in the air, one above the other.
    Document doc;
    const PanelId lower = doc.add(Panel{.name = "lower"});
    doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
    const PanelId upper = doc.add(Panel{.name = "upper"});
    doc.add(upper, Rect{.width = 25_cm, .height = 25_cm});
    doc.arrange(lower, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 90});
    doc.arrange(upper, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement start = arranged(doc, mesh);
    Cloth cloth(mesh, start);
    cloth.leaveOut({0});
    cloth.hold(0, 0, {0, 80, 0});
    EXPECT(!cloth.holding(), "a panel left out cannot be taken hold of");
    run(cloth, Body{}, 3.0);
    double moved = 0.0, highest = 0.0;
    for (std::size_t i = 0; i < start[0].size(); ++i) moved = std::max(moved, length(cloth.positions()[0][i] - start[0][i]));
    for (const Vec3& p : cloth.positions()[1]) highest = std::max(highest, p.y);
    EXPECT(moved == 0.0, "the panel left out has not moved at all");
    EXPECT(highest < 3.0, "the other fell through where it is, to the floor");

    cloth.leaveOut({});
    run(cloth, Body{}, 3.0);
    EXPECT((cloth.sound() && cloth.positions()[0][0].y < 4.0), "taken back, it falls too");
}

TEST_CASE("the seams of a panel left out hold nothing, and are drawn closed when it is taken back")
{
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId right = doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(left, Arrangement{.placed = true, .at = {-25, 150, 0}});
    doc.arrange(right, Arrangement{.placed = true, .at = {25, 150, 0}});
    doc.add(Seam::between({left, leftRect.right()}, {right, rightRect.left()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement start = arranged(doc, mesh);
    Cloth cloth(mesh, start);
    cloth.leaveOut({1});
    run(cloth, Body{}, 0.3);  // not yet at the floor
    double aside = 0.0;
    for (std::size_t i = 0; i < start[0].size(); ++i) aside = std::max(aside, std::abs(cloth.positions()[0][i].x - start[0][i].x));
    EXPECT(aside < 0.5, "the seam does not draw the panel that takes part towards the one left out");
    EXPECT(!cloth.sewing(), "and there is nothing to sew");

    const double fallen = cloth.positions()[0][0].y;
    EXPECT(fallen < start[0][0].y - 10.0, "the panel that takes part has fallen");
    cloth.leaveOut({});
    EXPECT(cloth.sewing(), "taken back, the seam is drawn in again");
    run(cloth, Body{}, 6.0);
    double widest = 0.0;
    for (const Stitch& s : mesh.stitches) widest = std::max(widest, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
    EXPECT((cloth.sound() && widest < 0.5), "and closes");
}

TEST_CASE("a held particle that is pinned stays where it was pinned when it is let go")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 50, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const Vec3 start = cloth.positions()[0][0];
    cloth.hold(0, 0, start);
    cloth.pin(0, 0);
    EXPECT(!cloth.holding(), "pinned, the hand has let go of it");
    cloth.letGo();
    run(cloth, Body{}, 1.0);
    EXPECT(length(cloth.positions()[0][0] - start) < 1e-12, "and it stays");
}

TEST_CASE("a hand led to no place takes hold of nothing")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 50, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const double nowhere = std::numeric_limits<double>::quiet_NaN();
    cloth.hold(0, 0, {nowhere, 0, 0});
    EXPECT(!cloth.holding(), "a place that is no number is ignored");
    cloth.hold(0, 0, {0, 60, 0});
    cloth.hold(0, 0, {0, std::numeric_limits<double>::infinity(), 0});
    run(cloth, Body{}, 0.5);
    EXPECT(cloth.sound(), "and every particle is still somewhere");
}

// #251
TEST_CASE("without the ground cloth goes below y = 0, and a floor far below still stops it")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 90});  // lying flat above the floor
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 4_cm});
    const auto lowestOf = [](const Cloth& cloth) {
        double lowest = 1e9;
        for (const Vec3& p : cloth.positions()[0]) lowest = std::min(lowest, p.y);
        return lowest;
    };

    Cloth onGround(mesh, arranged(doc, mesh));
    run(onGround, Body{}, 3.0);
    EXPECT((lowestOf(onGround) >= 0.0 && lowestOf(onGround) < 2.0), "with the ground it rests on the floor");

    Cloth without(mesh, arranged(doc, mesh));
    const Body none{.floor = noGround};
    run(without, none, 3.0);
    EXPECT((lowestOf(without) < -20.0), "without it the cloth goes through y = 0");

    run(without, none, 40.0);
    EXPECT((without.sound() && lowestOf(without) > noGround - 2.0 && lowestOf(without) < noGround + 2.0), "and comes to rest on the floor far below");
}

// #304
TEST_CASE("pleats fitted by a hip line stay pressed as the cloth hangs: the hidden layers lie under the face, and a hand on them holds the face")
{
    // 24 cm at the top with two pleats 3 cm deep, so 36 cm of cloth; 8 cm down, 30 cm wide, and so to the bottom,
    // where each pleat hides 3 cm and is 1.5 cm deep.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& flat = mesh.panels[0];
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t point : flat.along(rect.top())->points) cloth.pin(0, point);
    const auto nearest = [&](Vec2 at) {
        uint32_t found = 0;
        for (uint32_t i = 0; i < flat.points.size(); ++i)
            if (length(flat.points[i] - at) < length(flat.points[found] - at)) found = i;
        return found;
    };
    run(cloth, Body{}, 4.0);
    const Placement& at = cloth.positions();
    double shutWorst = 0.0, behindLeast = 1e9;
    for (const Pleat& pleat : flat.pleats) {
        const PleatLines lines = linesOf(pleat);
        const Vec3 fold = at[0][nearest(lines.fold[2])], laidOn = at[0][nearest(lines.laidOn[2])], inner = at[0][nearest(lines.inner[2])];
        shutWorst = std::max(shutWorst, length(fold - laidOn));
        behindLeast = std::min(behindLeast, length(inner - fold));
    }
    double left = 1e9, right = -1e9;
    for (uint32_t i = 0; i < flat.points.size(); ++i)
        if (flat.points[i].y < 1e-9) left = std::min(left, at[0][i].x), right = std::max(right, at[0][i].x);
    std::printf("      pressed pleats: fold %.2f cm from where it is laid on at the bottom, the bottom %.1f cm wide, fastest %.2f cm/s, stretch %.1f%%\n", shutWorst, right - left,
                cloth.fastest(), 100 * worstStretch(mesh, at));
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((shutWorst > 0.3 && shutWorst < 0.6), "each pleat is shut at the bottom: its fold lies over the line it is laid on, three layers of 1.5 mm out as it is shown");
    // Its fold turns round, half a circle as wide as the layers are shown apart: 3.5 mm of the cloth's 1.5 cm.
    EXPECT(std::abs(behindLeast - 1.15) < 0.15, "its inner fold is a pleat's depth in under the face, less the cloth its fold's round takes");
    EXPECT(std::abs(right - left - 30.0) < 1.0, "so the bottom is as wide as the hips are given");
    EXPECT(cloth.fastest() < 1.0, "and the cloth comes to rest");

    // A hand on a hidden particle at the bottom leads the face over it.
    const Pleat& pleat = flat.pleats[0];
    const uint32_t hidden = nearest(linesOf(pleat).inner[2]);
    const uint32_t face = nearest(linesOf(pleat).fold[2]);
    const Vec3 faceBefore = at[0][face];
    cloth.hold(0, hidden, at[0][hidden] + Vec3{0.0, 0.0, 10.0});
    EXPECT(cloth.holding(), "the hand takes hold");
    run(cloth, Body{}, 0.5);
    EXPECT(cloth.positions()[0][face].z > faceBefore.z + 5.0, "and the face over it goes where the hand does");
}

TEST_CASE("what a pressed pleat hides is shown under the face as it is shown: seen from the front, the face hides it; at the pleated edge the pleats lie flat, sewn into what holds them")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& flat = mesh.panels[0];
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t point : flat.along(rect.top())->points) cloth.pin(0, point);
    const auto nearest = [&](Vec2 at) {
        uint32_t found = 0;
        for (uint32_t i = 0; i < flat.points.size(); ++i)
            if (length(flat.points[i] - at) < length(flat.points[found] - at)) found = i;
        return found;
    };
    run(cloth, Body{}, 2.0);
    const std::vector<Vec3>& at = cloth.positions()[0];
    // Seen from the front, the way the folds stand out: each hidden particle the face is in front of is behind it.
    // The fold's round, half a circle as wide as the layers are shown apart (2.25 mm), takes 3.5 mm of the cloth
    // behind the fold: it stands out past the fold's line, the edge the fold shows.
    constexpr double foldsRound = 0.36;
    const PleatLines first = linesOf(flat.pleats[0]);
    const Vec3 front = normalized(at[nearest(first.fold[1])] - at[nearest(first.laidOn[1])]);
    const Vec3 right = normalized(cross(Vec3{0.0, 1.0, 0.0}, front)), up = cross(front, right);
    const auto seen = [&](const Vec3& p) { return Vec2{dot(p, right), dot(p, up)}; };
    std::size_t hidden = 0, inFront = 0;
    for (uint32_t h = 0; h < flat.points.size(); ++h) {
        if (!flat.pressedIn[h]) continue;
        const PleatLines lines = linesOf(flat.pleats[*flat.pressedIn[h]]);
        if (std::min(distanceToSegment(flat.points[h], lines.fold[0], lines.fold[1]), distanceToSegment(flat.points[h], lines.fold[1], lines.fold[2])) < foldsRound) continue;
        const Vec2 spot = seen(at[h]);
        for (const auto& t : flat.triangles) {
            if (flat.covered(t)) continue;
            const Vec2 a = seen(at[t[0]]), b = seen(at[t[1]]), c = seen(at[t[2]]);
            const double whole = cross(b - a, c - a);
            if (std::abs(whole) < 1e-12) continue;
            const double sa = cross(b - spot, c - spot) / whole, sb = cross(c - spot, a - spot) / whole, sc = 1.0 - sa - sb;
            if (sa < 0.0 || sb < 0.0 || sc < 0.0) continue;
            const double face = dot(at[t[0]], front) * sa + dot(at[t[1]], front) * sb + dot(at[t[2]], front) * sc;
            ++hidden;
            if (dot(at[h], front) > face) ++inFront;
            break;
        }
    }
    double atTheEdge = 0.0, turning = 0.0;
    for (const Pleat& pleat : flat.pleats) {
        const PleatLines lines = linesOf(pleat);
        atTheEdge = std::max(atTheEdge, length(at[nearest(lines.fold[0])] - at[nearest(lines.laidOn[0])]));
        // Below the hip line, where the fold stands out all its three layers, the cloth folds under it within them.
        const auto onTheFold = [&](uint32_t i) { return !flat.pressedIn[i] && distanceToSegment(flat.points[i], lines.fold[1], lines.fold[2]) < 1e-3; };
        for (const auto& t : flat.triangles)
            for (int k = 0; k < 3; ++k) {
                const uint32_t fold = t[k], under = t[(k + 1) % 3];
                if ((onTheFold(fold) && flat.pressedIn[under]) || (onTheFold(under) && flat.pressedIn[fold]))
                    turning = std::max(turning, std::abs(dot(at[fold] - at[under], front)));
            }
    }
    std::printf("      %zu hidden particles under the face, %zu of them in front of it; under a fold %.2f cm behind it; at the pleated edge each fold %.2f cm from where it is laid on\n", hidden, inFront, turning, atTheEdge);
    EXPECT((hidden > 20 && inFront == 0), "seen from the front, every hidden particle the face is over lies behind it, but for the fold's round, the edge it shows");
    EXPECT((turning > 0.0 && turning < 0.45), "the cloth folds back under a fold within the three layers of 1.5 mm it stands out: between it and the cloth under it");
    EXPECT(atTheEdge < 0.15, "at the pleated edge a fold stands no further out than the cloth beside it");
}

// #310
TEST_CASE("the cloth of a pressed pleat deeper than the face beside a side lies a centimetre in from that side, and at both sides the cloth is shown as it is, as the panel sewn there is")
{
    // 12 cm at the top with four pleats 3 cm deep: 1.5 cm of face between the first fold and its side.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 24_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& flat = mesh.panels[0];
    const Cloth cloth(mesh, arranged(doc, mesh));  // laid flat, its pleats pressed: the face lies at one depth
    const std::vector<Vec3>& at = cloth.positions()[0];
    // Across the panel at its top, up it and out of it, as it is laid: narrower at the top, where its pleats are deeper.
    const std::vector<uint32_t>& leftSide = flat.along(rect.left())->points;
    const std::vector<uint32_t>& rightSide = flat.along(rect.right())->points;
    const auto topOf = [&](const std::vector<uint32_t>& side) { return *std::ranges::max_element(side, {}, [&](uint32_t i) { return flat.points[i].y; }); };
    const Vec3 across = normalized(at[topOf(rightSide)] - at[topOf(leftSide)]);
    const Vec3 out = normalized(cross(across, at[leftSide.back()] - at[leftSide.front()]));
    const Vec3 up = cross(out, across);
    // How far across a side is at a height: between the two of its particles round it, or at its nearer end.
    const auto sideAt = [&](const std::vector<uint32_t>& side, double height) {
        for (std::size_t k = 1; k < side.size(); ++k) {
            const double low = dot(at[side[k - 1]], up), high = dot(at[side[k]], up);
            if ((height - low) * (height - high) > 0.0) continue;
            const double t = std::abs(high - low) < 1e-12 ? 0.0 : (height - low) / (high - low);
            return dot(at[side[k - 1]], across) * (1.0 - t) + dot(at[side[k]], across) * t;
        }
        const bool nearFront = std::abs(height - dot(at[side.front()], up)) < std::abs(height - dot(at[side.back()], up));
        return dot(at[nearFront ? side.front() : side.back()], across);
    };
    double nearest = 1e9;
    for (uint32_t h = 0; h < flat.points.size(); ++h) {
        if (!flat.pressedIn[h]) continue;
        const double x = dot(at[h], across), height = dot(at[h], up);
        nearest = std::min({nearest, x - sideAt(leftSide, height), sideAt(rightSide, height) - x});
    }
    // The cloth where it comes out under a fold is not lifted; nor, below the pleated edge, are the sides.
    const PleatLines lines = linesOf(flat.pleats[1]);
    uint32_t comesOut = 0;
    for (uint32_t i = 0; i < flat.points.size(); ++i)
        if (length(flat.points[i] - lines.laidOn[2]) < length(flat.points[comesOut] - lines.laidOn[2])) comesOut = i;
    double lifted = 0.0;
    for (const auto* side : {&leftSide, &rightSide})
        for (const uint32_t i : *side) lifted = std::max(lifted, std::abs(dot(at[i] - at[comesOut], out)));
    std::printf("      the hidden cloth %.2f cm in from a side at the nearest; the sides lifted %.3f cm\n", nearest, lifted);
    EXPECT(nearest > 1.0 - 1e-6, "the cloth of a pressed pleat lies a centimetre in from a side of its panel at the nearest");
    EXPECT(lifted < 1e-6, "the cloth at the sides is shown as it is, as the panel sewn there is");
}

TEST_CASE("at a hem cut on a slant either way, each fold stands out over where it is laid on, the fold next to a side too")
{
    // As the Pleated skirt sample's front and back: 36 cm at the top, twelve pleats 3 cm deep, fitted 14 cm down to
    // 55 cm, the hem 5 cm higher at one side than at the other.
    for (const bool higherLeft : {true, false}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 42.5_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 12, .depth = 3_cm, .hipDown = 14_cm, .hipWidth = 55_cm});
        const OpRef<LineBetween> hem = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {0_cm, higherLeft ? 5_cm : 0_cm},
                                                                  .to = rect.bottomRight(), .toOffset = {0_cm, higherLeft ? 0_cm : 5_cm}});
        doc.add(panel, Cut{.along = hem.line(), .keep = Cut::Side::Left});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        REQUIRE((mesh.panels.size() == 1 && mesh.panels[0].problem.empty()));
        const PanelMesh& flat = mesh.panels[0];
        const auto nearest = [&](Vec2 at) {
            uint32_t found = 0;
            for (uint32_t i = 0; i < flat.points.size(); ++i)
                if (length(flat.points[i] - at) < length(flat.points[found] - at)) found = i;
            return found;
        };
        const Cloth cloth(mesh, arranged(doc, mesh));  // laid, its pleats pressed
        double least = 1e9;
        for (const Pleat& pleat : flat.pleats) {
            const PleatLines lines = linesOf(pleat);
            least = std::min(least, length(cloth.positions()[0][nearest(lines.fold[2])] - cloth.positions()[0][nearest(lines.laidOn[2])]));
        }
        std::printf("      the hem %s at the left: at the hem each fold at least %.2f cm over where it is laid on, as shown\n", higherLeft ? "higher" : "lower", least);
        EXPECT(least > 0.4, "at a hem cut on a slant each fold stands two layers of 2.25 mm out over where it is laid on, the fold next to a side too");
    }
}

TEST_CASE("the cloth where a pressed pleat ends is held under its fold, which stands three layers over it as shown; a drape resumed from what is shown is as it was")
{
    // The same skirt, unpinned at the top so that nothing but the pleats holds its folds; it lies on the floor.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    const PanelMesh& flat = mesh.panels[0];
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t point : flat.along(rect.top())->points) cloth.pin(0, point);
    const auto nearest = [&](Vec2 at) {
        uint32_t found = 0;
        for (uint32_t i = 0; i < flat.points.size(); ++i)
            if (length(flat.points[i] - at) < length(flat.points[found] - at)) found = i;
        return found;
    };
    // The cloth is pulled open across the bottom, as tight hips would: the pleats stay shut all the same.
    const auto bottom = flat.along(rect.bottom())->points;
    const uint32_t first = *std::ranges::min_element(bottom, {}, [&](uint32_t p) { return flat.points[p].x; });
    const uint32_t last = *std::ranges::max_element(bottom, {}, [&](uint32_t p) { return flat.points[p].x; });
    run(cloth, Body{}, 2.0);
    cloth.pin(0, first);
    cloth.hold(0, last, cloth.positions()[0][last] + Vec3{3.0, 0.0, 0.0});
    run(cloth, Body{}, 2.0);
    double widest = 0.0, least = 1e9;
    for (const Pleat& pleat : flat.pleats)
        for (std::size_t k = 1; k < 3; ++k) {
            const PleatLines lines = linesOf(pleat);
            const double apart = length(cloth.positions()[0][nearest(lines.fold[k])] - cloth.positions()[0][nearest(lines.laidOn[k])]);
            widest = std::max(widest, apart), least = std::min(least, apart);
        }
    std::printf("      pulled open: each fold %.2f to %.2f cm over where it is laid on, as shown\n", least, widest);
    EXPECT((least > 0.42 && widest < 0.48), "each fold lies on where it is laid on at the hip line and the bottom, only its three layers of 1.5 mm out as shown");

    const Cloth again = Cloth::resumed(mesh, cloth.positions(), cloth.time(), true);
    double moved = 0.0;
    for (std::size_t i = 0; i < flat.points.size(); ++i) moved = std::max(moved, length(again.positions()[0][i] - cloth.positions()[0][i]));
    EXPECT(moved < 0.1, "resumed from where it is shown, the cloth is shown within a millimetre of where it was: the layers are not added twice");
}

// #307
TEST_CASE("the layers of pressed pleats are as thick as the fabric; each fold stands out two layers over the cloth under it, and what it hides lies between")
{
    struct Hung {
        double fold = 0.0;   // how far the fold stands out from the line it is laid on, at the bottom, as shown
        double inner = 0.0;  // how far behind the fold its inner fold lies, at the bottom, as shown (the cloth hangs a little tilted)
        double layer = 0.0;  // how far behind the face the cloth under a pleat's face lies at its inner fold, as laid before it falls
        bool still = false;
    };
    const auto hang = [](double thickness) {
        Document doc;
        doc.set(Fabric{.thickness = thickness});
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        const PanelMesh& flat = mesh.panels[0];
        const auto nearest = [&](Vec2 at) {
            uint32_t found = 0;
            for (uint32_t i = 0; i < flat.points.size(); ++i)
                if (length(flat.points[i] - at) < length(flat.points[found] - at)) found = i;
            return found;
        };
        Hung hung;
        // Laid in space before it falls, flat and facing +z.
        const Placement laid = arranged(doc, mesh);
        const PleatLines first = linesOf(flat.pleats[0]);
        hung.layer = std::abs(laid[0][nearest(first.fold[2])].z - laid[0][nearest(first.inner[2])].z);
        Cloth cloth(mesh, laid);
        for (const uint32_t point : flat.along(rect.top())->points) cloth.pin(0, point);
        run(cloth, Body{}, 4.0);
        for (const Pleat& pleat : flat.pleats) {
            const PleatLines lines = linesOf(pleat);
            const Vec3 fold = cloth.positions()[0][nearest(lines.fold[2])];
            hung.fold = std::max(hung.fold, length(fold - cloth.positions()[0][nearest(lines.laidOn[2])]));
            hung.inner = std::max(hung.inner, std::abs(fold.z - cloth.positions()[0][nearest(lines.inner[2])].z));
        }
        hung.still = cloth.sound() && cloth.fastest() < 1.0;
        return hung;
    };
    const Hung cotton = hang(0.1), wool = hang(0.4);
    std::printf("      pressed pleats: 1 mm cloth, fold %.2f cm out, inner fold %.2f cm behind, layer %.2f cm; 4 mm cloth, fold %.2f cm out, inner fold %.2f cm behind, layer %.2f cm\n",
                cotton.fold, cotton.inner, cotton.layer, wool.fold, wool.inner, wool.layer);
    EXPECT((cotton.still && wool.still), "both come to rest");
    EXPECT((std::abs(cotton.fold - 2 * 0.225) < 0.15 && std::abs(wool.fold - 2 * 0.4) < 0.15), "each fold stands two layers out, of 2.25 mm in a cotton and as thick as a wool");
    EXPECT((cotton.inner < 0.8 * cotton.fold && wool.inner < 0.8 * wool.fold), "what a pleat hides lies between its fold and the cloth under it, in a cotton and in a wool");
    EXPECT((std::abs(cotton.layer - 0.1) < 0.02 && std::abs(wool.layer - 0.4) < 0.02), "laid, the cloth under the face lies as far behind it as the cloth is thick");
}

// #351
TEST_CASE("the cloth a pressed pleat hides lies behind its face also when the cloth it starts from has it in front, as a drape carried over to another count of pleats may have it")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    const PanelMesh& flat = mesh.panels[0];

    const Placement start = arranged(doc, mesh);
    Placement inFront = start;  // each hidden particle on the other side of the face
    std::size_t hidden = 0;
    for (std::size_t i = 0; i < flat.points.size(); ++i) {
        if (!flat.pressedIn[i]) continue;
        inFront[0][i].z = -start[0][i].z;
        ++hidden;
    }
    REQUIRE(hidden > 0);
    const Cloth behind(mesh, start), carriedOver(mesh, inFront);
    double apart = 0.0;
    for (std::size_t i = 0; i < flat.points.size(); ++i) apart = std::max(apart, length(behind.positions()[0][i] - carriedOver.positions()[0][i]));
    EXPECT((apart < 1e-9), "the hidden cloth lies where it does for a start that has it behind: where the start has it says nothing of which side is behind");
}

// #304
TEST_CASE("a crease of 180 degrees folds a sheet onto itself along its line and it stays folded; with a hold of 0 it is only a mark")
{
    for (const double hold : {1.0, 0.0}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
        const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 5, 0}, .tilt = 90});  // lying flat, just above the floor
        // Folded towards the side that is up, so that the fold lies on the sheet and not under it.
        const Vec3 up = inSpace(doc.get(panel).arrangement, {0.0, 0.0, 1.0});
        doc.add(panel, Crease{.line = across.line.line(), .angle = up.y > 0.0 ? 180_deg : -180_deg, .hold = hold});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, Body{}, 3.0);
        const auto across_ = [&] {
            double nearest = 1e9, farthest = -1e9, lowest = 1e9, highest = -1e9;
            for (const Vec3& p : cloth.positions()[0]) {
                nearest = std::min(nearest, p.z), farthest = std::max(farthest, p.z);
                lowest = std::min(lowest, p.y), highest = std::max(highest, p.y);
            }
            return std::array{farthest - nearest, highest - lowest};
        };
        const auto [wide, thick] = across_();
        std::printf("      crease hold %.0f: the sheet is %.1f cm across and %.1f cm thick, fastest %.2f cm/s, stretch %.1f%%\n", hold, wide, thick, cloth.fastest(),
                    100 * worstStretch(mesh, cloth.positions()));
        EXPECT((cloth.sound()), "every position is still a number");
        if (hold > 0.0) {
            EXPECT((wide > 13.0 && wide < 17.5), "folded in half on its line it is half as wide: 15 cm, and the layers' thickness");
            EXPECT((thick < 4.0), "and its two layers lie together");
            run(cloth, Body{}, 3.0);
                        EXPECT((across_()[0] < 17.5), "and it stays folded");
        } else {
            EXPECT((wide > 28.0), "with no hold the line marks nothing: the sheet lies flat, as it is");
        }
    }
}

// #304
TEST_CASE("a crease turns the cloth towards the front of its panel for a positive angle and towards its back for a negative one")
{
    for (const double angle : {90.0, -90.0}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "flap"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
        const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
        doc.add(panel, Crease{.line = across.line.line(), .angle = angle});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});  // standing, its front towards the viewer
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        const PanelMesh& flat = mesh.panels[0];
        Cloth cloth(mesh, arranged(doc, mesh), Behaviour{.bend = 1e-6});  // stiff, as card is: the free half does not sag
        // The lower half is held; the upper half is free to turn about the line.
        const double line = 15.0;
        for (uint32_t i = 0; i < flat.points.size(); ++i)
            if (flat.points[i].y <= line + 1e-6) cloth.pin(0, i);
        run(cloth, Body{}, 3.0);
        // Which way the panel's front faces, from its first triangle as it was arranged.
        const Placement start = arranged(doc, mesh);
        const std::array<uint32_t, 3>& t = flat.triangles[0];
        const Vec3 facing = normalized(cross(start[0][t[1]] - start[0][t[0]], start[0][t[2]] - start[0][t[0]]));
        double front = 0.0, depth = 0.0;
        std::size_t count = 0;
        for (uint32_t i = 0; i < flat.points.size(); ++i)
            if (flat.points[i].y > line + 6.0) front += dot(cloth.positions()[0][i], facing), ++count;
        front /= static_cast<double>(count);
        depth = dot(cloth.positions()[0][0], facing);
        std::printf("      crease %.0f degrees: the free half stands %.1f cm in front of the held half\n", angle, front - depth);
        EXPECT((cloth.sound()), "every position is still a number");
        EXPECT((angle > 0.0 ? front - depth > 5.0 : front - depth < -5.0), "the free half turns towards the front for a positive angle, and towards the back for a negative one");
    }
}

// #304
TEST_CASE("a panel with knife pleats pressed by creases hangs with its pleats closed")
{
    // 24 cm wide, two pleats each 3 cm deep: a fold at 6 and one at 9, one at 15 and one at 18, so 12 cm show.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const auto fold = [&](double at, double angle) {
        const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {Expr(at), 0_cm}, .to = rect.topLeft(), .toOffset = {Expr(at), 0_cm}});
        doc.add(panel, Crease{.line = line.line(), .angle = angle});
    };
    fold(6.0, -180.0);
    fold(9.0, 180.0);
    fold(15.0, 180.0);
    fold(18.0, -180.0);
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    const PanelMesh& flat = mesh.panels[0];
    REQUIRE(flat.problem.empty());
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t point : flat.along(rect.top())->points) cloth.pin(0, point);
    run(cloth, Body{}, 4.0);
    const Placement& at = cloth.positions();
    double left = 1e9, right = -1e9, topLeft = 1e9, topRight = -1e9;
    for (uint32_t i = 0; i < flat.points.size(); ++i) {
        if (flat.points[i].y < 1e-9) left = std::min(left, at[0][i].x), right = std::max(right, at[0][i].x);
        if (flat.points[i].y > 20.0 - 1e-9) topLeft = std::min(topLeft, at[0][i].x), topRight = std::max(topRight, at[0][i].x);
    }
    std::printf("      creased pleats: the top %.1f cm wide, the bottom %.1f cm wide, fastest %.2f cm/s, stretch %.1f%%\n", topRight - topLeft, right - left, cloth.fastest(),
                100 * worstStretch(mesh, at));
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((std::abs(topRight - topLeft - 12.0) < 1.0), "the top is as wide as the pleats leave it: 24 cm less 12 hidden");
    EXPECT((right - left < 15.0), "and the pleats stay closed down to the bottom, which is no wider");
    EXPECT((cloth.fastest() < 2.0), "and the cloth comes to rest");
}

//----------------------------------------------------------------------------
// The cloth falling, hanging and resting.

TEST_CASE("a dropped cloth comes to rest on the floor")
{
    Document doc;
    PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 40_cm, .height = 40_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 80});  // nearly lying down, 30 cm up
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body nobody;
    run(cloth, nobody, 0.1);
    EXPECT((cloth.fastest() > 50.0), "it is falling after a tenth of a second");
    run(cloth, nobody, 3.0);
    double lowest = 1e9, highest = -1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        lowest = std::min(lowest, p.y);
        highest = std::max(highest, p.y);
    }
    std::printf("      on the floor: y %.2f..%.2f, fastest %.2f cm/s, stretch %.1f%%\n", lowest, highest, cloth.fastest(), 100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((lowest > 0.25 && highest < 3.0), "it lies on the floor, not through it");
    EXPECT((cloth.fastest() < 2.0), "and has come to rest");
    EXPECT((worstStretch(mesh, cloth.positions()) < 0.03), "without stretching");
    EXPECT((std::abs(cloth.time() - 3.1) < 1e-6), "time has moved on 3.1 seconds");
}

TEST_CASE("cloth rests on a body")
{
    Document doc;
    PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 50_cm, .height = 50_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 0}, .tilt = 90});  // lying flat, above the ball
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Body ball = bodyFrom(tests::limb({0, 50, 0}, {0, 50, 0}, 15, 15, 48));
    Cloth cloth(mesh, arranged(doc, mesh));
    double deepest = 1e9;
    for (int i = 0; i < 240; ++i) {
        cloth.step(ball);
        for (const Vec3& p : cloth.positions()[0]) deepest = std::min(deepest, distanceTo(ball, p));
    }
    double highest = -1e9, lowest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        highest = std::max(highest, p.y);
        lowest = std::min(lowest, p.y);
    }
    std::printf("      on a ball: y %.1f..%.1f, never closer than %.2f cm, fastest %.2f cm/s\n", lowest, highest, deepest, cloth.fastest());
    EXPECT((cloth.sound() && deepest > 0.2), "no particle ever goes inside the ball");
    EXPECT((highest > 64.5 && highest < 66.5), "its middle rests on top of the ball");
    EXPECT((lowest < 55.0 && lowest > 30.0), "its sides hang down around it");
}

namespace {

// A panel 20 cm wide and 30 cm high, standing upright with its middle at `height` above the floor.
struct Standing {
    Document doc;
    PanelId panel;
    explicit Standing(double height) {
        panel = doc.add(Panel{.name = "standing"});
        doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, height, 0}});
    }
    ClothMesh mesh() const { return meshOf(doc, evaluate(doc), {.particleDistance = 2_cm}); }
};

double lowestOf(const Cloth& cloth) {
    double lowest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) lowest = std::min(lowest, p.y);
    return lowest;
}

// The most any side of a triangle differs from its flat length, as a part of it.
double outOfShape(const ClothMesh& mesh, const Placement& now) {
    double most = 0.0;
    for (const auto& t : mesh.panels[0].triangles)
        for (int i = 0; i < 3; ++i) {
            const Vec2 side = mesh.panels[0].points[t[(i + 1) % 3]] - mesh.panels[0].points[t[i]];
            most = std::max(most, std::abs(length(now[0][t[(i + 1) % 3]] - now[0][t[i]]) / std::hypot(side.x, side.y) - 1.0));
        }
    return most;
}

constexpr double freeFall = 981.0 / 60.0 + 0.1;  // cm per second: what one step of falling gives, and no more

} // namespace

TEST_CASE("a panel under the floor is lifted to stand on it, at rest and in shape")
{
    for (const double height : {0.0, -30.0}) {  // half under the floor, and wholly
        const Standing under(height);
        const ClothMesh mesh = under.mesh();
        Cloth cloth(mesh, arranged(under.doc, mesh));
        cloth.step(Body{});
        std::printf("      from %.0f cm: lowest %.2f, out of shape %.2f%%, fastest %.1f cm/s\n", height, lowestOf(cloth),
                    100 * outOfShape(mesh, cloth.positions()), cloth.fastest());
        EXPECT(lowestOf(cloth) > 0.25, "above the floor after one step");
        EXPECT(outOfShape(mesh, cloth.positions()) < 0.01, "it keeps its shape");
        EXPECT(cloth.fastest() <= freeFall, "nowhere faster than free fall would make it");
    }
}

TEST_CASE("draped cloth carried under the floor is lifted when it next steps, not while it is carried")
{
    Standing standing(15.4);
    const ClothMesh mesh = standing.mesh();
    Cloth cloth(mesh, arranged(standing.doc, mesh));
    run(cloth, Body{}, 0.1);
    const Arrangement was = standing.doc.get(standing.panel).arrangement;
    Arrangement down = was;
    down.at.y -= 10.0;
    standing.doc.arrange(standing.panel, down);
    const Cloth under = Cloth::continued(mesh, arranged(standing.doc, mesh), cloth, mesh, {Moved{standing.panel, Motion{.before = was, .after = down}}});
    EXPECT(lowestOf(under) < -9.0, "carried, it is where it was carried to");
    // Carried back up before it steps, it is as it was: nothing was added on the way.
    standing.doc.arrange(standing.panel, was);
    const Cloth back = Cloth::continued(mesh, arranged(standing.doc, mesh), under, mesh, {Moved{standing.panel, Motion{.before = down, .after = was}}});
    EXPECT(std::abs(lowestOf(back) - lowestOf(cloth)) < 1e-9, "carried back, it is where it was");

    Cloth played = under;
    played.step(Body{});
    EXPECT((lowestOf(played) > 0.25 && played.fastest() < 100.0), "played, it stands on the floor without jumping");
    // Brought back as it was under the floor, as by undo, it is lifted all the same.
    Cloth resumed = Cloth::resumed(mesh, under.positions(), under.time(), true);
    resumed.step(Body{});
    EXPECT((lowestOf(resumed) > 0.25 && resumed.fastest() < 100.0), "and so is a drape brought back");
}

TEST_CASE("cloth carried into the body is put outside it without being thrown out")
{
    // A box, and a panel flat against its front, 2 cm inside it.
    BodySurface box;
    for (const double z : {-20.0, 20.0})
        for (const double y : {10.0, 90.0})
            for (const double x : {-30.0, 30.0}) box.points.push_back({x, y, z});
    box.triangles = {{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4}, {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
    const Body body = bodyFrom(box);
    REQUIRE((distanceTo(body, {0, 50, 18}) < -1.9 && distanceTo(body, {0, 50, 22}) > 1.9));

    Standing standing(50.0);
    const ClothMesh mesh = standing.mesh();
    const Arrangement was = standing.doc.get(standing.panel).arrangement;
    Arrangement into = was;
    into.at.z += 18.0;
    Cloth before(mesh, arranged(standing.doc, mesh));
    standing.doc.arrange(standing.panel, into);
    Cloth cloth = Cloth::continued(mesh, arranged(standing.doc, mesh), before, mesh, {Moved{standing.panel, Motion{.before = was, .after = into}}});
    cloth.step(body);
    double nearest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) nearest = std::min(nearest, distanceTo(body, p));
    std::printf("      inside the body: nearest %.2f cm, fastest %.1f cm/s\n", nearest, cloth.fastest());
    EXPECT(nearest > 0.25, "outside after one step");
    EXPECT(cloth.fastest() <= freeFall, "nowhere faster than free fall would make it");
}

// #315
TEST_CASE("a thicker fabric bends less easily: hung over a bar, a 5 mm cloth folds round over a wider curve than a 1 mm one")
{
    // A strip 6 cm wide and 60 cm long laid across a bar 2 cm thick, 100 cm up, its middle on the bar.
    const auto hung = [](double thickness) {
        Document doc;
        doc.set(Fabric{.thickness = thickness});
        const PanelId panel = doc.add(Panel{.name = "strip"});
        doc.add(panel, Rect{.width = 6_cm, .height = 60_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 102, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        const Body bar = bodyFrom(tests::limb({-15, 100, 0}, {15, 100, 0}, 1, 1, 24));
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, bar, 12.0);  // a stiff cloth swings a while before it hangs still
        // How far apart its two sides hang, 10 cm under the bar.
        double front = 0.0, back = 0.0;
        int inFront = 0, behind = 0;
        for (const Vec3& p : cloth.positions()[0]) {
            if (std::abs(p.y - 90.0) > 1.0) continue;
            if (p.z > 0.0) front += p.z, ++inFront;
            else back += p.z, ++behind;
        }
        const double apart = inFront > 0 && behind > 0 ? front / inFront - back / behind : 0.0;
        std::printf("      %.0f mm cloth over a bar: its sides %.2f cm apart 10 cm under it, fastest %.2f cm/s\n", 10 * thickness, apart, cloth.fastest());
        return std::pair{apart, cloth.sound() && cloth.fastest() < 2.0};
    };
    const auto [cotton, cottonStill] = hung(0.1_cm);
    const auto [wool, woolStill] = hung(0.5_cm);
    EXPECT((cottonStill && woolStill), "both come to rest over the bar");
    EXPECT(cotton > 1.0, "the cloth hangs round the bar, on both sides of it");
    EXPECT(wool > cotton + 2.0, "the thicker cloth folds round over a wider curve: its sides hang further apart than the thinner one's, by more than its thickness");
}

//----------------------------------------------------------------------------
// Cloth kept from passing through cloth.

TEST_CASE("cloth does not pass through cloth")
{
    // Two sheets lying flat, one 10 cm above the other, dropped onto the floor; the upper one is smaller and off-centre.
    Document doc;
    PanelId lower = doc.add(Panel{.name = "lower"});
    doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
    PanelId upper = doc.add(Panel{.name = "upper"});
    doc.add(upper, Rect{.width = 25_cm, .height = 25_cm});
    doc.arrange(lower, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 90});
    doc.arrange(upper, Arrangement{.placed = true, .at = {3.3, 30, 2.7}, .tilt = 90, .roll = 20});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const auto settle = [&](bool collides) {
        Behaviour behaviour;
        behaviour.collidesWithItself = collides;
        Cloth cloth(mesh, arranged(doc, mesh), behaviour);
        run(cloth, Body{}, 3.0);
        return cloth;
    };
    const Cloth with = settle(true), without = settle(false);
    const auto closest = [&](const Cloth& cloth) {
        double nearest = 1e9;
        for (const Vec3& a : cloth.positions()[1])
            for (const Vec3& b : cloth.positions()[0]) nearest = std::min(nearest, length(a - b));
        return nearest;
    };
    const auto meanHeight = [](const Cloth& cloth, std::size_t panel) {
        double sum = 0.0;
        for (const Vec3& p : cloth.positions()[panel]) sum += p.y;
        return sum / cloth.positions()[panel].size();
    };
    std::printf("      two sheets: closest particles %.2f cm apart (%.2f without), upper rests %.2f cm above the lower, fastest %.2f cm/s\n", closest(with),
                closest(without), meanHeight(with, 1) - meanHeight(with, 0), with.fastest());
    EXPECT((with.sound() && with.fastest() < 2.0), "both sheets come to rest");
    EXPECT((closest(with) > 1.1), "no particle of one is closer than the cloth's thickness to the other");
    EXPECT((meanHeight(with, 1) - meanHeight(with, 0) > 0.8), "the upper sheet lies on the lower one");
    EXPECT((closest(without) < 0.5), "switched off, the sheets end up in the same place");
    EXPECT((worstStretch(mesh, with.positions()) < 0.03), "and neither is stretched");

    // A sheet folded back on itself by a seam does not collapse into itself.
    Document fold;
    PanelId sheet = fold.add(Panel{.name = "sheet"});
    OpRef<Rect> rect = fold.add(sheet, Rect{.width = 40_cm, .height = 20_cm});
    fold.add(Seam{.a = {SeamStretch::whole({sheet, rect.left()})}, .b = {SeamStretch::whole({sheet, rect.right()})}});  // left edge onto right edge, same way up: a flat loop
    fold.arrange(sheet, Arrangement{.placed = true, .at = {0, 15, 0}, .tilt = 90});
    const ClothMesh loop = meshOf(fold, evaluate(fold), {.particleDistance = 2_cm});
    Cloth folded(loop, arranged(fold, loop));
    run(folded, Body{}, 4.0);
    double tooClose = 0;
    const auto& now = folded.positions()[0];
    const auto& pattern = loop.panels[0].points;
    std::vector<char> sewn(now.size(), 0);
    for (const Stitch& stitch : loop.stitches) sewn[stitch.pointA] = sewn[stitch.pointB] = 1;
    for (std::size_t i = 0; i < now.size(); ++i)
        for (std::size_t j = i + 1; j < now.size(); ++j)
            if (!sewn[i] && !sewn[j] && std::hypot(pattern[i].x - pattern[j].x, pattern[i].y - pattern[j].y) > 3.0 && length(now[i] - now[j]) < 1.0) ++tooClose;
    double widest = 0.0;
    for (const Stitch& stitch : loop.stitches) widest = std::max(widest, length(now[stitch.pointA] - now[stitch.pointB]));
    std::printf("      folded loop: widest stitch %.2f cm, %g pairs of far-apart particles closer than 1 cm\n", widest, tooClose);
    EXPECT((folded.sound() && widest < 0.1), "its seam closes");
    EXPECT((tooClose == 0), "and its two layers stay apart");
}

// #307
TEST_CASE("layers of cloth that touch rest further apart in a thicker fabric, by as much as it is thicker")
{
    // A sheet dropped onto another lying on the floor, in a fabric 0.2 mm thick and in one 8 mm thick.
    const auto settle = [](double thickness) {
        Document doc;
        doc.set(Fabric{.thickness = thickness});
        PanelId lower = doc.add(Panel{.name = "lower"});
        doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
        PanelId upper = doc.add(Panel{.name = "upper"});
        doc.add(upper, Rect{.width = 25_cm, .height = 25_cm});
        doc.arrange(lower, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 90});
        doc.arrange(upper, Arrangement{.placed = true, .at = {3.3, 30, 2.7}, .tilt = 90, .roll = 20});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, Body{}, 3.0);
        double above = 0.0;
        for (const Vec3& a : cloth.positions()[1]) {
            double nearest = 1e9;
            for (const Vec3& b : cloth.positions()[0]) nearest = std::min(nearest, length(a - b));
            above += nearest;
        }
        struct Rested {
            double apart;
            bool still;
        };
        return Rested{above / static_cast<double>(cloth.positions()[1].size()), cloth.sound() && cloth.fastest() < 2.0};
    };
    const auto thin = settle(0.02), thick = settle(0.8);
    std::printf("      upper sheet on the lower: %.2f cm from it in a fabric of 0.2 mm, %.2f cm in one of 8 mm\n", thin.apart, thick.apart);
    EXPECT((thin.still && thick.still), "both come to rest");
    EXPECT((std::abs(thick.apart - thin.apart - 0.78) < 0.15), "the thick one rests further from the cloth under it by as much as it is thicker");
}

//----------------------------------------------------------------------------
// Seams drawn closed, and those left open.

TEST_CASE("seams pull panels together")
{
    // A front and a back, facing each other 20 cm apart, sewn down both sides.
    Document doc;
    PanelId front = doc.add(Panel{.name = "front"});
    OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    PanelId back = doc.add(Panel{.name = "back"});
    OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    doc.add(Seam::between({front, frontRect.left()}, {back, backRect.right()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 10}});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 100, -10}, .turn = 180});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    cloth.pin(0, mesh.panels[0].along(frontRect.top())->points.back());   // hold the front up by its two top corners
    cloth.pin(0, mesh.panels[0].along(frontRect.top())->points.front());
    const auto widestGap = [&] {
        double gap = 0.0;
        for (const Stitch& s : mesh.stitches) gap = std::max(gap, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
        return gap;
    };
    EXPECT((std::abs(widestGap() - 20.0) < 1e-9 && mesh.stitches.size() == 32), "the stitches start 20 cm long");
    run(cloth, Body{}, 0.1);
    EXPECT((widestGap() > 10.0 && widestGap() < 20.0), "they are drawn in at the speed of a thread, not at once");
    run(cloth, Body{}, 4.0);
    std::printf("      sewn: widest stitch %.3f cm, fastest %.2f cm/s, stretch %.1f%%\n", widestGap(), cloth.fastest(), 100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound() && widestGap() < 0.1), "and end up closed");
    double lowestBack = 1e9;
    for (const Vec3& p : cloth.positions()[1]) lowestBack = std::min(lowestBack, p.y);
    EXPECT((lowestBack > 60.0), "the back hangs from the front instead of falling to the floor");
    EXPECT((worstStretch(mesh, cloth.positions()) < 0.05), "without stretching");
}

TEST_CASE("a seam that cannot close is reported as left open, with how far apart it stayed")
{
    // Two panels 20 cm apart, every particle pinned: their seam cannot close.
    // Beside them two free ones, whose seam does.
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId right = doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 30_cm});
    const SeamId held = doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    doc.add(Seam::between({left, leftRect.right()}, {right, rightRect.left()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 10}});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 100, -10}, .turn = 180});
    doc.arrange(left, Arrangement{.placed = true, .at = {90, 100, 0}});
    doc.arrange(right, Arrangement{.placed = true, .at = {112, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t panel : {0u, 1u})
        for (uint32_t point = 0; point < mesh.panels[panel].points.size(); ++point) cloth.pin(panel, point);

    run(cloth, Body{}, 2.0);
    EXPECT((cloth.sewing() && cloth.openSeams().empty()), "while it is still trying, nothing is reported");
    run(cloth, Body{}, 3.0);
    REQUIRE(!cloth.sewing());
    REQUIRE(cloth.openSeams().size() == 1);
    EXPECT(cloth.openSeams()[0].seam == held, "the seam that was held apart, not the one that closed");
    EXPECT_NEAR(cloth.openSeams()[0].widest, 20.0, "as far apart as its panels");

    const Cloth again = Cloth::resumed(mesh, cloth.positions(), cloth.time(), true);
    EXPECT((again.openSeams() == cloth.openSeams()), "a cloth brought back as it was says the same");
    const Cloth unfinished = Cloth::resumed(mesh, cloth.positions(), cloth.time(), false);
    EXPECT((unfinished.sewing() && unfinished.openSeams().empty()), "one brought back still sewing has not given up yet");
    const Cloth carried = Cloth::continued(mesh, arranged(doc, mesh), cloth, mesh);
    EXPECT((carried.sewing() && carried.openSeams().empty()), "after a change the seams are drawn in anew");

    cloth.leaveOut({1});
    EXPECT(cloth.openSeams().empty(), "the seam of a panel left out holds nothing, and is not open");
}

TEST_CASE("a seam left open is no longer reported once it closes")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    const SeamId seam = doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 30, 5}});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 30, -5}, .turn = 180});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    // One stitched point held under the floor, where the one sewn to it cannot follow.
    const Stitch& stitch = mesh.stitches.front();
    cloth.hold(stitch.panelA, stitch.pointA, {10, -40, 0});
    run(cloth, Body{}, 6.0);
    REQUIRE(!cloth.sewing());
    REQUIRE(cloth.openSeams().size() == 1);
    EXPECT((cloth.openSeams()[0].seam == seam && cloth.openSeams()[0].widest > 30.0), "held apart, it is reported with its widest stitch");

    cloth.letGo();  // its thread, still pulling, closes it
    run(cloth, Body{}, 3.0);
    EXPECT(cloth.openSeams().empty(), "closed, it is not reported any more");
}

TEST_CASE("a front with creases folded right back, sewn to a band as long as it shows, hangs from it with every stitch closed")
{
    // 60 cm wide, three knife pleats 3 cm deep (a crease at 12 and 15, 27 and 30, 42 and 45) lay 18 cm over itself: 42 cm show.
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 60_cm, .height = 30_cm});
    const auto fold = [&](double at, double angle) {
        const OpRef<LineBetween> line = doc.add(front, LineBetween{.from = frontRect.bottomLeft(), .fromOffset = {Expr(at), 0_cm}, .to = frontRect.topLeft(), .toOffset = {Expr(at), 0_cm}});
        doc.add(front, Crease{.line = line.line(), .angle = angle});
    };
    for (const double at : {12.0, 27.0, 42.0}) fold(at, -180.0), fold(at + 3.0, 180.0);
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 42_cm, .height = 4_cm});
    doc.add(Seam::between({band, bandRect.bottom()}, {front, frontRect.top()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 0}});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 104, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t point : mesh.panels[1].along(bandRect.top())->points) cloth.pin(1, point);
    run(cloth, Body{}, 8.0);
    double widest = 0.0;
    for (const Stitch& s : mesh.stitches) widest = std::max(widest, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
    std::printf("      creased front sewn to a band: %zu stitches, widest %.3f cm, fastest %.2f cm/s, stretch %.1f%%\n", mesh.stitches.size(), widest, cloth.fastest(),
                100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound() && !mesh.stitches.empty()), "every position is still a number, and there are stitches");
    EXPECT((widest < 0.5), "every stitch ends up closed, the layers of a pleat sewn into one place of the band");
    // Cloth pressed by creases stretches a little by itself (the pinned pleats of the test above 6%); sewn by the flat pairing it is 38%.
    EXPECT((worstStretch(mesh, cloth.positions()) < 0.12), "and no edge is stretched by more than 12%");
}

//----------------------------------------------------------------------------
// A drape kept through changes of the
// pattern.

TEST_CASE("cloth stays draped when the pattern changes")
{
    // A cloth hanging over a ball; then the pattern is made wider.
    Document doc;
    PanelId panel = doc.add(Panel{.name = "cloth"});
    OpRef<Rect> rect = doc.add(panel, Rect{.width = 50_cm, .height = 50_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 0}, .tilt = 90});
    const Body ball = bodyFrom(tests::limb({0, 50, 0}, {0, 50, 0}, 15, 15, 48));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, ball, 3.0);
    const auto heights = [](const Cloth& c, std::size_t which = 0) {
        std::pair<double, double> range{1e9, -1e9};
        for (const Vec3& p : c.positions()[which]) range = {std::min(range.first, p.y), std::max(range.second, p.y)};
        return range;
    };
    const auto draped = heights(cloth);

    // The same pattern again changes nothing.
    Cloth same = Cloth::continued(mesh, arranged(doc, mesh), cloth, mesh);
    double moved = 0.0;
    for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) moved = std::max(moved, length(same.positions()[0][i] - cloth.positions()[0][i]));
    EXPECT((moved < 1e-9 && same.time() == cloth.time()), "carried over to the same pattern, every particle stays where it is");

    // Wider by 12 cm: the cloth there was stays draped, and a panel sewn to
    // nothing grows about its middle: a new strip continues from each side.
    doc.set(rect, &Rect::width, 62_cm);
    const ClothMesh wider = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth carried = Cloth::continued(wider, arranged(doc, wider), cloth, mesh);
    const auto after = heights(carried);
    std::printf("      draped y %.1f..%.1f; carried to the wider pattern y %.1f..%.1f\n", draped.first, draped.second, after.first, after.second);
    EXPECT((carried.positions()[0].size() > cloth.positions()[0].size()), "the wider pattern has more particles");
    EXPECT((std::abs(after.second - draped.second) < 0.5), "its middle is still resting on the ball, not back in the air");
    EXPECT((after.first < 55.0), "and its sides still hang");
    EXPECT((carried.time() == cloth.time()), "time carries on");
    // Particles at spots that had a particle before are exactly where those were.
    int shared = 0;
    double off = 0.0;
    for (std::size_t n = 0; n < wider.panels[0].points.size(); ++n)
        for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i)
            if (std::hypot(mesh.panels[0].points[i].x - (wider.panels[0].points[n].x - 6.0), mesh.panels[0].points[i].y - wider.panels[0].points[n].y) < 1e-9) {
                ++shared;
                off = std::max(off, length(carried.positions()[0][n] - cloth.positions()[0][i]));
            }
    EXPECT((shared > 300 && off < 1e-9), "particles at the same spot from the middle are exactly where they were");
    run(carried, ball, 2.0);
    double deepest = 1e9;
    for (const Vec3& p : carried.positions()[0]) deepest = std::min(deepest, distanceTo(ball, p));
    std::printf("      two seconds on: stretch %.1f%%, nearest to the ball %.2f cm, fastest %.2f cm/s\n", 100 * worstStretch(wider, carried.positions()), deepest, carried.fastest());
    EXPECT((carried.sound() && deepest > 0.2 && worstStretch(wider, carried.positions()) < 0.04), "it settles again, whole and outside the ball");

    // A second panel added later starts where it is arranged; the first stays draped.
    PanelId extra = doc.add(Panel{.name = "extra"});
    doc.add(extra, Rect{.width = 10_cm, .height = 10_cm});
    doc.arrange(extra, Arrangement{.placed = true, .at = {80, 120, 0}});
    const ClothMesh two = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth withExtra = Cloth::continued(two, arranged(doc, two), carried, wider);
    EXPECT((std::abs(heights(withExtra, 1).second - 125.0) < 1e-9), "a new panel starts where it is arranged");
    EXPECT((std::abs(heights(withExtra, 0).second - heights(carried).second) < 1e-6), "while the first stays draped");
    // Carried through space while it hangs: a quarter turn and 30 cm up. It
    // goes as a whole, drape and all; nothing starts again.
    const Arrangement was = doc.get(panel).arrangement;
    Arrangement now = was;
    now.at.y += 30.0;
    now.turn += 90.0;
    const Motion motion{.before = was, .after = now};
    Cloth carriedOff = Cloth::continued(two, arranged(doc, two), withExtra, two, {Moved{panel, motion}});
    double furthest = 0.0;
    for (std::size_t i = 0; i < two.panels[0].points.size(); ++i)
        furthest = std::max(furthest, length(carriedOff.positions()[0][i] - motion(withExtra.positions()[0][i])));
    EXPECT((furthest < 1e-9), "a panel carried through space takes its drape with it");
    EXPECT((std::abs(heights(carriedOff, 0).second - (heights(withExtra, 0).second + 30.0)) < 1e-9), "30 cm higher, as it was carried");
    const Vec3 sideways = motion.turned({1, 0, 0});
    EXPECT((std::abs(sideways.x) < 1e-12 && std::abs(sideways.z + 1.0) < 1e-12), "and turned a quarter about the vertical");
}

TEST_CASE("a change of wrap bends the cloth as it bends the panel, keeping how far it hangs from it")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 120, 20}, .turn = 20, .wrap = 60});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement flat = arranged(doc, mesh);
    const Cloth fresh(mesh, flat);

    // Bent more, and carried elsewhere in the same change.
    const Arrangement was = doc.get(panel).arrangement;
    Arrangement now = was;
    now.wrap = 180.0;
    now.at.y += 15.0;
    now.turn += 70.0;
    doc.arrange(panel, now);
    const Placement bent = arranged(doc, mesh);
    const std::vector<Moved> moved{Moved{panel, Motion{.before = was, .after = now}}};

    const Cloth unhung = Cloth::continued(mesh, bent, fresh, mesh, moved);
    double off = 0.0;
    for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) off = std::max(off, length(unhung.positions()[0][i] - bent[0][i]));
    EXPECT((off < 1e-9), "cloth that hangs nowhere else than its panel is just where the new arrangement puts it");

    // Cloth that hangs 3 cm below where its panel is arranged still does, turned with the panel.
    Placement hanging = flat;
    for (Vec3& at : hanging[0]) at = at + Vec3{2, -3, 0};
    const Cloth draped = Cloth::continued(mesh, bent, Cloth(mesh, hanging), mesh, moved);
    const Vec3 turnedWith = moved[0].motion.turned({2, -3, 0});
    off = 0.0;
    for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) off = std::max(off, length(draped.positions()[0][i] - (bent[0][i] + turnedWith)));
    EXPECT((off < 1e-9), "its drape is kept on the new curve");
}

TEST_CASE("a panel that has no cloth for a while takes its drape back when it has some again")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    const OpRef<AdjustPoint> corner = doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 0_cm, .dy = 0_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 80, .anchor = Vec2{15, 15}});
    const ClothMesh whole = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth draped(whole, arranged(doc, whole));
    run(draped, Body{}, 3.0);

    // The corner dragged past the opposite side: the outline crosses itself.
    doc.set(corner, &AdjustPoint::dx, Expr(-45));
    const ClothMesh crossed = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    REQUIRE((crossed.panels[0].triangles.empty() && !crossed.panels[0].problem.empty()));
    Cloth waiting = Cloth::continued(crossed, arranged(doc, crossed), draped, whole);
    EXPECT(waiting.positions()[0].empty(), "while it cannot be meshed it has no cloth");
    run(waiting, Body{}, 0.5);
    // Further, still crossed: it waits through any number of changes.
    doc.set(corner, &AdjustPoint::dx, Expr(-50));
    const ClothMesh further = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Cloth still = Cloth::continued(further, arranged(doc, further), waiting, crossed);

    doc.set(corner, &AdjustPoint::dx, Expr(0));
    const ClothMesh mended = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Cloth back = Cloth::continued(mended, arranged(doc, mended), still, further);
    REQUIRE(back.positions()[0].size() == draped.positions()[0].size());
    double off = 0.0;
    for (std::size_t i = 0; i < draped.positions()[0].size(); ++i) off = std::max(off, length(back.positions()[0][i] - draped.positions()[0][i]));
    EXPECT(off < 1e-9, "its drape is back as it hung");

    // Moved in space while it waits: the drape goes along.
    const Arrangement was = doc.get(panel).arrangement;
    Arrangement now = was;
    now.at.y += 40.0;
    now.turn += 90.0;
    const Motion motion{.before = was, .after = now};
    doc.arrange(panel, now);
    const Cloth carried = Cloth::continued(further, arranged(doc, further), still, further, {Moved{panel, motion}});
    const Cloth moved = Cloth::continued(mended, arranged(doc, mended), carried, further);
    REQUIRE(moved.positions()[0].size() == draped.positions()[0].size());
    off = 0.0;
    for (std::size_t i = 0; i < draped.positions()[0].size(); ++i) off = std::max(off, length(moved.positions()[0][i] - motion(draped.positions()[0][i])));
    EXPECT(off < 1e-9, "a panel moved while it had no cloth took its drape along");
}

namespace {

// A loose tube round a limb that is wider below, its sides parted by a point
// halfway up so that they can be sewn a part at a time; and two panels well
// away from it that a change can sew.
struct Stocking {
    Document doc;
    PanelId tube, left, right;
    EdgeRef lowerA, lowerB, upperA, upperB;
    OpRef<Rect> leftRect, rightRect;
    Body leg = bodyFrom(tests::limb({0, 30, 0}, {0, 110, 0}, 14, 8, 48));
    Stocking() {
        tube = doc.add(Panel{.name = "tube"});
        const OpRef<Rect> rect = doc.add(tube, Rect{.width = 70_cm, .height = 40_cm});
        const OpRef<AddPoint> onRight = doc.add(tube, AddPoint{.at = {rect.right(), 0.5}});
        const OpRef<AddPoint> onLeft = doc.add(tube, AddPoint{.at = {rect.left(), 0.5}});
        // The right side runs upwards, the left side downwards.
        lowerA = rect.right();
        lowerB = onLeft.after(rect.left());
        upperA = onRight.after(rect.right());
        upperB = rect.left();
        doc.arrange(tube, Arrangement{.placed = true, .at = {0, 80, 70.0 / radians(340.0)}, .wrap = 340});
        left = doc.add(Panel{.name = "left"});
        leftRect = doc.add(left, Rect{.width = 10_cm, .height = 10_cm});
        right = doc.add(Panel{.name = "right"});
        rightRect = doc.add(right, Rect{.width = 10_cm, .height = 10_cm});
        doc.arrange(left, Arrangement{.placed = true, .at = {80, 120, 0}});
        doc.arrange(right, Arrangement{.placed = true, .at = {100, 120, 0}});
    }
    ClothMesh mesh() const { return meshOf(doc, evaluate(doc), {.particleDistance = 2_cm}); }
};

// The furthest any particle of the first panel lower than `below` on its
// pattern gets from where it is now, while the cloth plays for 3 s.
double strays(Cloth& cloth, const ClothMesh& mesh, const Body& body, double below = 1e9) {
    const std::vector<Vec3> from = cloth.positions()[0];
    double most = 0.0;
    for (int step = 0; step < 180; ++step) {
        cloth.step(body);
        for (std::size_t i = 0; i < from.size(); ++i)
            if (mesh.panels[0].points[i].y < below) most = std::max(most, length(cloth.positions()[0][i] - from[i]));
    }
    return most;
}

} // namespace

TEST_CASE("draped cloth keeps its weight and friction while a seam elsewhere is drawn closed")
{
    Stocking stocking;
    stocking.doc.add(Seam::between({stocking.tube, stocking.lowerA}, {stocking.tube, stocking.lowerB}));
    stocking.doc.add(Seam::between({stocking.tube, stocking.upperA}, {stocking.tube, stocking.upperB}));
    const ClothMesh mesh = stocking.mesh();
    Cloth cloth(mesh, arranged(stocking.doc, mesh));
    EXPECT(cloth.draped().empty(), "a cloth started where it is arranged is not draped yet");
    run(cloth, stocking.leg, 8.0);
    std::printf("      draped: fastest %.2f cm/s\n", cloth.fastest());
    REQUIRE((!cloth.sewing() && cloth.fastest() < 1.0));

    // The panels well away from it are sewn.
    stocking.doc.add(Seam::between({stocking.left, stocking.leftRect.right()}, {stocking.right, stocking.rightRect.left()}));
    const ClothMesh sewn = stocking.mesh();
    Cloth carried = Cloth::continued(sewn, arranged(stocking.doc, sewn), cloth, mesh);
    REQUIRE(carried.sewing());
    EXPECT((carried.draped() == std::vector<std::uint32_t>{0, 1, 2}), "cloth that was draped still is, also on the panels just sewn");
    const double moved = strays(carried, sewn, stocking.leg);
    std::printf("      a seam elsewhere: the tube strays %.2f cm\n", moved);
    EXPECT(moved < 0.5, "nothing moves of the cloth that was not changed");
}

TEST_CASE("with the first part of a split edge sewn and draped, sewing the second part closes it and leaves the first where it was")
{
    Stocking stocking;
    stocking.doc.add(Seam::between({stocking.tube, stocking.lowerA}, {stocking.tube, stocking.lowerB}));
    const ClothMesh mesh = stocking.mesh();
    Cloth cloth(mesh, arranged(stocking.doc, mesh));
    run(cloth, stocking.leg, 8.0);
    std::printf("      draped: fastest %.2f cm/s\n", cloth.fastest());
    REQUIRE((!cloth.sewing() && cloth.fastest() < 1.0));

    const SeamId upper = stocking.doc.add(Seam::between({stocking.tube, stocking.upperA}, {stocking.tube, stocking.upperB}));
    const ClothMesh both = stocking.mesh();
    Cloth carried = Cloth::continued(both, arranged(stocking.doc, both), cloth, mesh);
    const auto widest = [&](const Cloth& now) {
        double gap = 0.0;
        for (const Stitch& s : both.stitches)
            if (s.seam == upper) gap = std::max(gap, length(now.positions()[s.panelA][s.pointA] - now.positions()[s.panelB][s.pointB]));
        return gap;
    };
    const double apart = widest(carried);
    REQUIRE(apart > 1.0);
    // Brought back as it is now, as by undo or from a file, it behaves the same.
    Cloth back = Cloth::resumed(both, carried.positions(), carried.time(), false, carried.draped());
    for (Cloth* now : {&carried, &back}) {
        const double moved = strays(*now, both, stocking.leg, 10.0);
        std::printf("      the second part: %.2f cm apart, then %.2f; the first part strays %.2f cm\n", apart, widest(*now), moved);
        EXPECT((!now->sewing() && widest(*now) < joinedWithin && now->openSeams().empty()), "the second part closes");
        EXPECT(moved < 0.5, "the first part stays where it was");
    }
}

TEST_CASE("a strip pleated with no hip line, sewn to a band held still, hangs with its pleats folded from the band to the hem")
{
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 3_cm});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 150, 0}});
    const PanelId strip = doc.add(Panel{.name = "strip"});
    const OpRef<Rect> rect = doc.add(strip, Rect{.width = 24_cm, .height = 30_cm});
    doc.add(strip, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm});
    doc.arrange(strip, Arrangement{.placed = true, .at = {0, 133.5, 0}});
    doc.add(Seam::between({band, bandRect.bottom()}, {strip, rect.top()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const uint32_t bandAt = static_cast<uint32_t>(mesh.find(band) - mesh.panels.data()), stripAt = static_cast<uint32_t>(mesh.find(strip) - mesh.panels.data());
    for (uint32_t point = 0; point < mesh.panels[bandAt].points.size(); ++point) cloth.pin(bandAt, point);
    Body nothing;
    nothing.floor = noGround;
    run(cloth, nothing, 4.0);
    // How wide the strip hangs at its hem: flat it is 48 cm of cloth, with its four pleats folded 24 cm.
    const PanelMesh& flat = mesh.panels[stripAt];
    double left = 1e9, right = -1e9;
    for (std::size_t i = 0; i < flat.points.size(); ++i)
        if (flat.points[i].y < 1e-9) left = std::min(left, cloth.positions()[stripAt][i].x), right = std::max(right, cloth.positions()[stripAt][i].x);
    std::printf("      the hem hangs %.1f cm wide; the cloth still moves %.2f cm/s; %zu triangles pass through each other\n", right - left, cloth.fastest(), crossings(mesh, cloth.positions()));
    EXPECT(cloth.openSeams().empty(), "the seam to the band is closed");
    EXPECT((right - left < 30.0), "at the hem the strip is nearer its pleated 24 cm than the 48 cm of its cloth: the pleats are folded there too");
    EXPECT((cloth.fastest() < 5.0), "and it hangs still");
    EXPECT((crossings(mesh, cloth.positions()) <= 8), "with next to no cloth through cloth");
}
