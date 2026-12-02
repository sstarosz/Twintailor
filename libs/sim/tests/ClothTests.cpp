// Unit tests of Cloth.cpp: the hand, pins and panels left out.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "twintailor/core/Document.h"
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
    doc.add(Seam{.a = {left, leftRect.right()}, .b = {right, rightRect.left()}});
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
