#pragma once
// Vulkan is loaded when the program runs, so nothing needs linking. Nothing here
// throws: problems come back as words.
//
// A scene is handed to the graphics card once, and stays there while it is the
// one drawn, so it is not changed once it has been drawn.

#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "twintailor/render/Scene.h"

// Vulkan's handles, without its headers.
struct VkInstance_T;
struct VkSurfaceKHR_T;

namespace twintailor::render {

struct View;

// A picture read back from the graphics card: rows from the top, four bytes
// a pixel (red, green, blue, alpha).
struct Picture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels;
    Colour at(int x,
              int y) const;
};

class Swapchain;

class Renderer {
public:
    struct Options {
        // Turn on what drawing into windows needs: surfaces and swapchains.
        bool forWindows = false;
    };
    [[nodiscard]] static std::expected<std::unique_ptr<Renderer>, std::string> create(Options options);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // The widest line the card draws, in pixels; 1 where it draws none wider.
    float widestLine() const;
    // Vulkan's instance, for a toolkit that makes the surface of a window.
    VkInstance_T* instance() const;

    // A picture of the view's size: the scene as the view sees it, and the
    // overlay in front of everything whatever its depth (the gizmo), so that it
    // can always be seen and taken hold of. The scene must not be null.
    std::expected<Picture, std::string> draw(const std::shared_ptr<const Scene>& scene,
                                             const View& view,
                                             std::span<const Surface> overlay = {});

    // Draws into a window's surface, which the toolkit made with instance()
    // and keeps. The swapchain must go before the surface and the renderer.
    // A renderer not made for windows says that it cannot.
    [[nodiscard]] std::expected<std::unique_ptr<Swapchain>, std::string> swapchainFor(VkSurfaceKHR_T* surface);

private:
    Renderer();
    friend class Swapchain;
    struct Inside;
    std::unique_ptr<Inside> m_inside;
};

// A window's pictures: each present() draws one and shows it. A window of a
// new size gets a new swapchain by itself.
class Swapchain {
public:
    ~Swapchain();
    Swapchain(const Swapchain&) = delete;
    Swapchain& operator=(const Swapchain&) = delete;
    // As Renderer::draw, with the view's size the window's. Empty when it was
    // shown, or could not be this time (the window was being resized or
    // hidden); words when something went wrong.
    std::expected<void, std::string> present(const std::shared_ptr<const Scene>& scene,
                                             const View& view,
                                             std::span<const Surface> overlay = {});

private:
    friend class Renderer;
    explicit Swapchain(Renderer& renderer,
                       VkSurfaceKHR_T* surface);
    struct Inside;
    std::unique_ptr<Inside> m_inside;
};

}  // namespace twintailor::render
