// Unit tests of ClothStep.cpp: the cloth falling, hanging and resting.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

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
