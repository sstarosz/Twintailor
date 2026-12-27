#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <optional>
#include <ranges>
#include <tuple>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "Lines.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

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
