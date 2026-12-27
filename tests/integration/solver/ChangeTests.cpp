#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <ranges>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "Lines.h"
#include "Locator.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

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
