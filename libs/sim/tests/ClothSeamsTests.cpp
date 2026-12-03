// Unit tests of ClothSeams.cpp: seams drawn closed, and those left open.

#include <algorithm>
#include <cmath>
#include <cstdio>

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

TEST_CASE("seams pull panels together")
{
    // A front and a back, facing each other 20 cm apart, sewn down both sides.
    Document doc;
    PanelId front = doc.add(Panel{.name = "front"});
    OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    PanelId back = doc.add(Panel{.name = "back"});
    OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    doc.add(Seam::between({front, frontRect.left()}, {back, backRect.right()}));
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 100, 10}});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 100, -10}, .turn = 180});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    cloth.pin(0, mesh.panels[0].along(frontRect.top())->points.back());   // hold the front up by its two top corners
    cloth.pin(0, mesh.panels[0].along(frontRect.top())->points.front());
    const auto widestGap = [&] {
        double gap = 0.0;
        for (const Stitch& s : mesh.stitches) gap = std::max(gap, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
        return gap;
    };
    EXPECT((std::abs(widestGap() - 20.0) < 1e-9 && mesh.stitches.size() == 32), "the stitches start 20 cm long");
    run(cloth, Body{}, 0.1);
    EXPECT((widestGap() > 10.0 && widestGap() < 20.0), "they are drawn in at the speed of a thread, not at once");
    run(cloth, Body{}, 4.0);
    std::printf("      sewn: widest stitch %.3f cm, fastest %.2f cm/s, stretch %.1f%%\n", widestGap(), cloth.fastest(), 100 * worstStretch(mesh, cloth.positions()));
    EXPECT((cloth.sound() && widestGap() < 0.1), "and end up closed");
    double lowestBack = 1e9;
    for (const Vec3& p : cloth.positions()[1]) lowestBack = std::min(lowestBack, p.y);
    EXPECT((lowestBack > 60.0), "the back hangs from the front instead of falling to the floor");
    EXPECT((worstStretch(mesh, cloth.positions()) < 0.05), "without stretching");
}

TEST_CASE("a seam that cannot close is reported as left open, with how far apart it stayed")
{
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
    for (const uint32_t panel : {0u, 1u})
        for (uint32_t point = 0; point < mesh.panels[panel].points.size(); ++point) cloth.pin(panel, point);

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

TEST_CASE("a seam left open is no longer reported once it closes")
{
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

TEST_CASE("one edge sewn to two others is drawn closed along both")
{
    // A tall panel, with the right side 60 cm long, facing two panels one above the other, each 30 cm on that side.
    Document doc;
    const PanelId tall = doc.add(Panel{.name = "tall"});
    const OpRef<Rect> tallRect = doc.add(tall, Rect{.width = 10_cm, .height = 60_cm});
    const PanelId upper = doc.add(Panel{.name = "upper"});
    const OpRef<Rect> upperRect = doc.add(upper, Rect{.width = 10_cm, .height = 30_cm});
    const PanelId lower = doc.add(Panel{.name = "lower"});
    const OpRef<Rect> lowerRect = doc.add(lower, Rect{.width = 10_cm, .height = 30_cm});
    // The tall side runs up; the left sides of the others run down, upper first.
    Seam seam = Seam::between({tall, tallRect.right()}, {upper, upperRect.left()});
    seam.b.push_back(SeamEdge{{lower, lowerRect.left()}});
    doc.add(seam);
    doc.arrange(tall, Arrangement{.placed = true, .at = {0, 100, 10}});
    doc.arrange(upper, Arrangement{.placed = true, .at = {0, 115, -10}, .turn = 180});
    doc.arrange(lower, Arrangement{.placed = true, .at = {0, 85, -10}, .turn = 180});
    const ClothMesh mesh = meshOf(doc, evaluate(doc), {.particleDistance = 2_cm});
    Cloth cloth(mesh, arranged(doc, mesh));
    cloth.pin(0, mesh.panels[0].along(tallRect.top())->points.back());
    cloth.pin(0, mesh.panels[0].along(tallRect.top())->points.front());
    const auto widestGap = [&] {
        double gap = 0.0;
        for (const Stitch& s : mesh.stitches) gap = std::max(gap, length(cloth.positions()[s.panelA][s.pointA] - cloth.positions()[s.panelB][s.pointB]));
        return gap;
    };
    EXPECT((!mesh.stitches.empty() && std::abs(widestGap() - 20.0) < 1.0), "the stitches start about 20 cm long");
    run(cloth, Body{}, 4.0);
    EXPECT((cloth.sound() && widestGap() < 0.1), "and end up closed along both pieces");
    EXPECT((worstStretch(mesh, cloth.positions()) < 0.05), "without stretching");
}
