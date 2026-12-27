#include <array>
#include <cmath>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/render/Camera.h"

using namespace twintailor;
using namespace twintailor::render;

namespace {

// Where the graphics card draws a point, by the view's matrix: x and y from -1
// to 1 (y down), depth from 0 to 1, behind the eye where w <= 0.
struct Drawn {
    double x = 0.0, y = 0.0, depth = 0.0, w = 0.0;
};
Drawn byTheCard(const View& view,
                Vec3 p) {
    std::array<double, 4> out{};
    for (int row = 0; row < 4; ++row) {
        out[row] = view.matrix.at(row, 0) * p.x + view.matrix.at(row, 1) * p.y + view.matrix.at(row, 2) * p.z + view.matrix.at(row, 3);
    }
    if (out[3] <= 0.0) {
        return {0.0, 0.0, 0.0, out[3]};
    }
    return {out[0] / out[3], out[1] / out[3], out[2] / out[3], out[3]};
}

// Whether every corner of a box is in a picture of this size.
bool inView(const OrbitCamera& camera,
            ViewSize size,
            const Bounds3& box) {
    const View view = camera.view(size);
    bool inside = true;
    for (int corner = 0; corner < 8; ++corner) {
        const Vec3 p{corner & 1 ? box.max.x : box.min.x, corner & 2 ? box.max.y : box.min.y, corner & 4 ? box.max.z : box.min.z};
        const Drawn at = byTheCard(view, p);
        inside = inside && at.w > 0.0 && std::abs(at.x) <= 1.0 && std::abs(at.y) <= 1.0 && at.depth > 0.0 && at.depth < 1.0;
    }
    return inside;
}

}  // namespace

static_assert(
    [] {
        Matrix m;
        m.at(1, 2) = 5.0F;
        return m.values[9] == 5.0F && std::as_const(m).at(1, 2) == 5.0F;
    }(),
    "a matrix keeps its numbers column after column");

TEST_CASE("the camera looks at its target from the front, with y up") {
    OrbitCamera camera;
    camera.pitch = 0.0;
    const View view = camera.view({800, 800});
    const Drawn middle = byTheCard(view, camera.target);
    EXPECT((std::abs(middle.x) < 1e-5 && std::abs(middle.y) < 1e-5 && middle.depth > 0.0 && middle.depth < 1.0),
           "the target is in the middle of the picture");
    EXPECT((camera.eye().z > camera.target.z), "it starts in front of the body, which faces +z");
    const Drawn right = byTheCard(view, camera.target + Vec3{10.0, 0.0, 0.0});
    const Drawn up = byTheCard(view, camera.target + Vec3{0.0, 10.0, 0.0});
    EXPECT((right.x > 0.0 && up.y < 0.0), "+x is to the right and +y up (the picture's y runs down)");
    const Drawn behind = byTheCard(view, camera.eye() + camera.toEye() * 10.0);
    EXPECT((behind.w <= 0.0), "what is behind the camera is said to be");
    EXPECT((view.toLight.y > camera.toEye().y && dot(view.toLight, camera.toEye()) > 0.9), "the light is at the eye, a little above it");
}

TEST_CASE("a point is drawn by the card where the view says it is") {
    OrbitCamera camera;
    camera.yaw = 40.0;
    camera.pitch = 25.0;
    for (const ViewSize size : {ViewSize{1200, 900}, ViewSize{300, 900}}) {
        const View view = camera.view(size);
        const Vec3 point{25.0, 130.0, -15.0};
        const std::optional<PicturePoint> said = pictureOf(view, point);
        REQUIRE(said.has_value());
        const Drawn card = byTheCard(view, point);
        EXPECT(
            (std::abs((card.x + 1.0) / 2.0 * size.width - said->x) < 1e-2 && std::abs((card.y + 1.0) / 2.0 * size.height - said->y) < 1e-2),
            "wide or narrow, the matrix and pictureOf agree");
    }
}

