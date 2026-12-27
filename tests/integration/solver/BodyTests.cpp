#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <ranges>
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
