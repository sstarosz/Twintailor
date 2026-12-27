// Unit tests of Cloth.cpp: the hand, pins, panels left out and pressed pleats.

#include <cstdint>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <numeric>
#include <ranges>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Spread.h"
#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "Locator.h"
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

TEST_CASE("a pinned cloth hangs") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "flag"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 50_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 150, 0}, .tilt = 60});  // held out at an angle
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement start = arranged(doc, mesh);
    Cloth cloth(mesh, start);
    const EdgeParticles* top = mesh.panels[0].along(rect.top());
    for (const uint32_t point : top->points) {
        cloth.pin(0, point);
    }
    run(cloth, Body{}, 8.0);
    const double pinnedHeight = start[0][top->points.front()].y;
    double lowest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        lowest = std::min(lowest, p.y);
    }
    std::printf("      hanging: %.1f cm below its pins, fastest %.2f cm/s, stretch %.1f%%\n", pinnedHeight - lowest, cloth.fastest(),
                100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((length(cloth.positions()[0][top->points.front()] - start[0][top->points.front()]) < 1e-12), "the pins have not moved");
    EXPECT((pinnedHeight - lowest > 49.0 && pinnedHeight - lowest < 51.5), "it hangs its full 50 cm, and no more than 3% longer");
    EXPECT((cloth.fastest() < 5.0), "and has nearly stopped swinging");
}

TEST_CASE("a held particle is led by the hand and the cloth follows it") {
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
    for (std::size_t i = 1; i < cloth.positions()[0].size(); ++i) {
        highest = std::max(highest, cloth.positions()[0][i].y);
    }
    std::printf("      held corner at %.1f cm up; the rest of the cloth reaches %.1f cm, stretch %.1f%%\n", cloth.positions()[0][0].y,
                highest, 100 * worstStretch(mesh, cloth.positions()));
    EXPECT((length(cloth.positions()[0][0] - up) < 1e-9), "then it is where the hand is");
    EXPECT((highest > 30.0 && worstStretch(mesh, cloth.positions()) < 0.1), "and the cloth hangs from it, whole");
    cloth.letGo();
    EXPECT(!cloth.holding(), "let go, it is not held");
    cloth.hold(0, 99999, up);
    EXPECT((!cloth.holding()), "a particle that is not there is not held");
}

TEST_CASE("cloth lifted by a corner and let go falls back down and lies there, whichever way it happens to fall") {
    // It lands on the floor or on a fold of itself: a layer or two of cloth up, not more. Now and then the corner ends on top
    // of a heap, or a fold is still coming down: at about one start in fifteen, and which one the last digit decides. So it
    // is asked at twelve that differ by a thousandth of a millimetre.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 5, 0}, .tilt = 90});  // lying flat, just above the floor
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Body nobody;
    int lies = 0;
    for (int start = 0; start < 12; ++start) {
        Placement at = arranged(doc, mesh);
        for (std::size_t i = 0; i < at[0].size(); ++i) {
            at[0][i].y += 1e-5 * start * std::sin(static_cast<double>(i));
        }
        Cloth cloth(mesh, at);
        run(cloth, nobody, 1.0);
        cloth.hold(0, 0, cloth.positions()[0][0] + Vec3{0, 40, 0});
        run(cloth, nobody, 1.55);
        cloth.letGo();
        run(cloth, nobody, 3.0);
        std::printf("      let go, the corner lies %.1f cm up, the fastest goes %.1f cm/s\n", cloth.positions()[0][0].y, cloth.fastest());
        if (cloth.sound() && cloth.positions()[0][0].y < 5.0 && cloth.fastest() < 10.0) {
            ++lies;
        }
    }
    EXPECT(lies >= 8, "let go, it falls back down and lies there");
}

TEST_CASE(
    "a cloth that hangs from the hand that lifted it by a corner does not go through itself, and does not pull its corner off the hand") {
    // The hand stops, and the cloth swings on past it. It is asked at eight starts that differ by a thousandth of a millimetre.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 5, 0}, .tilt = 90});  // lying flat, just above the floor
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Body nobody;
    std::size_t through = 0;
    double off = 0.0;
    for (int start = 0; start < 8; ++start) {
        Placement at = arranged(doc, mesh);
        for (std::size_t i = 0; i < at[0].size(); ++i) {
            at[0][i].y += 1e-5 * start * std::sin(static_cast<double>(i));
        }
        Cloth cloth(mesh, at);
        run(cloth, nobody, 1.0);
        const Vec3 hand = cloth.positions()[0][0] + Vec3{0, 40, 0};
        cloth.hold(0, 0, hand);
        run(cloth, nobody, 0.5);
        for (int step = 0; step < 63; ++step) {
            cloth.step(nobody), off = std::max(off, length(cloth.positions()[0][0] - hand));
        }
        through += crossings(mesh, cloth.positions()) > 0 ? 1 : 0;
    }
    std::printf("      hanging from the hand, %zu of 8 go through themselves; the corner was at most %.2f cm off the hand\n", through, off);
    EXPECT((through == 0), "the cloth keeps clear of itself");
    EXPECT((off < 0.1), "and hangs from the hand");
}

TEST_CASE("a hand draws cloth along as fast as it goes, without jerking it, and the cloth flies on when it is let go") {
    // The held particle was at its place for the step within its first few sub-steps, at 3 m a second, and stood still for
    // the rest: sixty times a second the cloth was jerked along, and it was drawn through the cloth it lay on.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 200, 0}, .tilt = 90});
    for (const auto& [distance, speed] : {std::pair{2.0, 150.0}, {1.0, 150.0}}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Cloth cloth(mesh, arranged(doc, mesh));
        // By the middle of an edge, along the cloth.
        const std::vector<Vec3>& at = cloth.positions()[0];
        const auto led =
            static_cast<uint32_t>(std::ranges::max_element(at, {}, [](Vec3 p) { return p.x - 0.1 * std::abs(p.z); }) - at.begin());
        const Vec3 from = at[led];
        const auto along = [&] {
            double all = 0.0;
            for (const Vec3& p : cloth.positions()[0]) {
                all += p.x;
            }
            return all / static_cast<double>(cloth.positions()[0].size());
        };
        double stretch = 0.0;
        for (int i = 1; i <= 30; ++i) {
            cloth.hold(0, led, from + Vec3{speed * i / 60.0, 0, 0});
            cloth.step(Body{});
            if (i > 15) {
                stretch = std::max(stretch, worstStretch(mesh, cloth.positions()));  // it goes with the hand by then
            }
        }
        const double behind = from.x + speed * 0.5 - at[led].x;
        cloth.letGo();
        const double before = along();
        cloth.step(Body{});
        const double flies = (along() - before) * 60.0;
        std::printf("      led at %.0f cm/s, particles %.0f cm apart: stretched %.0f%%, and flies on at %.0f cm/s\n", speed, distance,
                    100.0 * stretch, flies);
        EXPECT((behind < 0.01), "it is where the hand is");
        EXPECT((stretch < 0.05), "the hand does not stretch it");
        EXPECT((flies > 0.7 * speed), "let go, it goes on about as fast as it was led");
    }
}

TEST_CASE("a hand that goes at 2 to 3 m a second takes the cloth along whole, at nearly any speed, and let go it flies on") {
    // The held particle itself fell behind the hand, as it had no room along its way beside the cloth it is of, and the cloth
    // was left behind. At a few speeds the sheet still folds on itself and is stretched (docs/known-limits.md): which ones is
    // chance, so it is asked at twelve.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 200, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    int whole = 0;
    double slowest = 1.0;
    constexpr int trials = 12;
    for (int trial = 0; trial < trials; ++trial) {
        const double speed = 200.0 + 7.0 * trial;
        Cloth cloth(mesh, arranged(doc, mesh));
        const std::vector<Vec3>& at = cloth.positions()[0];
        const auto led =
            static_cast<uint32_t>(std::ranges::max_element(at, {}, [](Vec3 p) { return p.x - 0.1 * std::abs(p.z); }) - at.begin());
        const Vec3 from = at[led];
        double stretch = 0.0;
        for (int i = 1; i <= 30; ++i) {
            cloth.hold(0, led, from + Vec3{speed * i / 60.0, 0, 0});
            cloth.step(Body{});
            if (i > 15) {
                stretch = std::max(stretch, worstStretch(mesh, cloth.positions()));  // it goes with the hand by then
            }
        }
        EXPECT((from.x + speed * 0.5 - at[led].x < 0.01), "it is where the hand is");
        if (stretch >= 0.1) {
            continue;  // left behind, it is stretched by 70 % and more
        }
        ++whole;
        const auto along = [&] {
            double all = 0.0;
            for (const Vec3& p : cloth.positions()[0]) {
                all += p.x;
            }
            return all / static_cast<double>(cloth.positions()[0].size());
        };
        cloth.letGo();
        const double before = along();
        cloth.step(Body{});
        slowest = std::min(slowest, (along() - before) * 60.0 / speed);
    }
    std::printf("      led at 200 to 277 cm/s: whole in %d of %d, and flies on at %.0f %% of that\n", whole, trials, 100.0 * slowest);
    EXPECT((whole >= 9), "no part of it is left behind");
    EXPECT((slowest > 0.7), "let go, it goes on about as fast as it was led");
}

TEST_CASE("cloth drawn fast over other cloth comes along whole: what its room stopped once is not left behind") {
    // A particle that had used up its room stood still, so it seemed to go nowhere and got no more room: it stayed behind
    // while the cloth round it was drawn on, and was stretched to several times its length.
    Document doc;
    const PanelId under = doc.add(Panel{.name = "under"});
    doc.add(under, Rect{.width = 130_cm, .height = 24_cm});
    const PanelId drawn = doc.add(Panel{.name = "drawn"});
    doc.add(drawn, Rect{.width = 16_cm, .height = 12_cm});
    doc.arrange(under, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
    doc.arrange(drawn, Arrangement{.placed = true, .at = {-52, 100.15, 0}, .tilt = 90});
    for (const double distance : {2.0, 2.3}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Cloth cloth(mesh, arranged(doc, mesh));
        for (uint32_t i = 0; i < cloth.positions()[0].size(); ++i) {
            cloth.pin(0, i);
        }
        run(cloth, Body{}, 0.5);
        const std::vector<Vec3>& at = cloth.positions()[1];
        const auto led =
            static_cast<uint32_t>(std::ranges::max_element(at, {}, [](Vec3 p) { return p.x - 0.1 * std::abs(p.z); }) - at.begin());
        const Vec3 from = at[led];
        double gone = 0.0;
        double stretch = 0.0;
        for (int i = 1; i <= 25; ++i) {
            gone += 200.0 / 60.0 * std::min(1.0, (i - 0.5) / 6.0);  // the hand gathers its speed, and keeps 1 cm above the cloth
            cloth.hold(1, led, from + Vec3{gone, std::min(1.0, i / 5.0), 0});
            cloth.step(Body{});
            stretch = std::max(stretch, worstStretch(mesh, cloth.positions()));
        }
        std::printf("      particles %.1f cm apart: stretched %.0f%%\n", distance, 100.0 * stretch);
        EXPECT((stretch < 0.1), "the hand does not stretch it");  // one that its room stops lags for a step
    }
}

TEST_CASE("a panel left out stays where it is and nothing touches it; taken back, it carries on") {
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
    double moved = 0.0;
    double highest = 0.0;
    for (std::size_t i = 0; i < start[0].size(); ++i) {
        moved = std::max(moved, length(cloth.positions()[0][i] - start[0][i]));
    }
    for (const Vec3& p : cloth.positions()[1]) {
        highest = std::max(highest, p.y);
    }
    EXPECT(moved == 0.0, "the panel left out has not moved at all");
    EXPECT(highest < 3.0, "the other fell through where it is, to the floor");

    cloth.leaveOut({});
    run(cloth, Body{}, 3.0);
    EXPECT((cloth.sound() && cloth.positions()[0][0].y < 4.0), "taken back, it falls too");
}

// #211
TEST_CASE("cloth dropped on a frozen panel stays on it, and the frozen panel does not move") {
    for (const double distance : {1.0, 2.0}) {
        Document doc;
        const PanelId lower = doc.add(Panel{.name = "lower"});
        doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
        const PanelId upper = doc.add(Panel{.name = "upper"});
        doc.add(upper, Rect{.width = 25_cm, .height = 25_cm});
        doc.arrange(lower, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 90});
        doc.arrange(upper, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        const Placement start = arranged(doc, mesh);
        Cloth cloth(mesh, start);
        cloth.leaveOut({}, {0});
        cloth.hold(0, 0, {0, 80, 0});
        EXPECT(!cloth.holding(), "a frozen panel cannot be taken hold of");
        run(cloth, Body{}, 3.0);
        EXPECT((cloth.positions()[0] == start[0]), "the frozen panel has not moved at all");
        double lowest = 1e9;
        double highest = 0.0;
        for (const Vec3& p : cloth.positions()[1]) {
            lowest = std::min(lowest, p.y), highest = std::max(highest, p.y);
        }
        const double lies = start[0][0].y + apartWhenTouching(mesh.panels[0].thickness, mesh.panels[1].thickness);
        EXPECT((lowest > lies - 0.05 && highest < lies + 0.05), "the other lies on it, as far off it as the two are thick");
        EXPECT(cloth.fastest() < 0.5, "and rests");

        cloth.leaveOut({}, {});
        run(cloth, Body{}, 3.0);
        EXPECT((cloth.sound() && cloth.positions()[0][0].y < 4.0 && cloth.positions()[1][0].y < 4.0),
               "let go, it falls, and the other with it");
    }
}

TEST_CASE(
    "cloth sewn to a frozen panel is drawn to it and hangs from it; two frozen panels are not sewn, and one that was sewn stays so when let go") {
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId right = doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(left, Arrangement{.placed = true, .at = {-15, 150, 0}});
    doc.arrange(right, Arrangement{.placed = true, .at = {15, 150, 0}});
    doc.add(Seam::between({left, leftRect.right()}, {right, rightRect.left()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement start = arranged(doc, mesh);
    const auto widest = [&](const Cloth& cloth) {
        double most = 0.0;
        for (const Stitch& s : mesh.stitches) {
            most = std::max(most, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
        }
        return most;
    };
    Cloth cloth(mesh, start);
    cloth.leaveOut({}, {0, 1});
    run(cloth, Body{}, 0.1);
    EXPECT((cloth.positions() == start && !cloth.sewing()), "both frozen, neither moves and there is nothing to sew");
    cloth.leaveOut({}, {0});
    EXPECT(cloth.sewing(), "one let go, the open seam is drawn in");
    run(cloth, Body{}, 3.0);
    EXPECT((cloth.positions()[0] == start[0]), "the frozen panel has not moved");
    EXPECT((!cloth.sewing() && widest(cloth) < 0.1), "the other has come to it and hangs from it");

    cloth.leaveOut({}, {0, 1});
    cloth.leaveOut({}, {0});
    EXPECT(!cloth.sewing(), "frozen and let go, the shut seam is not sewn again");
    cloth.leaveOut({}, {});
    run(cloth, Body{}, 0.2);
    EXPECT((cloth.positions()[0][0].y < start[0][0].y - 5.0 && widest(cloth) < 0.1), "let go, both fall as one");
}

TEST_CASE("the seams of a panel left out hold nothing, and are drawn closed when it is taken back") {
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
    for (std::size_t i = 0; i < start[0].size(); ++i) {
        aside = std::max(aside, std::abs(cloth.positions()[0][i].x - start[0][i].x));
    }
    EXPECT(aside < 0.5, "the seam does not draw the panel that takes part towards the one left out");
    EXPECT(!cloth.sewing(), "and there is nothing to sew");

    const double fallen = cloth.positions()[0][0].y;
    EXPECT(fallen < start[0][0].y - 10.0, "the panel that takes part has fallen");
    cloth.leaveOut({});
    EXPECT(cloth.sewing(), "taken back, the seam is drawn in again");
    run(cloth, Body{}, 6.0);
    double widest = 0.0;
    for (const Stitch& s : mesh.stitches) {
        widest = std::max(widest, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
    }
    EXPECT((cloth.sound() && widest < 0.5), "and closes");
}

TEST_CASE("a held particle that is pinned stays where it was pinned when it is let go") {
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

TEST_CASE("a hand led to no place takes hold of nothing") {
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
TEST_CASE("without the ground cloth goes below y = 0, and a floor far below still stops it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 90});  // lying flat above the floor
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 4_cm});
    const auto lowestOf = [](const Cloth& cloth) {
        double lowest = 1e9;
        for (const Vec3& p : cloth.positions()[0]) {
            lowest = std::min(lowest, p.y);
        }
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
    EXPECT((without.sound() && lowestOf(without) > noGround - 2.0 && lowestOf(without) < noGround + 2.0),
           "and comes to rest on the floor far below");
}

// #304
TEST_CASE("a crease of 180 degrees folds a sheet onto itself along its line and it stays folded; with a hold of 0 it is only a mark",
          "[slow]") {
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
            double nearest = 1e9;
            double farthest = -1e9;
            double lowest = 1e9;
            double highest = -1e9;
            for (const Vec3& p : cloth.positions()[0]) {
                nearest = std::min(nearest, p.z), farthest = std::max(farthest, p.z);
                lowest = std::min(lowest, p.y), highest = std::max(highest, p.y);
            }
            return std::array{farthest - nearest, highest - lowest};
        };
        const auto [wide, thick] = across_();
        std::printf("      crease hold %.0f: the sheet is %.1f cm across and %.1f cm thick, fastest %.2f cm/s, stretch %.1f%%\n", hold,
                    wide, thick, cloth.fastest(), 100 * worstStretch(mesh, cloth.positions()));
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

TEST_CASE(
    "a fold held less than all the way in thick cloth is round: the cloth turns over a band beside the line, and its two layers stand apart at the fold; held all the way it is pressed sharp",
    "[slow]") {
    // How high a sheet of 4 mm cloth folded in half on the floor stands at its fold, and how far the cloth is
    // turned at the fold's own line.
    const auto folded = [](double hold) {
        Document doc;
        doc.set(FabricId{}, Fabric{.thickness = 0.4, .stiffnessWarp = 80.0, .stiffnessWeft = 80.0});
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
        const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 5, 0}, .tilt = 90});
        const Vec3 up = inSpace(doc.get(panel).arrangement, {0.0, 0.0, 1.0});
        doc.add(panel, Crease{.line = across.line.line(), .angle = up.y > 0.0 ? 180_deg : -180_deg, .hold = hold});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, Body{}, 4.0);
        EXPECT((cloth.sound()), "every position is still a number");
        // The fold is the cloth within 2 cm of the line on the flat panel.
        const std::vector<Vec3>& at = cloth.positions()[0];
        double lowest = 1e9;
        double highest = -1e9;
        for (std::size_t k = 0; k < at.size(); ++k) {
            if (std::abs(mesh.panels[0].points[k].y - 15.0) < 2.0) {
                lowest = std::min(lowest, at[k].y), highest = std::max(highest, at[k].y);
            }
        }
        std::printf("      hold %.1f: the fold stands %.2f cm high, fastest %.2f cm/s, stretch %.1f%%\n", hold, highest - lowest,
                    cloth.fastest(), 100 * worstStretch(mesh, cloth.positions()));
        return highest - lowest;
    };
    const double pressed = folded(1.0);
    const double soft = folded(0.6);
    // Held 0.6, 4 mm cloth turns with a radius of 0.8 cm: 5 thicknesses for a fold not held at all.
    EXPECT((soft > 1.55 && soft < 2.2), "the round fold stands about twice its radius of 0.8 cm high");
    EXPECT((pressed < soft - 0.25), "the pressed one lies flatter: its layers a layer apart");
}

TEST_CASE(
    "a seam that folds the cloth turns its two panels at the seam as a crease turns one: towards their fronts for a positive angle, towards their backs for a negative one") {
    for (const double angle : {90.0, -90.0}) {
        // Two halves of the crease's flap, one above the other, sewn where the crease was.
        Document doc;
        const PanelId lower = doc.add(Panel{.name = "held"});
        const OpRef<Rect> held = doc.add(lower, Rect{.width = 30_cm, .height = 15_cm});
        const PanelId upper = doc.add(Panel{.name = "free"});
        const OpRef<Rect> free = doc.add(upper, Rect{.width = 30_cm, .height = 15_cm});
        Seam seam = Seam::between({lower, held.top()}, {upper, free.bottom()});
        seam.fold = angle;
        doc.add(seam);
        doc.arrange(lower, Arrangement{.placed = true, .at = {0, 92.5, 0}});  // standing, their fronts towards the viewer
        doc.arrange(upper, Arrangement{.placed = true, .at = {0, 107.5, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        EXPECT((std::ranges::all_of(mesh.stitches, [&](const Stitch& stitch) { return stitch.fold == angle; })),
               "each stitch of the seam has its fold");
        Cloth cloth(mesh, arranged(doc, mesh), Behaviour{.bend = 1e-6});  // stiff, as card is: the free panel does not sag
        for (uint32_t i = 0; i < mesh.panels[0].points.size(); ++i) {
            cloth.pin(0, i);
        }
        run(cloth, Body{}, 3.0);
        const Placement start = arranged(doc, mesh);
        const std::array<uint32_t, 3>& t = mesh.panels[0].triangles[0];
        const Vec3 facing = normalized(cross(start[0][t[1]] - start[0][t[0]], start[0][t[2]] - start[0][t[0]]));
        double front = 0.0;
        std::size_t count = 0;
        for (uint32_t i = 0; i < mesh.panels[1].points.size(); ++i) {
            if (mesh.panels[1].points[i].y > 6.0) {
                front += dot(cloth.positions()[1][i], facing), ++count;
            }
        }
        front /= static_cast<double>(count);
        const double depth = dot(cloth.positions()[0][0], facing);
        std::printf("      seam folded %.0f degrees: the free panel stands %.1f cm in front of the held one\n", angle, front - depth);
        EXPECT((cloth.sound() && !cloth.sewing()), "the seam is shut and every position is still a number");
        EXPECT((angle > 0.0 ? front - depth > 5.0 : front - depth < -5.0),
               "the free panel turns towards the front for a positive angle, and towards the back for a negative one");
    }
}

TEST_CASE(
    "a seam's fold turns the cloth as far as it is asked: a stiff panel sewn to one held still stands at 45, 90, 135 and 170 degrees to it, at any particle distance",
    "[slow]") {
    for (const double particles : {2_cm, 1_cm}) {
        for (const double angle : {45.0, 90.0, 135.0, 170.0}) {
            Document doc;
            const FabricId card =
                doc.add(Fabric{.name = "card", .stiffnessWarp = 1000.0, .stiffnessWeft = 1000.0});  // the free panel stays flat
            const PanelId lower = doc.add(Panel{.name = "held", .fabric = card});
            const OpRef<Rect> held = doc.add(lower, Rect{.width = 16_cm, .height = 5_cm});
            const PanelId upper = doc.add(Panel{.name = "free", .fabric = card});
            const OpRef<Rect> free = doc.add(upper, Rect{.width = 16_cm, .height = 5_cm});
            Seam seam = Seam::between({lower, held.top()}, {upper, free.bottom()});
            seam.fold = angle;
            doc.add(seam);
            doc.arrange(lower, Arrangement{.placed = true, .at = {0, 97.5, 0}});  // standing, their fronts towards +z
            doc.arrange(upper, Arrangement{.placed = true, .at = {0, 102.6, 0}});
            const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
            Cloth cloth(mesh, arranged(doc, mesh));
            for (uint32_t i = 0; i < mesh.panels[0].points.size(); ++i) {
                cloth.pin(0, i);
            }
            run(cloth, Body{}, 4.0);
            Vec3 facing{};
            for (const std::array<uint32_t, 3>& t : mesh.panels[1].triangles) {
                facing = facing + cross(cloth.positions()[1][t[1]] - cloth.positions()[1][t[0]],
                                        cloth.positions()[1][t[2]] - cloth.positions()[1][t[0]]);
            }
            double turned = -std::atan2(facing.y, facing.z) * 180.0 / std::numbers::pi;
            if (turned < -90.0) {
                turned += 360.0;
            }
            std::printf("      seam asked to fold %.0f degrees, particles %.0f cm apart: the free panel stands at %.1f\n", angle, particles,
                        turned);
            EXPECT((cloth.sound() && !cloth.sewing()), "the seam is shut and every position is still a number");
            EXPECT((std::abs(turned - angle) < 5.0),
                   "the free panel stands at the angle the seam asks, within 5 degrees: 15 to 39 short before, at every angle");
        }
    }
}

TEST_CASE("a seam's fold turns the cloth round nothing: two panels sewn with a fold, falling freely, do not start turning as a whole") {
    // The two panels of the test above, folded 90 degrees at their seam, falling with nothing to hold them: only
    // the cloth itself acts on itself, and what it does to itself cannot turn it as a whole.
    Document doc;
    const PanelId lower = doc.add(Panel{.name = "lower"});
    const OpRef<Rect> held = doc.add(lower, Rect{.width = 30_cm, .height = 15_cm});
    const PanelId upper = doc.add(Panel{.name = "upper"});
    const OpRef<Rect> free = doc.add(upper, Rect{.width = 30_cm, .height = 15_cm});
    Seam seam = Seam::between({lower, held.top()}, {upper, free.bottom()});
    seam.fold = 90.0;
    doc.add(seam);
    doc.arrange(lower, Arrangement{.placed = true, .at = {0, 992.5, 0}});
    doc.arrange(upper, Arrangement{.placed = true, .at = {0, 1007.5, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, Body{}, 1.0);
    const Placement before = cloth.positions();
    cloth.step(Body{});
    // How fast it turns as a whole, about its middle: the turn of all its particles together, each counted
    // alike (their masses differ a little, so a little turn is left even in cloth that does not turn).
    Vec3 middle{};
    std::size_t count = 0;
    for (const auto& panel : cloth.positions()) {
        for (const Vec3& p : panel) {
            middle = middle + p, ++count;
        }
    }
    middle = middle * (1.0 / static_cast<double>(count));
    Vec3 turning{};
    double spread = 0.0;
    for (std::size_t p = 0; p < cloth.positions().size(); ++p) {
        for (std::size_t i = 0; i < cloth.positions()[p].size(); ++i) {
            const Vec3 from = cloth.positions()[p][i] - middle;
            const Vec3 speed = (cloth.positions()[p][i] - before[p][i]) * 60.0;
            turning = turning + cross(from, speed);
            spread += dot(from, from);
        }
    }
    const double degreesASecond = length(turning) / spread * 180.0 / std::numbers::pi;
    std::printf("      a folded seam falling freely: the cloth turns %.2f degrees a second\n", degreesASecond);
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((degreesASecond < 3.0), "the cloth folds at its seam but does not turn as a whole");
}

TEST_CASE(
    "a seam sewn start to start, whose two fronts face opposite ways, folds towards the front of its first side for a positive angle and towards its back for a negative one") {
    for (const double angle : {90.0, -90.0}) {
        // The free panel stands above the held one with its back towards the viewer: sewn start to start the seam lies straight.
        Document doc;
        const PanelId lower = doc.add(Panel{.name = "held"});
        const OpRef<Rect> held = doc.add(lower, Rect{.width = 30_cm, .height = 15_cm});
        const PanelId upper = doc.add(Panel{.name = "free"});
        const OpRef<Rect> free = doc.add(upper, Rect{.width = 30_cm, .height = 15_cm});
        doc.add(Seam{.a = {SeamStretch::whole({lower, held.top()})}, .b = {SeamStretch::whole({upper, free.bottom()})}, .fold = angle});
        doc.arrange(lower, Arrangement{.placed = true, .at = {0, 92.5, 0}});
        doc.arrange(upper, Arrangement{.placed = true, .at = {0, 107.5, 0}, .turn = 180});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        REQUIRE(!mesh.stitches.empty());
        EXPECT((std::ranges::all_of(mesh.stitches, [&](const Stitch& stitch) { return stitch.reversed && stitch.fold == angle; })),
               "each stitch of the seam is sewn start to start and has its fold");
        Cloth cloth(mesh, arranged(doc, mesh), Behaviour{.bend = 1e-6});  // stiff, as card is: the free panel does not sag
        for (uint32_t i = 0; i < mesh.panels[0].points.size(); ++i) {
            cloth.pin(0, i);
        }
        run(cloth, Body{}, 3.0);
        const Placement start = arranged(doc, mesh);
        const std::array<uint32_t, 3>& t = mesh.panels[0].triangles[0];
        const Vec3 facing = normalized(cross(start[0][t[1]] - start[0][t[0]], start[0][t[2]] - start[0][t[0]]));
        double front = 0.0;
        std::size_t count = 0;
        for (uint32_t i = 0; i < mesh.panels[1].points.size(); ++i) {
            if (mesh.panels[1].points[i].y > 6.0) {
                front += dot(cloth.positions()[1][i], facing), ++count;
            }
        }
        front /= static_cast<double>(count);
        const double depth = dot(cloth.positions()[0][0], facing);
        std::printf("      seam sewn start to start, folded %.0f degrees: the free panel stands %.1f cm in front of the held one\n", angle,
                    front - depth);
        EXPECT((cloth.sound() && !cloth.sewing()), "the seam is shut and every position is still a number");
        EXPECT((angle > 0.0 ? front - depth > 5.0 : front - depth < -5.0),
               "the free panel turns towards the front of the first side for a positive angle, and towards its back for a negative one");
    }
}

// #304
TEST_CASE("a crease turns the cloth towards the front of its panel for a positive angle and towards its back for a negative one") {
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
        for (uint32_t i = 0; i < flat.points.size(); ++i) {
            if (flat.points[i].y <= line + 1e-6) {
                cloth.pin(0, i);
            }
        }
        run(cloth, Body{}, 3.0);
        // Which way the panel's front faces, from a triangle of the held half as it was arranged: the free
        // half may be arranged folded already.
        const Placement start = arranged(doc, mesh);
        const auto held = std::ranges::find_if(flat.triangles, [&](const std::array<uint32_t, 3>& corners) {
            return std::ranges::all_of(corners, [&](uint32_t corner) { return flat.points[corner].y <= line + 1e-6; });
        });
        REQUIRE(held != flat.triangles.end());
        const std::array<uint32_t, 3>& t = *held;
        const Vec3 facing = normalized(cross(start[0][t[1]] - start[0][t[0]], start[0][t[2]] - start[0][t[0]]));
        double front = 0.0;
        double depth = 0.0;
        std::size_t count = 0;
        for (uint32_t i = 0; i < flat.points.size(); ++i) {
            if (flat.points[i].y > line + 6.0) {
                front += dot(cloth.positions()[0][i], facing), ++count;
            }
        }
        front /= static_cast<double>(count);
        depth = dot(cloth.positions()[0][0], facing);
        std::printf("      crease %.0f degrees: the free half stands %.1f cm in front of the held half\n", angle, front - depth);
        EXPECT((cloth.sound()), "every position is still a number");
        EXPECT((angle > 0.0 ? front - depth > 5.0 : front - depth < -5.0),
               "the free half turns towards the front for a positive angle, and towards the back for a negative one");
    }
}

// #304
TEST_CASE("a panel with knife pleats pressed by creases hangs with its pleats folded from the top to the bottom") {
    // 24 cm wide, two pleats each 3 cm deep: a fold at 6 and one at 9, one at 15 and one at 18, so 12 cm show when
    // they are pressed flat. Folded 140 degrees they stand open a little: pressed flat, cloth lies on cloth and does
    // not come to rest (docs/known-limits.md).
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const auto fold = [&](double at, double angle) {
        const OpRef<LineBetween> line = doc.add(
            panel,
            LineBetween{.from = rect.bottomLeft(), .fromOffset = {Expr(at), 0_cm}, .to = rect.topLeft(), .toOffset = {Expr(at), 0_cm}});
        doc.add(panel, Crease{.line = line.line(), .angle = angle});
    };
    fold(6.0, -140.0);
    fold(9.0, 140.0);
    fold(15.0, 140.0);
    fold(18.0, -140.0);
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    const PanelMesh& flat = mesh.panels[0];
    REQUIRE(flat.problem.empty());
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t point : flat.along(rect.top())->points) {
        cloth.pin(0, point);
    }
    run(cloth, Body{}, 4.0);
    const Placement& at = cloth.positions();
    double left = 1e9;
    double right = -1e9;
    double topLeft = 1e9;
    double topRight = -1e9;
    for (uint32_t i = 0; i < flat.points.size(); ++i) {
        if (flat.points[i].y < 1e-9) {
            left = std::min(left, at[0][i].x), right = std::max(right, at[0][i].x);
        }
        if (flat.points[i].y > 20.0 - 1e-9) {
            topLeft = std::min(topLeft, at[0][i].x), topRight = std::max(topRight, at[0][i].x);
        }
    }
    std::printf("      creased pleats: the top %.1f cm wide, the bottom %.1f cm wide, fastest %.2f cm/s, stretch %.1f%%\n",
                topRight - topLeft, right - left, cloth.fastest(), 100 * worstStretch(mesh, at));
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((topRight - topLeft > 12.0 && topRight - topLeft < 15.0),
           "the top is a little wider than the 12 cm that pleats pressed flat would leave of its 24");
    EXPECT((std::abs(right - left - (topRight - topLeft)) < 1.0), "and the pleats stay folded down to the bottom, which is as wide");
    EXPECT((cloth.fastest() < 2.0), "and the cloth comes to rest");
}

namespace {

// The panel of the test above, each fold two particle distances wide, its creases pressed by `angle` degrees and its pleats
// `further` apart than those, as cm at particles 1.5 cm apart. It hangs from its upper edge, folded or still flat.
struct NarrowPleats {
    ClothMesh mesh;
    Cloth cloth;

    static NarrowPleats of(double distance,
                           double angle,
                           double further = 0.0,
                           bool fromFlat = false,
                           int shaken = 0) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const double scale = distance / 1.5;
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = Expr((24.0 + further) * scale), .height = 20_cm});
        const auto fold = [&](double at, double turned) {
            const OpRef<LineBetween> line = doc.add(
                panel,
                LineBetween{.from = rect.bottomLeft(), .fromOffset = {Expr(at), 0_cm}, .to = rect.topLeft(), .toOffset = {Expr(at), 0_cm}});
            doc.add(panel, Crease{.line = line.line(), .angle = turned});
        };
        fold(6.0 * scale, -angle);
        fold(9.0 * scale, angle);
        fold((15.0 + further) * scale, angle);
        fold((18.0 + further) * scale, -angle);
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Placement start = arranged(doc, mesh);
        if (fromFlat) {
            for (std::size_t i = 0; i < start[0].size(); ++i) {
                start[0][i] = {mesh.panels[0].points[i].x, 100.0 + mesh.panels[0].points[i].y, 0.0};
            }
        }
        // Each particle up to 0.03 mm from its place, another way for each number: what is right at one start is right at all.
        for (std::size_t i = 0; shaken > 0 && i < start[0].size(); ++i) {
            const auto by = [&](int axis) { return 0.003 * std::sin(static_cast<double>(1 + axis + 3 * i) * (12.9898 + shaken)); };
            start[0][i] = start[0][i] + Vec3{by(0), by(1), by(2)};
        }
        Cloth cloth(mesh, start);
        for (const uint32_t point : mesh.panels[0].along(rect.top())->points) {
            cloth.pin(0, point);
        }
        return {std::move(mesh), std::move(cloth)};
    }
};

}  // namespace

TEST_CASE("knife pleats pressed by creases stay at rest at any particle distance: they do not twitch") {
    // At 2, 1.5 and 1 cm (30, 40 and 60 sub-steps a step). Particles beside a crease, and the edges of two folds that meet,
    // were kept a particle distance apart as well as by the creases; the two pushed the cloth to and fro and it went at 3.5
    // to 7 cm/s for good.
    for (const double distance : {2.0, 1.5, 1.0}) {
        auto [mesh, cloth] = NarrowPleats::of(distance, 140.0);
        run(cloth, Body{}, 4.0);
        double fastest = 0.0;
        while (cloth.time() < 6.0) {
            cloth.step(Body{});
            fastest = std::max(fastest, cloth.fastest());
        }
        std::printf("      creased pleats at %.1f cm, %d sub-steps, from 4 to 6 s: fastest %.2f cm/s, %zu triangles through each other\n",
                    distance, cloth.substeps(), fastest, crossings(mesh, cloth.positions()));
        EXPECT((fastest < 1.0), "from 4 to 6 s no particle goes faster than 1 cm/s");
        EXPECT((crossings(mesh, cloth.positions()) == 0), "and no cloth goes through cloth");
    }
}

TEST_CASE("knife pleats come to rest however they start: a crease beside pinned cloth throws no point to and fro",
          "[slow]") {
    // The pins hold the crease's top at another angle than the crease asks for, and one free point hardly turns it.
    int trembling = 0;
    constexpr int starts = 12;
    for (int start = 1; start <= starts; ++start) {
        auto [mesh, cloth] = NarrowPleats::of(1.0, 140.0, 0.0, false, start);
        run(cloth, Body{}, 2.5);
        double fastest = 0.0;
        for (int step = 0; step < 20; ++step) {
            cloth.step(Body{}), fastest = std::max(fastest, cloth.fastest());
        }
        std::printf("      start %d: fastest %.2f cm/s\n", start, fastest);
        trembling += fastest > 1.0 ? 1 : 0;
    }
    EXPECT(trembling == 0, "after 2.5 s all of them hang still");
}

TEST_CASE("pleats pressed flat hang without going through themselves, however far apart they are",
          "[slow]") {
    // Where a layer hung from its pins touched the pinned edge of the next, one corner beside them was thrown up to 24 cm in
    // one correction: the cloth went through itself in hundreds of places, and in one case of three broke down altogether.
    for (const double distance : {2.0, 1.5}) {
        for (const double further : {1.5, 2.5, 4.0}) {
            auto [mesh, cloth] = NarrowPleats::of(distance, 180.0, further);
            std::size_t most = 0;
            double fastest = 0.0;
            while (cloth.time() < 3.0) {
                cloth.step(Body{});
                most = std::max(most, crossings(mesh, cloth.positions()));
                fastest = std::max(fastest, cloth.fastest());
            }
            std::printf(
                "      pleats pressed flat at %.1f cm, %.1f cm further apart: at most %zu triangles through each other, fastest %.0f cm/s\n",
                distance, further, most, fastest);
            EXPECT(cloth.sound(), "the cloth is somewhere: it did not break down");
            EXPECT((most == 0), "no cloth goes through cloth at any time");
        }
    }
}

TEST_CASE("pleats that fold from flat never go through themselves beside their creases") {
    // The two layers beside a crease were taken for neighbours in the mesh, and nothing kept them from each other.
    auto [mesh, cloth] = NarrowPleats::of(2.0, 180.0, 0.0, true);
    std::size_t most = 0;
    while (cloth.time() < 6.0) {
        cloth.step(Body{});
        most = std::max(most, crossings(mesh, cloth.positions()));
    }
    std::printf("      pleats folded from flat: at most %zu triangles through each other\n", most);
    EXPECT(cloth.sound(), "the cloth is somewhere: it did not break down");
    EXPECT((most == 0), "no cloth goes through cloth at any time");
}

TEST_CASE("a fold pressed shut that ends inside its panel keeps its two halves out of each other") {
    // Two narrow pleats, pressed from the upper edge down to 12 cm above the lower one.
    int through = 0;
    for (const double angle : {174.0, 180.0}) {
        for (const auto& [particles, thickness, weight] :
             {std::tuple{1.625, 0.05, 120.0}, {1.7, 0.1, 220.0}, {1.775, 0.1, 220.0}, {1.925, 0.05, 120.0}}) {
            Document doc;
            const FabricId fabric = doc.add(Fabric{.name = "cloth", .thickness = thickness, .weight = weight});
            const PanelId panel = doc.add(Panel{.name = "strip", .fabric = fabric});
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
            for (const auto& [at, turn] : {std::pair{6.0, -angle}, {9.5, angle}, {14.5, angle}, {18.0, -angle}}) {
                const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = rect.bottomLeft(),
                                                                           .fromOffset = {Expr(at), 12_cm},
                                                                           .to = rect.topLeft(),
                                                                           .toOffset = {Expr(at), 0_cm}});
                doc.add(panel, Crease{.line = line.line(), .angle = turn});
            }
            doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
            const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
            Cloth cloth(mesh, arranged(doc, mesh));
            const std::vector<Vec2>& flat = mesh.panels[0].points;
            const double top = std::ranges::max(flat, {}, &Vec2::y).y;
            for (uint32_t i = 0; i < flat.size(); ++i) {
                if (flat[i].y > top - 0.01) {
                    cloth.pin(0, i);
                }
            }
            Body nothing;
            nothing.floor = noGround;
            run(cloth, nothing, 4.0);
            REQUIRE(cloth.sound());
            through += crossings(mesh, cloth.positions()) > 0 ? 1 : 0;
        }
    }
    std::printf("      folds pressed shut that end inside their panel: %d of 8 strips go through themselves\n", through);
    EXPECT(through == 0, "no half of a fold goes through the other");
}

TEST_CASE("pleats pressed shut, or nearly, hang from a band without going through themselves at their folds") {
    // Four knife pleats 3 cm deep in thin wool, 42 cm long and sewn to a band held still. Shut, the two sides of a fold lie on
    // each other from the fold on, and the cloth beside it is as near as cloth may come.
    for (const auto& [angle, distance] : {std::pair{180.0, 2.15},
                                          {180.0, 2.25},
                                          {180.0, 2.35},
                                          {180.0, 2.45},
                                          {176.0, 1.75},
                                          {176.0, 1.95},
                                          {176.0, 2.15},
                                          {176.0, 2.25}}) {
        Document doc;
        const FabricId wool = doc.add(Fabric{.name = "wool",
                                             .thickness = 0.06,
                                             .weight = 210.0,
                                             .stiffnessWarp = 10.6,
                                             .stiffnessWeft = 7.6,
                                             .stretchWarp = 2.0,
                                             .stretchWeft = 3.0,
                                             .stretchBias = 4.0,
                                             .damping = 20.0});
        const PanelId band = doc.add(Panel{.name = "band", .fabric = wool});
        const PanelId strip = doc.add(Panel{.name = "strip", .fabric = wool});
        const OpRef<Rect> held = doc.add(band, Rect{.width = 12_cm, .height = 4_cm});
        const OpRef<Rect> rect = doc.add(strip, Rect{.width = 12_cm, .height = 42_cm});
        doc.add(strip, Pleats{.edge = rect.top(),
                              .count = 4,
                              .depth = 3_cm,
                              .hipDown = 14_cm,
                              .hipWidth = 18.3_cm,
                              .stitchedDown = 14_cm,
                              .angle = Expr(angle) * 1_deg});
        doc.add(Seam::between({band, held.bottom()}, {strip, rect.top()}));
        doc.arrange(band, Arrangement{.placed = true, .at = {0, 100, 0}});
        doc.arrange(strip, Arrangement{.placed = true, .at = {0, 76, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Cloth cloth(mesh, arranged(doc, mesh));
        for (uint32_t point = 0; point < mesh.panels[0].points.size(); ++point) {
            cloth.pin(0, point);
        }
        run(cloth, Body{}, 2.0);
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      pleats pressed to %.0f degrees at %.2f cm: %zu triangles through each other, fastest %.1f cm/s\n", angle,
                    distance, through, cloth.fastest());
        EXPECT(cloth.sound(), "every position is still a number");
        EXPECT((through == 0), "no cloth goes through cloth");
    }
}

//----------------------------------------------------------------------------
// The cloth falling, hanging and resting.

TEST_CASE(
    "a band sewn across a seam that folds almost right back comes to rest, whatever the particles' distance: layers through each other by a hair are not thrown apart",
    "[slow]") {
    // The fold throws both panels to one side as it shuts, and they swing on together like a pendulum. Only the air stops
    // that, by a fifth to a quarter with each swing: at the coarser distances they still go at 2 to 3 cm a second after 4
    // seconds. So it is asked after 8. A tremble does not die away.
    double worst = 0.0;
    for (const double particles : {1.8, 1.85, 1.9, 2.0, 2.2}) {
        Document doc;
        const PanelId band = doc.add(Panel{.name = "band"});
        const PanelId left = doc.add(Panel{.name = "left"});
        const PanelId right = doc.add(Panel{.name = "right"});
        const OpRef<Rect> strip = doc.add(band, Rect{.width = 24_cm, .height = 5_cm});
        const OpRef<Rect> one = doc.add(left, Rect{.width = 12_cm, .height = 12_cm});
        const OpRef<Rect> other = doc.add(right, Rect{.width = 12_cm, .height = 12_cm});
        doc.arrange(band, Arrangement{.placed = true, .at = {0, 102.5, 0}});
        doc.arrange(left, Arrangement{.placed = true, .at = {-7.5, 92.5, 0}});
        doc.arrange(right, Arrangement{.placed = true, .at = {7.5, 92.5, 0}});
        Seam under = Seam::between({left, one.right()}, {right, other.left()});
        under.fold = 170.0;
        doc.add(under);
        doc.add(
            Seam{.a = {{band, {strip.bottom(), 0.0}, {strip.bottom(), 0.5}, true}}, .b = {SeamStretch::whole({left, one.top()}, false)}});
        doc.add(Seam{.a = {{band, {strip.bottom(), 0.5}, {strip.bottom(), 1.0}, true}},
                     .b = {SeamStretch::whole({right, other.top()}, false)}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Cloth cloth(mesh, arranged(doc, mesh));
        for (uint32_t i = 0; i < mesh.panels[0].points.size(); ++i) {
            if (cloth.positions()[0][i].y > 105.0 - 0.01) {
                cloth.pin(0, i);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 7.5);
        double fastest = 0.0;
        for (int i = 0; i < 30; ++i) {
            cloth.step(nothing), fastest = std::max(fastest, cloth.fastest());
        }
        std::printf("      %.1f cm particles: at most %.2f cm/s from 7.5 to 8 s\n", particles, fastest);
        worst = std::max(worst, fastest);
    }
    EXPECT(worst < 2.0, "it hangs still");
}

TEST_CASE("a dropped cloth comes to rest on the floor") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 40_cm, .height = 40_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 80});  // nearly lying down, 30 cm up
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body nobody;
    run(cloth, nobody, 0.1);
    EXPECT((cloth.fastest() > 50.0), "it is falling after a tenth of a second");
    run(cloth, nobody, 3.0);
    double lowest = 1e9;
    double highest = -1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        lowest = std::min(lowest, p.y);
        highest = std::max(highest, p.y);
    }
    std::printf("      on the floor: y %.2f..%.2f, fastest %.2f cm/s, stretch %.1f%%\n", lowest, highest, cloth.fastest(),
                100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound()), "every position is still a number");
    EXPECT((lowest > 0.25 && highest < 3.0), "it lies on the floor, not through it");
    EXPECT((cloth.fastest() < 2.0), "and has come to rest");
    EXPECT((worstStretch(mesh, cloth.positions()) < 0.03), "without stretching");
    EXPECT((std::abs(cloth.time() - 3.1) < 1e-6), "time has moved on 3.1 seconds");
}

TEST_CASE("cloth rests on a body") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 50_cm, .height = 50_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 0}, .tilt = 90});  // lying flat, above the ball
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Body ball = bodyFrom(tests::limb({0, 50, 0}, {0, 50, 0}, 15, 15, 48));
    Cloth cloth(mesh, arranged(doc, mesh));
    double deepest = 1e9;
    for (int i = 0; i < 240; ++i) {
        cloth.step(ball);
        for (const Vec3& p : cloth.positions()[0]) {
            deepest = std::min(deepest, distanceTo(ball, p));
        }
    }
    double highest = -1e9;
    double lowest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        highest = std::max(highest, p.y);
        lowest = std::min(lowest, p.y);
    }
    std::printf("      on a ball: y %.1f..%.1f, never closer than %.2f cm, fastest %.2f cm/s\n", lowest, highest, deepest, cloth.fastest());
    EXPECT((cloth.sound() && deepest > 0.2), "no particle ever goes inside the ball");
    EXPECT((highest > 64.5 && highest < 66.5), "its middle rests on top of the ball");
    EXPECT((lowest < 55.0 && lowest > 30.0), "its sides hang down around it");
}

