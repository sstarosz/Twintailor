// Unit tests of GizmoParts.cpp: where a gizmo's parts are as a view sees it.

#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "GizmoHelpers.h"
#include "GizmoParts.h"

using namespace twintailor;
using namespace twintailor::render;
using namespace twintailor::tests;

TEST_CASE("an arrow keeps its size on the screen, and a gizmo behind the eye is not seen")
{
    const View view = aslant().view(size);
    const std::optional<Seen> seen = seenFrom(gizmo, view);
    REQUIRE(seen);
    EXPECT_NEAR(seen->arrow, gizmoArrowPixels * seen->perPixel, "the arrow is as many pixels long as it should be");
    EXPECT_NEAR(length(seen->toEye), 1.0, "the way to the eye is of unit length");

    Gizmo behind = gizmo;
    behind.centre = view.eye - view.forward * 50.0;
    EXPECT(!seenFrom(behind, view), "behind the eye there is nothing to see");
}

TEST_CASE("move has three arrows and three squares, scale the panel's own and one square, rotate neither")
{
    EXPECT(directionsOf(inMode(GizmoMode::Move)).size() == 3, "an arrow along each axis");
    EXPECT(planesOf(inMode(GizmoMode::Move)).size() == 3, "a square between each two axes");
    EXPECT(directionsOf(inMode(GizmoMode::Scale)).size() == 3, "the panel's own x, y and z");
    EXPECT(planesOf(inMode(GizmoMode::Scale)).size() == 1, "one square, between the panel's x and y");
    EXPECT(directionsOf(inMode(GizmoMode::Rotate)).empty(), "rotating has rings, not arrows");
    EXPECT(planesOf(inMode(GizmoMode::Rotate)).empty(), "nor squares");
}

TEST_CASE("a square seen edge on is not shown")
{
    const Seen seen{.toEye = {0.0, 0.0, 1.0}};
    EXPECT(planeShown(seen, {.a = {1.0, 0.0, 0.0}, .b = {0.0, 1.0, 0.0}}), "one that faces the eye is");
    EXPECT(!planeShown(seen, {.a = {0.0, 0.0, 1.0}, .b = {0.0, 1.0, 0.0}}), "one seen edge on is not");
}

TEST_CASE("a ring about an axis shows only its front half and a little more")
{
    const Seen seen{.toEye = {0.0, 0.0, 1.0}};
    constexpr double radius = 10.0;
    const Ring edgeOn = ringOf(gizmo, seen, {0.0, 1.0, 0.0}, radius, true);
    EXPECT(!edgeOn.closed, "seen edge on it is open");
    for (const Vec3& point : edgeOn.points)
        EXPECT(dot(point - gizmo.centre, seen.toEye) >= -0.25 * radius - 1e-9, "no point lies far behind the centre");

    EXPECT(ringOf(gizmo, seen, {0.0, 0.0, 1.0}, radius, true).closed, "facing the eye it is whole");
    EXPECT(ringOf(gizmo, seen, {0.0, 1.0, 0.0}, radius, false).closed, "and so is the one that is never cut");
}
