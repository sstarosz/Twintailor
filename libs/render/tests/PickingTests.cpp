#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Measurement.h"
#include "twintailor/render/Picking.h"
#include "twintailor/render/Scene.h"
#include "twintailor/session/Session.h"
#include "twintailor/sim/Mesh.h"

using namespace twintailor;
using namespace twintailor::render;

namespace {

// A camera looking straight at the point (0, 100, 0) from the front.
OrbitCamera level() {
    OrbitCamera camera;
    camera.target = {0.0, 100.0, 0.0};
    camera.pitch = 0.0;
    camera.yaw = 0.0;
    camera.distance = 400.0;
    return camera;
}

// A square facing the camera, `size` cm across, centred on (0, 100, z).
Surface square(float size,
               float z,
               std::optional<PanelId> panel) {
    const float h = size / 2.0F;
    return {.points = {{-h, 100.0F - h, z}, {h, 100.0F - h, z}, {h, 100.0F + h, z}, {-h, 100.0F + h, z}},
            .normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}},
            .triangles = {0, 1, 2, 0, 2, 3},
            .colour = {},
            .panel = panel};
}

constexpr ViewSize size{.width = 1200, .height = 900};

}  // namespace

TEST_CASE("the panel under the mouse is found, unless the body is in front of it") {
    const OrbitCamera camera = level();
    Scene scene;
    scene.surfaces.push_back(square(40.0F, 0.0F, PanelId{7}));
    const std::optional<PanelId> middle = panelAt(scene, camera.view(size), {600, 450});
    EXPECT((middle == PanelId{7}), "the middle of the picture is on the panel");
    EXPECT((!panelAt(scene, camera.view(size), {20, 20}).has_value()), "a corner of the picture is on nothing");

    scene.surfaces.push_back(square(10.0F, 30.0F, std::nullopt));  // the body, nearer the camera
    EXPECT((!panelAt(scene, camera.view(size), {600, 450}).has_value()), "where the body is in front, no panel is under the mouse");
    const std::optional<PicturePoint> beside = pictureOf(camera.view(size), {15.0, 100.0, 0.0});
    REQUIRE(beside.has_value());
    EXPECT((panelAt(scene, camera.view(size), *beside) == PanelId{7}), "beside the body the panel is under the mouse again");

    // The same with the body's geometry in a shared shape.
    const Surface nearer = square(10.0F, 30.0F, std::nullopt);
    Surface shaped{.points = {}, .normals = {}, .triangles = {}, .colour = {}};
    shaped.shape = std::make_shared<const Shape>(Shape{.points = nearer.points, .normals = nearer.normals, .triangles = nearer.triangles});
    scene.surfaces.back() = shaped;
    EXPECT((!panelAt(scene, camera.view(size), {600, 450}) && panelAt(scene, camera.view(size), *beside) == PanelId{7}),
           "a shape is in the way as any surface is");
}

TEST_CASE("through a see-through body the cloth behind it is under the mouse") {
    const OrbitCamera camera = level();
    Scene scene;
    Surface body = square(40.0F, 30.0F, std::nullopt);  // nearer the camera than the cloth
    body.colour.alpha = 0.35F;
    body.nearestOnly = true;
    scene.surfaces = {body, square(10.0F, 0.0F, PanelId{7})};
    EXPECT((panelAt(scene, camera.view(size), {600, 450}) == PanelId{7}), "what shows through the body can be clicked");
    const std::optional<ClothHit> hit = clothAt(scene, camera.view(size), {600, 450});
    EXPECT((hit && hit->panel == PanelId{7}), "and pulled");
    const std::optional<PicturePoint> bodyAlone = pictureOf(camera.view(size), {15.0, 100.0, 30.0});
    REQUIRE(bodyAlone.has_value());
    EXPECT((!panelAt(scene, camera.view(size), *bodyAlone) && !clothAt(scene, camera.view(size), *bodyAlone)),
           "with no cloth behind it, there is nothing there");
}