TEST_CASE("a narrow round of the body does not show through cloth between its particles") {
    for (const double radius : {1.0, 1.5}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "cloth"});
        doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 101, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        // A post with a round tip, between the particles as they are laid.
        const Vec3 tip{0.37, 100.0 - radius, 0.21};
        const BodySurface post = tests::limb(tip - Vec3{0, 40, 0}, tip, 6.0, radius, 24);
        const Body body = bodyFrom(post);
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, body, 4.0);
        EXPECT(skinThrough(mesh, cloth.positions(), post) == 0, "the tip stays under the cloth");
        EXPECT((cloth.sound() && cloth.fastest() < 5.0), "which comes to rest on it");
    }
}

TEST_CASE(
    "a narrow round of the body never shows through sewn cloth once its seam is drawn in, and nothing moves the cloth at rest later") {
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const PanelId right = doc.add(Panel{.name = "right"});
    const OpRef<Rect> a = doc.add(left, Rect{.width = 14_cm, .height = 24_cm});
    const OpRef<Rect> b = doc.add(right, Rect{.width = 14_cm, .height = 24_cm});
    doc.add(Seam::between({left, a.right()}, {right, b.left()}));
    doc.arrange(left, Arrangement{.placed = true, .at = {-9, 103, 0}, .tilt = 90});
    doc.arrange(right, Arrangement{.placed = true, .at = {9, 103, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const BodySurface post = tests::limb({3, 60, 0}, {3, 100, 0}, 1.5, 1.5, 24);
    const Body body = bodyFrom(post);
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, body, 0.8);
    REQUIRE(!cloth.sewing());
    std::size_t shows = 0;
    for (int step = 0; step < 150; ++step) {
        cloth.step(body);
        shows = std::max(shows, skinThrough(mesh, cloth.positions(), post));
    }
    EXPECT(shows == 0, "the tip is under the cloth from then on");
    EXPECT(cloth.fastest() < 5.0, "which comes to rest on it");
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
    for (const Vec3& p : cloth.positions()[0]) {
        lowest = std::min(lowest, p.y);
    }
    return lowest;
}

// The most any side of a triangle differs from its flat length, as a part of it.
double outOfShape(const ClothMesh& mesh,
                  const Placement& now) {
    double most = 0.0;
    for (const auto& t : mesh.panels[0].triangles) {
        for (int i = 0; i < 3; ++i) {
            const Vec2 side = mesh.panels[0].points[t[(i + 1) % 3]] - mesh.panels[0].points[t[i]];
            most = std::max(most, std::abs(length(now[0][t[(i + 1) % 3]] - now[0][t[i]]) / std::hypot(side.x, side.y) - 1.0));
        }
    }
    return most;
}

constexpr double freeFall = 981.0 / 60.0 + 0.1;  // cm per second: what one step of falling gives, and no more

}  // namespace

TEST_CASE("a thin rod does not show through cloth that falls on it from far above") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 24_cm, .height = 16_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0.3, 120, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    for (const double radius : {0.5, 1.5}) {
        const BodySurface rod = tests::limb({0, 100, -15}, {0, 100, 15}, radius, radius, 32);
        const Body body = bodyFrom(rod);
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, body, 3.0);
        EXPECT(skinThrough(mesh, cloth.positions(), rod) == 0, "the rod stays under the cloth");
        EXPECT(std::ranges::max(cloth.positions()[0], {}, &Vec3::y).y > 100.0, "which hangs over it");
    }
}

TEST_CASE("cloth that starts with an arm right through it, near its edge, comes off the arm") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    int caught = 0;
    for (const double radius : {3.0, 4.0}) {
        for (const double strap : {1.0, 2.0}) {
            for (const double particles : {1.6, 2.0, 2.4}) {
                const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
                Cloth cloth(mesh, arranged(doc, mesh));
                for (const uint32_t point : mesh.panels[0].along(rect.top())->points) {
                    cloth.pin(0, point);
                }
                const double middle = 12.0 - strap - radius;  // so that the arm's far side is `strap` from the edge
                const Body arm = bodyFrom(tests::limb({middle, 100, -20}, {middle, 100, 20}, radius, radius, 48));
                run(cloth, arm, 3.0);
                std::size_t beyond = 0;
                for (const Vec3& at : cloth.positions()[0]) {
                    if (at.x > middle && std::abs(at.y - 100.0) < radius) {
                        ++beyond;
                    }
                }
                std::printf("      an arm of %.0f cm, %.0f cm from the edge, particles %.1f cm: stretch %.0f %%, %zu on the far side\n",
                            2.0 * radius, strap, particles, 100.0 * worstStretch(mesh, cloth.positions()), beyond);
                if (beyond > 0 || worstStretch(mesh, cloth.positions()) > 0.15) {
                    ++caught;
                }
            }
        }
    }
    // Which of them stay is chance: of 108 such sheets 6 did, so of 12 hardly ever more than 2.
    EXPECT(caught <= 2, "nearly all of the 12 are off the arm, and as long as they were cut");
}

TEST_CASE("cloth pulled long through an arm goes back as far as its lengths draw it, not a little at a time") {
    // Each of these stayed on the far side, two to four times as long as it was cut.
    struct Sheet {
        double radius, strap, particles;
    };
    int caught = 0;
    for (const auto& [radius, strap, particles] :
         {Sheet{3.0, 1.0, 2.25}, Sheet{3.0, 1.0, 2.4}, Sheet{3.0, 1.5, 1.9}, Sheet{3.0, 1.5, 2.35}, Sheet{3.0, 2.0, 2.35},
          Sheet{3.0, 2.0, 2.45}, Sheet{4.0, 1.5, 2.35}, Sheet{4.0, 2.0, 1.6}}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "cloth"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 30_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Cloth cloth(mesh, arranged(doc, mesh));
        for (const uint32_t point : mesh.panels[0].along(rect.top())->points) {
            cloth.pin(0, point);
        }
        const double middle = 12.0 - strap - radius;
        run(cloth, bodyFrom(tests::limb({middle, 100, -20}, {middle, 100, 20}, radius, radius, 48)), 2.0);
        const double stretch = worstStretch(mesh, cloth.positions());
        std::printf("      an arm of %.0f cm, %.1f cm from the edge, particles %.2f cm: stretch %.0f %%\n", 2.0 * radius, strap, particles,
                    100.0 * stretch);
        caught += stretch > 0.15 ? 1 : 0;
    }
    EXPECT(caught <= 1, "nearly all of the 8 are off the arm");
}

TEST_CASE(
    "cloth that starts with a thin arm through it comes off it too, whatever the arm's width, its distance from the edge and the particles' distance",
    "[slow]") {
    // What was led through the arm went no further than what led it: in a thin arm that is inside still. It stayed there, and
    // came out on one side while the cloth next to it came out on the other. Not round sizes, and many: a few pass by chance.
    int caught = 0;
    int trials = 0;
    for (const double radius : {2.04, 2.37, 2.71}) {
        for (const double strap : {1.93, 2.56, 3.27, 3.81}) {
            for (const double distance : {1.53, 1.94, 2.33}) {
                Document doc;
                const PanelId panel = doc.add(Panel{.name = "cloth"});
                const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 30_cm});
                doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
                const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
                Cloth cloth(mesh, arranged(doc, mesh));
                for (const uint32_t i : mesh.panels[0].along(rect.top())->points) {
                    cloth.pin(0, i);
                }
                const double middle = 12.0 - strap - radius;
                run(cloth, bodyFrom(tests::limb({middle - 1.0, 101, -20}, {middle + 1.0, 101, 20}, radius, radius, 48)), 4.0);
                caught += worstStretch(mesh, cloth.positions()) > 0.6 ? 1 : 0;
                ++trials;
            }
        }
    }
    std::printf("      a sheet with a thin arm through it stays caught at %d of %d\n", caught, trials);
    EXPECT(caught <= 2, "it hangs beside the arm");
}

TEST_CASE(
    "a front and a back laid too far to one side of a leaning post are sewn shut all the same: the seam with the post between its two edges comes past it",
    "[slow]") {
    // The two edges meet above on one side of the post and below on the other. In the middle they pull straight at each other
    // through it, and each was put back where it was before it had come past the post's middle: the seam hung open for good.
    int open = 0;
    int trials = 0;
    for (const double radius : {4.0, 6.0}) {
        for (const double ease : {0.9, 1.15, 1.4}) {
            for (const double over : {2.5, 4.0}) {
                for (const double distance : {1.6, 2.1}) {
                    Document doc;
                    const PanelId front = doc.add(Panel{.name = "front"});
                    const PanelId back = doc.add(Panel{.name = "back"});
                    const double width = std::numbers::pi * radius * ease;
                    const OpRef<Rect> one = doc.add(front, Rect{.width = width, .height = 24_cm});
                    const OpRef<Rect> other = doc.add(back, Rect{.width = width, .height = 24_cm});
                    doc.add(Seam::between({front, one.left()}, {back, other.right()}));
                    doc.add(Seam::between({front, one.right()}, {back, other.left()}));
                    const double middle = over - radius + width / 2.0;
                    doc.arrange(front, Arrangement{.placed = true, .at = {middle, 95, radius + 1.5}});
                    doc.arrange(back, Arrangement{.placed = true, .at = {middle, 95, -radius - 1.5}, .turn = 180});
                    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
                    Cloth cloth(mesh, arranged(doc, mesh));
                    run(cloth, bodyFrom(tests::limb({-5, 60, 0}, {5, 130, 0}, radius, radius, 48)), 2.0);
                    REQUIRE(cloth.sound());
                    open += cloth.sewing() || worstStretch(mesh, cloth.positions()) > 0.6 ? 1 : 0;
                    ++trials;
                }
            }
        }
    }
    std::printf("      a front and a back round a leaning post: open or pulled long at %d of %d\n", open, trials);
    EXPECT(open <= 1, "the seams shut and the cloth keeps its length");
}

TEST_CASE(
    "sheets arranged in one place start a layer apart, and fall in a heap without going through each other; sheets side by side stay where they are") {
    // Upright and in one plane they lay in each other, which no crossing shows, and went through each other as they fell.
    for (const double distance : {1.5, 1.9, 2.0, 2.3}) {
        Document doc;
        for (int sheet = 0; sheet < 3; ++sheet) {
            const PanelId panel = doc.add(Panel{.name = "sheet"});
            doc.add(panel, Rect{.width = sheet == 0 ? 20_cm : 18_cm, .height = 30_cm});
            doc.arrange(panel, Arrangement{.placed = true, .at = {0, 15, 40}});
        }
        const PanelId beside = doc.add(Panel{.name = "beside"});
        doc.add(beside, Rect{.width = 20_cm, .height = 30_cm});
        doc.arrange(beside, Arrangement{.placed = true, .at = {20, 15, 40}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        const Placement start = arranged(doc, mesh);
        Cloth cloth(mesh, start);
        const double layer = mesh.panels[0].layerGap;
        for (std::size_t p = 0; p < 4; ++p) {
            const double further = p < 3 ? static_cast<double>(p) * layer : 0.0;
            double most = 0.0;
            for (std::size_t i = 0; i < start[p].size(); ++i) {
                most = std::max(most, length(cloth.positions()[p][i] - start[p][i] - Vec3{0, 0, further}));
            }
            INFO("panel " << p << " at " << distance << " cm: " << most << " cm from where it should start");
            EXPECT(most < 1e-9, "each lies a layer further out than the one before, and the one beside them has not moved");
        }
        run(cloth, Body{}, 3.0);
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      three sheets arranged in one place, %.1f cm between particles: %zu crossings after they fell\n", distance,
                    through);
        REQUIRE(cloth.sound());
        EXPECT(through == 0, "none went through another");
    }
}

TEST_CASE("a corner of a hung sheet that is through the sheet behind it comes back out, in fine cloth too") {
    // Moved less as soon as one time left no fewer crossings, it crept, and was still through the other after four seconds.
    for (const double distance : {1.0, 1.05, 1.12, 1.16}) {
        Document doc;
        const PanelId behind = doc.add(Panel{.name = "behind"});
        const PanelId front = doc.add(Panel{.name = "front"});
        const OpRef<Rect> its = doc.add(behind, Rect{.width = 24_cm, .height = 24_cm});
        const OpRef<Rect> ours = doc.add(front, Rect{.width = 24_cm, .height = 24_cm});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Placement start(2);
        for (const Vec2 at : mesh.panels[0].points) {
            start[0].push_back({at.x - 12.0, at.y + 88.0, 0.0});
        }
        // The front one is bent back along a line across its lower corner. No particle lies right in front of another.
        for (const Vec2 at : mesh.panels[1].points) {
            const Vec3 flat{at.x - 11.63, at.y + 88.23, 0.8};
            const Vec3 out = normalized(Vec3{1, -1, 0});
            const double past = std::max(0.0, dot(flat - Vec3{12, 98, 0.8}, out));
            start[1].push_back(flat + out * (past * (std::cos(0.7) - 1.0)) - Vec3{0, 0, past * std::sin(0.7)});
        }
        REQUIRE(crossings(mesh, start) > 30);
        Cloth cloth(mesh, start);
        for (const uint32_t point : mesh.panels[0].along(its.top())->points) {
            cloth.pin(0, point);
        }
        for (const uint32_t point : mesh.panels[1].along(ours.top())->points) {
            cloth.pin(1, point);
        }
        run(cloth, Body{}, 1.0);
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      a corner through a sheet, %.2f cm between particles: %zu crossings after a second\n", distance, through);
        REQUIRE(cloth.sound());
        EXPECT(through == 0, "the corner is out");
    }
}

TEST_CASE("a rolled up sheet with an arm through its wall does not go through its own turns while it comes off the arm",
          "[slow]") {
    // One and a half turns, a centimetre apart. The arm fills the lower half of the roll and goes through its wall along it.
    const Body arm = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, 5, 5, 48));
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 30_cm, .height = 50_cm});
    int tangled = 0;
    constexpr int trials = 12;
    for (int trial = 0; trial < trials; ++trial) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.4 + trial / 11.0});
        double left = mesh.panels[0].points[0].x;
        double low = mesh.panels[0].points[0].y;
        for (const Vec2& point : mesh.panels[0].points) {
            left = std::min(left, point.x), low = std::min(low, point.y);
        }
        Placement start(1);
        for (const Vec2& point : mesh.panels[0].points) {
            const double up = point.y - low;
            const double turned = up / 5.0;
            const double round = 4.0 + 0.03 * up;
            start[0].push_back({point.x - left - 15.0, 105.0 + 0.1 * (trial - 6) + round * std::cos(turned),
                                0.2 * (trial % 5) + round * std::sin(turned)});
        }
        Cloth cloth(mesh, start);
        run(cloth, arm, 3.0);
        REQUIRE(cloth.sound());
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      %.2f cm between particles: through itself at %zu places\n", 1.4 + trial / 11.0, through);
        tangled += through > 20 ? 1 : 0;
    }
    EXPECT(tangled <= 1, "nearly none of the 12 is crumpled through itself");
}

TEST_CASE("cloth that starts with an arm through it falls the same each time, to the last digit") {
    // Large enough to be shared out over the cores, each as they happen to run. With so many tries of three sheets, one
    // that looks at what another core just moves ends in several ways; on a computer with one or two cores it cannot.
    struct Hole {
        double width, radius, strap, higher;
    };
    for (const Hole& hole : {Hole{40, 4, 2, 10}, Hole{60, 4, 1, 0}, Hole{40, 4, 2, -10}}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "cloth"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = hole.width, .height = 60_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.7});
        const double middle = hole.width / 2.0 - hole.strap - hole.radius;  // so that the arm's far side is `strap` from the edge
        const Body arm =
            bodyFrom(tests::limb({middle, 100 + hole.higher, -20}, {middle, 100 + hole.higher, 20}, hole.radius, hole.radius, 48));
        std::vector<Placement> ends;
        for (int time = 0; time < 6; ++time) {
            Cloth cloth(mesh, arranged(doc, mesh));
            for (const uint32_t point : mesh.panels[0].along(rect.top())->points) {
                cloth.pin(0, point);
            }
            run(cloth, arm, 0.6);
            const bool known = std::ranges::any_of(ends, [&](const Placement& end) {
                return std::ranges::equal(end[0], cloth.positions()[0],
                                          [](const Vec3& a, const Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; });
            });
            if (!known) {
                ends.push_back(cloth.positions());
            }
        }
        INFO("a sheet " << hole.width << " cm wide ended in " << ends.size() << " ways");
        EXPECT(ends.size() == 1, "the same place for every particle, six times over");
    }
}

TEST_CASE("cloth hangs still between two parts of the body, however narrow the gap it fits in") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    for (const double gap : {0.3, 0.4, 0.8}) {
        const double out = 4.0 + gap / 2.0;
        BodySurface arms = tests::limb({-15, 100, out}, {15, 100, out}, 4, 4, 48);
        const BodySurface other = tests::limb({-15, 100, -out}, {15, 100, -out}, 4, 4, 48);
        const auto first = static_cast<uint32_t>(arms.points.size());
        arms.points.insert(arms.points.end(), other.points.begin(), other.points.end());
        for (const auto& [a, b, c] : other.triangles) {
            arms.triangles.push_back({first + a, first + b, first + c});
        }
        const Body body = bodyFrom(arms);
        Cloth cloth(mesh, arranged(doc, mesh));
        for (const uint32_t point : mesh.panels[0].along(rect.top())->points) {
            cloth.pin(0, point);
        }
        run(cloth, body, 2.0);
        double fastest = 0.0;
        for (int step = 0; step < 60; ++step) {
            cloth.step(body), fastest = std::max(fastest, cloth.fastest());
        }
        std::printf("      in a gap of %.0f mm: fastest %.2f cm/s\n", gap * 10.0, fastest);
        EXPECT(fastest < 5.0, "it rests");
        EXPECT(lowestOf(cloth) > 84.5, "as long as it was cut");
    }
}

TEST_CASE("cloth that starts inside the body comes out of it in half a second and does not leap off it") {
    const BodySurface ball = tests::limb({0, 100, 0}, {0, 100, 0}, 15, 15, 32);
    const Body body = bodyFrom(ball);
    // Fine cloth, which has more sub-steps, comes out no faster.
    for (const auto& [depth, particles] : {std::pair{2.0, 1.5}, std::pair{4.0, 1.5}, std::pair{8.0, 1.5}, std::pair{6.0, 0.7}}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "cloth"});
        doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 115.0 - depth, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Cloth cloth(mesh, arranged(doc, mesh));
        double nearest = 1e9;
        double highest = 0.0;
        for (int step = 0; step < 120; ++step) {
            cloth.step(body);
            for (const Vec3& p : cloth.positions()[0]) {
                if (step >= 30) {
                    nearest = std::min(nearest, distanceTo(body, p));
                }
                highest = std::max(highest, p.y);
            }
        }
        std::printf(
            "      %.0f cm inside, particles %.1f cm apart: after half a second never nearer than %.2f cm, never higher than %.2f cm over the ball\n",
            depth, particles, nearest, highest - 115.0);
        EXPECT(nearest > 0.2, "outside, and it stays outside");
        EXPECT(highest < 116.0, "it stays on the ball");
        EXPECT(cloth.fastest() < 5.0, "and rests there");
    }
}

TEST_CASE("two sheets that start inside the body, one on the other, come out of it without going through each other") {
    // Put outside one particle at a time before the first step, the lower one ended through the upper one in half of the runs.
    const Body ball = bodyFrom(tests::limb({0, 100, 0}, {0, 100, 0}, 15, 15, 32));
    const Body arm = bodyFrom(tests::limb({-20, 107, 0}, {20, 107, 0}, 8, 8, 48));
    for (const Body* body : {&ball, &arm}) {
        for (const double particles : {1.7, 1.9, 2.1, 2.3}) {
            Document doc;
            for (const double depth : {6.0, 5.0}) {
                const PanelId panel = doc.add(Panel{.name = "cloth"});
                doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
                doc.arrange(panel, Arrangement{.placed = true, .at = {0, 115.0 - depth, 0}, .tilt = 90});
            }
            const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
            Cloth cloth(mesh, arranged(doc, mesh));
            run(cloth, *body, 2.0);
            double nearest = 1e9;
            for (const std::vector<Vec3>& panel : cloth.positions()) {
                for (const Vec3& p : panel) {
                    nearest = std::min(nearest, distanceTo(*body, p));
                }
            }
            const std::size_t through = crossings(mesh, cloth.positions());
            std::printf("      %s, particles %.1f cm apart: %zu places through each other, nearest to the body %.2f cm\n",
                        body == &ball ? "ball" : "arm", particles, through, nearest);
            EXPECT(through == 0, "neither goes through the other");
            EXPECT(nearest > 0.2, "both are outside");
        }
    }
}

