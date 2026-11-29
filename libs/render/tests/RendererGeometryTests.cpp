// Unit tests of RendererGeometry.cpp: what the graphics card is handed, and that
// it keeps it. Skipped where there is no Vulkan.

#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "RendererHelpers.h"

using namespace twintailor;
using namespace twintailor::render;
using namespace twintailor::tests;

TEST_CASE("a surface with a shared shape is drawn as one with its own points, picture after picture, and another takes its place")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    const auto shapeOfSquare = [](float size, float z, Colour colour) {
        const Surface own = square(size, z, colour);
        Surface shared{.points = {}, .normals = {}, .triangles = {}, .colour = colour};
        shared.shape = std::make_shared<const Shape>(Shape{.points = own.points, .normals = own.normals, .triangles = own.triangles});
        return shared;
    };
    const Colour red{1.0f, 0.0f, 0.0f}, green{0.0f, 1.0f, 0.0f};
    const Lines line{{{-40, 100, 40}, {40, 100, 40}}, {0.0f, 0.0f, 1.0f, 1.0f}};
    const auto pictureOf = [&](std::vector<Surface> surfaces) {
        Scene scene;
        scene.surfaces = std::move(surfaces);
        scene.lines = {line};
        const auto picture = draw(scene, 96, 72);
        REQUIRE(picture);
        return picture->pixels;
    };
    const auto plain = pictureOf({square(60.0f, 0.0f, red), square(20.0f, 20.0f, green)});
    {
        // A shape behind, a surface of its own in front, and a line: each from its own buffer.
        const Surface behind = shapeOfSquare(60.0f, 0.0f, red);
        EXPECT(pictureOf({behind, square(20.0f, 20.0f, green)}) == plain, "the same picture");
        EXPECT(pictureOf({behind, square(20.0f, 20.0f, green)}) == plain, "and again, from the card");
        const Surface front = shapeOfSquare(20.0f, 20.0f, green);
        EXPECT(pictureOf({behind, front}) == plain, "two shapes");
        Surface again = behind;
        again.colour = green;
        again.back = std::nullopt;
        EXPECT(pictureOf({again}) == pictureOf({square(60.0f, 0.0f, green)}), "a shape takes the colour it is drawn in");
    }
    // Those are gone; others are made, which may take their places in memory.
    for (const float size : {40.0f, 10.0f, 50.0f}) {
        const Surface next = shapeOfSquare(size, 0.0f, red);
        EXPECT(pictureOf({next}) == pictureOf({square(size, 0.0f, red)}), "the new shape, not what was there before");
    }
    EXPECT(pictureOf({square(60.0f, 0.0f, red), square(20.0f, 20.0f, green)}) == plain, "and without any, as at first");
}

TEST_CASE("a scene is handed to the card once: it is drawn from wherever it is seen, with whatever is in front of it, until another is drawn")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    const Colour red{1.0f, 0.0f, 0.0f}, green{0.0f, 1.0f, 0.0f}, blue{0.0f, 0.0f, 1.0f};
    Scene made;
    made.surfaces.push_back(square(60.0f, 0.0f, red));
    made.lines.push_back({.points = {{-40, 100, 40}, {40, 100, 40}}, .colour = blue, .lift = 0.5f});
    Surface inFront = square(10.0f, 30.0f, green);
    inFront.lit = false;
    OrbitCamera camera;
    camera.yaw = 30.0;
    const View ahead = facing(96, 72), aside = camera.view({96, 72});

    const auto kept = std::make_shared<Scene>(made);
    const auto straight = renderer()->draw(kept, ahead);
    REQUIRE(straight);
    // The same scene, kept, against one that is handed over afresh.
    const auto again = [&](const View& view, const std::vector<Surface>& overlay) {
        const auto picture = renderer()->draw(kept, view, overlay);
        REQUIRE(picture);
        return picture->pixels;
    };
    const auto fromAside = again(aside, {});
    const auto covered = again(ahead, {inFront});
    const auto uncovered = again(ahead, {});
    EXPECT((fromAside == draw(made, aside)->pixels), "from another side, as a fresh one");
    EXPECT((covered == draw(made, ahead, {inFront})->pixels && covered != straight->pixels), "with something in front");
    EXPECT((uncovered == straight->pixels), "and without it again");

    // A scene is not changed once drawn: what is changed in it all the same is not sent to the card.
    REQUIRE(renderer()->draw(kept, ahead));  // `draw` above has drawn others since
    kept->surfaces[0].colour = green;
    EXPECT((again(ahead, {}) == straight->pixels), "it is the one the card holds");
    const auto changed = renderer()->draw(std::make_shared<const Scene>(*kept), ahead);
    REQUIRE(changed);
    EXPECT(changed->pixels != straight->pixels, "another scene is drawn as it is");
}
