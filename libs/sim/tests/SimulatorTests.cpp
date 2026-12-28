// Unit tests of Cloth.cpp: what each call promises. How cloth moves is tested in tests/integration/SolverTests.cpp.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numbers>
#include <ranges>
#include <ratio>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "Spread.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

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
    Simulator cloth(mesh, start);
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
    const auto widest = [&](const Simulator& cloth) {
        double most = 0.0;
        for (const Stitch& s : mesh.stitches) {
            most = std::max(most, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
        }
        return most;
    };
    Simulator cloth(mesh, start);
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

TEST_CASE("a held particle that is pinned stays where it was pinned when it is let go") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 50, 0}});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Simulator cloth(mesh, arranged(doc, mesh));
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
    Simulator cloth(mesh, arranged(doc, mesh));
    const double nowhere = std::numeric_limits<double>::quiet_NaN();
    cloth.hold(0, 0, {nowhere, 0, 0});
    EXPECT(!cloth.holding(), "a place that is no number is ignored");
    cloth.hold(0, 0, {0, 60, 0});
    cloth.hold(0, 0, {0, std::numeric_limits<double>::infinity(), 0});
    run(cloth, Body{}, 0.5);
    EXPECT(cloth.sound(), "and every particle is still somewhere");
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
            Simulator cloth(mesh, arranged(doc, mesh));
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
        Simulator cloth(mesh, arrangedNow);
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
    Simulator hangs(mesh, at);
    run(hangs, body, 4.0);
    REQUIRE(!hangs.sewing());
    Going going;
    hangs.going(going);
    Simulator again = Simulator::resumed(mesh, hangs.positions(), hangs.time(), true, going);
    run(hangs, body, 1.0), run(again, same, 1.0);
    double most = 0.0;
    for (std::size_t i = 0; i < at[0].size(); ++i) {
        most = std::max(most, length(hangs.positions()[0][i] - again.positions()[0][i]));
    }
    std::printf("      made again, the skirt is %.6f cm from where it would have been\n", most);
    EXPECT(most == 0.0, "every particle is at the same place");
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
    Simulator cloth(mesh, arranged(doc, mesh));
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

    const Simulator again = Simulator::resumed(mesh, cloth.positions(), cloth.time(), true);
    EXPECT((again.openSeams() == cloth.openSeams()), "a cloth brought back as it was says the same");
    const Simulator unfinished = Simulator::resumed(mesh, cloth.positions(), cloth.time(), false);
    EXPECT((unfinished.sewing() && unfinished.openSeams().empty()), "one brought back still sewing has not given up yet");
    const Simulator carried = Simulator::continued(mesh, arranged(doc, mesh), cloth, mesh);
    EXPECT((carried.sewing() && carried.openSeams().empty()), "after a change the seams are drawn in anew");

    cloth.leaveOut({1});
    EXPECT(cloth.openSeams().empty(), "the seam of a panel left out holds nothing, and is not open");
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
    Simulator cloth(mesh, arranged(doc, mesh));
    for (int step = 0; step < 60; ++step) {
        cloth.step(Body{});
    }
    Going going;
    cloth.going(going);
    REQUIRE(going.pushedOut.leftSome > 30);
    REQUIRE(going.pushedOut.between < 1.0);
    Going again;
    Simulator::resumed(mesh, cloth.positions(), cloth.time(), true, going).going(again);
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
    Simulator cloth(mesh, arranged(doc, mesh));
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

TEST_CASE("a change of wrap bends the cloth as it bends the panel, keeping how far it hangs from it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 120, 20}, .turn = 20, .wrap = 60});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Placement flat = arranged(doc, mesh);
    const Simulator fresh(mesh, flat);

    // Bent more, and carried elsewhere in the same change.
    const Arrangement was = doc.get(panel).arrangement;
    Arrangement now = was;
    now.wrap = 180.0;
    now.at.y += 15.0;
    now.turn += 70.0;
    doc.arrange(panel, now);
    const Placement bent = arranged(doc, mesh);
    const std::vector<Moved> moved{Moved{panel, Motion{.before = was, .after = now}}};

    const Simulator unhung = Simulator::continued(mesh, bent, fresh, mesh, moved);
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
    const Simulator draped = Simulator::continued(mesh, bent, Simulator(mesh, hanging), mesh, moved);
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
    Simulator draped(whole, arranged(doc, whole));
    run(draped, Body{}, 3.0);

    // The corner dragged past the opposite side: the outline crosses itself.
    const ClothMesh crossed = meshOf(doc, testing::crossed(doc, panel, rect.topRight(), {-45, 0}), {.particleDistance = 2_cm});
    REQUIRE((crossed.panels[0].triangles.empty() && !crossed.panels[0].problem.empty()));
    Simulator waiting = Simulator::continued(crossed, arranged(doc, crossed), draped, whole);
    EXPECT(waiting.positions()[0].empty(), "while it cannot be meshed it has no cloth");
    run(waiting, Body{}, 0.5);
    // Further, still crossed: it waits through any number of changes.
    const ClothMesh further = meshOf(doc, testing::crossed(doc, panel, rect.topRight(), {-50, 0}), {.particleDistance = 2_cm});
    const Simulator still = Simulator::continued(further, arranged(doc, further), waiting, crossed);

    const ClothMesh mended = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Simulator back = Simulator::continued(mended, arranged(doc, mended), still, further);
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
    const Simulator carried = Simulator::continued(further, arranged(doc, further), still, further, {Moved{panel, motion}});
    const Simulator moved = Simulator::continued(mended, arranged(doc, mended), carried, further);
    REQUIRE(moved.positions()[0].size() == draped.positions()[0].size());
    off = 0.0;
    for (std::size_t i = 0; i < draped.positions()[0].size(); ++i) {
        off = std::max(off, length(moved.positions()[0][i] - motion(draped.positions()[0][i])));
    }
    EXPECT(off < 1e-9, "a panel moved while it had no cloth took its drape along");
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
            Simulator cloth(mesh, at, alone);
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
        Simulator cloth(mesh, at, alone);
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
        Simulator cloth(mesh, at, alone);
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

TEST_CASE("finer cloth takes more sub-steps, in proportion to how many particles there are along a length") {
    const auto substepsAt = [](double distance) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "flag"});
        doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100, 0}});
        const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = distance});
        return Simulator(mesh, arranged(doc, mesh)).substeps();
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
    Simulator cloth(mesh, arranged(doc, mesh));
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

TEST_CASE("a step says how long each of its parts took, and how much it looked at") {
    // Two sheets lying flat, one 4 mm over the other: the search finds cloth near cloth.
    Document doc;
    for (const double height : {5.0, 5.4}) {
        const PanelId panel = doc.add(Panel{.name = "sheet"});
        doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, height, 0}, .tilt = 90});
    }
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Simulator cloth(mesh, arranged(doc, mesh));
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
    Simulator cloth(mesh, arranged(doc, mesh));
    for (int i = 0; i < 5; ++i) {
        cloth.step(nothing);
    }
    const Placement then = cloth.positions();
    Simulator copy = cloth;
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
    Simulator cloth(mesh, arranged(doc, mesh));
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
        Simulator cloth(mesh, start);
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
            Simulator cloth(mesh, start);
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
            Simulator cloth(mesh, start, {}, &stop);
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