TEST_CASE("cloth pinned just under the skin is not pulled long beside its pins") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 107.55, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Body body = bodyFrom(tests::limb({0, 100, 0}, {0, 100, 0}, 8, 8, 32));
    Cloth cloth(mesh, arranged(doc, mesh));
    const std::vector<Vec3> start = cloth.positions()[0];
    for (uint32_t i = 0; i < start.size(); ++i) {
        if (std::abs(start[i].x) < 1.2 && std::abs(start[i].z) < 3.0) {
            cloth.pin(0, i);
        }
    }
    run(cloth, body, 3.0);
    const double stretch = worstStretch(mesh, cloth.positions());
    std::printf("      pinned 4.5 mm under the skin: stretch %.0f%%\n", 100.0 * stretch);
    EXPECT(stretch < 0.2, "it keeps its length");
}

TEST_CASE("a panel under the floor is lifted to stand on it, at rest and in shape") {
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

TEST_CASE("draped cloth carried under the floor is lifted when it next steps, not while it is carried") {
    Standing standing(15.4);
    const ClothMesh mesh = standing.mesh();
    Cloth cloth(mesh, arranged(standing.doc, mesh));
    run(cloth, Body{}, 0.1);
    const Arrangement was = standing.doc.get(standing.panel).arrangement;
    Arrangement down = was;
    down.at.y -= 10.0;
    standing.doc.arrange(standing.panel, down);
    const Cloth under =
        Cloth::continued(mesh, arranged(standing.doc, mesh), cloth, mesh, {Moved{standing.panel, Motion{.before = was, .after = down}}});
    EXPECT(lowestOf(under) < -9.0, "carried, it is where it was carried to");
    // Carried back up before it steps, it is as it was: nothing was added on the way.
    standing.doc.arrange(standing.panel, was);
    const Cloth back =
        Cloth::continued(mesh, arranged(standing.doc, mesh), under, mesh, {Moved{standing.panel, Motion{.before = down, .after = was}}});
    EXPECT(std::abs(lowestOf(back) - lowestOf(cloth)) < 1e-9, "carried back, it is where it was");

    Cloth played = under;
    played.step(Body{});
    EXPECT((lowestOf(played) > 0.25 && played.fastest() < 100.0), "played, it stands on the floor without jumping");
    // Brought back as it was under the floor, as by undo, it is lifted all the same.
    Cloth resumed = Cloth::resumed(mesh, under.positions(), under.time(), true);
    resumed.step(Body{});
    EXPECT((lowestOf(resumed) > 0.25 && resumed.fastest() < 100.0), "and so is a drape brought back");
}

TEST_CASE("a leg of two halves that starts deep inside the thigh is sewn round it, with no cloth through cloth") {
    // The thigh is wider below, so that the leg stops there.
    const Body body = bodyFrom(tests::limb({0, 60, 0}, {0, 140, 0}, 13, 5, 40));
    constexpr double radius = 11.0;
    constexpr double tall = 30.0;
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> one = doc.add(front, Rect{.width = pi * radius, .height = tall});
    const OpRef<Rect> other = doc.add(back, Rect{.width = pi * radius, .height = tall});
    doc.add(Seam::between({front, one.right()}, {back, other.left()}));
    doc.add(Seam::between({back, other.right()}, {front, one.left()}));
    int through = 0;
    int open = 0;
    int looked = 0;
    for (const double aside : {8.0, 9.0}) {  // the thigh's middle is inside the leg, its skin 6 and 7 cm outside
        for (int start = 0; start < 6; ++start) {
            const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.8 + 0.07 * start});
            const double way = 2.0 * pi * start / 6 + 0.2;
            const Vec3 middle = Vec3{std::cos(way), 0, std::sin(way)} * aside;
            Placement at(2);
            for (std::size_t panel = 0; panel < 2; ++panel) {
                for (const Vec2 point : mesh.panels[panel].points) {
                    const double angle = pi * static_cast<double>(panel) + 0.94 * point.x / radius;
                    at[panel].push_back(middle + Vec3{radius * std::cos(angle), 85.0 + point.y, -radius * std::sin(angle)});
                }
            }
            Cloth cloth(mesh, at);
            run(cloth, body, 2.5);
            ++looked, through += crossings(mesh, cloth.positions()) > 0 ? 1 : 0;
            for (const auto& panel : cloth.positions()) {
                for (const Vec3& p : panel) {
                    if (distanceTo(body, p) < 0.0) {
                        ++open;
                        break;
                    }
                }
            }
            open += cloth.sewing() || worstStretch(mesh, cloth.positions()) > 0.3 ? 1 : 0;
        }
    }
    std::printf("      of %d starts cloth goes through cloth at %d, and %d are in the body, pulled long or not sewn\n", looked, through,
                open);
    EXPECT(through == 0, "it goes round the thigh as if it had started clear of it");
    EXPECT(open == 0, "outside the body, sewn, and no longer than it was cut");
}

TEST_CASE("cloth comes out of a body that is shown again without leaping off it") {
    const Body ball = bodyFrom(tests::limb({0, 100, 0}, {0, 100, 0}, 15, 15, 32));
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 111, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    cloth.step(Body{});
    double highest = 0.0;
    for (int step = 0; step < 120; ++step) {
        cloth.step(ball);
        for (const Vec3& p : cloth.positions()[0]) {
            highest = std::max(highest, p.y);
        }
    }
    std::printf("      never higher than %.2f cm over the ball\n", highest - 115.0);
    EXPECT(highest < 116.0, "it stays on the ball");
    EXPECT(cloth.fastest() < 5.0, "and rests there");
}

TEST_CASE("a body that moves pushes the cloth on it ahead") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 116, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, bodyFrom(tests::limb({0, 100, 0}, {0, 100, 0}, 15, 15, 32)), 1.0);
    double deepest = 0.0;
    for (int step = 1; step <= 20; ++step) {
        const double y = 100.0 + 0.8 * step;
        const Body ball = bodyFrom(tests::limb({0, y, 0}, {0, y, 0}, 15, 15, 32));
        cloth.step(ball);
        for (const Vec3& p : cloth.positions()[0]) {
            deepest = std::max(deepest, -distanceTo(ball, p));
        }
    }
    std::printf("      a ball that rises by 48 cm/s: the cloth is at most %.2f cm inside it\n", deepest);
    EXPECT(deepest < 0.1, "the ball does not sink into the cloth");
}

TEST_CASE("cloth carried into the body is put outside it without being thrown out") {
    // A box, and a panel flat against its front, 2 cm inside it.
    BodySurface box;
    for (const double z : {-20.0, 20.0}) {
        for (const double y : {10.0, 90.0}) {
            for (const double x : {-30.0, 30.0}) {
                box.points.push_back({x, y, z});
            }
        }
    }
    box.triangles = {{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4},
                     {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
    const Body body = bodyFrom(box);
    REQUIRE((distanceTo(body, {0, 50, 18}) < -1.9 && distanceTo(body, {0, 50, 22}) > 1.9));

    Standing standing(50.0);
    const ClothMesh mesh = standing.mesh();
    const Arrangement was = standing.doc.get(standing.panel).arrangement;
    Arrangement into = was;
    into.at.z += 18.0;
    const Cloth before(mesh, arranged(standing.doc, mesh));
    standing.doc.arrange(standing.panel, into);
    Cloth cloth =
        Cloth::continued(mesh, arranged(standing.doc, mesh), before, mesh, {Moved{standing.panel, Motion{.before = was, .after = into}}});
    cloth.step(body);
    double nearest = 1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        nearest = std::min(nearest, distanceTo(body, p));
    }
    std::printf("      inside the body: nearest %.2f cm, fastest %.1f cm/s\n", nearest, cloth.fastest());
    EXPECT(nearest > 0.25, "outside after one step");
    EXPECT(cloth.fastest() <= freeFall, "nowhere faster than free fall would make it");
}

// #315
TEST_CASE("a stiffer fabric bends less easily: hung over a bar, a stiff wool 5 mm thick folds round over a wider curve than a cotton") {
    // A strip 6 cm wide and 60 cm long laid across a bar 2 cm thick, 100 cm up, its middle on the bar.
    const auto hung = [](double thickness) {
        Document doc;
        doc.set(
            FabricId{},
            Fabric{.thickness = thickness, .stiffnessWarp = 500.0 * thickness * thickness, .stiffnessWeft = 500.0 * thickness * thickness});
        const PanelId panel = doc.add(Panel{.name = "strip"});
        doc.add(panel, Rect{.width = 6_cm, .height = 60_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 102, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        const Body bar = bodyFrom(tests::limb({-15, 100, 0}, {15, 100, 0}, 1, 1, 24));
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, bar, 12.0);  // a stiff cloth swings a while before it hangs still
        // How far apart its two sides hang, 10 cm under the bar.
        double front = 0.0;
        double back = 0.0;
        int inFront = 0;
        int behind = 0;
        for (const Vec3& p : cloth.positions()[0]) {
            if (std::abs(p.y - 90.0) > 1.0) {
                continue;
            }
            if (p.z > 0.0) {
                front += p.z, ++inFront;
            } else {
                back += p.z, ++behind;
            }
        }
        const double apart = inFront > 0 && behind > 0 ? front / inFront - back / behind : 0.0;
        std::printf("      %.0f mm cloth over a bar: its sides %.2f cm apart 10 cm under it, fastest %.2f cm/s\n", 10 * thickness, apart,
                    cloth.fastest());
        return std::pair{apart, cloth.sound() && cloth.fastest() < 2.0};
    };
    const auto [cotton, cottonStill] = hung(0.1_cm);
    const auto [wool, woolStill] = hung(0.5_cm);
    EXPECT((cottonStill && woolStill), "both come to rest over the bar");
    EXPECT(cotton > 1.0, "the cloth hangs round the bar, on both sides of it");
    EXPECT(
        wool > cotton + 2.0,
        "the stiffer cloth folds round over a wider curve: its sides hang further apart than the thinner one's, by more than its thickness");
}

// A flap held at one end sags as a beam does: its free end drops by w L^4 / (8 B) for a small drop, w its
// weight over each square cm, L its length, B how hard it is to bend. It is how a fabric's stiffness is
// measured.
TEST_CASE(
    "a flap of cloth held at one end sags as a beam of its fabric's stiffness does, and somewhat further where the particles are far apart") {
    static constexpr double overhang = 4.0;  // cm past the held part
    const auto drop = [](double thickness, double particleDistance) {
        Document doc;
        doc.set(
            FabricId{},
            Fabric{.thickness = thickness, .stiffnessWarp = 500.0 * thickness * thickness, .stiffnessWeft = 500.0 * thickness * thickness});
        const PanelId panel = doc.add(Panel{.name = "flap"});
        doc.add(panel, Rect{.width = 12_cm, .height = 8_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particleDistance});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > overhang - 1e-6) {
                cloth.pin(0, point);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 4.0);
        double held = 0.0;
        double free = 0.0;
        int heldCount = 0;
        int freeCount = 0;
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > overhang - 1e-6) {
                held += cloth.positions()[0][point].y, ++heldCount;
            }
            if (flat.points[point].y < 1e-6) {
                free += cloth.positions()[0][point].y, ++freeCount;
            }
        }
        return held / heldCount - free / freeCount;
    };
    constexpr double weight = 0.02 * 981.0;  // over each square cm
    const double beam =
        weight * std::pow(overhang, 4) / (8.0 * 50.0 * 16.0);  // 50 g cm2/s2 is a cotton's 5 µN·m, and the 4 mm cloth is 16 times as stiff
    const double fine = drop(0.4_cm, 1_cm);
    const double coarse = drop(0.4_cm, 2_cm);
    const double thin = drop(0.1_cm, 1_cm);
    std::printf("      a 4 cm flap drops %.2f cm (1 cm mesh) and %.2f cm (2 cm) in 4 mm cloth, a beam %.2f cm; in 1 mm cloth %.2f cm\n",
                fine, coarse, beam, thin);
    EXPECT((fine > 0.6 * beam && fine < 1.5 * beam), "it sags about as far as a beam of its stiffness does");
    // The row of particles that is held cannot bend, so the bend at its line is only half resisted: two rows past it, that shows.
    EXPECT((coarse > 0.6 * beam && coarse < 1.8 * beam), "and somewhat further where the particles are far apart");
    EXPECT(thin > 3.0 * fine, "softer cloth is much easier to bend");
}

// A strip droops as a beam does: its end drops by w L^4 / (8 B) for a small drop, w its weight over each square cm, L
// its length, B how hard it is to bend. It is held along its middle line and not at an end, so that the bend at the line is
// whole however coarse the triangles are.
TEST_CASE("a strip held along its middle droops on both sides as a beam of its fabric's stiffness does, whatever the particles' distance") {
    static constexpr double side = 8.0;  // cm on each side of the line
    const auto drop = [](double stiffness, double particleDistance) {
        Document doc;
        doc.set(FabricId{}, Fabric{.stiffnessWarp = stiffness, .stiffnessWeft = stiffness});
        const PanelId panel = doc.add(Panel{.name = "strip"});
        doc.add(panel, Rect{.width = 8_cm, .height = 16_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particleDistance});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (std::abs(flat.points[point].y - side) < 1e-6) {
                cloth.pin(0, point);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 6.0);
        double all = 0.0;
        int ends = 0;
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (std::abs(flat.points[point].y - side) > side - 1e-6) {
                all += 100.0 - cloth.positions()[0][point].y, ++ends;
            }
        }
        return all / ends;
    };
    const double beam = 0.02 * 981.0 * std::pow(side, 4) / (8.0 * 500.0 * 10.0);  // 10 g cm2/s2 is 1 µN·m
    const double fine = drop(500.0, 1_cm);
    const double coarse = drop(500.0, 2_cm);
    const double soft = drop(100.0, 1_cm);
    std::printf(
        "      a strip held along its middle droops %.2f cm (1 cm mesh) and %.2f cm (2 cm), a beam %.2f cm; five times as soft %.2f cm\n",
        fine, coarse, beam, soft);
    EXPECT((std::abs(fine / beam - 1.0) < 0.15), "it droops as far as a beam of its stiffness does");
    EXPECT((std::abs(coarse / beam - 1.0) < 0.25), "and about as far whatever the particles' distance");
    EXPECT(soft > 2.0 * fine, "softer cloth is much easier to bend");
}

TEST_CASE("a flap sags as a beam of its warp's stiffness where its warp hangs over, and of its weft's where its weft does") {
    static constexpr double overhang = 4.0;  // cm past the held part
    // How stiff a beam would be that sags as far.
    const auto measured = [](double warp, double weft, double grain) {
        Document doc;
        doc.set(FabricId{}, Fabric{.stiffnessWarp = warp, .stiffnessWeft = weft});
        const PanelId panel = doc.add(Panel{.name = "flap", .grain = grain});
        doc.add(panel, Rect{.width = 12_cm, .height = 8_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > overhang - 1e-6) {
                cloth.pin(0, point);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 4.0);
        double free = 0.0;
        int count = 0;
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y < 1e-6) {
                free += cloth.positions()[0][point].y, ++count;
            }
        }
        return 0.02 * 981.0 * std::pow(overhang, 4) / (8.0 * (100.0 - free / std::max(count, 1))) / 10.0;  // in µN·m
    };
    const double even = measured(120.0, 120.0, 0.0);
    const double warp = measured(160.0, 80.0, 0.0);
    const double weft = measured(160.0, 80.0, 90.0);
    const double bias = measured(160.0, 80.0, 45.0);
    std::printf(
        "      a flap of 160 along its warp and 80 along its weft is as stiff as %.0f, %.0f and %.0f on the bias; one of 120 both ways as %.0f\n",
        warp, weft, bias, even);
    const double stiffer = measured(192.0, 48.0, 0.0);
    const double softer = measured(192.0, 48.0, 90.0);
    std::printf("      and one of 192 and 48 as %.0f and %.0f\n", stiffer, softer);
    EXPECT((even > 0.75 * 120.0), "beside the held part, which cannot bend, it does not give way");
    EXPECT((std::abs(warp / even - 160.0 / 120.0) < 0.1), "a third stiffer along the warp than halfway");
    EXPECT((std::abs(weft / even - 80.0 / 120.0) < 0.1), "a third softer along the weft");
    EXPECT((std::abs(bias / even - 1.0) < 0.1), "and halfway on the bias");
    EXPECT((stiffer > 2.5 * softer), "four times as stiff one way as the other, it is much stiffer that way");
}

TEST_CASE("cloth ten times as stiff along its warp as along its weft hangs as far over an edge as each says") {
    // How far down from the edge the end of a strip points that hangs 8 cm over it, in degrees.
    const auto hangs = [](double grain) {
        constexpr double over = 8.0;
        Document doc;
        doc.set(FabricId{}, Fabric{.stiffnessWarp = 200.0, .stiffnessWeft = 20.0});
        const PanelId panel = doc.add(Panel{.name = "strip", .grain = grain});
        doc.add(panel, Rect{.width = 8_cm, .height = 14_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        Vec3 edge{};
        Vec3 end{};
        int edges = 0;
        int ends = 0;
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > over - 1e-6) {
                cloth.pin(0, point);
            }
            if (std::abs(flat.points[point].y - 14.0) < 1e-6) {
                edge = edge + cloth.positions()[0][point], ++edges;
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 5.0);
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y < 1e-6) {
                end = end + cloth.positions()[0][point], ++ends;
            }
        }
        const Vec3 way = end * (1.0 / ends) - edge * (1.0 / edges);
        return std::atan2(-way.y, std::hypot(way.x, way.z) - (14.0 - over)) * 180.0 / std::numbers::pi;
    };
    // A thin strip of 200 g/m² bent by its own weight, worked out without a limit to how far it bends.
    const double warp = hangs(0.0);
    const double weft = hangs(90.0);
    std::printf("      strips of 200 and 20 hang %.1f degrees down along the warp (right: 30.5) and %.1f along the weft (right: 74.9)\n",
                warp, weft);
    EXPECT((std::abs(warp - 30.5) < 5.0), "the strip along the warp hangs as one that stiff does");
    EXPECT((std::abs(weft - 74.9) < 5.0), "and the soft one along the weft is not held up by the stiff warp");
}

TEST_CASE("panels worked on side by side fall exactly as one after another, also with a panel of no cloth between them") {
    Document doc;
    std::vector<PanelId> panels;
    for (int k = 0; k < 4; ++k) {
        const PanelId panel = panels.emplace_back(doc.add(Panel{.name = "panel"}));
        doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {32.0 * k, 60, 0}, .turn = 10.0 * k, .tilt = 70});
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    Placement arrangedNow = arranged(doc, mesh);
    arrangedNow[1].clear();
    Body body;
    const auto fallen = [&] {
        Cloth cloth(mesh, arrangedNow);
        cloth.pin(0, 0), cloth.pin(2, 0), cloth.pin(3, 0);
        run(cloth, body, 1.0);
        return cloth.positions();
    };
    const Placement together = fallen();
    // Asked for from inside a piece of spread work, the workers are busy, and one thread does it all.
    Placement alone;
    spread(2, [&](std::size_t i) {
        if (i == 0) {
            alone = fallen();
        }
    });
    bool same = alone.size() == together.size();
    for (std::size_t p = 0; same && p < alone.size(); ++p) {
        for (std::size_t i = 0; same && i < alone[p].size(); ++i) {
            same = length(alone[p][i] - together[p][i]) == 0.0;
        }
    }
    EXPECT(same, "every particle is in the very same place");
    EXPECT(arrangedNow[1].empty(), "one panel has no cloth");
    EXPECT((length(together[0].back() - arrangedNow[0].back()) > 5.0), "and the others have moved");
}

namespace {

// How far the free end of a flap cut from `fabric`, held for 4 cm and 4 cm long past that, hangs below the held
// one, beside a panel of a much heavier and stiffer cloth.
double droopOf(const Fabric& fabric) {
    Document doc;
    const PanelId beside = doc.add(Panel{
        .name = "beside", .fabric = doc.add(Fabric{.name = "other", .weight = 900.0, .stiffnessWarp = 300.0, .stiffnessWeft = 300.0})});
    doc.add(beside, Rect{.width = 12_cm, .height = 8_cm});
    doc.arrange(beside, Arrangement{.placed = true, .at = {50, 100, 0}, .tilt = 90});
    const PanelId panel = doc.add(Panel{.name = "flap", .fabric = doc.add(fabric)});
    doc.add(panel, Rect{.width = 12_cm, .height = 8_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const PanelMesh& flat = mesh.panels[1];
    double free = 0.0;
    int count = 0;
    for (uint32_t point = 0; point < flat.points.size(); ++point) {
        if (flat.points[point].y > 4.0 - 1e-6) {
            cloth.pin(1, point);
        }
    }
    Body nothing;
    nothing.floor = noGround;
    run(cloth, nothing, 4.0);
    for (uint32_t point = 0; point < flat.points.size(); ++point) {
        if (flat.points[point].y < 1e-6) {
            free += cloth.positions()[1][point].y, ++count;
        }
    }
    return 100.0 - free / count;
}

}  // namespace

TEST_CASE("each panel bends as its own fabric does, whatever the others are cut from: a heavier one sags more, a stiffer one less") {
    const double usual = droopOf({.weight = 200.0, .stiffnessWarp = 40.0, .stiffnessWeft = 40.0});
    const double heavy = droopOf({.weight = 400.0, .stiffnessWarp = 40.0, .stiffnessWeft = 40.0});
    const double stiff = droopOf({.weight = 200.0, .stiffnessWarp = 160.0, .stiffnessWeft = 160.0});
    const double both = droopOf({.weight = 400.0, .stiffnessWarp = 80.0, .stiffnessWeft = 80.0});
    std::printf("      a 4 cm flap drops %.2f cm in a canvas, %.2f cm twice as heavy, %.2f cm four times as stiff, %.2f cm twice both\n",
                usual, heavy, stiff, both);
    EXPECT((heavy > 1.15 * usual), "twice as heavy it sags more");
    EXPECT((stiff < 0.6 * usual), "four times as stiff it sags less");
    EXPECT((std::abs(both - usual) < 0.05 * usual), "twice as heavy and twice as stiff it sags as far: its own numbers alone count");
}

namespace {

// How much longer a strip 40 cm long and 8 cm wide gets hanging from its upper end, in %.
double longerOf(const Fabric& fabric,
                double grain,
                double particles = 2_cm) {
    Document doc;
    doc.set(FabricId{}, fabric);
    const PanelId strip = doc.add(Panel{.name = "strip", .grain = grain});
    doc.add(strip, Rect{.width = 8_cm, .height = 40_cm});
    doc.arrange(strip, Arrangement{.placed = true, .at = {0, 150, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
    Cloth cloth(mesh, arranged(doc, mesh));
    const std::vector<Vec2>& flat = mesh.panels[0].points;
    double top = -1e9;
    double low = 1e9;
    for (const Vec2 p : flat) {
        top = std::max(top, p.y);
    }
    for (uint32_t i = 0; i < flat.size(); ++i) {
        if (flat[i].y > top - 1e-6) {
            cloth.pin(0, i);
        }
    }
    run(cloth, Body{}, 6.0);
    double high = -1e9;
    for (const Vec3& p : cloth.positions()[0]) {
        high = std::max(high, p.y), low = std::min(low, p.y);
    }
    return (high - low - 40.0) / 40.0 * 100.0;
}

}  // namespace

TEST_CASE("a strip stretches along its warp, its weft and its bias by as much as its fabric was measured to") {
    // It carries half its own weight of 2 kg/m2, 3.92 N for each metre of its width: a 25th of the 98.07 N/m
    // the threads are measured with, and 0.8 of the 4.9 N/m the bias is.
    const Fabric knit{.weight = 2000.0, .stretchWarp = 50.0, .stretchWeft = 100.0, .stretchBias = 0.0};
    const Fabric woven{.weight = 2000.0, .stretchWarp = 0.0, .stretchWeft = 0.0, .stretchBias = 5.0};
    const double warp = longerOf(knit, 0.0);
    const double weft = longerOf(knit, 90.0);
    const double straight = longerOf(woven, 0.0);
    const double bias = longerOf(woven, 45.0);
    const double other = longerOf(woven, -45.0);
    const double fine = longerOf(knit, 90.0, 1_cm);
    std::printf(
        "      a strip gets %.2f%% longer along the warp, %.2f%% along the weft (%.2f%% at 1 cm), %.2f%% on the straight, %.2f%% and %.2f%% on the bias\n",
        warp, weft, fine, straight, bias, other);
    EXPECT((std::abs(warp - 2.0) < 0.4), "along the warp, a 25th of 50%");
    EXPECT((std::abs(weft - 4.0) < 0.6), "turned a quarter, a 25th of the weft's 100%");
    EXPECT((std::abs(fine - 4.0) < 0.6), "with finer particles as much");
    EXPECT((straight < 0.5), "a woven cloth that gives on the bias alone does not give along its threads");
    EXPECT(
        (bias > 2.4 && bias < 4.2),
        "on the bias, near 0.8 of its 5%: less, as its pinned end cannot narrow and flat triangles whose threads do not give are stiffer than cloth");
    EXPECT((std::abs(other - bias) < 0.3), "on either bias alike");
}

TEST_CASE("cloth pulled far askew does not fly apart, however far") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Body nothing;
    nothing.floor = noGround;
    for (const double askew : {-8.0, -4.0, -2.0, -1.0, 1.0, 2.0, 4.0, 8.0}) {  // cm sideways for each cm up
        Placement start = arranged(doc, mesh);
        for (Vec3& p : start[0]) {
            p.x += askew * (p.y - 100.0);
        }
        Cloth cloth(mesh, start);
        run(cloth, nothing, 2.0);
        INFO("askew by " << askew);
        EXPECT((cloth.sound()), "every position is still a number");
    }
}

TEST_CASE("cloth pulled many times its length comes back whole, whatever its size and particle distance") {
    // The hand can pull a corner this far in a step or two. Eight sheets, each with its particles a little off
    // their places: one start alone can be lucky.
    for (const Vec3& longer : {Vec3{1, 12, 1}, Vec3{12, 12, 1}}) {
        int whole = 0;
        double fastest = 0.0;
        for (const double particleDistance : {1.5, 2.0}) {
            for (const double width : {16.0, 16.1, 16.2, 16.3}) {
                Document doc;
                const PanelId panel = doc.add(Panel{.name = "cloth"});
                doc.add(panel, Rect{.width = width, .height = 16_cm});
                doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
                const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particleDistance});
                Placement start = arranged(doc, mesh);
                for (std::size_t i = 0; i < start[0].size(); ++i) {
                    Vec3& p = start[0][i];
                    p = {p.x * longer.x, 100.0 + (p.y - 100.0) * longer.y, p.z};
                    p = p + Vec3{0.3 * std::sin(2.1 * static_cast<double>(i)), 0.0, 0.3 * std::cos(1.3 * static_cast<double>(i))};
                }
                Cloth cloth(mesh, start);
                Body nothing;
                nothing.floor = noGround;
                run(cloth, nothing, 0.7);
                const std::vector<Vec3> was = cloth.positions()[0];
                cloth.step(nothing);
                whole += static_cast<int>(cloth.sound());
                // Beside the fall of the whole sheet, which nothing holds.
                std::vector<Vec3> went;
                for (std::size_t i = 0; i < was.size(); ++i) {
                    went.push_back(cloth.positions()[0][i] - was[i]);
                }
                const Vec3 fall = std::accumulate(went.begin(), went.end(), Vec3{}) * (1.0 / static_cast<double>(went.size()));
                for (const Vec3& of : went) {
                    fastest = std::max(fastest, 60.0 * length(of - fall));
                }
            }
        }
        std::printf("      pulled %.0f times as wide and %.0f times as high: %d of 8 whole, the fastest goes %.0f cm/s beside the sheet\n",
                    longer.x, longer.y, whole, fastest);
        EXPECT(whole == 8, "every position of every sheet is still a number");
        EXPECT(fastest < 600.0, "and none is thrown away");
    }
}

TEST_CASE("a pleated strip so narrow that its pleats' sides are drawn to a point stays whole") {
    int whole = 0;
    for (const double height : {0.5, 1.0, 1.5, 2.0}) {
        for (const double width : {12.0, 24.0}) {
            Document doc;
            const PanelId strip = doc.add(Panel{.name = "strip"});
            const OpRef<Rect> rect = doc.add(strip, Rect{.width = width, .height = height});
            doc.add(strip, Pleats{.edge = rect.top(), .count = 2, .depth = 1_cm});
            doc.arrange(strip, Arrangement{.placed = true, .at = {0, 100, 0}});
            doc.add(Seam::between({strip, rect.bottom()}, {strip, rect.top()}));
            const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
            Cloth cloth(mesh, arranged(doc, mesh));
            Body nothing;
            nothing.floor = noGround;
            run(cloth, nothing, 0.5);
            whole += static_cast<int>(cloth.sound());
        }
    }
    EXPECT(whole == 8, "every position of every strip is still a number");
}

TEST_CASE("a stiff flap let go from level stops swinging sooner the more its fabric damps, and sags the same in the end") {
    // How far its free end goes up and down in its second second, and how far it hangs below the held one after eight.
    struct Swung {
        double wide = 0.0, sags = 0.0;
    };
    const auto swing = [](double damping) {
        Document doc;
        doc.set(FabricId{}, Fabric{.weight = 350.0, .stiffnessWarp = 80.0, .stiffnessWeft = 80.0, .damping = damping});
        const PanelId panel = doc.add(Panel{.name = "flap"});
        doc.add(panel, Rect{.width = 12_cm, .height = 12_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > 8.0 - 1e-6) {
                cloth.pin(0, point);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        const auto freeEnd = [&] {
            double sum = 0.0;
            int count = 0;
            for (uint32_t point = 0; point < flat.points.size(); ++point) {
                if (flat.points[point].y < 1e-6) {
                    sum += cloth.positions()[0][point].y, ++count;
                }
            }
            return sum / std::max(count, 1);
        };
        run(cloth, nothing, 1.0);
        double low = 1e9;
        double high = -1e9;
        for (int step = 0; step < 60; ++step) {
            cloth.step(nothing);
            low = std::min(low, freeEnd()), high = std::max(high, freeEnd());
        }
        run(cloth, nothing, 6.0);
        return Swung{.wide = high - low, .sags = 100.0 - freeEnd()};
    };
    const Swung loose = swing(0.0);
    const Swung some = swing(40.0);
    const Swung much = swing(200.0);
    std::printf(
        "      in its second second a flap swings %.3f cm with no damping, %.3f cm with 40%%, %.3f cm with 200%%; it sags %.3f, %.3f and %.3f cm\n",
        loose.wide, some.wide, much.wide, loose.sags, some.sags, much.sags);
    EXPECT((some.wide < 0.8 * loose.wide && much.wide < some.wide), "each swings less than the one before");
    EXPECT((std::abs(some.sags - loose.sags) < 0.02 * loose.sags && std::abs(much.sags - loose.sags) < 0.02 * loose.sags),
           "and all sag as far");
}

TEST_CASE("cloth slides down a slope of the body as freely as its own fabric does") {
    // Two squares laid on a steep ball, one on each side, of fabrics that differ in their friction alone.
    Document doc;
    const PanelId silk = doc.add(Panel{.name = "silk", .fabric = doc.add(Fabric{.name = "silk", .friction = 0.1})});
    const PanelId rough = doc.add(Panel{.name = "rough", .fabric = doc.add(Fabric{.name = "rough", .friction = 0.9})});
    for (const PanelId panel : {silk, rough}) {
        doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {panel == silk ? -17.0 : 17.0, 130, 0}, .tilt = 90});
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const Body ball = bodyFrom(tests::limb({0, 100, -0.1}, {0, 100, 0.1}, 30, 30, 32));
    run(cloth, ball, 0.6);
    const auto height = [&](std::size_t panel) {
        double sum = 0.0;
        for (const Vec3& p : cloth.positions()[panel]) {
            sum += p.y;
        }
        return sum / static_cast<double>(cloth.positions()[panel].size());
    };
    std::printf("      on a slope: friction 0.1 is at %.1f cm, 0.9 at %.1f cm\n", height(0), height(1));
    EXPECT((height(1) > height(0) + 2.0), "the one with less friction has slid further down");
}

//----------------------------------------------------------------------------
// Cloth kept from passing through cloth.

TEST_CASE("cloth does not pass through cloth") {
    // Two sheets lying flat, one 10 cm above the other, dropped onto the floor; the upper one is smaller and off-centre.
    Document doc;
    const PanelId lower = doc.add(Panel{.name = "lower"});
    doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
    const PanelId upper = doc.add(Panel{.name = "upper"});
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
    const Cloth with = settle(true);
    const Cloth without = settle(false);
    const auto closest = [&](const Cloth& cloth) {
        double nearest = 1e9;
        for (const Vec3& a : cloth.positions()[1]) {
            for (const Vec3& b : cloth.positions()[0]) {
                nearest = std::min(nearest, length(a - b));
            }
        }
        return nearest;
    };
    const auto meanHeight = [](const Cloth& cloth, std::size_t panel) {
        double sum = 0.0;
        for (const Vec3& p : cloth.positions()[panel]) {
            sum += p.y;
        }
        return sum / static_cast<double>(cloth.positions()[panel].size());
    };
    std::printf(
        "      two sheets: closest particles %.2f cm apart (%.2f without), upper rests %.2f cm above the lower, fastest %.2f cm/s, %zu crossings\n",
        closest(with), closest(without), meanHeight(with, 1) - meanHeight(with, 0), with.fastest(), crossings(mesh, with.positions()));
    EXPECT((with.sound() && with.fastest() < 2.0), "both sheets come to rest");
    EXPECT((crossings(mesh, with.positions()) == 0), "no cloth of one goes through the other");
    EXPECT((closest(with) > Fabric{}.thickness), "no particle of one is closer than the cloth's thickness to the other");
    EXPECT((meanHeight(with, 1) - meanHeight(with, 0) > Fabric{}.thickness), "the upper sheet lies on the lower one");
    EXPECT((closest(without) < 0.5), "switched off, the sheets end up in the same place");
    EXPECT((worstStretch(mesh, with.positions()) < 0.03), "and neither is stretched");
}

TEST_CASE(
    "where two pleated panels and the two ends of their band meet, the pleat that lies under the next panel stays under it, and the seams shut") {
    // A pleat starts 1.5 cm before the end of each panel and is 3 cm deep: half of its layers lies under the next panel.
    for (const double distance : {2.02, 2.24, 2.29, 2.3, 2.4, 2.5}) {
        Document doc;
        const FabricId wool = doc.add(Fabric{.name = "wool",
                                             .thickness = 0.06,
                                             .weight = 210.0,
                                             .stiffnessWarp = 10.6,
                                             .stiffnessWeft = 7.6,
                                             .stretchWarp = 2.0,
                                             .stretchWeft = 3.0,
                                             .stretchBias = 4.0,
                                             .damping = 20.0});
        const PanelId band = doc.add(Panel{.name = "band", .fabric = wool});
        const PanelId front = doc.add(Panel{.name = "front", .fabric = wool});
        const PanelId back = doc.add(Panel{.name = "back", .fabric = wool});
        const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 48_cm, .height = 4_cm});
        const auto pleated = [&](PanelId panel, double z, double turn) {
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 24_cm});
            doc.add(panel, Pleats{.edge = rect.top(),
                                  .count = 8,
                                  .depth = 3_cm,
                                  .hipDown = 10_cm,
                                  .hipWidth = 36_cm,
                                  .stitchedDown = 10_cm,
                                  .angle = 140_deg});
            doc.arrange(panel, Arrangement{.placed = true, .at = {0, 296, z}, .turn = turn, .wrap = 160});
            return rect;
        };
        const OpRef<Rect> frontRect = pleated(front, 9, 0);
        const OpRef<Rect> backRect = pleated(back, -9, 180);
        doc.arrange(band, Arrangement{.placed = true, .at = {48.0 / (2.0 * std::numbers::pi), 311, 0}, .turn = 90, .wrap = 350});
        doc.add(Seam::between({band, bandRect.left()}, {band, bandRect.right()}));
        doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
        doc.add(Seam::between({back, backRect.right()}, {front, frontRect.left()}));
        doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                     .b = {SeamStretch::whole({front, frontRect.top()}, false), SeamStretch::whole({back, backRect.top()}, false)}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, bodyFrom(tests::limb({0, 330, 0}, {0, 270, 0}, 7.3, 10.0, 32)), 1.5);
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      two pleated panels on one band at %.2f cm: %zu triangles through each other, fastest %.1f cm/s%s\n", distance,
                    through, cloth.fastest(), cloth.sewing() ? ", still sewing" : "");
        EXPECT(cloth.sound(), "every position is still a number");
        EXPECT(!cloth.sewing(), "every seam is shut");
        EXPECT((through == 0), "no cloth goes through cloth");
    }
}