TEST_CASE("the cloth under the mouse gives the spot and the nearest particle") {
    const OrbitCamera camera = level();
    Scene scene;
    scene.surfaces.push_back(square(40.0F, 0.0F, PanelId{3}));
    const std::optional<PicturePoint> nearCorner = pictureOf(camera.view(size), {15.0, 112.0, 0.0});  // near the corner (20, 120)
    REQUIRE(nearCorner.has_value());
    const std::optional<ClothHit> hit = clothAt(scene, camera.view(size), *nearCorner);
    REQUIRE(hit.has_value());
    EXPECT((hit->panel == PanelId{3}), "it is the panel");
    EXPECT((hit->point == 2U), "the particle nearest the spot is the top right corner");
    EXPECT((length(hit->at - Vec3{15.0, 112.0, 0.0}) < 1e-6), "the spot is where the ray meets the cloth");
}

TEST_CASE("the spot of the cloth under the mouse is found on its flat panel, from either side, between the particles round it") {
    const OrbitCamera camera = level();
    // The front of the cloth, then its back half a millimetre behind it, with only the back met.
    Surface cloth = square(40.0F, 0.05F, PanelId{3});
    const Surface back = square(40.0F, -0.05F, PanelId{3});
    cloth.sides = 2;
    cloth.points.insert(cloth.points.end(), back.points.begin(), back.points.end());
    cloth.normals.insert(cloth.normals.end(), back.normals.begin(), back.normals.end());
    cloth.triangles = {4, 5, 6, 4, 6, 7};
    Scene scene;
    scene.surfaces.push_back(cloth);
    // The flat panel: the square as the table has it, its lower left corner at the origin.
    sim::ClothMesh mesh;
    mesh.panels.push_back({.panel = PanelId{3}, .points = {{0, 0}, {40, 0}, {40, 40}, {0, 40}}, .triangles = {{0, 1, 2}, {0, 2, 3}}});
    const std::optional<ClothHit> hit = clothAt(scene, camera.view(size), *pictureOf(camera.view(size), {15.0, 112.0, 0.0}));
    REQUIRE(hit.has_value());
    const std::optional<Vec2> flat = flatOf(mesh, *hit);
    REQUIRE(flat.has_value());
    // The back is met half a millimetre behind the place aimed at: seen in perspective, a hair beside it.
    EXPECT((length(*flat - Vec2{35.0, 32.0}) < 0.01), "the spot clicked, not its nearest particle, on the flat panel");
    EXPECT((!flatOf(sim::ClothMesh{}, *hit)), "a mesh without the panel has no such spot");
}

TEST_CASE("the spot under the mouse on a piece of cloth beside a crease is found between the particles of the cloth's triangle") {
    const OrbitCamera camera = level();
    // One layer of four particles, and after it two points beside a crease down the left side: each a tenth of
    // the way from a particle on the crease (0, 3) to the third of their triangle (1). The piece drawn is the
    // strip along the crease.
    Surface cloth = square(40.0F, 0.0F, PanelId{3});
    const auto between = [&](std::uint32_t from, std::uint32_t to) {
        const Point a = cloth.points[from];
        const Point b = cloth.points[to];
        cloth.points.push_back({a.x + (b.x - a.x) * 0.1F, a.y + (b.y - a.y) * 0.1F, a.z});
        cloth.normals.push_back(cloth.normals[from]);
        cloth.between.push_back({.from = from, .to = to, .share = 0.1F});
    };
    between(0, 1);
    between(3, 1);
    cloth.triangles = {0, 4, 5, 0, 5, 3};
    Scene scene;
    scene.surfaces.push_back(cloth);
    sim::ClothMesh mesh;
    mesh.panels.push_back({.panel = PanelId{3}, .points = {{0, 0}, {40, 0}, {40, 40}, {0, 40}}, .triangles = {{0, 1, 3}, {1, 2, 3}}});
    // 3 cm from the left side, 10 cm up.
    const std::optional<ClothHit> hit = clothAt(scene, camera.view(size), *pictureOf(camera.view(size), {-17.0, 90.0, 0.0}));
    REQUIRE(hit.has_value());
    EXPECT((hit->particles[0] < 4 && hit->particles[1] < 4 && hit->particles[2] < 4),
           "its particles are particles of the cloth, not points beside the crease");
    EXPECT((std::abs(hit->shares[0] + hit->shares[1] + hit->shares[2] - 1.0) < 1e-9), "their shares add up to 1");
    EXPECT((hit->point == 0U), "the particle nearest the spot is the one on the crease below it");
    const std::optional<Vec2> flat = flatOf(mesh, *hit);
    REQUIRE(flat.has_value());
    EXPECT((length(*flat - Vec2{3.0, 10.0}) < 0.01), "and the spot is where it was clicked on the flat panel");
}

