// Unit tests of RendererWindow.cpp: drawing into a window, one that is never
// shown (Windows only). Skipped where there is no Vulkan.

#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "HiddenWindow.h"
#include "RendererHelpers.h"

using namespace twintailor;
using namespace twintailor::render;
using namespace twintailor::tests;

#ifdef _WIN32
TEST_CASE("a window is drawn into, picture after picture, also when it changes size")
{
    auto made = Renderer::create({.forWindows = true});
    if (!made) SKIP("No Vulkan on this machine: " << made.error());
    Renderer& drawing = **made;
    const tests::HiddenWindow window(drawing.instance(), 400, 300);  // goes after the swapchain, before the renderer
    auto chain = drawing.swapchainFor(window.surface());
    REQUIRE(chain);
    Scene first;
    first.surfaces.push_back(square(60.0f, 0.0f, {1.0f, 0.0f, 0.0f}));
    first.lines.push_back({.points = {{-40, 100, 40}, {40, 100, 40}}, .colour = {0.0f, 0.0f, 1.0f}});
    const auto scene = std::make_shared<const Scene>(first);
    const std::vector<Surface> overlay{square(10.0f, 30.0f, {0.0f, 1.0f, 0.0f})};
    const auto shown = [&](int width, int height) {
        const std::expected<void, std::string> presented = (*chain)->present(scene, facing(width, height), overlay);
        INFO((presented ? std::string() : presented.error()));
        return presented.has_value();
    };
    for (int i = 0; i < 5; ++i) EXPECT(shown(400, 300), "picture after picture");
    for (int i = 0; i < 3; ++i) EXPECT(shown(401, 300), "also asked for a size the window does not quite have");
    window.resize(500, 300);
    for (int i = 0; i < 3; ++i) EXPECT(shown(500, 300), "a window of a new size");
    window.resize(0, 0);
    EXPECT(shown(0, 0), "one with no size has nothing to show");
    EXPECT(shown(400, 300), "even if it is asked for a picture");
    window.resize(400, 300);
    EXPECT(shown(400, 300), "and shows again");
    EXPECT(drawing.draw(scene, facing(64, 48)), "the same renderer still draws off screen");
}
#endif

TEST_CASE("a renderer not made to draw into windows says so when asked for one")
{
    if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
    const auto chain = renderer()->swapchainFor(nullptr);  // refused before the window is looked at
    EXPECT((!chain && chain.error().find("window") != std::string::npos), "words, not a crash");
}