TEST_CASE("where the side seams of a pleated skirt meet those of its waistband all four corners meet: neither seam pulls the other open") {
    Document doc;
    const auto half = [&](const char* name, double z, double turn) {
        const PanelId band = doc.add(Panel{.name = "band"});
        const PanelId skirt = doc.add(Panel{.name = name});
        const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 4_cm});
        const OpRef<Rect> rect = doc.add(skirt, Rect{.width = 24_cm, .height = 16_cm});
        doc.add(skirt, Pleats{.edge = rect.top(), .count = 4, .depth = 2_cm});
        doc.arrange(band, Arrangement{.placed = true, .at = {0, 311, z}, .turn = turn, .wrap = 100});
        doc.arrange(skirt, Arrangement{.placed = true, .at = {0, 300, z}, .turn = turn, .wrap = 100});
        return std::tuple{band, bandRect, skirt, rect};
    };
    const auto [frontBand, frontBandRect, front, frontRect] = half("front", 10, 0);
    const auto [backBand, backBandRect, back, backRect] = half("back", -10, 180);
    doc.add(Seam::between({frontBand, frontBandRect.left()}, {backBand, backBandRect.right()}));
    doc.add(Seam::between({frontBand, frontBandRect.right()}, {backBand, backBandRect.left()}));
    doc.add(Seam::between({front, frontRect.left()}, {back, backRect.right()}));
    doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    // Last: of stitches that ask for different things, the ones pulled last win.
    doc.add(Seam::between({frontBand, frontBandRect.bottom()}, {front, frontRect.top()}));
    doc.add(Seam::between({backBand, backBandRect.bottom()}, {back, backRect.top()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    // It hangs from hips wider than its waist: only pulled tight does the corner show what its stitches ask.
    run(cloth, bodyFrom(tests::limb({0, 325, 0}, {0, 290, 0}, 7.0, 13.0, 32)), 1.5);
    double widest = 0.0;
    std::size_t sides = 0;
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.under != 0.0 || stitch.panelA == stitch.panelB) {
            continue;
        }
        ++sides;
        widest =
            std::max(widest, length(cloth.positions()[stitch.panelA][stitch.pointA] - cloth.positions()[stitch.panelB][stitch.pointB]));
    }
    std::printf("      four corners at a waist: the widest of %zu side stitches is %.3f cm\n", sides, widest);
    EXPECT(sides >= 20, "the bands and the skirts are sewn at both sides");
    EXPECT(widest == 0.0, "the corners of the skirt are one point, and so are those of the band");
}

TEST_CASE("a sheet rolled into a loop is sewn as soon as its two edges meet, and its layers stay apart where it falls flat") {
    // At 2.4 cm the cloth beside the seam holds it 2 mm open, which kept the garment being sewn for 3 seconds more.
    for (const double distance : {2.0, 2.4}) {
        Document doc;
        const PanelId sheet = doc.add(Panel{.name = "sheet"});
        const OpRef<Rect> rect = doc.add(sheet, Rect{.width = 40_cm, .height = 20_cm});
        doc.add(Seam{.a = {SeamStretch::whole({sheet, rect.left()})}, .b = {SeamStretch::whole({sheet, rect.right()})}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        const std::vector<Vec2>& pattern = mesh.panels[0].points;
        // Lying on its side on the floor, its edges 3 cm apart at the top.
        constexpr double radius = 6.4;
        constexpr double turned = 5.8;
        std::vector<std::vector<Vec3>> start = arranged(doc, mesh);
        for (std::size_t i = 0; i < pattern.size(); ++i) {
            const double turn = pattern[i].x / 40.0 * turned;
            start[0][i] = {radius * std::sin(turn), 15.0 - radius * std::cos(turn), pattern[i].y};
        }
        Cloth loop(mesh, start);
        int sewnAfter = 0;
        for (int step = 1; step <= 240; ++step) {
            loop.step(Body{});
            if (sewnAfter == 0 && !loop.sewing()) {
                sewnAfter = step;
            }
        }
        const std::vector<Vec3>& now = loop.positions()[0];
        std::vector<char> sewn(now.size(), 0);
        double widest = 0.0;
        for (const Stitch& stitch : mesh.stitches) {
            sewn[stitch.pointA] = sewn[stitch.pointB] = 1;
            widest = std::max(widest, length(now[stitch.pointA] - now[stitch.pointB]));
        }
        int tooClose = 0;
        for (std::size_t i = 0; i < now.size(); ++i) {
            for (std::size_t j = i + 1; j < now.size(); ++j) {
                if ((sewn[i] == 0) && (sewn[j] == 0) && length(pattern[i] - pattern[j]) > 3.0 &&
                    length(now[i] - now[j]) < Fabric{}.thickness) {
                    ++tooClose;
                }
            }
        }
        std::printf(
            "      rolled loop at %.1f cm: sewn after %d steps, widest stitch %.2f cm, %d pairs of particles too close, %zu crossings\n",
            distance, sewnAfter, widest, tooClose, crossings(mesh, loop.positions()));
        EXPECT((sewnAfter > 0 && sewnAfter < 60), "it is sewn within a second");
        EXPECT((loop.sound() && widest < 0.1), "its seam closes");
        EXPECT((tooClose == 0), "and its two layers stay apart");
    }
}

// #307
TEST_CASE("layers of cloth that touch rest further apart in a thicker fabric, by as much as it is thicker",
          "[slow]") {
    // A sheet dropped onto another lying on the floor, in a fabric 0.2 mm thick and in one 8 mm thick.
    const auto settle = [](double thickness) {
        Document doc;
        doc.set(
            FabricId{},
            Fabric{.thickness = thickness, .stiffnessWarp = 500.0 * thickness * thickness, .stiffnessWeft = 500.0 * thickness * thickness});
        const PanelId lower = doc.add(Panel{.name = "lower"});
        doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
        const PanelId upper = doc.add(Panel{.name = "upper"});
        doc.add(upper, Rect{.width = 25_cm, .height = 25_cm});
        doc.arrange(lower, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 90});
        doc.arrange(upper, Arrangement{.placed = true, .at = {3.3, 30, 2.7}, .tilt = 90, .roll = 20});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, Body{}, 3.0);
        // The height most of a sheet lies at, its middle one: part of the upper sheet may hang over the lower one's
        // edge. The particles of the two lie beside each other, not over each other, so their distance would
        // say more of the mesh than of the fabric.
        const auto height = [&](std::size_t panel) {
            std::vector<double> heights;
            for (const Vec3& p : cloth.positions()[panel]) {
                heights.push_back(p.y);
            }
            std::ranges::sort(heights);
            return heights[heights.size() / 2];
        };
        struct Rested {
            double apart;
            bool still;
        };
        return Rested{height(1) - height(0), cloth.sound() && cloth.fastest() < 2.0};
    };
    const auto thin = settle(0.02);
    const auto thick = settle(0.8);
    std::printf("      upper sheet on the lower: %.2f cm from it in a fabric of 0.2 mm, %.2f cm in one of 8 mm\n", thin.apart, thick.apart);
    EXPECT((thin.still && thick.still), "both come to rest");
    EXPECT((std::abs(thick.apart - thin.apart - 0.78) < 0.15),
           "the thick one rests further from the cloth under it by as much as it is thicker");
}

//----------------------------------------------------------------------------
// Cloth against cloth.

TEST_CASE("a sheet dropped onto another rests on it as far away as the fabric is thick, whatever the particles' distance",
          "[slow]") {
    // A sheet dropped onto another lying on the floor, in a fabric 1 mm thick and in one 5 mm thick, of particles 1.5 cm and 3 cm apart.
    struct Rested {
        double above;  // how far the upper sheet lies above the lower, in the middle of it
        double fastest;
        std::size_t crossings;
    };
    const auto settle = [](double thickness, double particles) {
        Document doc;
        doc.set(
            FabricId{},
            Fabric{.thickness = thickness, .stiffnessWarp = 500.0 * thickness * thickness, .stiffnessWeft = 500.0 * thickness * thickness});
        const PanelId lower = doc.add(Panel{.name = "lower"});
        doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
        const PanelId upper = doc.add(Panel{.name = "upper"});
        doc.add(upper, Rect{.width = 20_cm, .height = 20_cm});
        doc.arrange(lower, Arrangement{.placed = true, .at = {0, 2, 0}, .tilt = 90});
        doc.arrange(upper, Arrangement{.placed = true, .at = {3.3, 8, 2.7}, .tilt = 90, .roll = 20});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, Body{}, 3.0);
        // The height most of a sheet lies at, its middle one: part of the upper sheet may hang over the lower one's edge.
        const auto height = [&](std::size_t panel) {
            std::vector<double> heights;
            for (const Vec3& p : cloth.positions()[panel]) {
                heights.push_back(p.y);
            }
            std::ranges::sort(heights);
            return heights[heights.size() / 2];
        };
        return Rested{height(1) - height(0), cloth.fastest(), crossings(mesh, cloth.positions())};
    };
    for (const double thickness : {0.1, 0.5}) {
        for (const double particles : {1.5, 3.0}) {
            const Rested rested = settle(thickness, particles);
            std::printf(
                "      fabric %.0f mm, particles %.1f cm: the upper sheet rests %.2f cm above the lower, fastest %.2f cm/s, %zu crossings\n",
                10 * thickness, particles, rested.above, rested.fastest, rested.crossings);
            EXPECT((rested.fastest < 1.0), "both sheets come to rest");
            EXPECT((rested.crossings == 0), "no cloth passes through cloth");
            EXPECT((std::abs(rested.above - apartWhenTouching(thickness, thickness)) < 0.02),
                   "the upper sheet lies on the lower one as far from it as the fabric is thick, and half a millimetre more");
        }
    }
}

TEST_CASE("each two layers rest as far apart as those two are thick, whatever else is in the scene") {
    // Three piles on the floor: thin on thin, thick on thin, thick on thick.
    constexpr double thin = 0.05;
    constexpr double thick = 0.4;
    Document doc;
    doc.set(FabricId{}, Fabric{.thickness = thin});
    const FabricId heavy = doc.add(Fabric{.thickness = thick, .stiffnessWarp = 60.0, .stiffnessWeft = 60.0});
    const auto pile = [&](double x, bool lowerThick, bool upperThick) {
        const auto sheet = [&](Expr side, bool isThick, Vec3 at, double roll) {
            const PanelId panel = isThick ? doc.add(Panel{.name = "sheet", .fabric = heavy}) : doc.add(Panel{.name = "sheet"});
            doc.add(panel, Rect{.width = side, .height = side});
            doc.arrange(panel, Arrangement{.placed = true, .at = at, .tilt = 90, .roll = roll});
        };
        sheet(30_cm, lowerThick, {x, 1, 0}, 0);
        sheet(16_cm, upperThick, {x + 1.3, 3, 0.7}, 20);
    };
    pile(0, false, false), pile(60, false, true), pile(120, true, true);
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, Body{}, 2.0);
    const auto height = [&](std::size_t panel) {
        std::vector<double> heights;
        for (const Vec3& p : cloth.positions()[panel]) {
            heights.push_back(p.y);
        }
        std::ranges::sort(heights);
        return heights[heights.size() / 2];
    };
    const std::array<double, 3> apart{height(1) - height(0), height(3) - height(2), height(5) - height(4)};
    std::printf("      0.5 mm on 0.5 mm: %.2f mm; 4 mm on 0.5 mm: %.2f mm; 4 mm on 4 mm: %.2f mm\n", 10 * apart[0], 10 * apart[1],
                10 * apart[2]);
    EXPECT((cloth.fastest() < 1.0 && crossings(mesh, cloth.positions()) == 0), "all come to rest, none through another");
    EXPECT((std::abs(apart[0] - apartWhenTouching(thin, thin)) < 0.02),
           "two thin layers lie as near as they are thin, though thicker cloth is there");
    EXPECT((std::abs(apart[1] - apartWhenTouching(thin, thick)) < 0.02), "a thick one on a thin one lies half of each away");
    EXPECT((std::abs(apart[2] - apartWhenTouching(thick, thick)) < 0.02), "two thick ones lie as far as they are thick");
}

TEST_CASE("the cloth under a hand is led through other cloth, and what lies on cloth with no hand does not go through it") {
    // A sheet held still in the air by its edges and a small one lying on it. A hand leads the middle of the small one to below the sheet.
    Document doc;
    const PanelId lower = doc.add(Panel{.name = "lower"});
    const OpRef<Rect> rect = doc.add(lower, Rect{.width = 30_cm, .height = 30_cm});
    const PanelId upper = doc.add(Panel{.name = "upper"});
    doc.add(upper, Rect{.width = 3_cm, .height = 3_cm});
    doc.arrange(lower, Arrangement{.placed = true, .at = {0, 40, 0}, .tilt = 90});
    doc.arrange(upper, Arrangement{.placed = true, .at = {0, 41.5, 0}, .tilt = 90});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    uint32_t middle = 0;
    for (uint32_t i = 0; i < mesh.panels[1].points.size(); ++i) {
        if (length(mesh.panels[1].points[i] - Vec2{1.5, 1.5}) < length(mesh.panels[1].points[middle] - Vec2{1.5, 1.5})) {
            middle = i;
        }
    }
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const auto& edge : {rect.top(), rect.bottom(), rect.left(), rect.right()}) {
        for (const uint32_t point : mesh.panels[0].along(edge)->points) {
            cloth.pin(0, point);
        }
    }
    // How far the small sheet is over the sheet where it lies, by the middle heights of the two, and how far its highest
    // particle is under the lowest of the sheet there.
    const auto beside = [&] {
        const Vec3 centre = cloth.positions()[1][middle];
        std::vector<Vec3> there;
        for (const Vec3& at : cloth.positions()[0]) {
            if (std::hypot(at.x - centre.x, at.z - centre.z) < 3.0) {
                there.push_back(at);
            }
        }
        return there;
    };
    const auto height = [](const std::vector<Vec3>& of) {
        return std::ranges::fold_left(of, 0.0, [](double sum, Vec3 at) { return sum + at.y; }) / static_cast<double>(of.size());
    };
    const auto over = [&] { return height(cloth.positions()[1]) - height(beside()); };
    const auto under = [&] { return std::ranges::min(beside(), {}, &Vec3::y).y - std::ranges::max(cloth.positions()[1], {}, &Vec3::y).y; };
    run(cloth, Body{}, 1.0);
    const double lying = over();
    cloth.hold(1, middle, cloth.positions()[1][middle] - Vec3{0, 5, 0});
    run(cloth, Body{}, 1.0);
    const double led = under();
    cloth.letGo();
    run(cloth, Body{}, 0.25);
    std::printf("      lying on the sheet %.2f cm over it; led by the hand %.2f cm under it; let go, %zu crossings\n", lying, led,
                crossings(mesh, cloth.positions()));
    EXPECT((lying > 0.0), "with no hand the small sheet lies on the other");
    EXPECT((led > 0.0), "led by the hand, all of it is under the other");
    EXPECT((crossings(mesh, cloth.positions()) == 0), "and no cloth is left through cloth");
}

TEST_CASE(
    "cloth slides down sloping cloth as far as its weight and its friction say, and lies still where the slope is less steep than its friction") {
    for (const double slope : {17.0, 22.0, 40.0}) {  // at 40 it reaches 3 m a second
        constexpr double friction = 0.35;
        Document doc;
        const FabricId fabric = doc.add(Fabric{.name = "sheet", .friction = friction});
        const PanelId under = doc.add(Panel{.name = "under", .fabric = fabric});
        doc.add(under, Rect{.width = 24_cm, .height = 300_cm});
        const PanelId over = doc.add(Panel{.name = "over", .fabric = fabric});
        doc.add(over, Rect{.width = 14_cm, .height = 14_cm});
        doc.arrange(under, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90.0 - slope});
        doc.arrange(over, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90.0 - slope});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Placement start = arranged(doc, mesh);
        // The way out of the slope, upwards.
        const std::array<uint32_t, 3> corners = mesh.panels[0].triangles.front();
        Vec3 out = normalized(cross(start[0][corners[1]] - start[0][corners[0]], start[0][corners[2]] - start[0][corners[0]]));
        if (out.y < 0.0) {
            out = out * -1.0;
        }
        for (Vec3& at : start[1]) {
            at = at + out * 0.2;
        }
        Cloth cloth(mesh, start);
        for (uint32_t point = 0; point < start[0].size(); ++point) {
            cloth.pin(0, point);
        }
        run(cloth, Body{}, 1.0);
        const double angle = slope * std::numbers::pi / 180.0;
        const double slid = length(cloth.positions()[1].front() - start[1].front());
        const double drag = Behaviour{}.airDrag;
        const double pull = std::max(0.0, 981.0 * (std::sin(angle) - friction * std::cos(angle)));
        const double right = pull / (drag * drag) * (drag - 1.0 + std::exp(-drag));  // a second, held back by the air
        std::printf("      %.0f degrees down, friction %.2f: slid %.1f cm in a second, %.1f is right\n", slope, friction, slid, right);
        EXPECT((std::abs(slid - right) < 1.0 + 0.1 * right), "as far as its weight pulls it past its friction");
    }
}

// The two sides of a seam pass each other just before they meet. Cloth that counts as tangled there is no longer kept from
// the sleeve inside it. At one particle distance the last digit decides whether the two get caught in each other, so many are
// asked, and one or two may be.
TEST_CASE("two sleeves drawn shut at once, one over the other, end one inside the other, at nearly any distance between particles",
          "[slow]") {
    constexpr double arm = 5.0;
    constexpr double shirtRound = arm + 1.3;
    Document doc;
    const Fabric shirting{.name = "shirt",
                          .thickness = 0.03,
                          .weight = 120.0,
                          .stiffnessWarp = 4.0,
                          .stiffnessWeft = 3.0,
                          .stretchWarp = 1.5,
                          .stretchWeft = 3.0,
                          .stretchBias = 4.0};
    const Fabric suiting{.name = "jacket",
                         .thickness = 0.1,
                         .weight = 210.0,
                         .stiffnessWarp = 10.6,
                         .stiffnessWeft = 7.6,
                         .stretchWarp = 2.0,
                         .stretchWeft = 3.0,
                         .stretchBias = 4.0};
    const double jacketRound = shirtRound + apartWhenTouching(shirting.thickness, suiting.thickness) + 0.1;
    const auto sleeve = [&](const Fabric& fabric, double round) {
        const PanelId panel = doc.add(Panel{.name = fabric.name, .fabric = doc.add(fabric)});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * round, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    };
    sleeve(shirting, shirtRound), sleeve(suiting, jacketRound);
    constexpr int trials = 8;
    int clean = 0;
    int open = 0;
    for (int trial = 0; trial < trials; ++trial) {
        const double particles = 1.6 + 0.1 * trial;
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        // Bent round the arm, open underneath.
        Placement start = arranged(doc, mesh);
        for (std::size_t panel = 0; panel < 2; ++panel) {
            const double round = panel == 0 ? shirtRound : jacketRound;
            const double wide = round + (panel == 0 ? 1.0 : 2.0);
            for (std::size_t point = 0; point < start[panel].size(); ++point) {
                const Vec2 at = mesh.panels[panel].points[point];
                const double angle = (at.x - std::numbers::pi * round) / wide;
                start[panel][point] = {at.y - 12.0, 100.0 + wide * std::cos(angle), wide * std::sin(angle)};
            }
        }
        Cloth cloth(mesh, start);
        run(cloth, bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48)), 3.0);
        if (cloth.sewing()) {
            ++open;
        }
        if (crossings(mesh, cloth.positions()) == 0) {
            ++clean;
        }
    }
    std::printf("      a sleeve drawn shut over another: no cloth through cloth in %d of %d\n", clean, trials);
    EXPECT(open == 0, "both are shut");
    EXPECT(clean >= 6, "and no cloth goes through cloth");
}

TEST_CASE("cloth falls as fast as its weight and the air let it, alone and with other cloth close to it") {
    for (const int sheets : {1, 3}) {
        Document doc;
        const FabricId fabric = doc.add(Fabric{});
        for (int i = 0; i < sheets; ++i) {
            const PanelId sheet = doc.add(Panel{.name = "sheet", .fabric = fabric});
            doc.add(sheet, Rect{.width = 14_cm, .height = 14_cm});
            doc.arrange(sheet, Arrangement{.placed = true, .at = {0, 400.0 + 0.5 * i, 0}, .tilt = 90});
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        const Placement start = arranged(doc, mesh);
        Cloth cloth(mesh, start);
        run(cloth, Body{}, 0.75);
        const double drag = Behaviour{}.airDrag;
        const double seconds = 0.75;
        const double right = 981.0 / drag * (seconds - (1.0 - std::exp(-drag * seconds)) / drag);
        for (int i = 0; i < sheets; ++i) {
            const double fallen = start[i].front().y - cloth.positions()[i].front().y;
            std::printf("      sheet %d of %d fell %.1f cm in %.2f s, %.1f is right\n", i + 1, sheets, fallen, seconds, right);
            EXPECT((std::abs(fallen - right) < 0.03 * right), "as far as anything falls in that time");
        }
        EXPECT((crossings(mesh, cloth.positions()) == 0), "and none goes through another");
    }
}

TEST_CASE("pieces that only their seams draw together stay where they are as a whole: sewing pushes them nowhere") {
    // Two sheets whose seam folds almost right back, and a band across both. Their two sides meet at speed while the threads
    // are drawn in, and nothing else touches them.
    double furthest = 0.0;
    for (const double particles : {1.8, 1.9, 2.0, 2.2}) {
        Document doc;
        const PanelId band = doc.add(Panel{.name = "band"});
        const PanelId left = doc.add(Panel{.name = "left"});
        const PanelId right = doc.add(Panel{.name = "right"});
        const OpRef<Rect> strip = doc.add(band, Rect{.width = 24_cm, .height = 5_cm});
        const OpRef<Rect> one = doc.add(left, Rect{.width = 12_cm, .height = 12_cm});
        const OpRef<Rect> other = doc.add(right, Rect{.width = 12_cm, .height = 12_cm});
        doc.arrange(band, Arrangement{.placed = true, .at = {0, 402.5, 0}});
        doc.arrange(left, Arrangement{.placed = true, .at = {-7.5, 392.5, 0}});
        doc.arrange(right, Arrangement{.placed = true, .at = {7.5, 392.5, 0}});
        Seam between = Seam::between({left, one.right()}, {right, other.left()});
        between.fold = 170.0;
        doc.add(between);
        doc.add(
            Seam{.a = {{band, {strip.bottom(), 0.0}, {strip.bottom(), 0.5}, true}}, .b = {SeamStretch::whole({left, one.top()}, false)}});
        doc.add(Seam{.a = {{band, {strip.bottom(), 0.5}, {strip.bottom(), 1.0}, true}},
                     .b = {SeamStretch::whole({right, other.top()}, false)}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        const Placement start = arranged(doc, mesh);
        // The middle of the cloth's weight: each triangle's own middle counts as much as the triangle is large.
        const auto middle = [&mesh](const Placement& now) {
            Vec3 all;
            double weight = 0.0;
            for (std::size_t p = 0; p < now.size(); ++p) {
                for (const auto& [a, b, c] : mesh.panels[p].triangles) {
                    const std::vector<Vec2>& flat = mesh.panels[p].points;
                    const double area =
                        std::abs((flat[b].x - flat[a].x) * (flat[c].y - flat[a].y) - (flat[c].x - flat[a].x) * (flat[b].y - flat[a].y)) /
                        2.0;
                    all = all + (now[p][a] + now[p][b] + now[p][c]) * (area / 3.0), weight += area;
                }
            }
            return all * (1.0 / weight);
        };
        Cloth cloth(mesh, start);
        run(cloth, Body{}, 0.8);
        const Vec3 moved = middle(cloth.positions()) - middle(start);
        std::printf("      %.1f cm particles: %.2f cm sideways in 0.8 s\n", particles, std::hypot(moved.x, moved.z));
        furthest = std::max(furthest, std::hypot(moved.x, moved.z));
    }
    EXPECT(furthest < 0.2, "they fall, and drift nowhere");
}

TEST_CASE("cloth that goes through cloth falls with it: what holds the two together does not hold them up") {
    Document doc;
    for (const double tilt : {90.0, 0.0}) {
        const PanelId sheet = doc.add(Panel{.name = "sheet"});
        doc.add(sheet, Rect{.width = 14_cm, .height = 14_cm});
        doc.arrange(sheet, Arrangement{.placed = true, .at = {0, 400, tilt > 0.0 ? 0.7 : 0.0}, .tilt = tilt});
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement start = arranged(doc, mesh);
    REQUIRE(crossings(mesh, start) > 0);
    Cloth cloth(mesh, start);
    const auto height = [](const Placement& now) {
        double all = 0.0;
        double count = 0.0;
        for (const std::vector<Vec3>& panel : now) {
            for (const Vec3& at : panel) {
                all += at.y, ++count;
            }
        }
        return all / count;
    };
    run(cloth, Body{}, 0.5);
    const double drag = Behaviour{}.airDrag;
    const double seconds = 0.5;
    const double right = 981.0 / drag * (seconds - (1.0 - std::exp(-drag * seconds)) / drag);
    const double fallen = height(start) - height(cloth.positions());
    std::printf("      two sheets through each other fell %.1f cm in %.2f s, %.1f is right\n", fallen, seconds, right);
    EXPECT((std::abs(fallen - right) < 0.05 * right), "as far as anything falls in that time");
}

// #248
TEST_CASE("a sheet that falls in a heap under a heavy one never goes through itself, whatever the particles' distance") {
    // Stood on its edge, the light sheet folds up as it sinks, in folds as sharp as its triangles allow.
    for (const double particles : {1.9, 2.17, 2.3, 2.45, 2.6}) {
        Document doc;
        const PanelId light = doc.add(Panel{.name = "light", .particleDistance = particles});
        doc.add(light, Rect{.width = 30_cm, .height = 40_cm});
        const PanelId heavy =
            doc.add(Panel{.name = "heavy",
                          .particleDistance = particles,
                          .fabric = doc.add(Fabric{.name = "heavy", .weight = 2000.0, .stiffnessWarp = 300.0, .stiffnessWeft = 300.0})});
        doc.add(heavy, Rect{.width = 36_cm, .height = 30_cm});
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        Placement start(2);
        for (const Vec2 at : mesh.panels[0].points) {
            start[0].push_back({at.x - 15.0, 0.5 + 0.98 * at.y, 1.5 * std::sin(0.35 * at.y) + 0.3 * std::sin(0.4 * (at.x - 15.0))});
        }
        for (const Vec2 at : mesh.panels[1].points) {
            start[1].push_back({at.x - 18.0, 45.0, at.y - 15.0});
        }
        Cloth cloth(mesh, start);
        std::size_t most = 0;
        for (int tenth = 0; tenth < 30; ++tenth) {
            run(cloth, Body{}, 0.1);
            most = std::max(most, crossings(mesh, cloth.positions()));
        }
        double highest = 0.0;
        for (const Vec3& at : cloth.positions()[1]) {
            highest = std::max(highest, at.y);
        }
        std::printf("      a heap, particles %.2f cm: at most %zu crossings, %.1f cm high, stretch %.1f%%\n", particles, most, highest,
                    100 * worstStretch(mesh, cloth.positions()));
        EXPECT((cloth.sound() && highest < 25.0), "the light sheet has sunk under the heavy one");
        EXPECT((most == 0), "no cloth goes through cloth, on the way or at the end");
    }
}

// #248
TEST_CASE("a sheet folded in two and pressed by a heavy one does not go through itself") {
    Document doc;
    const PanelId light = doc.add(Panel{.name = "light"});
    doc.add(light, Rect{.width = 30_cm, .height = 40_cm});
    const PanelId heavy = doc.add(Panel{
        .name = "heavy", .fabric = doc.add(Fabric{.name = "heavy", .weight = 2000.0, .stiffnessWarp = 300.0, .stiffnessWeft = 300.0})});
    doc.add(heavy, Rect{.width = 36_cm, .height = 30_cm});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Placement start(2);
    constexpr double round = 1.0;
    constexpr double bent = pi * round / 2.0;  // the fold, half a turn of a circle, and half of the cloth in it
    for (const Vec2 at : mesh.panels[0].points) {
        const double x = at.x - 15.0;
        const double past = at.y - 20.0;
        if (std::abs(past) < bent) {
            start[0].push_back({x, 0.4 + round + round * std::sin(past / round), round * std::cos(past / round)});
        } else {
            start[0].push_back({x, past < 0.0 ? 0.4 : 0.4 + 2.0 * round, bent - std::abs(past)});
        }
    }
    for (const Vec2 at : mesh.panels[1].points) {
        start[1].push_back({at.x - 18.0, 3.4, at.y - 24.0});
    }
    Cloth cloth(mesh, start);
    std::size_t most = 0;
    for (int tenth = 0; tenth < 30; ++tenth) {
        run(cloth, Body{}, 0.1);
        most = std::max(most, crossings(mesh, cloth.positions()));
    }
    EXPECT((most == 0), "no cloth goes through cloth, on the way or at the end");
    EXPECT((cloth.sound() && cloth.fastest() < 5.0), "and it lies still");
}

TEST_CASE("cloth that goes through cloth is moved back out of it") {
    // A sheet held still in the air by its edges, and a smaller one arranged aslant through it.
    Document doc;
    const PanelId lower = doc.add(Panel{.name = "lower"});
    const OpRef<Rect> rect = doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
    const PanelId upper = doc.add(Panel{.name = "upper"});
    doc.add(upper, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(lower, Arrangement{.placed = true, .at = {0, 40, 0}, .tilt = 90});
    doc.arrange(upper, Arrangement{.placed = true, .at = {0, 41, 0}, .tilt = 60});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const auto& edge : {rect.top(), rect.bottom(), rect.left(), rect.right()}) {
        for (const uint32_t point : mesh.panels[0].along(edge)->points) {
            cloth.pin(0, point);
        }
    }
    const std::size_t through = crossings(mesh, cloth.positions());
    run(cloth, Body{}, 5.0);  // it comes out below the other at 3 seconds, and falls to the floor
    std::printf("      arranged through a sheet: %zu crossings; after five seconds %zu, fastest %.2f cm/s\n", through,
                crossings(mesh, cloth.positions()), cloth.fastest());
    EXPECT((through > 0), "the smaller sheet goes through the other");
    EXPECT((crossings(mesh, cloth.positions()) == 0), "and it comes back out");
    EXPECT((cloth.fastest() < 5.0), "and settles");
}

namespace {
// Two sheets hung by their upper edges, one `off` cm in front of the other and `beside` cm to its side. The lower part of the
// one in front leans back through the other, all of it from side to side.
struct ThroughAnother {
    Document doc;
    ClothMesh mesh;
    Placement at;
};
ThroughAnother lowerPartThrough(double beside,
                                double particles) {
    ThroughAnother made;
    const PanelId behind = made.doc.add(Panel{.name = "behind"});
    const PanelId front = made.doc.add(Panel{.name = "front"});
    made.doc.add(behind, Rect{.width = 24_cm, .height = 24_cm});
    made.doc.add(front, Rect{.width = 24_cm, .height = 24_cm});
    made.mesh = meshOf(made.doc, evaluate(made.doc), {.particleDistance = particles});
    made.at.resize(2);
    for (const Vec2 spot : made.mesh.panels[0].points) {
        made.at[0].push_back({spot.x, 100.0 + spot.y, 0.0});
    }
    for (const Vec2 spot : made.mesh.panels[1].points) {
        constexpr double hinge = 8.0;
        const double below = std::max(0.0, hinge - spot.y);
        made.at[1].push_back({spot.x + beside + 0.37, 100.23 + spot.y + below * (1.0 - std::cos(0.7)), 0.8 - below * std::sin(0.7)});
    }
    return made;
}
}  // namespace

TEST_CASE("the lower part of a sheet that hangs through another goes back in front of it, also where the two hang beside each other") {
    Body air;
    air.floor = noGround;
    for (const double beside : {0.0, 7.0}) {
        for (const double particles : {1.8, 2.0, 2.2}) {
            const ThroughAnother made = lowerPartThrough(beside, particles);
            Cloth cloth(made.mesh, made.at);
            for (uint32_t panel = 0; panel < 2; ++panel) {
                for (uint32_t i = 0; i < made.at[panel].size(); ++i) {
                    if (made.mesh.panels[panel].points[i].y > 24.0 - 0.01) {
                        cloth.pin(panel, i);
                    }
                }
            }
            const std::size_t through = crossings(made.mesh, cloth.positions());
            run(cloth, air, 1.0);
            double furthestBack = 1e9;
            for (const Vec3& spot : cloth.positions()[1]) {
                furthestBack = std::min(furthestBack, spot.z);
            }
            std::printf("      %.0f cm beside, %.1f cm particles: %zu crossings, after a second %zu, the front one at most %.1f cm back\n",
                        beside, particles, through, crossings(made.mesh, cloth.positions()), -furthestBack);
            EXPECT(through > 20, "it starts through the other");
            EXPECT((crossings(made.mesh, cloth.positions()) == 0), "nothing goes through any more");
            EXPECT(furthestBack > -1.0, "and it is in front");
        }
    }
}

TEST_CASE("a belt that a part of the tube under it has come over lies over all of the tube again: only two lines together cut it") {
    Document doc;
    const PanelId tube = doc.add(Panel{.name = "tube"});
    const PanelId belt = doc.add(Panel{.name = "belt"});
    const OpRef<Rect> round = doc.add(tube, Rect{.width = 40_cm, .height = 24_cm});
    const OpRef<Rect> strip = doc.add(belt, Rect{.width = 46_cm, .height = 5_cm});
    doc.add(Seam::between({tube, round.left()}, {tube, round.right()}));
    doc.add(Seam::between({belt, strip.left()}, {belt, strip.right()}));
    Body air;
    air.floor = noGround;
    for (const double particles : {1.8, 2.0, 2.2}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Placement at(2);
        const auto lay = [&](uint32_t panel, double width, double from, const auto& off) {
            for (const Vec2 spot : mesh.panels[panel].points) {
                const double angle = (spot.x / width - 0.5) * 2.0 * std::numbers::pi;
                at[panel].push_back({off(angle) * std::sin(angle), from + spot.y, off(angle) * std::cos(angle)});
            }
        };
        const double inner = 20.0 / std::numbers::pi;
        const double outer = 23.0 / std::numbers::pi;
        lay(0, 40.0, 100.0, [&](double) { return inner; });
        lay(1, 46.0, 107.5, [&](double angle) { return outer - 2.0 * std::clamp((1.0 - std::abs(angle)) / 0.4, 0.0, 1.0); });
        Cloth cloth(mesh, at);
        for (uint32_t i = 0; i < at[0].size(); ++i) {
            if (mesh.panels[0].points[i].y > 24.0 - 0.01) {
                cloth.pin(0, i);
            }
        }
        for (uint32_t i = 0; i < at[1].size(); ++i) {
            if (const double x = mesh.panels[1].points[i].x; x < 1.5 || x > 44.5) {
                cloth.pin(1, i);
            }
        }
        const std::size_t through = crossings(mesh, cloth.positions());
        run(cloth, air, 1.0);
        double inFront = 1e9;  // where the tube had come over the belt
        for (uint32_t i = 0; i < at[1].size(); ++i) {
            if (std::abs(mesh.panels[1].points[i].x - 23.0) < 3.0) {
                inFront = std::min(inFront, std::hypot(cloth.positions()[1][i].x, cloth.positions()[1][i].z));
            }
        }
        std::printf("      %.1f cm particles: %zu crossings, after a second %zu; the belt %.1f cm from the middle at least\n", particles,
                    through, crossings(mesh, cloth.positions()), inFront);
        EXPECT(through > 5, "the tube starts through the belt");
        EXPECT((crossings(mesh, cloth.positions()) == 0), "nothing goes through any more");
        EXPECT(inFront > inner - 0.1, "and the belt is outside there too");
    }
}

TEST_CASE("a skirt that hangs on a cone goes on to the last digit when it is made again as it is, over the same body found anew") {
    // What the solver found on the body in one step is not remembered in the next: made again, the skirt rested on other places of
    // the cone than before, and slipped along it.
    const BodySurface cone = tests::limb({0, 60, 0}, {0, 110, 0}, 16.0, 8.0, 48);
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 62_cm, .height = 24_cm});
    doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Placement at(1);
    const double round = 62.0 / (2.0 * std::numbers::pi);
    for (const Vec2 spot : mesh.panels[0].points) {
        at[0].push_back({round * std::sin(spot.x / round), 90.0 + spot.y, round * std::cos(spot.x / round)});
    }
    const Body body = bodyFrom(cone);
    const Body same = bodyFrom(cone);
    Cloth hangs(mesh, at);
    run(hangs, body, 4.0);
    REQUIRE(!hangs.sewing());
    Going going;
    hangs.going(going);
    Cloth again = Cloth::resumed(mesh, hangs.positions(), hangs.time(), true, going);
    run(hangs, body, 1.0), run(again, same, 1.0);
    double most = 0.0;
    for (std::size_t i = 0; i < at[0].size(); ++i) {
        most = std::max(most, length(hangs.positions()[0][i] - again.positions()[0][i]));
    }
    std::printf("      made again, the skirt is %.6f cm from where it would have been\n", most);
    EXPECT(most == 0.0, "every particle is at the same place");
}

TEST_CASE("cloth caught on the wrong side goes on as it hung when it is made again from its places, as when its project is opened") {
    // A pressed pleat, held at both ends, whose layers change places halfway down: what was pushed back in vain is not pushed at
    // full strength again, and is looked for at the same moments. At these particle distances it still moves, by up to 0.8 cm
    // elsewhere when something of that is forgotten.
    Body air;
    air.floor = noGround;
    double apart = 0.0;
    double through = 0.0;
    const std::vector<double> distances{1.5708, 1.7479, 1.7792, 1.8417, 1.8833, 1.9771};
    for (const double particles : distances) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "pleat"});
        const OpRef<Rect> cloth = doc.add(panel, Rect{.width = 26_cm, .height = 24_cm});
        for (const auto& [x, angle] : {std::pair{10.0, -180.0}, std::pair{16.0, 180.0}}) {
            const auto line = doc.add(
                panel,
                LineBetween{.from = cloth.bottomLeft(), .fromOffset = {Expr(x), 0_cm}, .to = cloth.topLeft(), .toOffset = {Expr(x), 0_cm}});
            doc.add(panel, Crease{.line = line.line(), .angle = Expr(angle)});
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Placement at(1);
        for (const Vec2 spot : mesh.panels[0].points) {
            const double side = 0.5 * std::clamp((spot.y - 10.0) / 5.0, -1.0, 1.0);
            if (spot.x > 16.0) {
                at[0].push_back({spot.x - 12.0, 100.0 + spot.y, -2.0 * side});
            } else if (spot.x > 10.0) {
                at[0].push_back({20.0 - spot.x, 100.0 + spot.y, -side * (spot.x - 10.0) / 3.0});
            } else {
                at[0].push_back({spot.x, 100.0 + spot.y, 0.0});
            }
        }
        const auto pin = [&](Cloth& one) {
            for (uint32_t i = 0; i < at[0].size(); ++i) {
                if (const double y = mesh.panels[0].points[i].y; y < 0.01 || y > 24.0 - 0.01) {
                    one.pin(0, i);
                }
            }
        };
        Cloth hangs(mesh, at);
        pin(hangs);
        run(hangs, air, 4.0);
        through += static_cast<double>(crossings(mesh, hangs.positions())) / static_cast<double>(distances.size());
        Going going;
        hangs.going(going);
        Cloth again = Cloth::resumed(mesh, hangs.positions(), hangs.time(), true, going);
        pin(again);
        run(hangs, air, 2.0), run(again, air, 2.0);
        double most = 0.0;
        for (std::size_t i = 0; i < at[0].size(); ++i) {
            most = std::max(most, length(hangs.positions()[0][i] - again.positions()[0][i]));
        }
        apart += most / static_cast<double>(distances.size());
    }
    std::printf("      pleats caught at %.0f places by the mean: made again they end %.3f cm from where they would have\n", through, apart);
    EXPECT(through > 10.0, "they are caught");
    EXPECT(apart < 0.001, "and stay as they are");
}

