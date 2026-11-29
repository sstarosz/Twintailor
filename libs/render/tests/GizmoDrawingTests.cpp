// Unit tests of GizmoDrawing.cpp: what is drawn of the gizmo and of the axes in
// the corner.

#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "GizmoHelpers.h"

using namespace twintailor;
using namespace twintailor::render;
using namespace twintailor::tests;
using session::GizmoMode;

TEST_CASE("the gizmo is drawn flat, without light and shade, so it stands out")
{
    for (const GizmoMode mode : {GizmoMode::Move, GizmoMode::Rotate, GizmoMode::Scale}) {
        std::vector<Surface> overlay;
        addGizmo(overlay, inMode(mode), aslant().view(size), std::nullopt);
        REQUIRE(!overlay.empty());
        bool flat = true;
        for (const Surface& part : overlay) flat = flat && !part.lit;
        EXPECT(flat, "every part of it is drawn in its colour alone");
    }
    EXPECT((gizmoArrowPixels >= 120.0 && gizmoRingPixels >= 95.0), "and big enough: arrows of at least 120 pixels, rings of at least 95");
}

TEST_CASE("the gizmo is as big on the screen near and far, and bigger on a denser screen")
{
    OrbitCamera camera = aslant();
    std::vector<Surface> near_, far_, dense;
    addGizmo(near_, gizmo, camera.view(size), std::nullopt);
    camera.distance = 1200.0;
    addGizmo(far_, gizmo, camera.view(size), std::nullopt);
    Gizmo denser = gizmo;
    denser.pixel = 2.0;
    addGizmo(dense, denser, camera.view(size), std::nullopt);
    const auto reach = [](const std::vector<Surface>& drawn) {
        double most = 0.0;
        for (const Point& p : drawn.front().points) most = std::max(most, static_cast<double>(p.x));
        return most;
    };
    EXPECT((std::abs(reach(far_) / reach(near_) - 3.0) < 0.05), "three times as far, three times as long in space");
    EXPECT((std::abs(reach(dense) / reach(far_) - 2.0) < 0.05), "twice the pixels, twice as long");
}

TEST_CASE("the handle held is drawn in the selection colour")
{
    const OrbitCamera camera = aslant();
    std::vector<Surface> overlay;
    addGizmo(overlay, gizmo, camera.view(size), GizmoHandle::AlongY);
    REQUIRE(overlay.size() == 6);  // three arrows, the two planes not seen edge on, the middle
    const Colour y = overlay[1].colour, x = overlay[0].colour;
    EXPECT((y.red == 1.0f && y.green == 0.75f), "the y arrow is amber");
    EXPECT((x.green != 0.75f), "the x arrow keeps its own colour");
}

TEST_CASE("the axes in the corner stay in the bottom left, x red, y green, z blue, however the camera turns")
{
    for (const double yaw : {0.0, 90.0, -135.0}) {
        OrbitCamera camera = aslant();
        camera.yaw = yaw;
        camera.distance = yaw == 90.0 ? 150.0 : 900.0;
        std::vector<Surface> overlay;
        addCornerAxes(overlay, camera.view(size), 1.0);
        REQUIRE(overlay.size() == 3);
        EXPECT((overlay[0].colour.red > overlay[0].colour.green && overlay[1].colour.green > overlay[1].colour.red &&
                overlay[2].colour.blue > overlay[2].colour.red),
               "x red, y green, z blue");
        bool inCorner = true;
        for (const Surface& arrow : overlay)
            for (const Point& p : arrow.points) {
                const std::optional<PicturePoint> at = pictureOf(camera.view(size), {p.x, p.y, p.z});
                inCorner = inCorner && at && at->x > 0.0 && at->x < 80.0 && at->y > size.height - 80.0 && at->y < size.height;
            }
        EXPECT(inCorner, "every point of them is drawn within 80 pixels of the bottom left corner");
    }
}
