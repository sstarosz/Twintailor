#pragma once
// Private to the library: what the files of the Renderer share, which is what
// it keeps for the graphics card between pictures.
//
//   Renderer::Inside& in = *inside_;
//   in.send(scene, overlay);                 // the card holds what is to be drawn
//   in.card.submit([&](const vk::raii::CommandBuffer& commands) { in.record(commands, ...); });

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "Card.h"
#include "twintailor/render/Renderer.h"

namespace twintailor::render {

// What the shaders are handed with every draw: 128 bytes, as many as every card allows.
struct Push {
    Matrix viewProjection;
    Colour colour;
    std::array<float, 4> toLight{};     // for lines: where the eye is, and how far they are lifted towards it
    Colour back;                        // the colour of a side seen from behind
    std::array<float, 4> eyeAndSunk{};  // for surfaces: where the eye is, and how far they are sunk away from it
};

struct Vertex {
    Point position;
    Point normal;
};

// A shape's geometry in the card's own memory, where it is drawn fastest, kept
// while anything holds the shape.
struct OnTheCard {
    std::weak_ptr<const Shape> of;
    Buffer vertices, indices;
};

// A surface to draw: where in the buffers it is, and how it looks.
struct Indexed {
    std::uint32_t count{}, first{};
    std::int32_t base{};
    Colour colour, back;
    bool lit{}, nearestOnly{};
    const OnTheCard* shape = nullptr;  // its own buffers; none: the shared ones
    float sunk{};
};
// Lines to draw.
struct Plain {
    std::uint32_t count{}, first{};
    Colour colour;
    float width{}, lift{};
};

// Geometry handed to the card: the buffers it is in, and what to draw from them.
struct Sent {
    Buffer vertices, indices;
    std::vector<Indexed> surfaces;
    std::vector<Plain> lines;
};

// A render pass for one kind of picture, and the ways of drawing into it.
struct Pass {
    vk::Format format = vk::Format::eUndefined;
    vk::ImageLayout finalLayout = vk::ImageLayout::eUndefined;
    vk::raii::RenderPass renderPass{nullptr};
    vk::raii::Pipeline surfaces{nullptr};
    vk::raii::Pipeline seeThrough{nullptr};  // surfaces that leave no depth: they hide nothing
    vk::raii::Pipeline depthOnly{nullptr};   // surfaces that leave their depth and no colour
    vk::raii::Pipeline lines{nullptr};
};

struct Renderer::Inside {
    Card card;
    vk::raii::ShaderModule surfaceVertex{nullptr}, surfaceFragment{nullptr}, lineVertex{nullptr}, lineFragment{nullptr};
    vk::raii::PipelineLayout layout{nullptr};
    std::vector<Pass> passes;

    std::vector<std::unique_ptr<OnTheCard>> shapes;
    Sent scene, overlay;
    std::weak_ptr<const Scene> sceneSent;  // the scene whose geometry `scene` holds

    // The picture read back by draw(), kept while its size stays.
    struct Offscreen {
        vk::Extent2D extent;
        Image colour, depth;
        vk::raii::Framebuffer framebuffer{nullptr};
        Buffer readBack;
    };
    std::optional<Offscreen> offscreen;

    const Pass& passFor(vk::Format format, vk::ImageLayout finalLayout);
    // Where a shape is on the card, putting it there the first time.
    const OnTheCard& onTheCard(const std::shared_ptr<const Shape>& shape);
    // Writes geometry into buffers on the card.
    void fill(Sent& into, std::span<const Surface> surfaces, std::span<const Lines> lines);
    // Has the card hold what is to be drawn: the scene unless it holds it
    // already, and what is in front of it. Called with the card idle.
    void send(const std::shared_ptr<const Scene>& shown, std::span<const Surface> front);
    void record(const vk::raii::CommandBuffer& commands, const View& view, Colour background, const Pass& pass, vk::Framebuffer framebuffer,
                vk::Extent2D extent) const;
};

} // namespace twintailor::render