TEST_CASE("a pressed pleat whose lower half starts on the wrong side draws itself out") {
    // It is held at its upper edge alone, and half way down its layers go through each other.
    Body air;
    air.floor = noGround;
    int free = 0;
    const std::vector<double> distances{0.97, 1.01, 1.55, 1.7, 1.85, 2.0, 2.15, 2.3};  // fine cloth stayed caught where coarse did not
    for (const double particles : distances) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "pleat"});
        const OpRef<Rect> cloth = doc.add(panel, Rect{.width = 26_cm, .height = 24_cm});
        for (const auto& [x, angle] : {std::pair{10.0, -180.0}, std::pair{16.0, 180.0}}) {
            const auto line = doc.add(
                panel,
                LineBetween{.from = cloth.bottomLeft(), .fromOffset = {Expr(x), 0_cm}, .to = cloth.topLeft(), .toOffset = {Expr(x), 0_cm}});
            doc.add(panel, Crease{.line = line.line(), .angle = Expr(angle)});
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Placement at(1);
        for (const Vec2 spot : mesh.panels[0].points) {
            const double folded = std::clamp((spot.x - 10.0) / 6.0, 0.0, 1.0);
            const double order = 0.5 * std::clamp((spot.y - 10.0) / 5.0, -1.0, 1.0);
            at[0].push_back({spot.x - 12.0 * folded, 100.0 + spot.y, -2.0 * order * folded});
        }
        Cloth hangs(mesh, at);
        for (uint32_t i = 0; i < at[0].size(); ++i) {
            if (mesh.panels[0].points[i].y > 24.0 - 0.01) {
                hangs.pin(0, i);
            }
        }
        REQUIRE(crossings(mesh, at) > 0);
        run(hangs, air, 6.0);
        free += crossings(mesh, hangs.positions()) == 0 ? 1 : 0;
    }
    std::printf("      caught pleats that are free after 6 seconds: %d of %zu\n", free, distances.size());
    EXPECT(std::cmp_equal(free, distances.size()), "none stays caught");
}

TEST_CASE("two sheets through each other fall, and do not hang in the air") {
    Body air;
    air.floor = noGround;
    const ThroughAnother made = lowerPartThrough(0.0, 2.0);
    const auto falls = [&](const Placement& at) {
        Cloth cloth(made.mesh, at);
        run(cloth, air, 0.3);
        double way = 0.0;
        for (std::size_t i = 0; i < at[1].size(); ++i) {
            way += (at[1][i].y - cloth.positions()[1][i].y) / static_cast<double>(at[1].size());
        }
        return way;
    };
    Placement apart = made.at;
    for (Vec3& spot : apart[0]) {
        spot.z -= 30.0;
    }
    const double crossed = falls(made.at);
    const double alone = falls(apart);
    std::printf("      in 0.3 s one sheet falls %.1f cm, and through another %.1f cm\n", alone, crossed);
    EXPECT(alone > 30.0, "alone it falls");
    EXPECT(crossed > 0.6 * alone, "crossed it falls too: without its speed it fell 5 cm of 34");
}

//----------------------------------------------------------------------------
// Seams drawn closed, and those left open.

TEST_CASE("seams pull panels together") {
    // A front and a back, facing each other 20 cm apart, sewn down both sides.
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    doc.add(Seam::between({front, frontRect.left()}, {back, backRect.right()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 10}});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 100, -10}, .turn = 180});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    cloth.pin(0, mesh.panels[0].along(frontRect.top())->points.back());  // hold the front up by its two top corners
    cloth.pin(0, mesh.panels[0].along(frontRect.top())->points.front());
    const auto widestGap = [&] {
        double gap = 0.0;
        for (const Stitch& s : mesh.stitches) {
            gap = std::max(gap, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
        }
        return gap;
    };
    EXPECT((std::abs(widestGap() - 20.0) < 1e-9 && mesh.stitches.size() == 32), "the stitches start 20 cm long");
    run(cloth, Body{}, 0.2);
    EXPECT((widestGap() < 1.0), "they are pulled together in a fraction of a second");
    run(cloth, Body{}, 4.0);
    std::printf("      sewn: widest stitch %.3f cm, fastest %.2f cm/s, stretch %.1f%%\n", widestGap(), cloth.fastest(),
                100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound() && widestGap() < 0.1), "and end up closed");
    double lowestBack = 1e9;
    for (const Vec3& p : cloth.positions()[1]) {
        lowestBack = std::min(lowestBack, p.y);
    }
    EXPECT((lowestBack > 60.0), "the back hangs from the front instead of falling to the floor");
    EXPECT((worstStretch(mesh, cloth.positions()) < 0.05), "without stretching");
}

TEST_CASE(
    "seams are drawn in from rest, faster and faster, and all are shut at the same moment: a small panel far away as a large one near") {
    // A front and a back facing each other 20 cm apart, sewn down one side, and a small band in front of the front, sewn to its top.
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 30_cm, .height = 40_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 30_cm, .height = 40_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 30_cm, .height = 3_cm});
    doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    doc.add(Seam::between({front, frontRect.top()}, {band, bandRect.bottom()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 10}});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 100, -10}, .turn = 180});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 130, 50}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const auto widestGap = [&](bool ofBand) {
        double gap = 0.0;
        for (const Stitch& s : mesh.stitches) {
            if ((s.panelA == 2 || s.panelB == 2) == ofBand) {
                gap = std::max(gap, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
            }
        }
        return gap;
    };
    const double near = widestGap(false);
    const double far = widestGap(true);
    REQUIRE(far > 1.5 * near);
    run(cloth, Body{}, 8.0 / 60.0);
    const double nearLeft = widestGap(false) / near;
    const double farLeft = widestGap(true) / far;
    std::printf("      %.1f and %.1f cm open; after 8 steps %.0f %% and %.0f %% of it left\n", near, far, 100 * nearLeft, 100 * farLeft);
    EXPECT((std::abs(nearLeft - farLeft) < 0.05), "both have come as large a part of their way");
    run(cloth, Body{}, 4.0 / 60.0);
    const double then = widestGap(true) / far;
    EXPECT((1.0 - farLeft < 2.0 * (farLeft - then) && farLeft > 0.6),
           "in the first eight steps less than twice as far as in the next four: it gathers speed");
    run(cloth, Body{}, 0.2);
    EXPECT((!cloth.sewing() && widestGap(false) < 0.2 && widestGap(true) < 0.2), "0.4 seconds after the start both are shut");
}

TEST_CASE(
    "a seam's fold that opens is folded at the seam's upper end and round at its lower end, as cloth: a tube sewn of a front and a back round a limb",
    "[slow]") {
    // A front and a back of 20 cm, sewn down both sides, round an upright limb 31 cm about: 9 cm to spare.
    // How far open the cloth is at the seams, front to back, near their upper ends and near their lower ends:
    // 180 degrees is flat, 0 folded shut.
    struct Open {
        double upper = 0.0, lower = 0.0;
    };
    const auto tube = [](double fold, double opens) {
        Document doc;
        doc.set(FabricId{},
                Fabric{.stiffnessWarp = 8.0, .stiffnessWeft = 8.0});  // how far a fold bends the cloth beside it goes by how stiff that is
        const PanelId front = doc.add(Panel{.name = "front"});
        const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
        for (Seam seam : {Seam::between({front, frontRect.right()}, {back, backRect.left()}),
                          Seam::between({back, backRect.right()}, {front, frontRect.left()})}) {
            seam.fold = fold, seam.opens = opens;
            doc.add(seam);
        }
        doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 8}});
        doc.arrange(back, Arrangement{.placed = true, .at = {0, 100, -8}, .turn = 180});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        for (const uint32_t point : mesh.panels[0].along(frontRect.top())->points) {
            cloth.pin(0, point);
        }
        for (const uint32_t point : mesh.panels[1].along(backRect.top())->points) {
            cloth.pin(1, point);
        }
        const Body limb = bodyFrom(tests::limb({0, 60, 0}, {0, 130, 0}, 5, 5, 48));
        run(cloth, limb, 5.0);
        // From a stitch's particle to the particle of its panel 3 cm in from the seam at the same height.
        const auto inFrom = [&](uint32_t panel, uint32_t point) {
            const PanelMesh& flat = mesh.panels[panel];
            const Vec2 at = flat.points[point];
            const Vec2 aim{at.x < 10.0 ? at.x + 3.0 : at.x - 3.0, at.y};
            uint32_t nearest = 0;
            for (uint32_t k = 0; k < flat.points.size(); ++k) {
                if (length(flat.points[k] - aim) < length(flat.points[nearest] - aim)) {
                    nearest = k;
                }
            }
            return normalized(cloth.positions()[panel][nearest] - cloth.positions()[panel][point]);
        };
        Open open;
        int upper = 0;
        int lower = 0;
        for (const Stitch& s : mesh.stitches) {
            const double up = mesh.panels[s.panelA].points[s.pointA].y;
            const double angle = degrees(std::acos(std::clamp(dot(inFrom(s.panelA, s.pointA), inFrom(s.panelB, s.pointB)), -1.0, 1.0)));
            if (up > 18.0 && up < 26.0) {
                open.upper += angle, ++upper;
            }
            if (up > 2.0 && up < 10.0) {
                open.lower += angle, ++lower;
            }
        }
        REQUIRE((upper > 0 && lower > 0));
        return Open{open.upper / upper, open.lower / lower};
    };
    const Open plain = tube(0.0, 0.0);
    const Open pressed = tube(-180.0, 0.0);
    const Open opening = tube(-180.0, 180.0);
    std::printf(
        "      the tube is open at its seams, upper end and lower end: %.1f and %.1f degrees with no fold, %.1f and %.1f folded right back, %.1f and %.1f with a fold that opens\n",
        plain.upper, plain.lower, pressed.upper, pressed.lower, opening.upper, opening.lower);
    EXPECT((pressed.upper < plain.upper - 15.0 && pressed.lower < plain.lower),
           "a seam folded right back keeps the cloth folded, as far as the limb inside lets it, to its lower end");
    EXPECT((opening.lower > pressed.lower + 30.0), "a fold that opens lets the cloth open towards the seam's lower end");
    EXPECT((plain.upper > 100.0 && plain.lower > 100.0), "with no fold the cloth goes round at the seam, as it does beside it");
}

// #100
TEST_CASE("a dart whose legs are sewn to each other is drawn shut: straight, concave and convex ones",
          "[slow]") {
    for (const Dart::Legs legs : {Dart::Legs::Straight, Dart::Legs::Concave, Dart::Legs::Convex}) {
        // A skirt's back, 40 cm at the waist, with a dart 4 cm wide and 12 cm deep in the middle of it.
        Document doc;
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<Rect> rect = doc.add(back, Rect{.width = 40_cm, .height = 30_cm});
        const OpRef<Dart> dart =
            doc.add(back, Dart{.at = {rect.top(), 20_cm}, .width = 4_cm, .height = 12_cm, .legs = legs, .bow = 0.5_cm});
        doc.add(Seam::between({back, dart.firstLeg()}, {back, dart.secondLeg()}));
        // Tilted, so that its weight pulls it out of its own plane: a cloth that stays flat cannot close a dart without stretching.
        doc.arrange(back, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 60});
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        // Held up by one corner, so that the cloth is free to rise into a cone about the dart's tip.
        cloth.pin(0, mesh.panels[0].along(rect.top())->points.front());
        const auto widestGap = [&] {
            double gap = 0.0;
            for (const Stitch& s : mesh.stitches) {
                gap = std::max(gap, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
            }
            return gap;
        };
        EXPECT((mesh.stitches.size() >= 10), "the legs are stitched to each other all the way down");
        EXPECT_NEAR(widestGap(), 4.0, "the stitches start as long as the dart is wide");
        run(cloth, Body{}, 5.0);
        // How much the cloth about the dart is stretched: within 8 cm of its middle line, away from the corner that carries the weight.
        double stretch = 0.0;
        for (const auto& t : mesh.panels[0].triangles) {
            for (int i = 0; i < 3; ++i) {
                const Vec2 a = mesh.panels[0].points[t[i]];
                const Vec2 b = mesh.panels[0].points[t[(i + 1) % 3]];
                if (std::abs(a.x - 20.0) > 8.0 || std::abs(b.x - 20.0) > 8.0) {
                    continue;
                }
                stretch = std::max(
                    stretch,
                    length(cloth.positions()[0][t[(i + 1) % 3]] - cloth.positions()[0][t[i]]) / std::hypot(b.x - a.x, b.y - a.y) - 1.0);
            }
        }
        std::printf("      dart, legs %d: widest stitch %.3f cm, stretch about it %.1f%%\n", static_cast<int>(legs), widestGap(),
                    100 * stretch);
        EXPECT((cloth.sound() && widestGap() < 0.1), "and end up closed");
        EXPECT((!cloth.sewing() && cloth.openSeams().empty()), "no seam is left open");
        EXPECT((stretch < 0.10), "and no edge about it is stretched by more than 10%");
    }
}

TEST_CASE("a dart inside a panel whose legs are sewn to each other is drawn shut: straight, concave and convex ones",
          "[slow]") {
    for (const Dart::Legs legs : {Dart::Legs::Straight, Dart::Legs::Concave, Dart::Legs::Convex}) {
        // A shirt's back, 40 cm wide and 50 cm long, with a waist dart 3 cm wide in the middle of it: 14 cm up and 12 cm down.
        Document doc;
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<Rect> rect = doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
        const OpRef<Dart> dart = doc.add(back, Dart{.at = {rect.bottom(), 20_cm},
                                                    .width = 3_cm,
                                                    .height = 26_cm,
                                                    .depth = 1_cm,
                                                    .legs = legs,
                                                    .bow = 0.3_cm,
                                                    .fromEdge = 22_cm,
                                                    .tail = -1_cm});
        doc.add(Seam{.a = {SeamStretch::whole({back, dart.firstTailLeg()}), SeamStretch::whole({back, dart.firstLeg()})},
                     .b = {SeamStretch::whole({back, dart.secondTailLeg()}, false), SeamStretch::whole({back, dart.secondLeg()}, false)}});
        // Tilted, so that its weight pulls it out of its own plane: a cloth that stays flat cannot close a dart without stretching.
        doc.arrange(back, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 60});
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 1_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        cloth.pin(0, mesh.panels[0].along(rect.top())->points.front());
        const auto widestGap = [&] {
            double gap = 0.0;
            for (const Stitch& s : mesh.stitches) {
                gap = std::max(gap, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
            }
            return gap;
        };
        EXPECT((mesh.stitches.size() >= 20), "the legs are stitched to each other from the tail to the tip");
        EXPECT_NEAR(widestGap(), 3.0, "the stitches start as long as the dart is wide");
        run(cloth, Body{}, 5.0);
        // How much the cloth about the dart is stretched: within 8 cm of its middle line, away from the corner that carries the weight.
        double stretch = 0.0;
        for (const auto& t : mesh.panels[0].triangles) {
            for (int i = 0; i < 3; ++i) {
                const Vec2 a = mesh.panels[0].points[t[i]];
                const Vec2 b = mesh.panels[0].points[t[(i + 1) % 3]];
                if (std::abs(a.x - 20.0) > 8.0 || std::abs(b.x - 20.0) > 8.0) {
                    continue;
                }
                stretch = std::max(
                    stretch,
                    length(cloth.positions()[0][t[(i + 1) % 3]] - cloth.positions()[0][t[i]]) / std::hypot(b.x - a.x, b.y - a.y) - 1.0);
            }
        }
        std::printf("      dart inside, legs %d: widest stitch %.3f cm, stretch about it %.1f%%\n", static_cast<int>(legs), widestGap(),
                    100 * stretch);
        EXPECT((cloth.sound() && widestGap() < 0.1), "and end up closed");
        EXPECT((!cloth.sewing() && cloth.openSeams().empty()), "no seam is left open");
        EXPECT((stretch < 0.10), "and no edge about it is stretched by more than 10%");
    }
}

TEST_CASE("a seam that cannot close is reported as left open, with how far apart it stayed") {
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
    for (const uint32_t panel : {0U, 1U}) {
        for (uint32_t point = 0; point < mesh.panels[panel].points.size(); ++point) {
            cloth.pin(panel, point);
        }
    }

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

TEST_CASE("cloth at rest does not move when a seam elsewhere is given up") {
    // A sheet lies on a ball. A metre away two pinned pieces are 6 cm apart, and the seam between them cannot close.
    // Beside it a pair with a seam of its own, which closes at once, hangs from its two outer corners.
    Document doc;
    const auto piece = [&](double width, double height, Vec3 at, double tilt) {
        const PanelId panel = doc.add(Panel{});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = width, .height = height});
        doc.arrange(panel, Arrangement{.placed = true, .at = at, .tilt = tilt});
        return std::pair{panel, rect};
    };
    piece(26, 26, {0.3, 108.6, 0.2}, -90);
    const auto [a, left] = piece(6, 10, {94, 100, 0}, 0);
    const auto [b, right] = piece(6, 10, {106, 100, 0}, 0);
    const auto [c, one] = piece(10, 20, {-100, 100, 0}, 0);
    const auto [d, other] = piece(10, 20, {-89, 100, 0}, 0);
    doc.add(Seam::between({a, left.right()}, {b, right.left()}));
    doc.add(Seam::between({c, one.right()}, {d, other.left()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t panel : {1U, 2U}) {
        for (uint32_t point = 0; point < mesh.panels[panel].points.size(); ++point) {
            cloth.pin(panel, point);
        }
    }
    for (const uint32_t panel : {3U, 4U}) {
        for (uint32_t point = 0; point < mesh.panels[panel].points.size(); ++point) {
            if (cloth.positions()[panel][point].y > 109.9 && std::abs(cloth.positions()[panel][point].x + 94.5) > 10.0) {
                cloth.pin(panel, point);
            }
        }
    }
    const Body ball = bodyFrom(tests::limb({0, 100, 0}, {0, 100, 0}, 8, 8, 48));

    run(cloth, ball, 1.0);
    EXPECT((cloth.sewing() && cloth.draped() == std::vector<std::uint32_t>{3, 4}),
           "the pair whose seam is shut is draped, while the other is still being sewn");
    while (cloth.sewing()) {
        cloth.step(ball);
    }
    const Placement lay = cloth.positions();
    run(cloth, ball, 1.0);
    REQUIRE(cloth.sound());
    double moved = 0.0;
    for (std::size_t i = 0; i < lay[0].size(); ++i) {
        moved = std::max(moved, length(cloth.positions()[0][i] - lay[0][i]));
    }
    CAPTURE(moved);
    EXPECT(moved < 0.01, "the sheet on the ball stays where it lies");
}

TEST_CASE("a stitch left a little open when sewing ended is not drawn in again after a change: the garment is not sewn again") {
    // Two panels side by side, every particle pinned, their sewn edges 3 mm apart: sewing ends with the seam that
    // little open, as cloth round a stitch can hold it. Sewn again after every change, a draped skirt was held up
    // and its band sprang up the body.
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 0}});
    doc.arrange(back, Arrangement{.placed = true, .at = {20.3, 100, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t panel : {0U, 1U}) {
        for (uint32_t point = 0; point < mesh.panels[panel].points.size(); ++point) {
            cloth.pin(panel, point);
        }
    }
    run(cloth, Body{}, 4.0);
    REQUIRE(!cloth.sewing());

    const Cloth carried = Cloth::continued(mesh, arranged(doc, mesh), cloth, mesh);
    EXPECT((!carried.sewing() && carried.openSeams().empty()), "after a change the seam is as closed as it was");
    const Cloth unfinished = Cloth::resumed(mesh, cloth.positions(), cloth.time(), false);
    const Cloth carriedWhileSewing = Cloth::continued(mesh, arranged(doc, mesh), unfinished, mesh);
    EXPECT(carriedWhileSewing.sewing(), "while it is still being sewn, it is sewn on");

    // Draped cloth goes on moving after sewing has ended: a stitch pulled a little further open is still closed.
    const uint32_t onTheSeam = mesh.panels[1].along(backRect.left())->points[3];
    const Vec3 there = cloth.positions()[1][onTheSeam];
    cloth.hold(1, onTheSeam, there + Vec3{0.6, 0, 0});
    run(cloth, Body{}, 0.5);
    cloth.letGo();
    REQUIRE((!cloth.sewing() && cloth.openSeams().empty()));
    const Cloth carriedLater = Cloth::continued(mesh, arranged(doc, mesh), cloth, mesh);
    EXPECT((!carriedLater.sewing() && carriedLater.openSeams().empty()), "a stitch that opened after sewing ended is as closed as it was");
}

TEST_CASE("cloth that goes through cloth, draped again as it was, is pushed out as hard as before, and given up as soon") {
    // Sewn to each other along their upper edges, the two stay through each other.
    Document doc;
    const PanelId one = doc.add(Panel{.name = "sheet"});
    const PanelId other = doc.add(Panel{.name = "sheet"});
    const OpRef<Rect> its = doc.add(one, Rect{.width = 20_cm, .height = 20_cm});
    const OpRef<Rect> ours = doc.add(other, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(one, Arrangement{.placed = true, .at = {0, 20, 0}});
    doc.arrange(other, Arrangement{.placed = true, .at = {0, 20, 0}, .turn = 90});
    doc.add(Seam::between({one, its.top()}, {other, ours.top()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    Cloth cloth(mesh, arranged(doc, mesh));
    for (int step = 0; step < 60; ++step) {
        cloth.step(Body{});
    }
    Going going;
    cloth.going(going);
    REQUIRE(going.pushedOut.leftSome > 30);
    REQUIRE(going.pushedOut.between < 1.0);
    Going again;
    Cloth::resumed(mesh, cloth.positions(), cloth.time(), true, going).going(again);
    EXPECT((again.pushedOut == going.pushedOut && again.eagerness == going.eagerness), "with all that came of it so far");
}

TEST_CASE("a seam left open is no longer reported once it closes") {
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

TEST_CASE("a front with creases folded right back, sewn to a band as long as it shows, hangs from it with every stitch closed",
          "[slow]") {
    // 60 cm wide, three knife pleats 3 cm deep (a crease at 12 and 15, 27 and 30, 42 and 45) lay 18 cm over itself: 42 cm show.
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 60_cm, .height = 30_cm});
    const auto fold = [&](double at, double angle) {
        const OpRef<LineBetween> line = doc.add(front, LineBetween{.from = frontRect.bottomLeft(),
                                                                   .fromOffset = {Expr(at), 0_cm},
                                                                   .to = frontRect.topLeft(),
                                                                   .toOffset = {Expr(at), 0_cm}});
        doc.add(front, Crease{.line = line.line(), .angle = angle});
    };
    for (const double at : {12.0, 27.0, 42.0}) {
        fold(at, -180.0), fold(at + 3.0, 180.0);
    }
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 42_cm, .height = 4_cm});
    doc.add(Seam::between({band, bandRect.bottom()}, {front, frontRect.top()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 0}});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 104, 0}});
    // A pleat's corner is caught now and then: at 4 of 24 particle distances one edge was stretched by more than the 12% that
    // all of them keep to on average.
    constexpr int distances = 4;
    double stretched = 0.0;
    for (int n = 0; n < distances; ++n) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.4 + 0.2 * n / (distances - 1)});
        Cloth cloth(mesh, arranged(doc, mesh));
        for (const uint32_t point : mesh.panels[1].along(bandRect.top())->points) {
            cloth.pin(1, point);
        }
        run(cloth, Body{}, 8.0);
        double widest = 0.0;
        for (const Stitch& s : mesh.stitches) {
            widest = std::max(widest, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
        }
        std::printf("      creased front sewn to a band: %zu stitches, widest %.3f cm, fastest %.2f cm/s, stretch %.1f%%\n",
                    mesh.stitches.size(), widest, cloth.fastest(), 100 * worstStretch(mesh, cloth.positions()));
        EXPECT((cloth.sound() && !mesh.stitches.empty()), "every position is still a number, and there are stitches");
        EXPECT((widest < 0.5), "every stitch ends up closed, the layers of a pleat sewn into one place of the band");
        // Cloth pressed by creases stretches a little by itself (the pinned pleats of the test above 6%); sewn by the flat pairing it is 38%.
        stretched += worstStretch(mesh, cloth.positions());
    }
    EXPECT((stretched / distances < 0.12), "and no edge is stretched by more than 12%, on average");
}

//----------------------------------------------------------------------------
// A drape kept through changes of the
// pattern.

