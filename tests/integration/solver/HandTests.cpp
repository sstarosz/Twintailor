#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ranges>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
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
