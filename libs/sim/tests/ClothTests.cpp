// Unit tests of Cloth.cpp: the hand, pins, panels left out and pressed pleats.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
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
        if (!pleatOf(flat, h)) continue;
        const PleatLines lines = linesOf(flat.pleats[*pleatOf(flat, h)]);
        if (std::min(distanceToSegment(flat.points[h], lines.fold[0], lines.fold[1]), distanceToSegment(flat.points[h], lines.fold[1], lines.fold[2])) < foldsRound) continue;
        const Vec2 spot = seen(at[h]);
        for (const auto& t : flat.triangles) {
            if (!allFace(flat, t)) continue;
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
        const auto onTheFold = [&](uint32_t i) { return !pleatOf(flat, i) && distanceToSegment(flat.points[i], lines.fold[1], lines.fold[2]) < 1e-3; };
        for (const auto& t : flat.triangles)
            for (int k = 0; k < 3; ++k) {
                const uint32_t fold = t[k], under = t[(k + 1) % 3];
                if ((onTheFold(fold) && pleatOf(flat, under).has_value()) || (onTheFold(under) && pleatOf(flat, fold).has_value()))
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
        if (!pleatOf(flat, h)) continue;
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
        if (!pleatOf(flat, i)) continue;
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
TEST_CASE("the cloth goes round a pleat's round fold, turned a third of the way at each of its three lines; a sharp fold turns it at one")
{
    // A pleated panel lying on the floor, its pleats folded. How far the cloth is turned at the first pleat's
    // visible fold itself, in degrees, on average along it below where the lines beside it have come out.
    const auto turnedAtTheFold = [](double round) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
        doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .foldRound = Expr(round)});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 5, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, Body{}, 2.0);
        const PanelMesh& flat = mesh.panels[0];
        const std::vector<Vec3>& at = cloth.positions()[0];
        const auto onTheFold = [&](uint32_t p) { return std::abs(flat.points[p].x - 18.0) < 1e-9 && flat.points[p].y > 1.0 && flat.points[p].y < 16.0; };
        double sum = 0.0;
        std::size_t sides = 0;
        for (std::size_t i = 0; i < flat.triangles.size(); ++i)
            for (std::size_t j = i + 1; j < flat.triangles.size(); ++j) {
                const auto &t = flat.triangles[i], &u = flat.triangles[j];
                const auto shared = std::ranges::count_if(t, [&](uint32_t corner) { return std::ranges::contains(u, corner) && onTheFold(corner); });
                if (shared != 2) continue;
                const Vec3 n = normalized(cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]])), m = normalized(cross(at[u[1]] - at[u[0]], at[u[2]] - at[u[0]]));
                sum += std::acos(std::clamp(dot(n, m), -1.0, 1.0)) * 180.0 / std::numbers::pi;
                ++sides;
            }
        REQUIRE(sides > 5);
        EXPECT((cloth.sound()), "every position is still a number");
        std::printf("      folds %.1f cm round: the cloth is turned %.0f degrees at the fold's own line, fastest %.2f cm/s\n", round, sum / static_cast<double>(sides), cloth.fastest());
        return sum / static_cast<double>(sides);
    };
    EXPECT((turnedAtTheFold(0.0) > 130.0), "a sharp fold turns the cloth right back at its one line");
    const double round = turnedAtTheFold(0.3);
    EXPECT((round > 25.0 && round < 100.0), "a round fold turns it there a third of the way, about 60 degrees: the lines beside it turn it the rest");
}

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