TEST_CASE("cloth stays draped when the pattern changes") {
    // A cloth hanging over a ball; then the pattern is made wider.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 50_cm, .height = 50_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 0}, .tilt = 90});
    const Body ball = bodyFrom(tests::limb({0, 50, 0}, {0, 50, 0}, 15, 15, 48));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const auto start = arranged(doc, mesh);
    Cloth cloth(mesh, start);
    run(cloth, ball, 3.0);
    const auto heights = [](const Cloth& c, std::size_t which = 0) {
        std::pair<double, double> range{1e9, -1e9};
        for (const Vec3& p : c.positions()[which]) {
            range = {std::min(range.first, p.y), std::max(range.second, p.y)};
        }
        return range;
    };
    const auto draped = heights(cloth);

    // The same pattern again changes nothing.
    const Cloth same = Cloth::continued(mesh, arranged(doc, mesh), cloth, mesh);
    double moved = 0.0;
    for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) {
        moved = std::max(moved, length(same.positions()[0][i] - cloth.positions()[0][i]));
    }
    EXPECT((moved < 1e-9 && same.time() == cloth.time()), "carried over to the same pattern, every particle stays where it is");

    // Wider by 12 cm: the cloth there was stays draped, and a panel sewn to
    // nothing grows about its middle: a new strip continues from each side.
    doc.set(rect, &Rect::width, 62_cm);
    const ClothMesh wider = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth carried = Cloth::continued(wider, arranged(doc, wider), cloth, mesh);
    const auto after = heights(carried);
    std::printf("      draped y %.1f..%.1f; carried to the wider pattern y %.1f..%.1f\n", draped.first, draped.second, after.first,
                after.second);
    EXPECT((carried.positions()[0].size() > cloth.positions()[0].size()), "the wider pattern has more particles");
    EXPECT((std::abs(after.second - draped.second) < 0.5), "its middle is still resting on the ball, not back in the air");
    EXPECT((after.first < 55.0), "and its sides still hang");
    EXPECT((carried.time() == cloth.time()), "time carries on");
    // Particles at spots that had a particle before are exactly where those were.
    int shared = 0;
    double off = 0.0;
    for (std::size_t n = 0; n < wider.panels[0].points.size(); ++n) {
        for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) {
            if (std::hypot(mesh.panels[0].points[i].x - (wider.panels[0].points[n].x - 6.0),
                           mesh.panels[0].points[i].y - wider.panels[0].points[n].y) < 1e-9) {
                ++shared;
                off = std::max(off, length(carried.positions()[0][n] - cloth.positions()[0][i]));
            }
        }
    }
    EXPECT((shared > 300 && off < 1e-9), "particles at the same spot from the middle are exactly where they were");
    run(carried, ball, 2.0);
    double deepest = 1e9;
    for (const Vec3& p : carried.positions()[0]) {
        deepest = std::min(deepest, distanceTo(ball, p));
    }
    std::printf("      two seconds on: stretch %.1f%%, nearest to the ball %.2f cm, fastest %.2f cm/s\n",
                100 * worstStretch(wider, carried.positions()), deepest, carried.fastest());
    EXPECT((carried.sound() && deepest > 0.2), "it settles again, whole and outside the ball");

    // The longest side is at the tip of a fold, and where the folds fall hangs on the last digits: 1 start in 100 ends over
    // 4 %. So the middle one of five, each from a hair higher than the one before it, and none far over it.
    std::array<double, 5> stretch{worstStretch(wider, carried.positions())};
    for (std::size_t n = 1; n < stretch.size(); ++n) {
        auto higher = start;
        for (Vec3& p : higher[0]) {
            p.y += 1e-6 * static_cast<double>(n);
        }
        Cloth other(mesh, higher);
        run(other, ball, 3.0);
        Cloth again = Cloth::continued(wider, arranged(doc, wider), other, mesh);
        run(again, ball, 2.0);
        REQUIRE(again.sound());
        stretch[n] = worstStretch(wider, again.positions());
    }
    std::ranges::sort(stretch);
    std::printf("      five starts: stretch %.1f, %.1f, %.1f, %.1f and %.1f%%\n", 100 * stretch[0], 100 * stretch[1], 100 * stretch[2],
                100 * stretch[3], 100 * stretch[4]);
    EXPECT((stretch[2] < 0.04 && stretch[4] < 0.08), "and hardly stretched");

    // A second panel added later starts where it is arranged; the first stays draped.
    const PanelId extra = doc.add(Panel{.name = "extra"});
    doc.add(extra, Rect{.width = 10_cm, .height = 10_cm});
    doc.arrange(extra, Arrangement{.placed = true, .at = {80, 120, 0}});
    const ClothMesh two = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Cloth withExtra = Cloth::continued(two, arranged(doc, two), carried, wider);
    EXPECT((std::abs(heights(withExtra, 1).second - 125.0) < 1e-9), "a new panel starts where it is arranged");
    EXPECT((std::abs(heights(withExtra, 0).second - heights(carried).second) < 1e-6), "while the first stays draped");
    // Carried through space while it hangs: a quarter turn and 30 cm up. It
    // goes as a whole, drape and all; nothing starts again.
    const Arrangement was = doc.get(panel).arrangement;
    Arrangement now = was;
    now.at.y += 30.0;
    now.turn += 90.0;
    const Motion motion{.before = was, .after = now};
    const Cloth carriedOff = Cloth::continued(two, arranged(doc, two), withExtra, two, {Moved{panel, motion}});
    double furthest = 0.0;
    for (std::size_t i = 0; i < two.panels[0].points.size(); ++i) {
        furthest = std::max(furthest, length(carriedOff.positions()[0][i] - motion(withExtra.positions()[0][i])));
    }
    EXPECT((furthest < 1e-9), "a panel carried through space takes its drape with it");
    EXPECT((std::abs(heights(carriedOff, 0).second - (heights(withExtra, 0).second + 30.0)) < 1e-9), "30 cm higher, as it was carried");
    const Vec3 sideways = motion.turned({1, 0, 0});
    EXPECT((std::abs(sideways.x) < 1e-12 && std::abs(sideways.z + 1.0) < 1e-12), "and turned a quarter about the vertical");
}

// #208
TEST_CASE("a draped tube of a front and a back made wider keeps its seams shut: the new cloth of neither goes through the other") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 30_cm});
    const PanelId front = doc.add(Panel{.name = "front"});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> one = doc.add(front, Rect{.width = width, .height = 30_cm});
    const OpRef<Rect> other = doc.add(back, Rect{.width = width, .height = 30_cm});
    doc.add(Seam::between({front, one.left()}, {back, other.right()}));
    doc.add(Seam::between({front, one.right()}, {back, other.left()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 50, 9}, .wrap = 150});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 50, -9}, .turn = 180, .wrap = 150});
    const Body cone = bodyFrom(tests::limb({0, 80, 0}, {0, 20, 0}, 3, 16, 48));
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, cone, 3.0);
    REQUIRE(!cloth.sewing());
    REQUIRE(crossings(mesh, cloth.positions()) == 0);

    for (const double to : {24.0, 38.0}) {
        doc.set(width, Expr(to));
        const ClothMesh changed = meshOf(doc, evaluate(doc));
        Cloth carried = Cloth::continued(changed, arranged(doc, changed), cloth, mesh);
        double widest = 0.0;
        for (const Stitch& stitch : changed.stitches) {
            widest = std::max(
                widest, length(carried.positions()[stitch.panelA][stitch.pointA] - carried.positions()[stitch.panelB][stitch.pointB]));
        }
        const std::size_t atOnce = crossings(changed, carried.positions());
        run(carried, cone, 2.0);
        const std::size_t later = crossings(changed, carried.positions());
        std::printf("      %.0f cm wide: widest stitch %.2f cm, %zu crossings at once, %zu after 2 s\n", to, widest, atOnce, later);
        EXPECT((widest < 0.5), "its seams are where they hung");
        EXPECT((atOnce == 0), "no cloth goes through cloth");
        EXPECT((carried.sound() && later == 0), "nor later");
    }
}

// #596
// The mean of eight starts, of a tube that is not tight. One stretched by half and held up on the cone by friction
// alone rests at the edge of slipping: it climbs by 0.5 to 4 cm when only the order its triangles are listed in is
// another, as the lengths are not worked out to the end in a step and the order decides what is left.
TEST_CASE("a line across the front of a draped tube leaves the cloth where it hangs") {
    const Body cone = bodyFrom(tests::limb({0, 80, 0}, {0, 20, 0}, 3, 16, 48));
    constexpr int starts = 8;
    double atOnce = 0.0;
    double later = 0.0;
    std::size_t through = 0;
    for (int start = 0; start < starts; ++start) {
        Document doc;
        const PanelId front = doc.add(Panel{.name = "front"});
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<Rect> one = doc.add(front, Rect{.width = 42_cm, .height = 30_cm});
        const OpRef<Rect> other = doc.add(back, Rect{.width = 42_cm, .height = 30_cm});
        doc.add(Seam::between({front, one.left()}, {back, other.right()}));
        doc.add(Seam::between({front, one.right()}, {back, other.left()}));
        const double wrap = 150.0 + 0.3 * start;
        doc.arrange(front, Arrangement{.placed = true, .at = {0, 50, 9}, .wrap = wrap});
        doc.arrange(back, Arrangement{.placed = true, .at = {0, 50, -9}, .turn = 180, .wrap = wrap});
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, cone, 4.0);
        REQUIRE(!cloth.sewing());

        // A line as it is drawn: a point on each side seam, and a seam over a side passes the new point.
        const LineOnEdges low = lineOnEdges(doc, front, {one.left(), 0.8}, {one.right(), 0.2});
        for (const SeamId id : doc.seams()) {
            Seam seam = doc.get(id);
            for (SeamStretch& stretch : seam.a) {
                const OpRef<AddPoint> point = stretch.from.edge == one.left() ? low.first : low.second;
                (stretch.forwards ? stretch.to : stretch.from).edge = point.after(stretch.from.edge);
            }
            doc.set(id, seam);
        }
        const ClothMesh changed = meshOf(doc, evaluate(doc));
        REQUIRE(changed.stitches.size() == mesh.stitches.size());
        Cloth carried = Cloth::continued(changed, arranged(doc, changed), cloth, mesh);
        const Locator in(changed.panels[0]);
        const auto furthest = [&] {
            double off = 0.0;
            for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) {
                off =
                    std::max(off, length(in.find(mesh.panels[0].points[i]).blend(carried.positions()[0].data()) - cloth.positions()[0][i]));
            }
            return off;
        };
        atOnce = std::max(atOnce, furthest());
        run(carried, cone, 2.0);
        later += furthest() / starts;
        through += crossings(changed, carried.positions());
    }
    std::printf("      a line across a draped tube: the cloth moves %.2f cm at once, %.2f cm after 2 s, by the mean of %d starts\n", atOnce,
                later, starts);
    EXPECT((atOnce < 0.1), "at once nothing moves that can be seen");
    EXPECT((later < 0.5), "and hardly anything as it comes to rest again");
    EXPECT((through == 0), "and no cloth goes through cloth");
}

TEST_CASE("cloth stretched over a body stays where it rests when it is made again as it is",
          "[slow]") {
    // As by an edit that changes nothing on it. How hard it squeezed hung on how far near cloth had been looked for while it
    // still moved, so it slipped along the body once that was looked for again. From some starts it slips by chance all the
    // same, so the middle one tells.
    constexpr int starts = 12;
    std::vector<double> moves;
    for (int start = 0; start < starts; ++start) {
        Document doc;
        const PanelId front = doc.add(Panel{.name = "front"});
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<Rect> one = doc.add(front, Rect{.width = 30_cm, .height = 30_cm});
        const OpRef<Rect> other = doc.add(back, Rect{.width = 30_cm, .height = 30_cm});
        doc.add(Seam::between({front, one.left()}, {back, other.right()}));
        doc.add(Seam::between({front, one.right()}, {back, other.left()}));
        const double level = 50.0 + 0.03 * start;
        doc.arrange(front, Arrangement{.placed = true, .at = {0, level, 9}, .wrap = 150});
        doc.arrange(back, Arrangement{.placed = true, .at = {0, level, -9}, .turn = 180, .wrap = 150});
        const Body cone = bodyFrom(tests::limb({0, 80, 0}, {0, 20, 0}, 3, 16, 48));
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        const ClothMesh again = mesh;
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, cone, 4.0);
        REQUIRE(!cloth.sewing());
        Cloth carried = Cloth::continued(again, arranged(doc, again), cloth, mesh);
        run(carried, cone, 1.0);
        double off = 0.0;
        for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
            for (std::size_t i = 0; i < mesh.panels[p].points.size(); ++i) {
                off = std::max(off, length(carried.positions()[p][i] - cloth.positions()[p][i]));
            }
        }
        moves.push_back(off);
    }
    std::ranges::sort(moves);
    const double middle = moves[starts / 2];
    std::printf("      cloth made again as it is moves %.3f cm at the middle one of %d starts, %.3f at most\n", middle, starts,
                moves.back());
    EXPECT(middle < 0.05, "it stays, but for a hair");
}

TEST_CASE("a tube sewn round a body does not fold through itself where its side seams end",
          "[slow]") {
    // The search passes by what lies right beside a seam. As the seams met, still fast, cloth there had room to go through the
    // cloth across the seam, and stayed through it: at 8 of these starts.
    constexpr int starts = 18;
    const Body cone = bodyFrom(tests::limb({0, 80, 0}, {0, 20, 0}, 3, 16, 48));
    int caught = 0;
    for (int start = 0; start < starts; ++start) {
        Document doc;
        const PanelId front = doc.add(Panel{.name = "front"});
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<Rect> one = doc.add(front, Rect{.width = 42_cm, .height = 30_cm});
        const OpRef<Rect> other = doc.add(back, Rect{.width = 42_cm, .height = 30_cm});
        doc.add(Seam::between({front, one.left()}, {back, other.right()}));
        doc.add(Seam::between({front, one.right()}, {back, other.left()}));
        const double wrap = 150.0 + 0.13 * start;
        doc.arrange(front, Arrangement{.placed = true, .at = {0, 50, 9}, .wrap = wrap});
        doc.arrange(back, Arrangement{.placed = true, .at = {0, 50, -9}, .turn = 180, .wrap = wrap});
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        Cloth cloth(mesh, arranged(doc, mesh));
        run(cloth, cone, 2.0);
        REQUIRE((cloth.sound() && !cloth.sewing()));
        caught += crossings(mesh, cloth.positions()) > 0 ? 1 : 0;
    }
    std::printf("      a tube sewn round a cone goes through itself at %d of %d starts\n", caught, starts);
    EXPECT(caught <= 2, "at hardly any start");
}

// #208
TEST_CASE("a skirt of a front and a back that hangs in folds over a cone gets fuller, and then longer, with no cloth through cloth") {
    Document doc;
    const Param sweep = doc.add(Parameter{.name = "sweep", .value = 100_deg, .unit = Unit::Angle});
    const Param length = doc.add(Parameter{.name = "length", .value = 40_cm});
    const RingSector half{.innerLength = 34_cm, .sweep = sweep, .depth = length};
    const PanelId front = doc.add(Panel{.name = "front"});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<RingSector> one = doc.add(front, half);
    const OpRef<RingSector> other = doc.add(back, half);
    doc.add(Seam::between({front, one.endSide()}, {back, other.startSide()}));
    doc.add(Seam::between({back, other.endSide()}, {front, one.startSide()}));
    const double radius = 34.0 / radians(179.0);
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 80, radius}, .wrap = 179});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 80, -radius}, .turn = 180, .wrap = 179});
    const Body cone = bodyFrom(tests::limb({0, 95, 0}, {0, 70, 0}, 7, 16, 48));
    ClothMesh mesh = meshOf(doc, evaluate(doc));
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, cone, 3.0);
    REQUIRE(!cloth.sewing());
    REQUIRE(crossings(mesh, cloth.positions()) == 0);

    struct Change {
        Param parameter;
        double to{};
        bool much{};  // so much at once that cloth beside a side seam may start through the other side's
    };
    for (const auto& [parameter, to, much] : {Change{sweep, 130.0, false}, Change{length, 45.0, false}, Change{length, 65.0, true}}) {
        doc.set(parameter, Expr(to));
        const ClothMesh changed = meshOf(doc, evaluate(doc));
        cloth = Cloth::continued(changed, arranged(doc, changed), cloth, mesh);
        mesh = changed;
        const std::size_t atOnce = crossings(mesh, cloth.positions());
        run(cloth, cone, 3.0);
        const std::size_t later = crossings(mesh, cloth.positions());
        std::printf("      %s %.0f: %zu crossings at once, %zu after 3 s\n", doc.get(parameter).name.c_str(), to, atOnce, later);
        EXPECT((much || atOnce == 0), "the change takes no cloth through cloth");
        EXPECT((cloth.sound() && !cloth.sewing() && later == 0), "and none is left through cloth once it hangs again");
    }
}

TEST_CASE("a sleeve down an arm made much longer starts with its new cloth stretched little") {
    // Where it lay through itself only what crossed was laid anew, and at these particle distances what lies beside it was
    // stretched by 700 to 900 %. By how much is chance at any one distance, up to 270 %, so it is their mean that is asked.
    Body arm = bodyFrom(tests::limb({0, 130, 0}, {25, 90, 0}, 5, 3.5, 48));
    arm.floor = noGround;
    double mean = 0.0;
    for (const double particles : {1.774, 1.809, 2.122, 2.157}) {
        Document doc;
        const Param length = doc.add(Parameter{.name = "length", .value = 25_cm});
        const PanelId sleeve = doc.add(Panel{.name = "sleeve"});
        const OpRef<Rect> tube = doc.add(sleeve, Rect{.width = 40_cm, .height = length});
        doc.add(Seam::between({sleeve, tube.right()}, {sleeve, tube.left()}));
        doc.arrange(sleeve, Arrangement{.placed = true, .at = {6, 112, 6.4}, .wrap = 360});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Cloth hangs(mesh, arranged(doc, mesh));
        run(hangs, arm, 2.0);
        doc.set(length, 40_cm);
        const ClothMesh longer = meshOf(doc, evaluate(doc), {.particleDistance = particles});
        Cloth cloth = Cloth::continued(longer, arranged(doc, longer), hangs, mesh);
        const double stretched = worstStretch(longer, cloth.positions());
        std::printf("      a sleeve made 15 cm longer, particles %.3f cm apart: stretched %.0f %% at once\n", particles, 100.0 * stretched);
        mean += stretched / 4.0;
        run(cloth, arm, 1.0);
        EXPECT(cloth.sound(), "it does not break down");
    }
    EXPECT((mean < 2.0), "as on a pattern that only goes straight on");
}

TEST_CASE("a skirt that hangs in folds is made longer from where it hangs, and the new cloth beside its side seams starts through no other",
          "[slow]") {
    // The front and the back hang against each other beside a side seam, closer at the hem than above it. Each gone on by itself,
    // the two crossed under the hem: at 1 of 8 starts when made 5 cm longer, at 6 of 8 when made 25 cm longer.
    const Body cone = bodyFrom(tests::limb({0, 95, 0}, {0, 70, 0}, 7, 16, 48));
    for (const double aside : {0.0, 0.1, 0.25}) {
        Document doc;
        const Param length = doc.add(Parameter{.name = "length", .value = 40_cm});
        const RingSector half{.innerLength = 34_cm, .sweep = 130_deg, .depth = length};
        const PanelId front = doc.add(Panel{.name = "front"});
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<RingSector> one = doc.add(front, half);
        const OpRef<RingSector> other = doc.add(back, half);
        doc.add(Seam::between({front, one.endSide()}, {back, other.startSide()}));
        doc.add(Seam::between({back, other.endSide()}, {front, one.startSide()}));
        const double radius = 34.0 / radians(179.0);
        doc.arrange(front, Arrangement{.placed = true, .at = {aside, 80, radius}, .wrap = 179});
        doc.arrange(back, Arrangement{.placed = true, .at = {aside, 80, -radius}, .turn = 180, .wrap = 179});
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        Cloth hangs(mesh, arranged(doc, mesh));
        run(hangs, cone, 3.0);
        REQUIRE(!hangs.sewing());
        REQUIRE(crossings(mesh, hangs.positions()) == 0);
        for (const double to : {45.0, 65.0}) {
            doc.set(length, Expr(to));
            const ClothMesh longer = meshOf(doc, evaluate(doc));
            Cloth cloth = Cloth::continued(longer, arranged(doc, longer), hangs, mesh);
            const std::size_t atOnce = crossings(longer, cloth.positions());
            const double stretched = worstStretch(longer, cloth.positions());
            run(cloth, cone, 2.0);
            const std::size_t later = crossings(longer, cloth.positions());
            std::printf("      laid %.1f cm aside, %.0f cm long: %zu crossings at once, %zu after 2 s; stretched %.0f %% at once\n", aside,
                        to, atOnce, later, 100.0 * stretched);
            CHECK(atOnce == 0);
            CHECK((cloth.sound() && !cloth.sewing() && later == 0));
        }
    }
}

TEST_CASE("a change of wrap bends the cloth as it bends the panel, keeping how far it hangs from it") {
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
    for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) {
        off = std::max(off, length(unhung.positions()[0][i] - bent[0][i]));
    }
    EXPECT((off < 1e-9), "cloth that hangs nowhere else than its panel is just where the new arrangement puts it");

    // Cloth that hangs 3 cm below where its panel is arranged still does, turned with the panel.
    Placement hanging = flat;
    for (Vec3& at : hanging[0]) {
        at = at + Vec3{2, -3, 0};
    }
    const Cloth draped = Cloth::continued(mesh, bent, Cloth(mesh, hanging), mesh, moved);
    const Vec3 turnedWith = moved[0].motion.turned({2, -3, 0});
    off = 0.0;
    for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) {
        off = std::max(off, length(draped.positions()[0][i] - (bent[0][i] + turnedWith)));
    }
    EXPECT((off < 1e-9), "its drape is kept on the new curve");
}

TEST_CASE("a panel that has no cloth for a while takes its drape back when it has some again") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 80, .anchor = Vec2{15, 15}});
    const ClothMesh whole = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth draped(whole, arranged(doc, whole));
    run(draped, Body{}, 3.0);

    // The corner dragged past the opposite side: the outline crosses itself.
    const ClothMesh crossed = meshOf(doc, testing::crossed(doc, panel, rect.topRight(), {-45, 0}), {.particleDistance = 2_cm});
    REQUIRE((crossed.panels[0].triangles.empty() && !crossed.panels[0].problem.empty()));
    Cloth waiting = Cloth::continued(crossed, arranged(doc, crossed), draped, whole);
    EXPECT(waiting.positions()[0].empty(), "while it cannot be meshed it has no cloth");
    run(waiting, Body{}, 0.5);
    // Further, still crossed: it waits through any number of changes.
    const ClothMesh further = meshOf(doc, testing::crossed(doc, panel, rect.topRight(), {-50, 0}), {.particleDistance = 2_cm});
    const Cloth still = Cloth::continued(further, arranged(doc, further), waiting, crossed);

    const ClothMesh mended = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Cloth back = Cloth::continued(mended, arranged(doc, mended), still, further);
    REQUIRE(back.positions()[0].size() == draped.positions()[0].size());
    double off = 0.0;
    for (std::size_t i = 0; i < draped.positions()[0].size(); ++i) {
        off = std::max(off, length(back.positions()[0][i] - draped.positions()[0][i]));
    }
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
    for (std::size_t i = 0; i < draped.positions()[0].size(); ++i) {
        off = std::max(off, length(moved.positions()[0][i] - motion(draped.positions()[0][i])));
    }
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
double strays(Cloth& cloth,
              const ClothMesh& mesh,
              const Body& body,
              double below = 1e9) {
    const std::vector<Vec3> from = cloth.positions()[0];
    double most = 0.0;
    for (int step = 0; step < 180; ++step) {
        cloth.step(body);
        for (std::size_t i = 0; i < from.size(); ++i) {
            if (mesh.panels[0].points[i].y < below) {
                most = std::max(most, length(cloth.positions()[0][i] - from[i]));
            }
        }
    }
    return most;
}

}  // namespace

TEST_CASE("draped cloth keeps its weight and friction while a seam elsewhere is drawn closed") {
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

TEST_CASE("while a seam cannot close, loose cloth falls at once and other pieces as soon as they are drawn together") {
    Document doc;
    const auto sheetAt = [&](const char* name, Vec3 at, OpRef<Rect>& rect) {
        const PanelId panel = doc.add(Panel{.name = name});
        rect = doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = at});
        return panel;
    };
    OpRef<Rect> heldRect;
    OpRef<Rect> apartRect;
    OpRef<Rect> leftRect;
    OpRef<Rect> rightRect;
    OpRef<Rect> looseRect;
    const PanelId held = sheetAt("held", {0, 200, 0}, heldRect);
    const PanelId apart = sheetAt("held apart", {40, 200, 0}, apartRect);
    const PanelId left = sheetAt("left", {100, 200, 0}, leftRect);
    const PanelId right = sheetAt("right", {130, 200, 0}, rightRect);
    sheetAt("loose", {200, 200, 0}, looseRect);
    doc.add(Seam::between({held, heldRect.right()}, {apart, apartRect.left()}));
    doc.add(Seam::between({left, leftRect.right()}, {right, rightRect.left()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t panel : {0U, 1U}) {
        for (uint32_t point = 0; point < mesh.panels[panel].points.size(); ++point) {
            cloth.pin(panel, point);
        }
    }
    const auto start = cloth.positions();
    const auto fallen = [&](std::size_t panel) {
        double sum = 0.0;
        for (std::size_t i = 0; i < start[panel].size(); ++i) {
            sum += start[panel][i].y - cloth.positions()[panel][i].y;
        }
        return sum / static_cast<double>(start[panel].size());
    };
    run(cloth, Body{}, 0.1);  // 10 cm apart, the two are drawn together in 0.14 s
    EXPECT((std::abs(fallen(2)) < 0.1 && std::abs(fallen(3)) < 0.1),
           "pieces wait where they are arranged until their threads are drawn in");
    EXPECT((std::abs(fallen(4) - 4.9) < 0.5), "loose cloth falls as fast as anything does");
    run(cloth, Body{}, 0.2);
    REQUIRE(cloth.sewing());
    std::printf("      0.3 seconds after the start: loose cloth has fallen %.1f cm, the two sewn to each other %.1f and %.1f\n", fallen(4),
                fallen(2), fallen(3));
    EXPECT((fallen(4) > 25.0), "loose cloth falls whatever is still being sewn");
    EXPECT((fallen(2) > 8.0 && fallen(3) > 8.0), "and so do two pieces once they are drawn together");
}

TEST_CASE("with the first part of a split edge sewn and draped, sewing the second part closes it and leaves the first where it was",
          "[slow]") {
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
        for (const Stitch& s : both.stitches) {
            if (s.seam == upper) {
                gap = std::max(gap, length(now.positions()[s.panelA][s.pointA] - now.positions()[s.panelB][s.pointB]));
            }
        }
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

TEST_CASE(
    "a sleeve sewn round an arm that wears another ends over it wherever it was laid, also one narrower than the one worn, whose seam stays shut meanwhile",
    "[slow]") {
    // The first hangs loose below the arm. The second is laid round the arm nearer than that, so it starts partly inside the first.
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    for (const double round : {6.5, 5.6}) {
        Document doc;
        const auto sleeve = [&](const char* name, double radius) {
            const PanelId panel = doc.add(Panel{.name = name});
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
            doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
        };
        sleeve("shirt", 6.3);
        sleeve("jacket", round);
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off) {
            start[panel].clear();
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), off * std::sin(angle)});
            }
        };
        lay(0, 7.3), lay(1, 9.0);
        Cloth shirt(mesh, start);
        shirt.leaveOut({1});
        run(shirt, body, 2.0);
        for (const double clear : {3.0, 1.5}) {
            start = shirt.positions();
            lay(1, arm + clear);
            Cloth cloth = Cloth::resumed(mesh, start, shirt.time(), false, {0});
            const auto through = [&] {
                return std::ranges::count_if(crossingPairs(mesh, cloth.positions()),
                                             [](const auto& pair) { return pair.first.panel != pair.second.panel; });
            };
            const auto laid = through();
            std::array<double, 2> open{};  // of each sleeve, its widest stitch now
            double opened = 0.0;
            for (int step = 0; step < 180; ++step) {
                cloth.step(body);
                open = {};
                for (const Stitch& s : mesh.stitches) {
                    open[s.panelA] =
                        std::max(open[s.panelA], length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
                }
                opened = std::max(opened, open[0]);
            }
            const auto roundness = [&](std::size_t panel) {
                double sum = 0.0;
                for (const Vec3& at : cloth.positions()[panel]) {
                    sum += std::hypot(at.y - 100.0, at.z);
                }
                return sum / static_cast<double>(cloth.positions()[panel].size());
            };
            std::printf(
                "      %.1f cm round, laid %.1f cm off the arm: the sleeves go through each other at %td places, then at %td; the worn seam opened %.2f mm on the way\n",
                round, clear, laid, through(), 10.0 * opened);
            EXPECT((laid > 20), "the second sleeve starts partly inside the first");
            EXPECT((through() == 0), "no cloth of one goes through the other at the end");
            EXPECT((roundness(1) > roundness(0)), "the second is outside the first");
            EXPECT((open[1] < 0.01), "its seam is shut");
            EXPECT((opened < 0.01), "the seam that was shut stays shut while the other is sewn");
        }
    }
}

TEST_CASE(
    "a sleeve sewn round a worn one, that was laid partly inside it, comes clear of it within a second and a half, at nearly any distance between particles",
    "[slow]") {
    // Which of the two is outside is told by the drape, but what the outer one does to itself while it slips out is not.
    constexpr double arm = 5.0;
    constexpr double worn = 6.3;
    constexpr double over = 6.5;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    int clean = 0;
    constexpr int trials = 12;
    for (int trial = 0; trial < trials; ++trial) {
        Document doc;
        const auto sleeve = [&](const char* name, double round, double tall, double thickness, double weight) {
            const PanelId panel =
                doc.add(Panel{.name = name, .fabric = doc.add(Fabric{.name = name, .thickness = thickness, .weight = weight})});
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * round, .height = tall});
            doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
        };
        sleeve("worn", worn, 28, 0.03, 120), sleeve("over", over, 24, 0.1, 210);
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.7 + 0.06 * trial});
        Placement start = arranged(doc, mesh);
        for (std::size_t panel = 0; panel < 2; ++panel) {
            const double round = panel == 0 ? worn : over;
            const double laid = panel == 0 ? worn + 1.0 : arm + 1.5;
            const double half = panel == 0 ? 14.0 : 12.0;
            for (std::size_t point = 0; point < start[panel].size(); ++point) {
                const Vec2 at = mesh.panels[panel].points[point];
                const double angle = (at.x - std::numbers::pi * round) / laid;
                start[panel][point] = {at.y - half, 100.0 + laid * std::cos(angle), laid * std::sin(angle)};
            }
        }
        Cloth first(mesh, start);
        first.leaveOut({1});
        run(first, body, 2.0);
        Cloth cloth = Cloth::resumed(mesh, first.positions(), first.time(), false, {0});
        run(cloth, body, 1.5);
        REQUIRE(cloth.sound());
        clean += crossings(mesh, cloth.positions()) == 0 ? 1 : 0;
    }
    std::printf("      a sleeve sewn round a worn one: clear of it and of itself in %d of %d\n", clean, trials);
    EXPECT(clean >= 11, "the sleeve ends over the worn one, and not crumpled through itself or through it");
}

TEST_CASE("a sleeve sewn under a worn one that is hardly wider goes under it, and the worn one is not crumpled through itself by that",
          "[slow]") {
    constexpr double arm = 5.0;
    constexpr double under = 6.3;
    constexpr double worn = 6.5;
    constexpr double laid = 7.3;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    std::size_t places = 0;
    constexpr int trials = 12;
    for (int trial = 0; trial < trials; ++trial) {
        Document doc;
        for (const double round : {under, worn}) {
            const PanelId panel = doc.add(Panel{.name = "sleeve"});
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * round, .height = 24_cm});
            doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.5 + 0.06 * trial});
        Placement start = arranged(doc, mesh);
        for (std::size_t panel = 0; panel < 2; ++panel) {
            for (std::size_t point = 0; point < start[panel].size(); ++point) {
                const Vec2 at = mesh.panels[panel].points[point];
                const double far = panel == 0 ? laid : worn;
                const double angle = at.x / far;
                start[panel][point] = {at.y, 100.0 + far * std::cos(angle), far * std::sin(angle)};
            }
        }
        Cloth cloth(mesh, start);
        cloth.leaveOut({0});
        run(cloth, body, 2.0);
        cloth.leaveOut({});
        run(cloth, body, 3.0);
        REQUIRE(cloth.sound());
        places += crossings(mesh, cloth.positions());
    }
    std::printf("      a sleeve sewn under a worn one: %zu places through cloth in all %d\n", places, trials);
    // Beside its seam the worn one folds. At one distance in some thirty it stays through itself there, at 30 places; where its
    // layers are not kept apart as it is moved, at two or three of these twelve.
    EXPECT(places <= 50, "the worn sleeve comes over the new one, and is not crumpled through itself");
}

TEST_CASE("a narrow band drawn down to a sheet stands up from the seam once it is shut: it does not fly on past the edge and turn over") {
    static constexpr double height = 3.0;  // cm: how far the band stands up
    int over = 0;
    int tried = 0;
    for (const double gap : {8.0, 12.0, 16.0}) {
        for (const double particles : {1.2, 1.35, 1.5, 1.65, 1.8, 1.95, 2.1}) {
            Document doc;
            const PanelId band = doc.add(Panel{.name = "band"});
            const PanelId sheet = doc.add(Panel{.name = "sheet"});
            const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 30_cm, .height = Expr(height)});
            const OpRef<Rect> rect = doc.add(sheet, Rect{.width = 30_cm, .height = 40_cm});
            doc.add(Seam::between({band, bandRect.bottom()}, {sheet, rect.top()}));
            // The sheet hangs lower, and further out, as a skirt is laid round the hips.
            doc.arrange(band, Arrangement{.placed = true, .at = {0, 150, 0}});
            doc.arrange(sheet, Arrangement{.placed = true, .at = {0, 150.0 - height / 2.0 - gap - 20.0, 6}});
            const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = particles});
            Cloth cloth(mesh, arranged(doc, mesh));
            const auto edge = [&](bool upper) {
                double sum = 0.0;
                int points = 0;
                for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) {
                    if (const double y = mesh.panels[0].points[i].y; upper ? y > height - 1e-6 : y < 1e-6) {
                        sum += cloth.positions()[0][i].y, ++points;
                    }
                }
                return sum / points;
            };
            Body nothing;
            nothing.floor = noGround;
            double least = 1.0;
            for (int step = 0; step < 24; ++step) {
                cloth.step(nothing);
                least = std::min(least, (edge(true) - edge(false)) / height);
            }
            REQUIRE(!cloth.sewing());
            ++tried;
            over += least < 0.3 ? 1 : 0;
        }
    }
    std::printf("      a band drawn down to a sheet: %d of %d turn over\n", over, tried);
    EXPECT(over <= 5, "hardly one turns over");
}

