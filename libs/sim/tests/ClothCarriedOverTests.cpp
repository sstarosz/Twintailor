// Unit tests of ClothCarriedOver.cpp: a drape kept through changes of the
// pattern.

#include <algorithm>
#include <cmath>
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

TEST_CASE("cloth stays draped when the pattern changes")
{
    // A cloth hanging over a ball; then the pattern is made wider.
    Document doc;
    PanelId panel = doc.add(Panel{.name = "cloth"});
    OpRef<Rect> rect = doc.add(panel, Rect{.width = 50_cm, .height = 50_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 80, 0}, .tilt = 90});
    const Body ball = bodyFrom(tests::limb({0, 50, 0}, {0, 50, 0}, 15, 15, 48));
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    run(cloth, ball, 3.0);
    const auto heights = [](const Cloth& c, std::size_t which = 0) {
        std::pair<double, double> range{1e9, -1e9};
        for (const Vec3& p : c.positions()[which]) range = {std::min(range.first, p.y), std::max(range.second, p.y)};
        return range;
    };
    const auto draped = heights(cloth);

    // The same pattern again changes nothing.
    Cloth same = Cloth::continued(mesh, arranged(doc, mesh), cloth, mesh);
    double moved = 0.0;
    for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) moved = std::max(moved, length(same.positions()[0][i] - cloth.positions()[0][i]));
    EXPECT((moved < 1e-9 && same.time() == cloth.time()), "carried over to the same pattern, every particle stays where it is");

    // Wider by 12 cm: the cloth there was stays draped, and a panel sewn to
    // nothing grows about its middle: a new strip continues from each side.
    doc.set(rect, &Rect::width, 62_cm);
    const ClothMesh wider = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth carried = Cloth::continued(wider, arranged(doc, wider), cloth, mesh);
    const auto after = heights(carried);
    std::printf("      draped y %.1f..%.1f; carried to the wider pattern y %.1f..%.1f\n", draped.first, draped.second, after.first, after.second);
    EXPECT((carried.positions()[0].size() > cloth.positions()[0].size()), "the wider pattern has more particles");
    EXPECT((std::abs(after.second - draped.second) < 0.5), "its middle is still resting on the ball, not back in the air");
    EXPECT((after.first < 55.0), "and its sides still hang");
    EXPECT((carried.time() == cloth.time()), "time carries on");
    // Particles at spots that had a particle before are exactly where those were.
    int shared = 0;
    double off = 0.0;
    for (std::size_t n = 0; n < wider.panels[0].points.size(); ++n)
        for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i)
            if (std::hypot(mesh.panels[0].points[i].x - (wider.panels[0].points[n].x - 6.0), mesh.panels[0].points[i].y - wider.panels[0].points[n].y) < 1e-9) {
                ++shared;
                off = std::max(off, length(carried.positions()[0][n] - cloth.positions()[0][i]));
            }
    EXPECT((shared > 300 && off < 1e-9), "particles at the same spot from the middle are exactly where they were");
    run(carried, ball, 2.0);
    double deepest = 1e9;
    for (const Vec3& p : carried.positions()[0]) deepest = std::min(deepest, distanceTo(ball, p));
    std::printf("      two seconds on: stretch %.1f%%, nearest to the ball %.2f cm, fastest %.2f cm/s\n", 100 * worstStretch(wider, carried.positions()), deepest, carried.fastest());
    EXPECT((carried.sound() && deepest > 0.2 && worstStretch(wider, carried.positions()) < 0.04), "it settles again, whole and outside the ball");

    // A second panel added later starts where it is arranged; the first stays draped.
    PanelId extra = doc.add(Panel{.name = "extra"});
    doc.add(extra, Rect{.width = 10_cm, .height = 10_cm});
    doc.arrange(extra, Arrangement{.placed = true, .at = {80, 120, 0}});
    const ClothMesh two = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth withExtra = Cloth::continued(two, arranged(doc, two), carried, wider);
    EXPECT((std::abs(heights(withExtra, 1).second - 125.0) < 1e-9), "a new panel starts where it is arranged");
    EXPECT((std::abs(heights(withExtra, 0).second - heights(carried).second) < 1e-6), "while the first stays draped");
    // Carried through space while it hangs: a quarter turn and 30 cm up. It
    // goes as a whole, drape and all; nothing starts again.
    const Arrangement was = doc.get(panel).arrangement;
    Arrangement now = was;
    now.at.y += 30.0;
    now.turn += 90.0;
    const Motion motion{.before = was, .after = now};
    Cloth carriedOff = Cloth::continued(two, arranged(doc, two), withExtra, two, {Moved{panel, motion}});
    double furthest = 0.0;
    for (std::size_t i = 0; i < two.panels[0].points.size(); ++i)
        furthest = std::max(furthest, length(carriedOff.positions()[0][i] - motion(withExtra.positions()[0][i])));
    EXPECT((furthest < 1e-9), "a panel carried through space takes its drape with it");
    EXPECT((std::abs(heights(carriedOff, 0).second - (heights(withExtra, 0).second + 30.0)) < 1e-9), "30 cm higher, as it was carried");
    const Vec3 sideways = motion.turned({1, 0, 0});
    EXPECT((std::abs(sideways.x) < 1e-12 && std::abs(sideways.z + 1.0) < 1e-12), "and turned a quarter about the vertical");
}