TEST_CASE("a ray through a place in the picture comes back to that place") {
    OrbitCamera camera;
    camera.yaw = 30.0;
    camera.pitch = 20.0;
    const View view = camera.view({1200, 900});
    for (const PicturePoint at : {PicturePoint{600, 450}, PicturePoint{100, 50}, PicturePoint{1100, 800}}) {
        const Ray ray = rayThrough(view, at);
        const std::optional<PicturePoint> back = pictureOf(view, ray.from + ray.direction * 250.0);
        REQUIRE(back.has_value());
        EXPECT((std::abs(back->x - at.x) < 1e-3 && std::abs(back->y - at.y) < 1e-3),
               "a point along the ray is drawn where the ray started");
    }
    EXPECT((!pictureOf(view, camera.eye() + camera.toEye() * 10.0).has_value()), "a point behind the camera is drawn nowhere");
}

TEST_CASE("orbit, pan and dolly move the camera as Maya's does") {
    OrbitCamera camera;
    const double distance = camera.distance;
    camera.orbit(300.0, 0.0);  // 90 degrees
    EXPECT((std::abs(camera.yaw + 90.0) < 1e-9 && std::abs(length(camera.eye() - camera.target) - distance) < 1e-9),
           "orbiting keeps the distance");
    camera.orbit(0.0, 1000.0);
    EXPECT((camera.pitch <= 89.0), "it cannot turn over the top");

    OrbitCamera panned;
    const Vec3 under = panned.target;
    panned.pan(100.0, 0.0, 800.0);
    const std::optional<PicturePoint> now = pictureOf(panned.view({800, 800}), under);
    REQUIRE(now.has_value());
    EXPECT((now->x > 400.0 && std::abs(now->y - 400.0) < 1e-3), "panning left moves what was in the middle to the right, under the mouse");
    EXPECT((std::abs(now->x - 500.0) < 0.4), "by as many pixels as the mouse");

    camera.dolly(0.5);
    EXPECT((std::abs(camera.distance - distance / 2.0) < 1e-9), "dolly brings it nearer");
    camera.dolly(1e-9);
    EXPECT((camera.distance >= 10.0), "but not through its target");
}

TEST_CASE("framing a box puts all of it in the picture") {
    OrbitCamera camera;
    camera.yaw = 30.0;
    const Bounds3 box{.min = {-40.0, 0.0, -25.0}, .max = {40.0, 175.0, 25.0}};
    camera.frame(box, {900, 900});
    EXPECT(inView(camera, {900, 900}, box), "every corner of the box is in view");
    EXPECT((std::abs(camera.target.y - 87.5) < 1e-9 && std::abs(camera.yaw - 30.0) < 1e-9),
           "about its middle, from where the camera looked");
}

TEST_CASE("framing puts all of a box in a picture that is narrower than it is tall") {
    const Bounds3 box{.min = {-80.0, 0.0, -20.0}, .max = {80.0, 175.0, 20.0}};  // a body with its arms out
    OrbitCamera narrow;
    OrbitCamera wide;
    OrbitCamera square;
    narrow.frame(box, {450, 900});
    EXPECT(inView(narrow, {450, 900}, box), "seen from farther off, so that its sides are in too");
    wide.frame(box, {1600, 900});
    square.frame(box, {900, 900});
    EXPECT((std::abs(wide.distance - square.distance) < 1e-9 && narrow.distance > square.distance),
           "a wide picture is framed by its height, as a square one is");

    const Bounds3 slim{.min = {-20.0, 0.0, -15.0}, .max = {20.0, 175.0, 15.0}};
    narrow.frame(slim, {600, 900});
    square.frame(slim, {900, 900});
    EXPECT((inView(narrow, {600, 900}, slim) && std::abs(narrow.distance - square.distance) < 1e-9),
           "a box that is slim enough for a narrow picture is framed by its height too");

    for (const double yaw : {0.0, 35.0, 90.0, 145.0}) {
        for (const double pitch : {-60.0, 0.0, 60.0}) {
            OrbitCamera turned;
            turned.yaw = yaw;
            turned.pitch = pitch;
            turned.frame(box, {300, 900});
            EXPECT(inView(turned, {300, 900}, box), "from wherever the camera looks");
        }
    }
}