TEST_CASE(
    "a waistband sewn to a pleated skirt over a loose shirt stands up from its seam: it does not fold over on its way to the body and stay caught under the skirt",
    "[slow]") {
    const Body body = bodyFrom(tests::limb({0, 135, 0}, {0, 70, 0}, 3.0, 20.0, 48));
    Document doc;
    const FabricId thin = doc.add(Fabric{.name = "thin", .thickness = 0.03, .weight = 120.0, .stiffnessWarp = 4.0, .stiffnessWeft = 3.0});
    const FabricId wool = doc.add(Fabric{.name = "wool",
                                         .thickness = 0.06,
                                         .weight = 210.0,
                                         .stiffnessWarp = 10.6,
                                         .stiffnessWeft = 7.6,
                                         .stretchWarp = 2.0,
                                         .stretchWeft = 3.0,
                                         .stretchBias = 4.0,
                                         .damping = 20.0});
    // A front and a back of each, facing each other with the body between them.
    std::array<PanelId, 2> shirt;
    std::array<PanelId, 2> band;
    std::array<PanelId, 2> skirt;
    std::array<OpRef<Rect>, 2> shirtRect;
    std::array<OpRef<Rect>, 2> bandRect;
    std::array<OpRef<RingSector>, 2> ring;
    const auto place = [&](PanelId panel, std::size_t k, double high, double away, double wrap) {
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, high, k == 0 ? away : -away}, .turn = k == 0 ? 0.0 : 180.0, .wrap = wrap});
    };
    for (std::size_t k = 0; k < 2; ++k) {
        shirt[k] = doc.add(Panel{.name = "shirt", .fabric = thin});
        shirtRect[k] = doc.add(shirt[k], Rect{.width = 44_cm, .height = 50_cm});
        place(shirt[k], k, 108, 17, 150);
    }
    for (std::size_t k = 0; k < 2; ++k) {
        band[k] = doc.add(Panel{.name = "band", .fabric = wool, .grain = 90.0});
        bandRect[k] = doc.add(band[k], Rect{.width = 34_cm, .height = 4_cm});
        place(band[k], k, 102, 19, 60);
        skirt[k] = doc.add(Panel{.name = "skirt", .fabric = wool});
        ring[k] = doc.add(skirt[k], RingSector{.innerLength = 34_cm, .sweep = 55_deg, .depth = 30_cm});
        doc.add(skirt[k], Pleats{.edge = ring[k].inner(), .count = 6, .depth = 2_cm});
        place(skirt[k], k, 100, 22, 100);
    }
    for (std::size_t k = 0; k < 2; ++k) {
        const std::size_t other = 1 - k;
        doc.add(Seam::between({shirt[k], shirtRect[k].left()}, {shirt[other], shirtRect[other].right()}));
        doc.add(Seam::between({band[k], bandRect[k].left()}, {band[other], bandRect[other].right()}));
        doc.add(Seam::between({skirt[k], ring[k].endSide()}, {skirt[other], ring[other].startSide()}));
        doc.add(Seam{.a = {SeamStretch::whole({band[k], bandRect[k].bottom()})},
                     .b = {SeamStretch::whole({skirt[k], ring[k].inner()}, false)}});
    }
    // How the band comes to the body differs by chance with where it starts, so it is looked at from several places.
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.8_cm});
    int folded = 0;
    int looked = 0;
    for (const double lift : {0.0, 0.3, 0.6, 0.9, 1.2, 1.5, 2.0, 2.5}) {
        Placement start = arranged(doc, mesh);
        for (const std::size_t panel : {std::size_t{2}, std::size_t{4}}) {
            for (Vec3& at : start[panel]) {
                at.y += lift;
            }
        }
        Cloth cloth(mesh, start);
        run(cloth, body, 0.5);  // later the loose shirt, which hangs from nothing, sags under the band and tips it
        REQUIRE(cloth.sound());
        // Along the band's upper edge: how far it stands above the edge that is sewn, straight under it in the pattern.
        for (const std::size_t panel : {std::size_t{2}, std::size_t{4}}) {
            const std::vector<Vec2>& flat = mesh.panels[panel].points;
            const std::vector<Vec3>& at = cloth.positions()[panel];
            const auto [low, high] = std::ranges::minmax(flat | std::views::transform(&Vec2::y));
            for (std::size_t i = 0; i < flat.size(); ++i) {
                if (flat[i].y < high - 0.01) {
                    continue;
                }
                std::size_t under = i;
                double aside = std::numeric_limits<double>::max();
                for (std::size_t j = 0; j < flat.size(); ++j) {
                    if (flat[j].y < low + 0.01 && std::abs(flat[j].x - flat[i].x) < aside) {
                        aside = std::abs(flat[j].x - flat[i].x), under = j;
                    }
                }
                ++looked, folded += at[i].y - at[under].y < 2.0 ? 1 : 0;
            }
        }
    }
    std::printf("      of its 4 cm the band stands less than 2 high at %d of %d places\n", folded, looked);
    EXPECT(looked > 100, "the upper edge was found");
    EXPECT(folded * 20 < looked, "the band stands up all the way round");
}

TEST_CASE("a tight band sewn shut over a loose tube stays over it, and is not drawn through it little by little",
          "[slow]") {
    constexpr double post = 9.0;
    constexpr double tube = 12.3;
    constexpr double tight = 8.835;
    constexpr double tall = 26.0;
    const Body body = bodyFrom(tests::limb({0, 70, 0}, {0, 130, 0}, post, post, 48));
    for (const double apart : {0.95, 1.1}) {
        Document doc;
        const auto round = [&](const char* name, double radius, double height, const Fabric& fabric) {
            const PanelId panel = doc.add(Panel{.name = name, .particleDistance = apart, .fabric = doc.add(fabric)});
            return std::pair{panel, doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = height})};
        };
        const auto shirt = round("tube", tube, tall,
                                 Fabric{.name = "shirt",
                                        .thickness = 0.03,
                                        .weight = 120.0,
                                        .stiffnessWarp = 4.0,
                                        .stiffnessWeft = 3.0,
                                        .stretchWarp = 1.5,
                                        .stretchWeft = 3.0,
                                        .stretchBias = 4.0});
        const auto band = round("band", tight, 4.0, Fabric{});
        for (const auto& [panel, rect] : {shirt, band}) {
            doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc));
        Placement start(2);
        for (uint32_t panel = 0; panel < 2; ++panel) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double off = panel == 0 ? tube : tube + 1.0;
                const double angle = at.x / off;
                start[panel].push_back({off * std::sin(angle), 100.0 + at.y, off * std::cos(angle)});
            }
        }
        Cloth cloth(mesh, start);
        for (uint32_t i = 0; i < mesh.panels[0].points.size(); ++i) {
            if (mesh.panels[0].points[i].y > tall / 2.0 - 0.01) {
                cloth.pin(0, i);  // the tube hangs by its top
            }
        }
        run(cloth, body, 4.0);
        REQUIRE(cloth.sound());
        // Seen from the post, straight out from each particle of the band: whether there is cloth of the tube.
        const auto under = std::ranges::count_if(cloth.positions()[1], [&](Vec3 at) {
            const Vec3 out = normalized(Vec3{at.x, 0, at.z});
            return std::ranges::any_of(mesh.panels[0].triangles, [&](const auto& t) {
                const Vec3 a = cloth.positions()[0][t[0]] - at;
                const Vec3 b = cloth.positions()[0][t[1]] - at;
                const Vec3 c = cloth.positions()[0][t[2]] - at;
                const double ab = dot(out, cross(a, b));
                const double bc = dot(out, cross(b, c));
                const double ca = dot(out, cross(c, a));
                const bool met = (ab > 0 && bc > 0 && ca > 0) || (ab < 0 && bc < 0 && ca < 0);
                return met && dot(a * bc + b * ca + c * ab, out) / (ab + bc + ca) > 0.0;
            });
        });
        const auto all = std::ssize(cloth.positions()[1]);
        std::printf("      %.2f cm between particles: %td of the band's %td particles lie under the tube\n", apart, under, all);
        EXPECT((under * 4 < all), "the band lies over the tube, but for a fold here and there");
    }
}

TEST_CASE(
    "draped cloth taken up again knows which sleeve is worn over which: the end of the inner one, turned out over the outer, goes back in",
    "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    const auto sleeve = [&](const char* name, double radius) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    };
    sleeve("shirt", 6.3);
    sleeve("jacket", 6.5);
    for (const double apart : {1.8, 2.0, 2.2}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), off * std::sin(angle)});
            }
        };
        lay(0, 7.3), lay(1, 9.0);
        Cloth worn(mesh, start);
        run(worn, body, 3.0);
        REQUIRE(!worn.sewing());
        const auto through = [&](const Placement& at) {
            return std::ranges::count_if(crossingPairs(mesh, at), [](const auto& pair) { return pair.first.panel != pair.second.panel; });
        };
        EXPECT((through(worn.positions()) == 0), "the one sleeve is worn over the other");
        // The last 4 cm of the inner sleeve, 2 cm further off the arm than it hangs.
        Placement at = worn.positions();
        double end = -1e9;
        for (const Vec3& spot : at[0]) {
            end = std::max(end, spot.x);
        }
        for (Vec3& spot : at[0]) {
            const double off = std::hypot(spot.y - 100.0, spot.z);
            const double further = 1.0 + std::clamp(spot.x - (end - 4.0), 0.0, 2.0) / off;
            spot.y = 100.0 + (spot.y - 100.0) * further, spot.z *= further;
        }
        Cloth cloth = Cloth::resumed(mesh, at, worn.time(), true);
        REQUIRE(!cloth.sewing());
        const auto turnedOut = through(at);
        run(cloth, body, 3.0);
        std::printf("      %.1f cm between particles: the sleeves go through each other at %td places, then at %td\n", apart, turnedOut,
                    through(cloth.positions()));
        EXPECT((turnedOut > 20), "the end of the inner sleeve is outside the outer");
        EXPECT((through(cloth.positions()) == 0), "it is back inside");
    }
}

TEST_CASE("a sleeve switched on over one that hangs already is worn over it, also when it is laid through it with its edges together",
          "[slow]") {
    // One piece is draped, and the next put on over it: at once, or after the project was closed and opened, or after the
    // pattern changed. Laid as wide as it is, the second has next to nothing to be sewn.
    enum class Before : uint8_t { Nothing, Opened, Changed };
    constexpr double arm = 5.0;
    constexpr double around = 6.5;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    const auto sleeve = [&](const char* name, double radius) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    };
    sleeve("shirt", 6.3);
    sleeve("jacket", around);
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    for (const auto& [wider, before] : {std::pair{-0.04, Before::Nothing},
                                        {0.0, Before::Nothing},
                                        {0.04, Before::Nothing},
                                        {-0.04, Before::Opened},
                                        {0.04, Before::Opened},
                                        {-0.04, Before::Changed},
                                        {0.04, Before::Changed}}) {
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), off * std::sin(angle)});
            }
        };
        lay(0, 7.3), lay(1, around + wider);
        Cloth cloth(mesh, start);
        cloth.leaveOut({1});
        run(cloth, body, 2.0);
        if (before == Before::Opened) {
            cloth = Cloth::resumed(mesh, cloth.positions(), cloth.time(), true, cloth.draped());
            cloth.leaveOut({1});
        } else if (before == Before::Changed) {
            const ClothMesh again = mesh;  // of the changed pattern, here the same
            cloth = Cloth::continued(again, start, cloth, mesh);
            cloth.leaveOut({1});
        }
        EXPECT((!cloth.sewing() && cloth.draped() == std::vector<uint32_t>{0}), "only the first has hung");
        const auto through = [&] {
            return std::ranges::count_if(crossingPairs(mesh, cloth.positions()),
                                         [](const auto& pair) { return pair.first.panel != pair.second.panel; });
        };
        const auto laid = through();
        cloth.leaveOut({});
        run(cloth, body, 3.0);
        std::printf("      laid %.2f cm off the arm, %s: the sleeves go through each other at %td places, then at %td\n",
                    around + wider - arm,
                    before == Before::Nothing  ? "at once"
                    : before == Before::Opened ? "opened again"
                                               : "the pattern changed",
                    laid, through());
        EXPECT((laid > 20), "the second sleeve is laid through the first");
        EXPECT((cloth.sound() && !cloth.sewing() && through() == 0), "no cloth of one goes through the other at the end");
    }
    // A piece with no seam has nothing to be sewn, and has not hung for that.
    Document plain;
    for (const char* name : {"cloth", "shawl"}) {
        plain.add(plain.add(Panel{.name = name}), Rect{.width = 20_cm, .height = 20_cm});
    }
    const ClothMesh two = meshOf(plain, evaluate(plain));
    const Placement high{std::vector<Vec3>(two.panels[0].points.size(), {0, 50, 0}),
                         std::vector<Vec3>(two.panels[1].points.size(), {0, 60, 0})};
    EXPECT((Cloth::resumed(two, high, 1.0, true, std::vector<uint32_t>{}).draped().empty()),
           "told that none has hung, it is not taken to mean all");
    EXPECT((Cloth::resumed(two, high, 1.0, true).draped().size() == 2), "told nothing, all has");
    Cloth hangs = Cloth::resumed(two, high, 1.0, true, {0});
    hangs.leaveOut({1});
    const ClothMesh changed = two;
    EXPECT((hangs.draped() == std::vector<uint32_t>{0} && Cloth::continued(changed, high, hangs, two).draped() == std::vector<uint32_t>{0}),
           "the shawl has not, nor after a change of the pattern");
}

TEST_CASE("cloth pinned through a frozen sleeve worn over it comes to rest there: nothing can give, and it is not pushed for good",
          "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    const auto sleeve = [&](const char* name, double radius) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    };
    sleeve("shirt", 6.3);
    sleeve("jacket", 6.5);
    for (const double apart : {1.6, 1.8, 1.9}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), off * std::sin(angle)});
            }
        };
        lay(0, 7.3), lay(1, 9.0);
        Cloth worn(mesh, start);
        run(worn, body, 3.0);
        REQUIRE(!worn.sewing());
        // Half a ring at the middle of the inner sleeve, 2 cm further off the arm than it hangs: outside the outer one.
        Placement at = worn.positions();
        double middle = 0.0;
        for (const Vec3& spot : at[0]) {
            middle += spot.x / static_cast<double>(at[0].size());
        }
        std::vector<uint32_t> pinned;
        for (uint32_t i = 0; i < at[0].size(); ++i) {
            Vec3& spot = at[0][i];
            if (std::abs(spot.x - middle) >= 1.2 || spot.y <= 100.0) {
                continue;
            }
            const double further = 1.0 + 2.0 / std::hypot(spot.y - 100.0, spot.z);
            spot.y = 100.0 + (spot.y - 100.0) * further, spot.z *= further;
            pinned.push_back(i);
        }
        REQUIRE(!pinned.empty());
        Cloth cloth = Cloth::resumed(mesh, at, worn.time(), true);
        cloth.leaveOut({}, {1});
        for (const uint32_t i : pinned) {
            cloth.pin(0, i);
        }
        run(cloth, body, 8.0);
        double fastest = 0.0;
        for (int step = 0; step < 60; ++step) {
            cloth.step(body);
            fastest = std::max(fastest, cloth.fastest());
        }
        std::printf("      %.2f cm between particles: the fastest moves at %.2f cm/s in the ninth second\n", apart, fastest);
        EXPECT((cloth.sound() && fastest < 15.0), "it does not shake: pushed without end it went at more than 100 cm/s");
    }
}

TEST_CASE("a tube sewn above one that lies on an arm is not worn over it: it comes to lie on it, and neither goes through the other",
          "[slow]") {
    // Neither is round the arm. The upper one's lower side faces the other's upper side; only its far side faces the same way.
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, 5, 5, 48));
    Document doc;
    for (const double radius : {6.3, 6.5}) {
        const PanelId panel = doc.add(Panel{.name = "tube"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    }
    for (const double apart : {1.7, 1.8, 1.9, 2.0, 2.1}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        for (const uint32_t panel : {0U, 1U}) {
            for (const Vec2 at : mesh.panels[panel].points) {
                const double radius = panel == 0 ? 7.3 : 6.6;
                const double angle = at.x / radius;
                start[panel].push_back({at.y - 12.0, 113.0 + radius * std::cos(angle), radius * std::sin(angle)});
            }
        }
        Cloth cloth(mesh, start);
        cloth.leaveOut({1});
        run(cloth, body, 3.0);
        cloth.leaveOut({});
        REQUIRE(crossings(mesh, cloth.positions()) == 0);
        run(cloth, body, 4.0);
        const std::size_t through = crossings(mesh, cloth.positions());
        std::printf("      %.1f cm between particles: %zu places through cloth after 4 s\n", apart, through);
        CHECK((cloth.sound() && !cloth.sewing() && through <= 2));
    }
}

TEST_CASE("a sleeve sewn askew round a frozen one, laid partly through it, comes out of it after its seam has met",
          "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    for (const double radius : {6.3, 6.5}) {
        const PanelId panel = doc.add(Panel{.name = "sleeve"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    }
    for (const double apart : {1.4, 1.5, 1.6, 1.7, 1.8, 1.9, 2.0, 2.1}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off, double askew) {
            start[panel].clear();
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back(
                    {at.y, 100.0 + off * std::cos(angle) + askew * (at.y - 12.0) / 12.0, off * std::sin(angle) + askew / 2.0});
            }
        };
        lay(0, 7.3, 0.0), lay(1, 9.0, 0.0);
        Cloth first(mesh, start);
        first.leaveOut({1});
        run(first, body, 0.8);
        start = first.positions();
        lay(1, 6.5, 2.0);
        Cloth cloth = Cloth::resumed(mesh, start, first.time(), false, {0});
        cloth.leaveOut({}, {0});
        const auto through = [&] {
            return std::ranges::count_if(crossingPairs(mesh, cloth.positions()),
                                         [](const auto& pair) { return pair.first.panel != pair.second.panel; });
        };
        const auto laid = through();
        REQUIRE(laid > 0);
        run(cloth, body, 2.0);
        std::printf("a sleeve sewn askew round a frozen one, particles %.1f cm apart: through it at %td places as laid, at %td after 2 s\n",
                    apart, laid, through());
        CHECK(!cloth.sewing());
        CHECK(through() == 0);
    }
}

TEST_CASE("a sleeve sewn askew round a frozen one, laid partly through it, is out of it soon after its seam has met",
          "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    Document doc;
    for (const double radius : {6.3, 6.5}) {
        const PanelId panel = doc.add(Panel{.name = "sleeve"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * radius, .height = 24_cm});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
    }
    for (const double apart : {1.8, 1.85, 2.0, 2.05, 2.1, 2.2}) {
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        Placement start(2);
        const auto lay = [&](uint32_t panel, double off, double askew) {
            start[panel].clear();
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / off;
                start[panel].push_back(
                    {at.y, 100.0 + off * std::cos(angle) + askew * (at.y - 12.0) / 12.0, off * std::sin(angle) + askew / 2.0});
            }
        };
        lay(0, 7.3, 0.0), lay(1, 9.0, 0.0);
        Cloth first(mesh, start);
        first.leaveOut({1});
        run(first, body, 0.8);
        start = first.positions();
        lay(1, 6.5, 2.0);
        Cloth cloth = Cloth::resumed(mesh, start, first.time(), false, {0});
        cloth.leaveOut({}, {0});
        REQUIRE(crossings(mesh, cloth.positions()) > 0);
        run(cloth, body, 0.3);
        std::printf("      particles %.2f cm apart: through the frozen sleeve at %zu places after 0.3 s\n", apart,
                    crossings(mesh, cloth.positions()));
        CHECK(!cloth.sewing());
        CHECK(crossings(mesh, cloth.positions()) == 0);
    }
}

TEST_CASE(
    "a frozen sleeve of two halves is still one garment: another sewn round the arm ends over it, or under it if it was laid under it, and the frozen one does not move",
    "[slow]") {
    constexpr double arm = 5.0;
    const Body body = bodyFrom(tests::limb({-40, 100, 0}, {40, 100, 0}, arm, arm, 48));
    // The first is draped alone, or not, and frozen. The second is laid partly through it, and is then the outer one, or
    // nearly all inside it.
    struct Case {
        double first, second;  // cm: how far round each is, over 2 pi
        double laid, aside;    // cm: how far round and how far aside of the arm's middle the second is laid
        bool over;
    };
    for (const Case one : {Case{6.3, 6.5, 6.5, 0.0, true}, Case{6.3, 6.5, 8.0, 0.0, true}, Case{7.0, 5.7, 5.8, 1.4, false}}) {
        Document doc;
        const auto sleeve = [&](double radius) {
            std::array<PanelId, 2> halves;
            std::array<OpRef<Rect>, 2> rects;
            for (std::size_t k = 0; k < 2; ++k) {
                halves[k] = doc.add(Panel{.name = "half"});
                rects[k] = doc.add(halves[k], Rect{.width = std::numbers::pi * radius, .height = 24_cm});
            }
            for (std::size_t k = 0; k < 2; ++k) {
                doc.add(Seam::between({halves[k], rects[k].right()}, {halves[1 - k], rects[1 - k].left()}));
            }
        };
        sleeve(one.first), sleeve(one.second);
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Placement start(4);
        const auto lay = [&](std::size_t panel, double wide, double off, double aside) {
            start[panel].clear();
            for (const Vec2 at : mesh.panels[panel].points) {
                const double angle = at.x / wide + (panel % 2 == 0 ? 0.0 : std::numbers::pi);
                start[panel].push_back({at.y, 100.0 + off * std::cos(angle), aside + off * std::sin(angle)});
            }
        };
        for (const std::size_t half : {0U, 1U}) {
            lay(half, one.first, one.first, 0.0), lay(half + 2, one.second, one.laid, one.aside);
        }
        Cloth first(mesh, start);
        first.leaveOut({2, 3});
        if (one.over) {
            run(first, body, 2.0);
        }
        const Placement draped = first.positions();
        for (const std::size_t half : {0U, 1U}) {
            start[half] = draped[half];
        }
        Cloth cloth = Cloth::resumed(mesh, start, first.time(), false, {0, 1});
        cloth.leaveOut({}, {0, 1});
        const auto through = [&] {
            return std::ranges::count_if(crossingPairs(mesh, cloth.positions()),
                                         [](const auto& pair) { return pair.first.panel / 2 != pair.second.panel / 2; });
        };
        const auto laid = through();
        run(cloth, body, 3.0);
        double open = 0.0;
        for (const Stitch& s : mesh.stitches) {
            if (s.panelA >= 2) {
                open = std::max(open, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
            }
        }
        std::array<double, 2> roundness{};
        for (std::size_t p = 0; p < 4; ++p) {
            for (const Vec3& at : cloth.positions()[p]) {
                roundness[p / 2] += std::hypot(at.y - 100.0, at.z) / static_cast<double>(2 * cloth.positions()[p].size());
            }
        }
        std::printf(
            "      laid %.1f cm from the middle, through the frozen one at %td places, then at %td; %.2f cm from the middle, the frozen one %.2f; open %.2f mm\n",
            one.laid, laid, through(), roundness[1], roundness[0], 10.0 * open);
        EXPECT((cloth.sound() && laid > 20), "the second starts partly through the first");
        EXPECT((cloth.positions()[0] == draped[0] && cloth.positions()[1] == draped[1]), "the frozen one has not moved");
        EXPECT((through() == 0), "no cloth of one goes through the other at the end");
        EXPECT((roundness[1] > roundness[0]) == one.over, "the second is on its side of it");
        EXPECT((!cloth.sewing() && open < 0.05), "and its seams are shut");
    }
}

TEST_CASE("a strip pleated with no hip line, sewn to a band held still, hangs with its pleats folded from the band to the hem") {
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
    const auto bandAt = static_cast<uint32_t>(mesh.find(band) - mesh.panels.data());
    const auto stripAt = static_cast<uint32_t>(mesh.find(strip) - mesh.panels.data());
    for (uint32_t point = 0; point < mesh.panels[bandAt].points.size(); ++point) {
        cloth.pin(bandAt, point);
    }
    Body nothing;
    nothing.floor = noGround;
    run(cloth, nothing, 4.0);
    // How wide the strip hangs at its hem: flat it is 48 cm of cloth, with its four pleats folded 24 cm.
    const PanelMesh& flat = mesh.panels[stripAt];
    double left = 1e9;
    double right = -1e9;
    for (std::size_t i = 0; i < flat.points.size(); ++i) {
        if (flat.points[i].y < 1e-9) {
            left = std::min(left, cloth.positions()[stripAt][i].x), right = std::max(right, cloth.positions()[stripAt][i].x);
        }
    }
    std::printf("      the hem hangs %.1f cm wide; the cloth still moves %.2f cm/s; %zu triangles pass through each other\n", right - left,
                cloth.fastest(), crossings(mesh, cloth.positions()));
    EXPECT(cloth.openSeams().empty(), "the seam to the band is closed");
    EXPECT((right - left < 30.0),
           "at the hem the strip is nearer its pleated 24 cm than the 48 cm of its cloth: the pleats are folded there too");
    EXPECT((cloth.fastest() < 5.0), "and it hangs still");
    EXPECT((crossings(mesh, cloth.positions()) <= 8), "with next to no cloth through cloth");
}

TEST_CASE(
    "deep pleats that hang still from a band go nowhere through it: layers a stitch holds on one spot are not counted as cloth through cloth") {
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 40_cm, .height = 4_cm});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 120, 0}});
    const PanelId strip = doc.add(Panel{.name = "strip"});
    const OpRef<Rect> rect = doc.add(strip, Rect{.width = 40_cm, .height = 20_cm});
    doc.add(strip, Pleats{.edge = rect.top(), .count = 7, .depth = 3_cm});
    doc.arrange(strip, Arrangement{.placed = true, .at = {0, 107, -0.5}});
    doc.add(Seam::between({band, bandRect.bottom()}, {strip, rect.top()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const PanelMesh& flat = mesh.panels[0];
    const double top = std::ranges::max(flat.points, {}, &Vec2::y).y;
    for (uint32_t point = 0; point < flat.points.size(); ++point) {
        if (flat.points[point].y > top - 0.01) {
            cloth.pin(0, point);
        }
    }
    run(cloth, Body{}, 3.0);
    const std::size_t lapped = crossingPairs(mesh, cloth.positions(), CrossingAt::Lap).size();
    std::printf("      %zu triangles pass through each other, %zu where the band's seam holds layers\n", crossings(mesh, cloth.positions()),
                lapped);
    EXPECT(lapped == 0, "none of its layers goes through another at the seam");
}

// #319
TEST_CASE("a seam stays shut under a hand that pulls the cloth hard beside it, with the body and other cloth in the way") {
    // A front and a back sewn down both sides round an upright limb, pinned at the top.
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    doc.add(Seam::between({back, backRect.right()}, {front, frontRect.left()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 8}});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 100, -8}, .turn = 180});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    // Held up by the middle of each top, clear of the seams.
    for (const uint32_t panel : {0U, 1U}) {
        for (const uint32_t point : mesh.panels[panel].along(panel == 0 ? frontRect.top() : backRect.top())->points) {
            if (std::abs(mesh.panels[panel].points[point].x - 10.0) < 3.0) {
                cloth.pin(panel, point);
            }
        }
    }
    const Body limb = bodyFrom(tests::limb({0, 60, 0}, {0, 130, 0}, 5, 5, 48));
    run(cloth, limb, 4.0);
    const auto widest = [&] {
        double most = 0.0;
        for (const Stitch& s : mesh.stitches) {
            most = std::max(most, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
        }
        return most;
    };
    const double worn = widest();
    uint32_t beside = 0;
    const PanelMesh& flat = mesh.panels[0];
    for (uint32_t i = 0; i < flat.points.size(); ++i) {
        if (length(flat.points[i] - Vec2{18, 10}) < length(flat.points[beside] - Vec2{18, 10})) {
            beside = i;
        }
    }
    double pulled = 0.0;
    for (const Vec3 way : {Vec3{25, 0, 0}, Vec3{-25, 0, 0}, Vec3{0, 0, 25}, Vec3{-15, 0, -20}}) {
        cloth.hold(0, beside, cloth.positions()[0][beside] + way);
        run(cloth, limb, 1.0);
        const double now = widest();
        pulled = std::max(pulled, now);
        std::printf("      pulled by (%.0f, %.0f, %.0f) cm: %.2f cm open\n", way.x, way.y, way.z, now);
        cloth.letGo();
        run(cloth, limb, 2.0);
    }
    std::printf("      the widest stitch: %.3f cm worn, %.2f pulled\n", worn, pulled);
    EXPECT((pulled < 0.1), "no stitch opens by a millimetre");
}

TEST_CASE("a hand pulling a pleat's fold sideways by 2 cm parts it from the cloth it lies on, and let go it shuts again within 2 seconds",
          "[slow]") {
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 3_cm});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 150, 0}});
    const PanelId strip = doc.add(Panel{.name = "strip"});
    const OpRef<Rect> rect = doc.add(strip, Rect{.width = 24_cm, .height = 30_cm});
    doc.add(strip, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm});
    doc.arrange(strip, Arrangement{.placed = true, .at = {0, 133.5, 0}});
    doc.add(Seam::between({band, bandRect.bottom()}, {strip, rect.top()}));
    const Result shapes = evaluate(doc);
    const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const auto bandAt = static_cast<uint32_t>(mesh.find(band) - mesh.panels.data());
    const auto stripAt = static_cast<uint32_t>(mesh.find(strip) - mesh.panels.data());
    for (uint32_t point = 0; point < mesh.panels[bandAt].points.size(); ++point) {
        cloth.pin(bandAt, point);
    }
    Body nothing;
    nothing.floor = noGround;
    run(cloth, nothing, 4.0);
    // The second pleat's fold half way down, the inner fold beside it, and the line the fold is laid on, at that height.
    const PanelMesh& flat = mesh.panels[stripAt];
    const PleatLines lines = linesOf(shapes[strip].pleats[1]);
    const auto nearestTo = [&](Vec2 place) {
        uint32_t best = 0;
        for (uint32_t i = 0; i < flat.points.size(); ++i) {
            if (length(flat.points[i] - place) < length(flat.points[best] - place)) {
                best = i;
            }
        }
        return best;
    };
    const uint32_t fold = nearestTo({lines.fold[0].x, 15.0});
    const uint32_t inner = nearestTo({lines.inner[0].x, flat.points[fold].y});
    // The line the fold is laid on, at the fold's height: a place of the cloth, where the triangle round it is now. The
    // particle nearest it may lie a centimetre off the line, and that is more than is measured here.
    const Vec2 laidOn{lines.laidOn[0].x, flat.points[fold].y};
    const auto around = std::ranges::find_if(flat.triangles, [&](const std::array<uint32_t, 3>& t) {
        const Vec2 a = flat.points[t[0]];
        const Vec2 b = flat.points[t[1]];
        const Vec2 c = flat.points[t[2]];
        return cross(b - a, laidOn - a) >= 0.0 && cross(c - b, laidOn - b) >= 0.0 && cross(a - c, laidOn - c) >= 0.0;
    });
    REQUIRE(around != flat.triangles.end());
    const auto laidOnNow = [&] {
        const std::array<uint32_t, 3>& t = *around;
        const Vec2 a = flat.points[t[0]];
        const Vec2 b = flat.points[t[1]];
        const Vec2 c = flat.points[t[2]];
        const double whole = cross(b - a, c - a);
        const double u = cross(c - b, laidOn - b) / whole;
        const double v = cross(a - c, laidOn - c) / whole;
        const Placement& now = cloth.positions();
        return now[stripAt][t[0]] * u + now[stripAt][t[1]] * v + now[stripAt][t[2]] * (1.0 - u - v);
    };
    // Sideways, the way the hand pulls: across the cloth the fold lies layers away from the line whatever the hand does.
    const auto open = [&] { return std::abs(cloth.positions()[stripAt][fold].x - laidOnNow().x); };
    const double hanging = open();
    // Towards the inner fold, back over its pleat: the other way the strip, which hangs free, follows the hand whole.
    const Vec3 from = cloth.positions()[stripAt][fold];
    const double away = from.x >= cloth.positions()[stripAt][inner].x ? -1.0 : 1.0;
    cloth.hold(stripAt, fold, from + Vec3{2.0 * away, 0, 0});
    run(cloth, nothing, 1.0);
    const double pulled = open();
    cloth.letGo();
    run(cloth, nothing, 2.0);
    const double after = open();
    std::printf(
        "      the fold lies %.2f cm from the line it is laid on; pulled 2 cm, %.2f cm; 2 s after it is let go, %.2f cm; a layer is %.2f cm from the next\n",
        hanging, pulled, after, flat.layerGap);
    EXPECT(
        (pulled > hanging + flat.layerGap),
        "pulled, the fold parts from the line it is laid on by more than a layer: the layers are cloth of their own and slide, not held to the face");
    EXPECT((after < hanging + 0.5 * flat.layerGap), "let go, it shuts again within 2 seconds");
}

TEST_CASE(
    "a crease fades out where it is hardly turned: a sheet held level by one half hangs down over a crease of 1 degree as over no crease, and stays up over one of 30") {
    // 20 cm square, level, its upper half held; the other half hangs over the line across its middle.
    const auto droops = [](std::optional<Expr> angle) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
        const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
        if (angle) {
            doc.add(panel, Crease{.line = across.line.line(), .angle = *angle});
        }
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}, .tilt = 90});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        const PanelMesh& flat = mesh.panels[0];
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > 10.0 - 1e-6) {
                cloth.pin(0, point);
            }
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 2.0);
        // How far under the held half the free edge hangs.
        double held = 0.0;
        double free = 0.0;
        int heldCount = 0;
        int freeCount = 0;
        for (uint32_t point = 0; point < flat.points.size(); ++point) {
            if (flat.points[point].y > 10.0 - 1e-6) {
                held += cloth.positions()[0][point].y, ++heldCount;
            }
            if (flat.points[point].y < 1e-6) {
                free += cloth.positions()[0][point].y, ++freeCount;
            }
        }
        return held / heldCount - free / freeCount;
    };
    const double plain = droops(std::nullopt);
    const double faded = droops(Expr(1.0));
    const double turned = droops(Expr(30.0));
    std::printf("      the free edge hangs %.1f cm down over no crease, %.1f cm over a crease of 1 degree, %.1f cm over one of 30\n", plain,
                faded, turned);
    EXPECT((std::abs(faded - plain) < 1.0), "a crease of 1 degree holds next to nothing: the cloth hangs as it does over no crease");
    EXPECT((turned < plain - 2.0), "a crease of 30 degrees holds the cloth up, firmly");
}