TEST_CASE("a change of wrap bends the cloth as it bends the panel, keeping how far it hangs from it")
{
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
    for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) off = std::max(off, length(unhung.positions()[0][i] - bent[0][i]));
    EXPECT((off < 1e-9), "cloth that hangs nowhere else than its panel is just where the new arrangement puts it");

    // Cloth that hangs 3 cm below where its panel is arranged still does, turned with the panel.
    Placement hanging = flat;
    for (Vec3& at : hanging[0]) at = at + Vec3{2, -3, 0};
    const Cloth draped = Cloth::continued(mesh, bent, Cloth(mesh, hanging), mesh, moved);
    const Vec3 turnedWith = moved[0].motion.turned({2, -3, 0});
    off = 0.0;
    for (std::size_t i = 0; i < mesh.panels[0].points.size(); ++i) off = std::max(off, length(draped.positions()[0][i] - (bent[0][i] + turnedWith)));
    EXPECT((off < 1e-9), "its drape is kept on the new curve");
}

TEST_CASE("a panel that has no cloth for a while takes its drape back when it has some again")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    const OpRef<AdjustPoint> corner = doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 0_cm, .dy = 0_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 20, 0}, .tilt = 80, .anchor = Vec2{15, 15}});
    const ClothMesh whole = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth draped(whole, arranged(doc, whole));
    run(draped, Body{}, 3.0);

    // The corner dragged past the opposite side: the outline crosses itself.
    doc.set(corner, &AdjustPoint::dx, Expr(-45));
    const ClothMesh crossed = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    REQUIRE((crossed.panels[0].triangles.empty() && !crossed.panels[0].problem.empty()));
    Cloth waiting = Cloth::continued(crossed, arranged(doc, crossed), draped, whole);
    EXPECT(waiting.positions()[0].empty(), "while it cannot be meshed it has no cloth");
    run(waiting, Body{}, 0.5);
    // Further, still crossed: it waits through any number of changes.
    doc.set(corner, &AdjustPoint::dx, Expr(-50));
    const ClothMesh further = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Cloth still = Cloth::continued(further, arranged(doc, further), waiting, crossed);

    doc.set(corner, &AdjustPoint::dx, Expr(0));
    const ClothMesh mended = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    const Cloth back = Cloth::continued(mended, arranged(doc, mended), still, further);
    REQUIRE(back.positions()[0].size() == draped.positions()[0].size());
    double off = 0.0;
    for (std::size_t i = 0; i < draped.positions()[0].size(); ++i) off = std::max(off, length(back.positions()[0][i] - draped.positions()[0][i]));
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
    for (std::size_t i = 0; i < draped.positions()[0].size(); ++i) off = std::max(off, length(moved.positions()[0][i] - motion(draped.positions()[0][i])));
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
double strays(Cloth& cloth, const ClothMesh& mesh, const Body& body, double below = 1e9) {
    const std::vector<Vec3> from = cloth.positions()[0];
    double most = 0.0;
    for (int step = 0; step < 180; ++step) {
        cloth.step(body);
        for (std::size_t i = 0; i < from.size(); ++i)
            if (mesh.panels[0].points[i].y < below) most = std::max(most, length(cloth.positions()[0][i] - from[i]));
    }
    return most;
}

} // namespace

TEST_CASE("draped cloth keeps its weight and friction while a seam elsewhere is drawn closed")
{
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

TEST_CASE("with the first part of a split edge sewn and draped, sewing the second part closes it and leaves the first where it was")
{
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
        for (const Stitch& s : both.stitches)
            if (s.seam == upper) gap = std::max(gap, length(now.positions()[s.panelA][s.pointA] - now.positions()[s.panelB][s.pointB]));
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

// #304
TEST_CASE("a new wrap does not bend a skirt hung from its band: its drape is kept")
{
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 48_cm, .height = 4_cm});
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(skirt, Rect{.width = 48_cm, .height = 20_cm});
    doc.add(skirt, Pleats{.edge = rect.top(), .count = 6, .depth = 2_cm, .hipDown = 8_cm, .hipWidth = 60_cm});
    doc.add(Seam::between({band, bandRect.bottom()}, {skirt, rect.top()}));
    doc.arrange(band, Arrangement{.placed = true, .at = {0, 100, 48.0 / radians(360.0)}, .wrap = 360});
    Arrangement was{.placed = true, .at = {0, 80, 12}, .wrap = 180};
    doc.arrange(skirt, was);
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    for (int i = 0; i < 60; ++i) cloth.step({});
    Arrangement now = was;
    now.wrap = 300.0;
    doc.arrange(skirt, now);
    const Cloth after = Cloth::continued(mesh, arranged(doc, mesh), cloth, mesh, {Moved{skirt, Motion{.before = was, .after = now}}});
    double most = 0.0;
    for (std::size_t i = 0; i < mesh.panels[1].points.size(); ++i) most = std::max(most, length(after.positions()[1][i] - cloth.positions()[1][i]));
    EXPECT(most < 0.05, "no particle of the drape moves");
}