// #307
TEST_CASE("cloth drawn with two sides gives the particle under the mouse from either side") {
    const OrbitCamera camera = level();
    // The front of the cloth, then its back half a millimetre behind it: point k + 4 is particle k.
    Surface cloth = square(40.0F, 0.05F, PanelId{3});
    const Surface back = square(40.0F, -0.05F, PanelId{3});
    cloth.sides = 2;
    cloth.points.insert(cloth.points.end(), back.points.begin(), back.points.end());
    cloth.normals.insert(cloth.normals.end(), back.normals.begin(), back.normals.end());
    cloth.triangles = {4, 5, 6, 4, 6, 7};  // only the back, so that the ray meets it
    Scene scene;
    scene.surfaces.push_back(cloth);
    const std::optional<PicturePoint> nearCorner = pictureOf(camera.view(size), {15.0, 112.0, 0.0});
    REQUIRE(nearCorner.has_value());
    const std::optional<ClothHit> hit = clothAt(scene, camera.view(size), *nearCorner);
    REQUIRE(hit.has_value());
    EXPECT((hit->point == 2U), "met on the back, the particle nearest the spot is still the top right corner");
}

TEST_CASE("a hand moved across the view keeps the spot it holds under the mouse") {
    OrbitCamera camera = level();
    camera.yaw = 40.0;
    camera.pitch = 25.0;
    const Vec3 held{10.0, 90.0, 5.0};
    const PicturePoint pressed = *pictureOf(camera.view(size), held);
    const PicturePoint now{pressed.x + 80.0, pressed.y - 30.0};
    const std::optional<Vec3> by = acrossTheView(camera.view(size), held, pressed, now);
    REQUIRE(by.has_value());
    const PicturePoint after = *pictureOf(camera.view(size), held + *by);
    EXPECT((std::abs(after.x - now.x) < 1e-6 && std::abs(after.y - now.y) < 1e-6), "the moved spot is drawn under the mouse");
    EXPECT((std::abs(dot(*by, camera.toEye())) < 1e-9), "it moves in the plane facing the camera");
}

// #250
TEST_CASE("the spot of the body under the mouse is found, whatever is in front of it") {
    const OrbitCamera camera = level();
    Scene scene;
    const Surface body = square(40.0F, 0.0F, std::nullopt);
    scene.surfaces = {body, square(10.0F, 30.0F, PanelId{7})};  // cloth nearer the camera
    const std::optional<PicturePoint> spot = pictureOf(camera.view(size), {5.0, 90.0, 0.0});
    REQUIRE(spot.has_value());
    const std::optional<SurfaceSpot> met = bodyAt(scene, camera.view(size), *spot);
    REQUIRE(met);
    // The spot is in the triangle, shares and all.
    const auto at = [&](std::uint32_t corner) {
        return scene.surfaces[0].shownPoints()[scene.surfaces[0].shownTriangles()[met->triangle * 3 + corner]];
    };
    const double x = at(0).x + (at(1).x - at(0).x) * met->u + (at(2).x - at(0).x) * met->v;
    const double y = at(0).y + (at(1).y - at(0).y) * met->u + (at(2).y - at(0).y) * met->v;
    EXPECT((std::abs(x - 5.0) < 0.05 && std::abs(y - 90.0) < 0.05), "where the mouse is");
    const std::optional<PicturePoint> through = pictureOf(camera.view(size), {0.0, 100.0, 30.0});
    REQUIRE(through.has_value());
    EXPECT(bodyAt(scene, camera.view(size), *through).has_value(), "behind cloth too");
    scene.surfaces[0].nearestOnly = true;
    scene.surfaces[0].colour.alpha = 0.35F;
    EXPECT(bodyAt(scene, camera.view(size), *spot).has_value(), "and of a see-through body");
    EXPECT((!bodyAt(scene, camera.view(size), {20, 20})), "beside the body, none");
}
