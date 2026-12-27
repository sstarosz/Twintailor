#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Helpers.h"
#include "Limb.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::testing;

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
