#pragma once
// What the renderer's tests draw with: one renderer for all of them, a square
// to draw and a camera facing it.
//
//   if (!renderer()) SKIP("No Vulkan on this machine: " << whyNoVulkan());
//   const auto picture = draw(scene, 96, 72);

#include <memory>
#include <string>
#include <vector>

#include "twintailor/render/Renderer.h"

namespace twintailor::tests {

using namespace twintailor::render;

// One renderer for all the tests: starting Vulkan takes a moment.
inline Renderer* renderer() {
    static std::expected<std::unique_ptr<Renderer>, std::string> made = Renderer::create({});
    return made ? made->get() : nullptr;
}

inline std::string whyNoVulkan() {
    const auto made = Renderer::create({});
    return made ? std::string() : made.error();
}

// A square facing the camera, `size` cm across, at depth z.
inline Surface square(float size, float z, Colour colour) {
    const float h = size / 2.0f;
    return {.points = {{-h, 100.0f - h, z}, {h, 100.0f - h, z}, {h, 100.0f + h, z}, {-h, 100.0f + h, z}},
            .normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}},
            .triangles = {0, 1, 2, 0, 2, 3},
            .colour = colour};
}

// A camera level with what it looks at, in front of it, and its picture of
// this size, lit from straight ahead.
inline View facing(int width, int height) {
    OrbitCamera camera;
    camera.pitch = 0.0;
    View view = camera.view({width, height});
    view.toLight = {0.0, 0.0, 1.0};
    return view;
}

inline std::expected<Picture, std::string> draw(const Scene& scene, const View& view, const std::vector<Surface>& overlay = {}) {
    return renderer()->draw(std::make_shared<const Scene>(scene), view, overlay);
}
inline std::expected<Picture, std::string> draw(const Scene& scene, int width, int height) { return draw(scene, facing(width, height)); }

} // namespace twintailor::tests