TEST_CASE(
    "pleats that open towards the hem hang wider there than pressed ones; one pleat whose folds have creases of their own, not pressed, opens while its neighbours stay shut",
    "[slow]") {
    // 24 cm at the band with four pleats 3 cm deep, 30 cm long, hung from a band held still.
    struct Hung {
        double hem = 0.0;              // how wide the strip is 2 cm above its hem
        std::array<double, 4> open{};  // how far each pleat's fold is from the line it is laid on there
    };
    const auto hang = [](Expr opens, bool thirdNotPressed) {
        Document doc;
        const PanelId band = doc.add(Panel{.name = "band"});
        const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 3_cm});
        doc.arrange(band, Arrangement{.placed = true, .at = {0, 150, 0}});
        const PanelId strip = doc.add(Panel{.name = "strip"});
        const OpRef<Rect> rect = doc.add(strip, Rect{.width = 24_cm, .height = 30_cm});
        const OpRef<Pleats> pleats = doc.add(strip, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm, .opens = opens});
        if (thirdNotPressed) {
            doc.add(strip, Crease{.line = pleats.fold(3), .angle = 0_deg, .hold = 0.0});
            doc.add(strip, Crease{.line = pleats.innerFold(3), .angle = 0_deg, .hold = 0.0});
        }
        doc.arrange(strip, Arrangement{.placed = true, .at = {0, 133.5, 0}});
        doc.add(Seam::between({band, bandRect.bottom()}, {strip, rect.top()}));
        const Result shapes = evaluate(doc);
        const ClothMesh mesh = meshOf(doc, shapes, {.particleDistance = 2_cm});
        Cloth cloth(mesh, arranged(doc, mesh));
        const auto bandAt = static_cast<uint32_t>(mesh.find(band) - mesh.panels.data());
        const auto stripAt = static_cast<uint32_t>(mesh.find(strip) - mesh.panels.data());
        for (uint32_t point = 0; point < mesh.panels[bandAt].points.size(); ++point) {
            cloth.pin(bandAt, point);
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 4.0);
        const PanelMesh& flat = mesh.panels[stripAt];
        const std::vector<Vec3>& at = cloth.positions()[stripAt];
        const auto nearestTo = [&](Vec2 place) {
            uint32_t best = 0;
            for (uint32_t i = 0; i < flat.points.size(); ++i) {
                if (length(flat.points[i] - place) < length(flat.points[best] - place)) {
                    best = i;
                }
            }
            return best;
        };
        Hung hung;
        double low = 1e9;
        double high = -1e9;
        for (uint32_t i = 0; i < flat.points.size(); ++i) {
            if (std::abs(flat.points[i].y - 2.0) < 1.1) {
                low = std::min(low, at[i].x), high = std::max(high, at[i].x);
            }
        }
        hung.hem = high - low;
        for (std::size_t k = 0; k < 4; ++k) {
            const PleatLines lines = linesOf(shapes[strip].pleats[k]);
            hung.open[k] = length(at[nearestTo({lines.fold[0].x, 2.0})] - at[nearestTo({lines.laidOn[0].x, 2.0})]);
        }
        return hung;
    };
    const Hung pressed = hang(0_deg, false);
    const Hung opening = hang(120_deg, false);
    const Hung one = hang(0_deg, true);
    std::printf(
        "      pressed: hem %.1f cm, folds %.1f %.1f %.1f %.1f cm off; opening 120: hem %.1f cm, folds %.1f %.1f %.1f %.1f; the third not pressed: hem %.1f cm, folds %.1f %.1f %.1f %.1f\n",
        pressed.hem, pressed.open[0], pressed.open[1], pressed.open[2], pressed.open[3], opening.hem, opening.open[0], opening.open[1],
        opening.open[2], opening.open[3], one.hem, one.open[0], one.open[1], one.open[2], one.open[3]);
    EXPECT((pressed.hem < 28.0), "pressed pleats hang about as wide at the hem as at the band, 24 cm");
    for (std::size_t k = 0; k < 4; ++k) {
        EXPECT((opening.open[k] > pressed.open[k] + 2.5), "every pleat that opens by 120 degrees stands open at the hem");
    }
    EXPECT((opening.hem > pressed.hem + 2.0), "and the hem hangs wider");
    EXPECT((one.open[2] > pressed.open[2] + 1.5), "the pleat whose two folds are not pressed opens");
    EXPECT((one.open[0] < pressed.open[0] + 1.0 && one.open[1] < pressed.open[1] + 1.0),
           "and the pleats before it stay shut, as the Pleats layer presses them");
}

TEST_CASE(
    "a strip whose pleats have a hip line, sewn to a band held still, hangs with its pleats stitched shut from the band to the hip line and folded under it") {
    // 24 cm at the band with four pleats 3 cm deep, so 48 cm of cloth; 8 cm down it is 36 cm wide.
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 3_cm});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 150, 0}});
    const PanelId strip = doc.add(Panel{.name = "strip"});
    const OpRef<Rect> rect = doc.add(strip, Rect{.width = 24_cm, .height = 30_cm});
    doc.add(strip, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 36_cm, .angle = 140_deg});
    doc.arrange(strip, Arrangement{.placed = true, .at = {0, 133.5, 0}});
    doc.add(Seam::between({band, bandRect.bottom()}, {strip, rect.top()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const auto bandAt = static_cast<uint32_t>(mesh.find(band) - mesh.panels.data());
    const auto stripAt = static_cast<uint32_t>(mesh.find(strip) - mesh.panels.data());
    for (uint32_t point = 0; point < mesh.panels[bandAt].points.size(); ++point) {
        cloth.pin(bandAt, point);
    }
    Body nothing;
    nothing.floor = noGround;
    run(cloth, nothing, 8.0);
    const PanelMesh& flat = mesh.panels[stripAt];
    const std::vector<Vec3>& hangs = cloth.positions()[stripAt];
    std::size_t stitches = 0;
    double widest = 0.0;
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.panelA == stripAt && stitch.panelB == stripAt) {
            ++stitches, widest = std::max(widest, length(hangs[stitch.pointA] - hangs[stitch.pointB]));
        }
    }
    double left = 1e9;
    double right = -1e9;
    for (std::size_t i = 0; i < flat.points.size(); ++i) {
        if (flat.points[i].y < 1e-9) {
            left = std::min(left, hangs[i].x), right = std::max(right, hangs[i].x);
        }
    }
    std::printf(
        "      %zu stitches hold the pleats down, the widest %.2f cm; the hem hangs %.1f cm wide; the cloth still moves %.2f cm/s; %zu triangles pass through each other\n",
        stitches, widest, right - left, cloth.fastest(), crossings(mesh, cloth.positions()));
    EXPECT(cloth.openSeams().empty(), "the seam to the band is closed, and no stitch of a pleat is open");
    EXPECT((stitches >= 16 && widest < joinedWithin), "each fold lies on the line it is laid on, from the band to the hip line");
    EXPECT((right - left < 42.0),
           "at the hem the strip is nearer the 36 cm of its hips than the 48 cm of its cloth: the pleats are folded there too");
    EXPECT((cloth.fastest() < 5.0), "and it hangs still");
    EXPECT((crossings(mesh, cloth.positions()) == 0), "with no cloth through cloth: the layers the stitches hold lie in their order");
}

TEST_CASE("a layer that a stitch puts back in its order is put back there, and not thrown past it") {
    // A small sheet is sewn behind the middle of a larger one that is held still, and lies through it all round the stitch.
    // Moved back within a sub-step, it had the speed of that way: it flew 2 cm on, and the edge of a pleat below its last
    // stitch was thrown, fell back and was thrown again, for good.
    Body nothing;
    nothing.floor = noGround;
    Behaviour alone;  // only the stitch moves the small sheet
    alone.collidesWithItself = false;
    constexpr double behind = 0.15;
    double furthest = 0.0;
    double stillThrough = 0.0;
    for (const double through : {0.1, 0.2}) {
        for (const double distance : {1.0, 1.5, 2.0}) {
            Document doc;
            for (const double wide : {10.0, 6.0}) {
                const PanelId panel = doc.add(Panel{.name = "sheet"});
                doc.add(panel, Rect{.width = wide, .height = wide});
                doc.arrange(panel, Arrangement{.placed = true, .at = {0, 50, 0}});
            }
            ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
            std::array<uint32_t, 2> middle{};
            Placement at(2);
            for (std::size_t k = 0; k < 2; ++k) {
                const std::vector<Vec2>& points = mesh.panels[k].points;
                const double half = k == 0 ? 5.0 : 3.0;
                middle[k] = static_cast<uint32_t>(
                    std::ranges::min_element(points, {}, [&](Vec2 point) { return std::hypot(point.x - half, point.y - half); }) -
                    points.begin());
                for (const Vec2 point : points) {
                    const Vec2 from = point - points[middle[k]];
                    at[k].push_back(
                        {from.x, 50.0 + from.y, k == 0 ? 0.0 : (behind + through) * std::min(1.0, length(from) / distance) - behind});
                }
            }
            mesh.stitches.push_back(
                Stitch{.panelA = 0, .pointA = middle[0], .panelB = 1, .pointB = middle[1], .seam = {}, .under = behind});
            Cloth cloth(mesh, at, alone);
            for (uint32_t point = 0; point < at[0].size(); ++point) {
                cloth.pin(0, point);
            }
            cloth.step(nothing);
            for (const Vec3& p : cloth.positions()[1]) {
                furthest = std::max(furthest, -p.z);
            }
            for (const uint32_t point : std::views::iota(0U, static_cast<uint32_t>(at[1].size()))) {
                if (length(mesh.panels[1].points[point] - mesh.panels[1].points[middle[1]]) < 1.5 * distance) {
                    stillThrough = std::max(stillThrough, cloth.positions()[1][point].z);
                }
            }
        }
    }
    std::printf("      after a step the furthest is %.2f cm behind, and beside the stitch none is more than %.2f cm through\n", furthest,
                stillThrough);
    EXPECT(furthest < 0.6, "it stops about where the stitch holds it");
    EXPECT(stillThrough < 0.1, "and beside the stitch it is back, or nearly");
}

TEST_CASE("a stitch through layers does not jump from saying which is on top to saying nothing as the cloth folds a hair more there") {
    // A small sheet is sewn behind the middle of a larger one that is folded there and held still, and lies through it beside
    // the stitch. On a fold a stitch does not say which side the layer belongs on. Said in full up to a limit and not at all
    // past it, a pleat beside a waistband was moved past the limit in one step and back in the next, for good.
    Document doc;
    for (const double wide : {10.0, 6.0}) {
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        doc.add(panel, Rect{.width = wide, .height = wide});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 50, 0}});
    }
    ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    std::array<uint32_t, 2> middle{};
    for (std::size_t k = 0; k < 2; ++k) {
        const std::vector<Vec2>& points = mesh.panels[k].points;
        const double half = k == 0 ? 5.0 : 3.0;
        middle[k] = static_cast<uint32_t>(
            std::ranges::min_element(points, {}, [&](Vec2 at) { return std::hypot(at.x - half, at.y - half); }) - points.begin());
    }
    constexpr double behind = 0.15;
    constexpr double through = 0.1;
    mesh.stitches.push_back(Stitch{.panelA = 0, .pointA = middle[0], .panelB = 1, .pointB = middle[1], .seam = {}, .under = behind});
    Behaviour alone;  // only the stitch moves the small sheet
    alone.collidesWithItself = false;
    Body nothing;
    nothing.floor = noGround;
    std::vector<Vec3> before;
    double jump = 0.0;
    double furthest = 0.0;
    for (double fold = 80.0; fold < 90.0; fold += 0.05) {
        const double turned = fold / 2.0 * std::numbers::pi / 180.0;
        Placement at(2);
        for (std::size_t k = 0; k < 2; ++k) {
            for (const Vec2 point : mesh.panels[k].points) {
                const Vec2 from = point - mesh.panels[k].points[middle[k]];
                const double back = k == 0 ? 0.0 : behind - through * std::min(1.0, length(from));
                at[k].push_back({from.x * std::cos(turned), 50.0 + from.y, -std::abs(from.x) * std::sin(turned) - back});
            }
        }
        Cloth cloth(mesh, at, alone);
        for (uint32_t point = 0; point < at[0].size(); ++point) {
            cloth.pin(0, point);
        }
        cloth.step(nothing);
        std::vector<Vec3> went;
        for (std::size_t i = 0; i < at[1].size(); ++i) {
            went.push_back(cloth.positions()[1][i] - at[1][i]), furthest = std::max(furthest, length(went.back()));
        }
        for (std::size_t i = 0; i < before.size(); ++i) {
            jump = std::max(jump, length(went[i] - before[i]));
        }
        before = std::move(went);
    }
    std::printf("      0.05 degrees more of a fold change a step by at most %.2f cm; the furthest goes %.2f cm\n", jump, furthest);
    EXPECT(furthest > 1.0, "where it says it, the stitch moves the layer back behind the cloth");
    EXPECT(jump < 1.0, "and it stops saying so little by little");
}

TEST_CASE("two layers sewn together along a row are not moved by where their sides, nearly side by side, happen to cross") {
    // A sheet is sewn behind another of the same mesh that is held still, by two neighbouring particles, and lies through it
    // beside them. Their sides lie almost along each other, so a hair more of a turn moves the place where two of them cross
    // from one end to the other. Pushed whole wherever that was, the edge of a stitched-down pleat trembled for good.
    Document doc;
    for (int k = 0; k < 2; ++k) {
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 50, 0}});
    }
    ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const std::vector<Vec2>& points = mesh.panels[0].points;
    const auto nearest = [&](Vec2 to) {
        return static_cast<uint32_t>(std::ranges::min_element(points, {}, [&](Vec2 at) { return std::hypot(at.x - to.x, at.y - to.y); }) -
                                     points.begin());
    };
    const uint32_t first = nearest({5.0, 5.0});
    const uint32_t second = nearest({points[first].x, points[first].y + 2.0});
    constexpr double behind = 0.15;
    constexpr double through = 0.1;
    for (const uint32_t point : {first, second}) {
        mesh.stitches.push_back(Stitch{.panelA = 0, .pointA = point, .panelB = 1, .pointB = point, .seam = {}, .under = behind});
    }
    Behaviour alone;  // only the stitches move the sheet behind
    alone.collidesWithItself = false;
    Body nothing;
    nothing.floor = noGround;
    std::vector<Vec3> before;
    double jump = 0.0;
    for (double degrees = -3.0; degrees < 3.0; degrees += 0.05) {
        const double turn = degrees * std::numbers::pi / 180.0;
        Placement at(2);
        for (const Vec2 point : points) {
            const Vec2 from = point - points[first];
            at[0].push_back({from.x, 50.0 + from.y, 0.0});
            const double beside = std::min(length(from), length(point - points[second]));
            at[1].push_back({from.x * std::cos(turn) - from.y * std::sin(turn) + 0.02,
                             50.0 + from.x * std::sin(turn) + from.y * std::cos(turn),
                             through * std::min(1.0, beside) - behind * (1.0 - std::min(1.0, beside))});
        }
        Cloth cloth(mesh, at, alone);
        for (uint32_t point = 0; point < at[0].size(); ++point) {
            cloth.pin(0, point);
        }
        cloth.step(nothing);
        std::vector<Vec3> went;
        for (std::size_t i = 0; i < at[1].size(); ++i) {
            went.push_back(cloth.positions()[1][i] - at[1][i]);
        }
        for (std::size_t i = 0; i < before.size(); ++i) {
            jump = std::max(jump, length(went[i] - before[i]));
        }
        before = std::move(went);
    }
    std::printf("      0.05 degrees more of a turn change a step by at most %.3f cm\n", jump);
    EXPECT(jump < 0.05, "a hair more of a turn changes next to nothing");
}

TEST_CASE("pleats pressed flat and sewn into a band come to rest",
          "[slow]") {
    // Their folds pressed the layers nearer each other than cloth keeps from cloth: 28 cm/s for good.
    Document doc;
    doc.set(FabricId{}, Fabric{.thickness = 0.1, .stiffnessWarp = 45.0, .stiffnessWeft = 45.0});
    const PanelId band = doc.add(Panel{.name = "band"});
    const PanelId strip = doc.add(Panel{.name = "strip"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 3_cm});
    const OpRef<Rect> rect = doc.add(strip, Rect{.width = 24_cm, .height = 30_cm});
    doc.add(strip, Pleats{.edge = rect.top(), .count = 6, .depth = 2_cm});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 150, 0}});
    doc.arrange(strip, Arrangement{.placed = true, .at = {0, 133.5, 0}});
    doc.add(Seam::between({band, bandRect.bottom()}, {strip, rect.top()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const auto bandAt = static_cast<uint32_t>(mesh.find(band) - mesh.panels.data());
    for (uint32_t point = 0; point < mesh.panels[bandAt].points.size(); ++point) {
        cloth.pin(bandAt, point);
    }
    Body nothing;
    nothing.floor = noGround;
    run(cloth, nothing, 5.0);
    double fastest = 0.0;
    for (int step = 0; step < 60; ++step) {
        cloth.step(nothing);
        fastest = std::max(fastest, cloth.fastest());
    }
    std::printf("      in their sixth second the pleats move %.2f cm/s at most\n", fastest);
    EXPECT((cloth.sound() && !cloth.sewing()), "they are sewn");
    EXPECT((fastest < 1.0), "and hang still");
}

TEST_CASE(
    "a seam sewn through the layers of a pleat holds each layer behind the back of the cloth that shows, as far apart as cloth keeps from cloth, and no cloth passes through cloth there",
    "[slow]") {
    // 24 cm at the band with four pleats 3 cm deep, free under the band, of cloth 3 mm thick.
    Document doc;
    doc.set(FabricId{}, Fabric{.thickness = 0.3, .stiffnessWarp = 45.0, .stiffnessWeft = 45.0});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 3_cm});
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 150, 0}});
    const PanelId strip = doc.add(Panel{.name = "strip"});
    const OpRef<Rect> rect = doc.add(strip, Rect{.width = 24_cm, .height = 30_cm});
    doc.add(strip, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm});
    doc.arrange(strip, Arrangement{.placed = true, .at = {0, 133.5, 0}});
    doc.add(Seam::between({band, bandRect.bottom()}, {strip, rect.top()}));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 1.5_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const auto bandAt = static_cast<uint32_t>(mesh.find(band) - mesh.panels.data());
    const auto stripAt = static_cast<uint32_t>(mesh.find(strip) - mesh.panels.data());
    for (uint32_t point = 0; point < mesh.panels[bandAt].points.size(); ++point) {
        cloth.pin(bandAt, point);
    }
    Body nothing;
    nothing.floor = noGround;
    run(cloth, nothing, 6.0);
    const PanelMesh& flat = mesh.panels[stripAt];
    const std::vector<Vec3>& hangs = cloth.positions()[stripAt];
    std::size_t through = 0;
    std::size_t behind = 0;
    // The strip's top lies inside the band: in from the band's lower edge, which is up, and behind the band.
    std::size_t lapped = 0;
    std::size_t inside = 0;
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.lap == 0.0) {
            continue;
        }
        ++lapped;
        const Vec3 from = cloth.positions()[stitch.panelA][stitch.pointA];
        const Vec3 to = cloth.positions()[stitch.panelB][stitch.pointB];
        // Cloth 3 mm thick: where a fold and the cloth it lies on meet at one particle of the band, one of the two is less far in.
        inside += to.y - from.y > 0.05 && to.y - from.y < 0.45 && to.z < from.z ? 1 : 0;
    }
    std::printf("      %zu of %zu stitches hold the strip's top inside the band\n", inside, lapped);
    EXPECT((lapped >= 8 && inside == lapped), "the strip's top lies inside the band: in from its edge, as far as 3 mm, and behind it");
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.under == 0.0 || stitch.lap != 0.0) {
            continue;
        }
        // The way the cloth that shows faces, by its triangles at the stitch; on the fold itself they face both ways.
        Vec3 faces{};
        double around = 0.0;
        for (const auto& t : flat.triangles) {
            if (t[0] != stitch.pointA && t[1] != stitch.pointA && t[2] != stitch.pointA) {
                continue;
            }
            const Vec3 face = cross(hangs[t[1]] - hangs[t[0]], hangs[t[2]] - hangs[t[0]]);
            faces = faces + face, around += length(face);
        }
        if (length(faces) < 0.8 * around) {
            continue;
        }
        ++through;
        const double out = dot(hangs[stitch.pointB] - hangs[stitch.pointA], faces) / length(faces);
        behind += std::abs(out + stitch.under) < 0.1 ? 1 : 0;
    }
    std::printf(
        "      %zu of %zu layers lie behind the cloth that shows, as far as they are sewn; the cloth still moves %.2f cm/s; %zu triangles pass through each other\n",
        behind, through, cloth.fastest(), crossings(mesh, cloth.positions()));
    EXPECT(cloth.openSeams().empty(), "the seam is closed, through the layers too");
    EXPECT((through >= 8 && behind == through), "each layer is behind the back of the cloth that shows: one 3.5 mm, the next 7 mm");
    EXPECT((cloth.fastest() < 5.0), "and it hangs still");
    EXPECT((crossings(mesh, cloth.positions()) == 0), "with no cloth through cloth: beside the seam too the layers lie in their order");
}

TEST_CASE("pleats of thick cloth come to rest on their band, however far apart the particles are",
          "[slow]") {
    for (const double distance : {2.05, 2.3}) {
        // The layers beside a crease press on each other, and rubbed they turned the pleats to and fro.
        Document doc;
        doc.set(FabricId{}, Fabric{.thickness = 0.3, .stiffnessWarp = 45.0, .stiffnessWeft = 45.0});
        const PanelId band = doc.add(Panel{.name = "band"});
        const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 3_cm});
        doc.arrange(band, Arrangement{.placed = true, .at = {0, 150, 0}});
        const PanelId strip = doc.add(Panel{.name = "strip"});
        const OpRef<Rect> rect = doc.add(strip, Rect{.width = 24_cm, .height = 30_cm});
        doc.add(strip, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm});
        doc.arrange(strip, Arrangement{.placed = true, .at = {0, 133.5, 0}});
        doc.add(Seam::between({band, bandRect.bottom()}, {strip, rect.top()}));
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Cloth cloth(mesh, arranged(doc, mesh));
        const auto bandAt = static_cast<uint32_t>(mesh.find(band) - mesh.panels.data());
        for (uint32_t point = 0; point < mesh.panels[bandAt].points.size(); ++point) {
            cloth.pin(bandAt, point);
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 5.0);
        double fastest = 0.0;
        for (int step = 0; step < 60; ++step) {
            run(cloth, nothing, 1.0 / 60.0), fastest = std::max(fastest, cloth.fastest());
        }
        std::printf("      %.2f cm between particles: at most %.2f cm/s in the sixth second\n", distance, fastest);
        EXPECT(fastest < 1.0, "the pleats hang still");
        EXPECT(crossings(mesh, cloth.positions()) == 0, "and none goes through itself");
    }
}

TEST_CASE("finer cloth takes more sub-steps, in proportion to how many particles there are along a length") {
    const auto substepsAt = [](double distance) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "flag"});
        doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        return Cloth(mesh, arranged(doc, mesh)).substeps();
    };
    EXPECT((substepsAt(defaultParticleDistance) == 30), "cloth at the default particle distance takes 30 sub-steps a step");
    EXPECT((substepsAt(3_cm) == 30), "coarser cloth takes no fewer");
    EXPECT((substepsAt(1_cm) == 60), "cloth at 1 cm takes twice as many");
    EXPECT((substepsAt(0.5_cm) == 120), "cloth at 0.5 cm takes four times as many");
}

TEST_CASE("cloth gives no more once its seams are closed: a small finer panel sets the sub-steps from first to last") {
    // A strip of wool at 2 cm, held at its top, with a small finer panel sewn to its bottom.
    Document doc;
    doc.set(FabricId{}, Fabric{.weight = 210.0, .stretchWarp = 2.0, .stretchWeft = 3.0, .stretchBias = 4.0});
    const PanelId strip = doc.add(Panel{.name = "strip"});
    const OpRef<Rect> upper = doc.add(strip, Rect{.width = 10_cm, .height = 60_cm});
    const PanelId fine = doc.add(Panel{.name = "fine", .particleDistance = 1_cm});
    const OpRef<Rect> lower = doc.add(fine, Rect{.width = 10_cm, .height = 4_cm});
    doc.add(Seam{.a = {SeamStretch::whole({strip, upper.bottom()})}, .b = {SeamStretch::whole({fine, lower.top()}, false)}});
    doc.arrange(strip, Arrangement{.placed = true, .at = {0, 150, 0}});
    doc.arrange(fine, Arrangement{.placed = true, .at = {0, 117, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc));
    REQUIRE((!mesh.stitches.empty() && mesh.panels.size() == 2));
    Cloth cloth(mesh, arranged(doc, mesh));
    for (const uint32_t point : mesh.panels[0].along(upper.top())->points) {
        cloth.pin(0, point);
    }
    EXPECT((cloth.sewing() && cloth.substeps() == 60), "while it is sewn on, the finer panel's 60");
    run(cloth, Body{}, 6.0);
    EXPECT((!cloth.sewing() && cloth.openSeams().empty()), "it is sewn");
    EXPECT((cloth.substeps() == 60), "and still 60");
    const auto [low, high] = std::ranges::minmax(cloth.positions()[0] | std::views::transform(&Vec3::y));
    const double stretch = 100.0 * ((high - low) / 60.0 - 1.0);
    std::printf("      a strip of wool with a finer panel at its bottom hangs %.3f %% longer than it was cut\n", stretch);
    EXPECT((stretch < 0.06), "it gives as little as while it was sewn");
}

TEST_CASE("finer cloth stretches as little as coarser cloth under its own weight") {
    // A strip hanging from its top: with as many sub-steps at every particle distance, cloth at 0.5 cm hung
    // several times further past its length than cloth at 2 cm, and trousers at 0.5 cm slid off the body.
    const auto hangsBeyond = [](double distance) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "strip"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 6_cm, .height = 30_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        Cloth cloth(mesh, arranged(doc, mesh));
        const EdgeParticles* top = mesh.panels[0].along(rect.top());
        for (const uint32_t point : top->points) {
            cloth.pin(0, point);
        }
        run(cloth, Body{}, 1.0);
        const double pinned = cloth.positions()[0][top->points.front()].y;
        double lowest = pinned;
        for (const Vec3& p : cloth.positions()[0]) {
            lowest = std::min(lowest, p.y);
        }
        return pinned - lowest - 30.0;
    };
    const double coarse = hangsBeyond(2_cm);
    const double fine = hangsBeyond(0.5_cm);
    std::printf("      hangs beyond its 30 cm: %.2f cm at 2 cm, %.2f cm at 0.5 cm\n", coarse, fine);
    EXPECT((fine < 1.5 * coarse + 0.1), "at 0.5 cm it hangs about as far past its length as at 2 cm");
}

TEST_CASE("a step says how long each of its parts took, and how much it looked at") {
    // Two sheets lying flat, one 4 mm over the other: the search finds cloth near cloth.
    Document doc;
    for (const double height : {5.0, 5.4}) {
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, height, 0}, .tilt = 90});
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    EXPECT((cloth.lastStep().whole() == 0.0 && cloth.lastStep().particles == 0), "nothing is timed before the first step");

    const auto began = std::chrono::steady_clock::now();
    cloth.step(Body{});
    const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    const StepTimes& step = cloth.lastStep();
    EXPECT((std::ranges::all_of(step.milliseconds, [](double ms) { return ms >= 0.0; })), "no part takes less than no time");
    EXPECT((step.whole() > 0.0 && step.whole() <= took), "the parts add up to no more than the step took on the clock");
    EXPECT((step.of(StepPart::Search) > 0.0 && step.of(StepPart::Edges) > 0.0), "the search and the edges are timed");
    EXPECT((step.particles == mesh.panels[0].points.size() + mesh.panels[1].points.size()), "it counts every particle");
    EXPECT((step.substeps == cloth.substeps()), "and the sub-steps");
    EXPECT((step.pairsLookedAt > 0), "and the pairs of cloth near cloth it looked at");

    const auto again = std::chrono::steady_clock::now();
    cloth.step(Body{});
    const double next = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - again).count();
    EXPECT((cloth.lastStep().whole() <= next), "the next step starts its times from nothing");

    std::vector<std::string_view> names;
    for (std::size_t part = 0; part < stepParts; ++part) {
        names.push_back(nameOf(static_cast<StepPart>(part)));
    }
    std::ranges::sort(names);
    EXPECT((std::ranges::adjacent_find(names) == names.end() && !std::ranges::contains(names, std::string_view())),
           "every part has a name of its own");
}

TEST_CASE("a copy of a cloth goes on by itself, from where the cloth was") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "sheet"});
    doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 60, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Body nothing;
    Cloth cloth(mesh, arranged(doc, mesh));
    for (int i = 0; i < 5; ++i) {
        cloth.step(nothing);
    }
    const Placement then = cloth.positions();
    Cloth copy = cloth;
    cloth.step(nothing);
    EXPECT(copy.positions() == then, "a step of the cloth leaves the copy where it was");
    copy.step(nothing);
    EXPECT(copy.positions() == cloth.positions(), "and a step of the copy takes it to the same place");
}

TEST_CASE("the latest step tells what is asked of each particle, panel by panel, as often as it is asked") {
    // Two sheets lying flat, one 4 mm over the other, fall onto the floor: cloth is near cloth and pushed off it.
    Document doc;
    for (const double height : {5.0, 5.4}) {
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, height, 0}, .tilt = 90});
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    const auto total = [&](Watched what) {
        double sum = 0.0;
        for (const std::vector<float>& panel : cloth.watched(what)) {
            for (const float value : panel) {
                sum += value;
            }
        }
        return sum;
    };
    EXPECT((total(Watched::PushedOutOfBody) == 0.0 && total(Watched::PairsLookedAt) == 0.0),
           "before the first step there is nothing to tell");
    cloth.step(Body{});
    EXPECT((cloth.watched(Watched::Nothing).empty()), "asked for nothing, it tells nothing");
    const std::vector<std::vector<float>> pairs = cloth.watched(Watched::PairsLookedAt);
    REQUIRE(pairs.size() == 2);
    EXPECT((pairs[0].size() == mesh.panels[0].points.size() && pairs[1].size() == mesh.panels[1].points.size()),
           "a number for every particle of each panel");
    EXPECT((total(Watched::PairsLookedAt) > 0.0), "the particles near the other sheet are in pairs");
    const double most = std::max(std::ranges::max(pairs[0]), std::ranges::max(pairs[1]));
    EXPECT_NEAR(topOf(Watched::PairsLookedAt, pairs), most, "the top of its colours is the most any particle has");

    for (int i = 0; i < 30; ++i) {
        cloth.step(Body{});
    }
    EXPECT((total(Watched::PushedOutOfBody) > 0.0), "the floor pushes the lower sheet out");
    EXPECT((total(Watched::PushedOffCloth) > 0.0), "and that one the upper, told of the same step");
    const std::vector<std::vector<float>> stretch = cloth.watched(Watched::Stretch);
    EXPECT((std::ranges::all_of(
               stretch, [](const std::vector<float>& p) { return std::ranges::all_of(p, [](float s) { return s > -1.0F && s < 0.5F; }); })),
           "the stretch of a resting sheet is small");
    EXPECT_NEAR(topOf(Watched::Stretch, stretch), 0.1, "the stretch's colours always run to 10 %");
    EXPECT((total(Watched::Tangled) == 0.0), "nothing goes through anything");
}

TEST_CASE("a large panel falls the same every time, however its strips are shared out",
          "[slow]") {
    Document doc;
    const PanelId sheet = doc.add(Panel{.name = "sheet"});
    doc.add(sheet, Rect{.width = 120_cm, .height = 90_cm});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement start = arranged(doc, mesh);
    const auto corner = static_cast<uint32_t>(std::ranges::min_element(mesh.panels[0].points, {}, [](Vec2 p) { return p.x + p.y; }) -
                                              mesh.panels[0].points.begin());
    const auto drape = [&] {
        Cloth cloth(mesh, start);
        cloth.pin(0, corner);
        for (int i = 0; i < 40; ++i) {
            cloth.step(Body{});
        }
        return cloth.positions();
    };
    const Placement once = drape();
    bool same = true;
    for (int again = 0; again < 4; ++again) {
        const Placement now = drape();
        for (std::size_t i = 0; i < once[0].size(); ++i) {
            same = same && length(now[0][i] - once[0][i]) == 0.0;
        }
    }
    EXPECT(same, "every drape ends in the same places to the last digit");
    EXPECT(worstStretch(mesh, once) < 0.2, "and nothing comes apart where two strips meet");
}

TEST_CASE("a lining sewn to the same edge as its skirt stays inside it, both wider than the band that gathers them",
          "[slow]") {
    // The seam draws both into folds. Let loose wherever a few places were through, the lining came out through the skirt all round.
    constexpr double ring = 10.5;
    constexpr double level = 120.0;
    constexpr double tall = 30.0;
    std::size_t through = 0;
    for (const double apart : {1.9, 2.0, 2.1}) {
        Document doc;
        std::array<PanelId, 3> panels;
        std::array<OpRef<Rect>, 3> rects;
        constexpr std::array radius{ring, 1.4 * ring - 1.0, 1.4 * ring};
        constexpr std::array height{4.0, tall, tall};
        constexpr std::array middle{level + 2.0, level - tall / 2.0 - 1.0, level - tall / 2.0 - 1.0};  // the band, the lining, the skirt
        for (std::size_t k = 0; k < 3; ++k) {
            panels[k] = doc.add(Panel{.name = "tube"});
            rects[k] = doc.add(panels[k], Rect{.width = 2.0 * std::numbers::pi * radius[k], .height = height[k]});
            doc.add(Seam::between({panels[k], rects[k].right()}, {panels[k], rects[k].left()}));
        }
        for (const std::size_t k : {1U, 2U}) {
            doc.add(Seam::between({panels[0], rects[0].bottom()}, {panels[k], rects[k].top()}));
        }
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = apart});
        std::vector<std::vector<Vec3>> start(3);
        for (std::size_t k = 0; k < 3; ++k) {
            for (const Vec2 at : mesh.panels[k].points) {
                start[k].push_back(
                    {radius[k] * std::sin(at.x / radius[k]), middle[k] + at.y - height[k] / 2.0, radius[k] * std::cos(at.x / radius[k])});
            }
        }
        Cloth cloth(mesh, start);
        REQUIRE(crossings(mesh, cloth.positions()) == 0);
        for (uint32_t i = 0; i < mesh.panels[0].points.size(); ++i) {
            cloth.pin(0, i);
        }
        Body nothing;
        nothing.floor = noGround;
        run(cloth, nothing, 4.0);
        REQUIRE((cloth.sound() && !cloth.sewing()));
        through += crossings(mesh, cloth.positions());
    }
    std::printf("      the lining goes through the skirt at %zu places in all\n", through);
    EXPECT(through < 60, "few places at any particle distance");
}

TEST_CASE("fine cloth that is no longer wanted is left while it is being made") {
    using Clock = std::chrono::steady_clock;
    using Milliseconds = std::chrono::duration<double, std::milli>;
    Document doc;
    for (const double x : {-40.0, 40.0}) {
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {x, 100, 0}});
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 0.5});
    const Placement start = arranged(doc, mesh);
    // Called off at a tenth of the way, at two tenths and so on, each beside one made whole: another program may slow both.
    constexpr int tenths = 10;
    double made = 0.0;
    double left = 0.0;
    for (int tenth = 0; tenth < tenths; ++tenth) {
        const auto began = Clock::now();
        {
            Cloth cloth(mesh, start);
            cloth.leaveOut({1});
        }
        const Milliseconds whole = Clock::now() - began;
        std::atomic<bool> stop = false;
        Clock::time_point calledOff;
        std::jthread other([&] {
            std::this_thread::sleep_for(whole * tenth / tenths);
            calledOff = Clock::now();
            stop = true;
        });
        {
            Cloth cloth(mesh, start, {}, &stop);
            if (!stop) {
                cloth.leaveOut({1}, {}, &stop);
            }
        }
        const auto ended = Clock::now();
        other.join();
        made += whole.count();
        left += std::max(Milliseconds(ended - calledOff).count(), 0.0);
    }
    std::printf("      made in %.0f ms; called off, it was left after %.1f ms\n", made / tenths, left / tenths);
    EXPECT((left < made / 10.0), "it is not made to the end first, which would take half of the time");
}
