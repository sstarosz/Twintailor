// Starting Vulkan for the renderer, its render passes, and drawing a picture
// that is read back.

#include "twintailor/render/Renderer.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "Card.h"
#include "Geometry.h"
#include "WindowChain.h"

namespace twintailor::render {

namespace {

// What the shaders are handed with every draw: 128 bytes, as many as every card allows.
struct Push {
    Matrix viewProjection;
    Colour colour;
    std::array<float, 4> toLight{};     // for lines: where the eye is, and how far they are lifted towards it; for the outline: its width
    Colour back;                        // the colour of a side seen from behind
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
    bool ofBody{};                     // it shows no panel: it hides a line whatever the line's `behind`
    const OnTheCard* shape = nullptr;  // its own buffers; none: the shared ones
    std::optional<Colour> wire{};
    bool outlined{};
};
// Lines to draw.
struct Plain {
    std::uint32_t count{}, first{};
    Colour colour;
    float width{}, lift{}, behind{};
};

// Geometry handed to the card: the buffers it is in, and what to draw from them.
struct Sent {
    Buffer vertices, indices;
    std::vector<Indexed> surfaces;
    std::vector<Plain> lines;
    Outline outline;
    bool anyOutlined() const { return std::ranges::any_of(surfaces, &Indexed::outlined); }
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
    vk::raii::Pipeline outline{nullptr};
    vk::raii::Pipeline wires{nullptr};       // the sides of triangles; none where the card cannot draw them so
};

} // namespace

struct Renderer::Inside {
    Card card;
    vk::raii::ShaderModule surfaceVertex{nullptr}, surfaceFragment{nullptr}, lineVertex{nullptr}, lineFragment{nullptr},
        outlineVertex{nullptr}, outlineFragment{nullptr};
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

    // Where the outlined surfaces are seen, drawn before the picture that has the line round them.
    struct Seen {
        vk::raii::DescriptorSetLayout reads{nullptr};
        vk::raii::PipelineLayout layout{nullptr};  // of the line, which reads it
        vk::raii::DescriptorPool pool{nullptr};
        vk::raii::DescriptorSet readFrom{nullptr};
        vk::raii::Sampler sampler{nullptr};
        vk::raii::RenderPass renderPass{nullptr};
        vk::raii::Pipeline hides{nullptr};  // what may be in front: its depth alone
        vk::raii::Pipeline marks{nullptr};
        vk::Extent2D extent;
        Image picture, depth;
        vk::raii::Framebuffer framebuffer{nullptr};
    } seen;
    void prepareSeen();
    void fitSeen(vk::Extent2D extent);  // called with the card idle

    // How a pipeline draws, but for its shaders.
    struct Way {
        vk::PrimitiveTopology topology = vk::PrimitiveTopology::eTriangleList;
        bool leavesDepth = true;
        vk::ColorComponentFlags writes = vk::FlagTraits<vk::ColorComponentFlagBits>::allFlags;
        vk::PolygonMode drawnAs = vk::PolygonMode::eFill;
    };
    vk::raii::Pipeline pipeline(const vk::raii::RenderPass& into, const vk::raii::PipelineLayout& with, const vk::raii::ShaderModule& vertex,
                                const vk::raii::ShaderModule& fragment, Way way) const;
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

namespace {

// The shaders, compiled to SPIR-V when the project is built.
#include "shaders/surface.vert.h"
#include "shaders/surface.frag.h"
#include "shaders/line.vert.h"
#include "shaders/line.frag.h"
#include "shaders/outline.vert.h"
#include "shaders/outline.frag.h"

constexpr vk::Format pictureFormat = vk::Format::eR8G8B8A8Unorm;
constexpr float wireLift = 0.05F;  // cm: less than the cloth keeps off the skin, so that no wire shows through it

constexpr vk::Format seenFormat = vk::Format::eR8Unorm;

} // namespace

Colour Picture::at(int x, int y) const {
    const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4;
    const auto part = [&](std::size_t of) { return static_cast<float>(pixels[i + of]) / 255.0F; };
    return {part(0), part(1), part(2), part(3)};
}

Renderer::Renderer() : inside_(std::make_unique<Inside>()) {}
Renderer::~Renderer() {
    if (inside_ && *inside_->card.device) waitBeforeGoing(inside_->card.device);
}

float Renderer::widestLine() const { return inside_->card.widestLine; }
VkInstance_T* Renderer::instance() const { return static_cast<VkInstance>(*inside_->card.instance); }

std::expected<std::unique_ptr<Renderer>, std::string> Renderer::create(Options options) try {
    std::unique_ptr<Renderer> made(new Renderer());
    Inside& in = *made->inside_;
    if (const std::expected<void, std::string> opened = in.card.open(options.forWindows); !opened) return std::unexpected(opened.error());

    const auto module = [&](const auto& code) { return vk::raii::ShaderModule(in.card.device, vk::ShaderModuleCreateInfo({}, sizeof code, code)); };
    in.surfaceVertex = module(surfaceVertexCode);
    in.surfaceFragment = module(surfaceFragmentCode);
    in.lineVertex = module(lineVertexCode);
    in.lineFragment = module(lineFragmentCode);
    in.outlineVertex = module(outlineVertexCode);
    in.outlineFragment = module(outlineFragmentCode);
    const vk::PushConstantRange push(vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0, sizeof(Push));
    in.layout = vk::raii::PipelineLayout(in.card.device, vk::PipelineLayoutCreateInfo({}, {}, push));
    in.prepareSeen();
    return made;
} catch (const std::exception& problem) {
    return std::unexpected(std::format("Vulkan could not start: {}. Update the graphics driver.", problem.what()));
}

vk::raii::Pipeline Renderer::Inside::pipeline(const vk::raii::RenderPass& into, const vk::raii::PipelineLayout& with, const vk::raii::ShaderModule& vertex,
                                              const vk::raii::ShaderModule& fragment, Way way) const {
    const vk::VertexInputBindingDescription binding(0, sizeof(Vertex), vk::VertexInputRate::eVertex);
    const std::array inputs{vk::VertexInputAttributeDescription(0, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, position)),
                            vk::VertexInputAttributeDescription(1, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, normal))};
    const vk::PipelineVertexInputStateCreateInfo vertexInput({}, binding, inputs);
    const vk::PipelineViewportStateCreateInfo viewport({}, 1, nullptr, 1, nullptr);
    const vk::PipelineMultisampleStateCreateInfo samples({}, vk::SampleCountFlagBits::e1);
    const vk::PipelineDepthStencilStateCreateInfo depth({}, VK_TRUE, way.leavesDepth ? VK_TRUE : VK_FALSE, vk::CompareOp::eLessOrEqual);
    const vk::PipelineColorBlendAttachmentState blend(VK_TRUE, vk::BlendFactor::eSrcAlpha, vk::BlendFactor::eOneMinusSrcAlpha, vk::BlendOp::eAdd,
                                                      vk::BlendFactor::eOne, vk::BlendFactor::eOneMinusSrcAlpha, vk::BlendOp::eAdd, way.writes);
    const vk::PipelineColorBlendStateCreateInfo blending({}, VK_FALSE, vk::LogicOp::eCopy, blend);
    std::vector<vk::DynamicState> dynamic{vk::DynamicState::eViewport, vk::DynamicState::eScissor};
    if (way.topology == vk::PrimitiveTopology::eLineList) dynamic.push_back(vk::DynamicState::eLineWidth);
    const vk::PipelineDynamicStateCreateInfo dynamicState({}, dynamic);
    const std::array stages{vk::PipelineShaderStageCreateInfo({}, vk::ShaderStageFlagBits::eVertex, *vertex, "main"),
                            vk::PipelineShaderStageCreateInfo({}, vk::ShaderStageFlagBits::eFragment, *fragment, "main")};
    const vk::PipelineInputAssemblyStateCreateInfo assembly({}, way.topology);
    // Cloth has two sides: nothing is culled.
    const vk::PipelineRasterizationStateCreateInfo raster({}, VK_FALSE, VK_FALSE, way.drawnAs, vk::CullModeFlagBits::eNone,
                                                          vk::FrontFace::eCounterClockwise, VK_FALSE, 0.0F, 0.0F, 0.0F, 1.0F);
    return vk::raii::Pipeline(card.device, nullptr,
                              vk::GraphicsPipelineCreateInfo({}, stages, &vertexInput, &assembly, nullptr, &viewport, &raster, &samples, &depth, &blending,
                                                             &dynamicState, *with, *into, 0));
}

void Renderer::Inside::prepareSeen() {
    const std::array attachments{
        vk::AttachmentDescription({}, seenFormat, vk::SampleCountFlagBits::e1, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore,
                                  vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eDontCare, vk::ImageLayout::eUndefined,
                                  vk::ImageLayout::eShaderReadOnlyOptimal),
        vk::AttachmentDescription({}, card.depthFormat, vk::SampleCountFlagBits::e1, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eDontCare,
                                  vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eDontCare, vk::ImageLayout::eUndefined,
                                  vk::ImageLayout::eDepthStencilAttachmentOptimal),
    };
    const vk::AttachmentReference colourAt(0, vk::ImageLayout::eColorAttachmentOptimal), depthAt(1, vk::ImageLayout::eDepthStencilAttachmentOptimal);
    const vk::SubpassDescription subpass({}, vk::PipelineBindPoint::eGraphics, {}, colourAt, {}, &depthAt);
    // The card is done with the picture before this one when it starts; the line reads what is drawn here.
    const vk::SubpassDependency readAfter(0, VK_SUBPASS_EXTERNAL, vk::PipelineStageFlagBits::eColorAttachmentOutput, vk::PipelineStageFlagBits::eFragmentShader,
                                          vk::AccessFlagBits::eColorAttachmentWrite, vk::AccessFlagBits::eShaderRead);
    seen.renderPass = vk::raii::RenderPass(card.device, vk::RenderPassCreateInfo({}, attachments, subpass, readAfter));
    seen.hides = pipeline(seen.renderPass, layout, surfaceVertex, surfaceFragment, {.writes = {}});
    seen.marks = pipeline(seen.renderPass, layout, surfaceVertex, surfaceFragment, {.leavesDepth = false});

    const vk::DescriptorSetLayoutBinding binding(0, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eFragment);
    seen.reads = vk::raii::DescriptorSetLayout(card.device, vk::DescriptorSetLayoutCreateInfo({}, binding));
    const vk::PushConstantRange push(vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0, sizeof(Push));
    seen.layout = vk::raii::PipelineLayout(card.device, vk::PipelineLayoutCreateInfo({}, *seen.reads, push));
    const vk::DescriptorPoolSize one(vk::DescriptorType::eCombinedImageSampler, 1);
    seen.pool = vk::raii::DescriptorPool(card.device, vk::DescriptorPoolCreateInfo(vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet, 1, one));
    seen.readFrom = std::move(vk::raii::DescriptorSets(card.device, vk::DescriptorSetAllocateInfo(*seen.pool, *seen.reads)).front());
    constexpr vk::SamplerAddressMode edge = vk::SamplerAddressMode::eClampToEdge;
    seen.sampler = vk::raii::Sampler(card.device, vk::SamplerCreateInfo({}, vk::Filter::eLinear, vk::Filter::eLinear, vk::SamplerMipmapMode::eNearest, edge, edge, edge));
}

void Renderer::Inside::fitSeen(vk::Extent2D extent) {
    if (seen.extent == extent) return;
    seen.extent = vk::Extent2D();  // none until all of it is there
    seen.picture = Image(card, extent, seenFormat, vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled, vk::ImageAspectFlagBits::eColor);
    seen.depth = Image(card, extent, card.depthFormat, vk::ImageUsageFlagBits::eDepthStencilAttachment, vk::ImageAspectFlagBits::eDepth);
    const std::array views{*seen.picture.view, *seen.depth.view};
    seen.framebuffer = vk::raii::Framebuffer(card.device, vk::FramebufferCreateInfo({}, *seen.renderPass, views, extent.width, extent.height, 1));
    const vk::DescriptorImageInfo image(*seen.sampler, *seen.picture.view, vk::ImageLayout::eShaderReadOnlyOptimal);
    card.device.updateDescriptorSets(vk::WriteDescriptorSet(*seen.readFrom, 0, 0, vk::DescriptorType::eCombinedImageSampler, image), {});
    seen.extent = extent;
}

const Pass& Renderer::Inside::passFor(vk::Format format, vk::ImageLayout finalLayout) {
    for (const Pass& pass : passes)
        if (pass.format == format && pass.finalLayout == finalLayout) return pass;
    Pass pass;
    pass.format = format;
    pass.finalLayout = finalLayout;
    const std::array attachments{
        vk::AttachmentDescription({}, format, vk::SampleCountFlagBits::e1, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eStore,
                                  vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eDontCare, vk::ImageLayout::eUndefined, finalLayout),
        vk::AttachmentDescription({}, card.depthFormat, vk::SampleCountFlagBits::e1, vk::AttachmentLoadOp::eClear, vk::AttachmentStoreOp::eDontCare,
                                  vk::AttachmentLoadOp::eDontCare, vk::AttachmentStoreOp::eDontCare, vk::ImageLayout::eUndefined,
                                  vk::ImageLayout::eDepthStencilAttachmentOptimal),
    };
    const vk::AttachmentReference colourAt(0, vk::ImageLayout::eColorAttachmentOptimal), depthAt(1, vk::ImageLayout::eDepthStencilAttachmentOptimal);
    const vk::SubpassDescription subpass({}, vk::PipelineBindPoint::eGraphics, {}, colourAt, {}, &depthAt);
    // The drawing waits for what used the pictures before it.
    std::vector<vk::SubpassDependency> order{vk::SubpassDependency(
        VK_SUBPASS_EXTERNAL, 0, vk::PipelineStageFlagBits::eColorAttachmentOutput | vk::PipelineStageFlagBits::eEarlyFragmentTests,
        vk::PipelineStageFlagBits::eColorAttachmentOutput | vk::PipelineStageFlagBits::eEarlyFragmentTests, {},
        vk::AccessFlagBits::eColorAttachmentWrite | vk::AccessFlagBits::eDepthStencilAttachmentWrite)};
    // A picture that is copied out is copied after it has been drawn. (One that
    // is shown in a window waits for the semaphore the drawing signals.)
    if (finalLayout == vk::ImageLayout::eTransferSrcOptimal)
        order.emplace_back(0, VK_SUBPASS_EXTERNAL, vk::PipelineStageFlagBits::eColorAttachmentOutput, vk::PipelineStageFlagBits::eTransfer,
                           vk::AccessFlagBits::eColorAttachmentWrite, vk::AccessFlagBits::eTransferRead);
    pass.renderPass = vk::raii::RenderPass(card.device, vk::RenderPassCreateInfo({}, attachments, subpass, order));

    pass.surfaces = pipeline(pass.renderPass, layout, surfaceVertex, surfaceFragment, {});
    pass.seeThrough = pipeline(pass.renderPass, layout, surfaceVertex, surfaceFragment, {.leavesDepth = false});
    pass.depthOnly = pipeline(pass.renderPass, layout, surfaceVertex, surfaceFragment, {.writes = {}});
    pass.lines = pipeline(pass.renderPass, layout, lineVertex, lineFragment, {.topology = vk::PrimitiveTopology::eLineList});
    pass.outline = pipeline(pass.renderPass, seen.layout, outlineVertex, outlineFragment, {.leavesDepth = false});
    if (card.drawsWires) pass.wires = pipeline(pass.renderPass, layout, lineVertex, lineFragment, {.drawnAs = vk::PolygonMode::eLine});
    passes.push_back(std::move(pass));
    return passes.back();
}

void Renderer::Inside::record(const vk::raii::CommandBuffer& commands, const View& view, Colour background, const Pass& pass, vk::Framebuffer framebuffer,
                              vk::Extent2D extent) const {
    const std::array clear{vk::ClearValue(vk::ClearColorValue(std::array<float, 4>{background.red, background.green, background.blue, 1.0F})),
                           vk::ClearValue(vk::ClearDepthStencilValue(1.0F, 0))};
    const Point toLight = pointOf(view.toLight), eye = pointOf(view.eye);
    Push push{view.matrix, {}, {toLight.x, toLight.y, toLight.z, 0.0F}, {}};
    const vk::ShaderStageFlags stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    const auto drawSurface = [&](const vk::raii::Pipeline& pipeline, const Sent& from, const Indexed& d) {
        commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *pipeline);
        push.colour = d.colour;
        push.back = d.back;
        push.toLight[3] = d.lit ? 0.0F : 1.0F;  // the light's w: lit (0), or drawn in its colour alone (1)
        commands.pushConstants<Push>(*layout, stages, 0, push);
        commands.bindVertexBuffers(0, {d.shape ? *d.shape->vertices.buffer : *from.vertices.buffer}, {vk::DeviceSize{0}});
        commands.bindIndexBuffer(d.shape ? *d.shape->indices.buffer : *from.indices.buffer, 0, vk::IndexType::eUint32);
        commands.drawIndexed(d.count, 1, d.first, d.base, 0);
    };
    const auto begin = [&](const vk::raii::RenderPass& renderPass, vk::Framebuffer into, const std::array<vk::ClearValue, 2>& from) {
        commands.beginRenderPass(vk::RenderPassBeginInfo(*renderPass, into, vk::Rect2D({0, 0}, extent), from), vk::SubpassContents::eInline);
        commands.setViewport(0, vk::Viewport(0.0F, 0.0F, static_cast<float>(extent.width), static_cast<float>(extent.height), 0.0F, 1.0F));
        commands.setScissor(0, vk::Rect2D({0, 0}, extent));
    };
    const bool outlines = scene.anyOutlined();
    if (outlines) {
        begin(seen.renderPass, *seen.framebuffer, {vk::ClearValue(vk::ClearColorValue(std::array<float, 4>{})), clear[1]});
        for (const Indexed& d : scene.surfaces)
            if (d.colour.alpha >= 1.0F) drawSurface(seen.hides, scene, d);
        for (Indexed d : scene.surfaces) {
            if (!d.outlined) continue;
            d.colour = d.back = {1.0F, 1.0F, 1.0F};
            d.lit = false;
            drawSurface(seen.marks, scene, d);
        }
        commands.endRenderPass();
    }
    begin(pass.renderPass, framebuffer, clear);
    for (const Indexed& d : scene.surfaces)
        if (d.colour.alpha >= 1.0F) drawSurface(pass.surfaces, scene, d);
    if (card.drawsWires)
        for (const Indexed& d : scene.surfaces) {
            if (!d.wire) continue;
            Push forWire = push;
            forWire.colour = *d.wire;
            forWire.toLight = {eye.x, eye.y, eye.z, wireLift};
            commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *pass.wires);
            commands.pushConstants<Push>(*layout, stages, 0, forWire);
            commands.bindVertexBuffers(0, {d.shape ? *d.shape->vertices.buffer : *scene.vertices.buffer}, {vk::DeviceSize{0}});
            commands.bindIndexBuffer(d.shape ? *d.shape->indices.buffer : *scene.indices.buffer, 0, vk::IndexType::eUint32);
            commands.drawIndexed(d.count, 1, d.first, d.base, 0);
        }
    commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *pass.lines);
    commands.bindVertexBuffers(0, {*scene.vertices.buffer}, {vk::DeviceSize{0}});  // the scene's lines are all in its shared buffer
    Push forLines = push;
    const auto drawLines = [&](const Plain& d, float shows) {
        forLines.colour = d.colour;
        forLines.colour.alpha *= shows;
        forLines.toLight = {eye.x, eye.y, eye.z, d.lift};
        commands.setLineWidth(std::clamp(d.width, 1.0F, card.widestLine));
        commands.pushConstants<Push>(*layout, stages, 0, forLines);
        commands.draw(d.count, 1, d.first, 0);
    };
    for (const Plain& d : scene.lines) drawLines(d, 1.0F);
    // Then what lets light through, over everything it is in front of.
    for (const Indexed& d : scene.surfaces)
        if (d.colour.alpha < 1.0F && !d.nearestOnly) drawSurface(pass.seeThrough, scene, d);
    // Of these the depth first, so that only the nearest side is then blended in.
    for (const Indexed& d : scene.surfaces)
        if (d.colour.alpha < 1.0F && d.nearestOnly) {
            drawSurface(pass.depthOnly, scene, d);
            drawSurface(pass.surfaces, scene, d);
        }
    if (outlines) {
        commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *pass.outline);
        commands.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *seen.layout, 0, *seen.readFrom, {});
        Push forOutline = push;
        forOutline.colour = scene.outline.colour;
        forOutline.toLight = {scene.outline.width, 0.0F, 0.0F, 0.0F};
        commands.pushConstants<Push>(*seen.layout, stages, 0, forOutline);
        commands.draw(3, 1, 0, 0);
    }
    const auto startDepthAgain = [&] {
        commands.clearAttachments(vk::ClearAttachment(vk::ImageAspectFlagBits::eDepth, 0, vk::ClearValue(vk::ClearDepthStencilValue(1.0F, 0))),
                                  vk::ClearRect(vk::Rect2D({0, 0}, extent), 0, 1));
    };
    if (std::ranges::any_of(scene.lines, [](const Plain& d) { return d.behind > 0.0F; })) {
        // Faintly over the panels, with the body alone in the depth so that it still hides them. Where a line shows
        // already it is drawn in its own colour once more, which changes nothing.
        startDepthAgain();
        for (const Indexed& d : scene.surfaces)
            if (d.ofBody) drawSurface(pass.depthOnly, scene, d);
        commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *pass.lines);
        commands.bindVertexBuffers(0, {*scene.vertices.buffer}, {vk::DeviceSize{0}});
        for (const Plain& d : scene.lines)
            if (d.behind > 0.0F) drawLines(d, d.behind);
    }
    if (!overlay.surfaces.empty()) {
        // In front of everything drawn so far: the depth starts again, so the
        // overlay hides only its own parts behind each other.
        startDepthAgain();
        for (const Indexed& d : overlay.surfaces) drawSurface(pass.surfaces, overlay, d);
    }
    commands.endRenderPass();
}

std::expected<Picture, std::string> Renderer::draw(const std::shared_ptr<const Scene>& scene, const View& view, std::span<const Surface> overlay) try {
    Inside& in = *inside_;
    const int width = view.size.width, height = view.size.height;
    if (width <= 0 || height <= 0) return Picture{std::max(width, 0), std::max(height, 0), {}};
    const vk::Extent2D extent(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    in.card.waitUntilDone();  // the buffers are free to be written
    const Pass& pass = in.passFor(pictureFormat, vk::ImageLayout::eTransferSrcOptimal);
    if (!in.offscreen || in.offscreen->extent != extent) {
        in.offscreen.reset();
        Inside::Offscreen o;
        o.extent = extent;
        o.colour = Image(in.card, extent, pictureFormat, vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc,
                         vk::ImageAspectFlagBits::eColor);
        o.depth = Image(in.card, extent, in.card.depthFormat, vk::ImageUsageFlagBits::eDepthStencilAttachment, vk::ImageAspectFlagBits::eDepth);
        const std::array views{*o.colour.view, *o.depth.view};
        o.framebuffer = vk::raii::Framebuffer(in.card.device, vk::FramebufferCreateInfo({}, *pass.renderPass, views, extent.width, extent.height, 1));
        o.readBack.fit(in.card, vk::DeviceSize{extent.width} * extent.height * 4, vk::BufferUsageFlagBits::eTransferDst);
        in.offscreen = std::move(o);
    }
    const Inside::Offscreen& target = *in.offscreen;
    in.send(scene, overlay);
    if (in.scene.anyOutlined()) in.fitSeen(extent);
    in.card.submit([&](const vk::raii::CommandBuffer& commands) {
        in.record(commands, view, scene->background, pass, *target.framebuffer, extent);
        commands.copyImageToBuffer(*target.colour.image, vk::ImageLayout::eTransferSrcOptimal, *target.readBack.buffer,
                                   vk::BufferImageCopy(0, 0, 0, vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eColor, 0, 0, 1), {0, 0, 0},
                                                       vk::Extent3D(extent, 1)));
        // The processor reads the copy.
        const vk::MemoryBarrier readable(vk::AccessFlagBits::eTransferWrite, vk::AccessFlagBits::eHostRead);
        commands.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eHost, {}, readable, {}, {});
    });
    in.card.waitUntilDone();
    Picture picture{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)};
    std::memcpy(picture.pixels.data(), target.readBack.mapped, picture.pixels.size());
    return picture;
} catch (const std::exception& problem) {
    return std::unexpected(std::format("The 3D view could not be drawn: {}", problem.what()));
}

//----------------------------------------------------------------------------
// What is drawn, handed to the graphics card: shapes kept in its own memory,
// and the buffers of a scene and of what is in front of it.

namespace {

// Writes points as the card reads them, each with its normal; one that has none faces +z.
void writeVertices(Vertex* into, std::span<const Point> points, std::span<const Point> normals) {
    for (std::size_t i = 0; i < points.size(); ++i) into[i] = {points[i], i < normals.size() ? normals[i] : Point{0, 0, 1}};
}

} // namespace

const OnTheCard& Renderer::Inside::onTheCard(const std::shared_ptr<const Shape>& shape) {
    for (const std::unique_ptr<OnTheCard>& one : shapes)
        if (one->of.lock() == shape) return *one;
    auto made = std::make_unique<OnTheCard>();
    made->of = shape;
    const vk::DeviceSize vertexBytes = shape->points.size() * sizeof(Vertex), indexBytes = shape->triangles.size() * sizeof(std::uint32_t);
    // Written where the processor can, then copied by the card into its own memory.
    Buffer staging;
    staging.fit(card, vertexBytes + indexBytes, vk::BufferUsageFlagBits::eTransferSrc);
    writeVertices(static_cast<Vertex*>(staging.mapped), shape->points, shape->normals);
    std::memcpy(static_cast<char*>(staging.mapped) + vertexBytes, shape->triangles.data(), indexBytes);
    made->vertices = Buffer::of(card, vertexBytes, vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eTransferDst,
                                vk::MemoryPropertyFlagBits::eDeviceLocal);
    made->indices = Buffer::of(card, indexBytes, vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst,
                               vk::MemoryPropertyFlagBits::eDeviceLocal);
    card.submit([&](const vk::raii::CommandBuffer& commands) {
        commands.copyBuffer(*staging.buffer, *made->vertices.buffer, vk::BufferCopy(0, 0, vertexBytes));
        commands.copyBuffer(*staging.buffer, *made->indices.buffer, vk::BufferCopy(vertexBytes, 0, indexBytes));
        const vk::MemoryBarrier readable(vk::AccessFlagBits::eTransferWrite, vk::AccessFlagBits::eVertexAttributeRead | vk::AccessFlagBits::eIndexRead);
        commands.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eVertexInput, {}, readable, {}, {});
    });
    card.waitUntilDone();  // the staging buffer goes with this call
    shapes.push_back(std::move(made));
    return *shapes.back();
}

void Renderer::Inside::fill(Sent& into, std::span<const Surface> surfaces, std::span<const Lines> lines) {
    into.surfaces.clear();
    into.lines.clear();
    std::size_t vertexCount = 0, indexCount = 0;
    for (const Surface& s : surfaces)
        if (!s.shape) vertexCount += s.points.size(), indexCount += s.triangles.size();
    for (const Lines& l : lines) vertexCount += l.points.size();
    into.vertices.fit(card, std::max<std::size_t>(vertexCount, 1) * sizeof(Vertex), vk::BufferUsageFlagBits::eVertexBuffer);
    into.indices.fit(card, std::max<std::size_t>(indexCount, 1) * sizeof(std::uint32_t), vk::BufferUsageFlagBits::eIndexBuffer);

    auto* vertex = static_cast<Vertex*>(into.vertices.mapped);
    auto* index = static_cast<std::uint32_t*>(into.indices.mapped);
    std::uint32_t vertexAt = 0, indexAt = 0;
    for (const Surface& s : surfaces) {
        if (s.shownTriangles().empty() || s.shownPoints().empty()) continue;
        if (s.shape) {
            into.surfaces.push_back({static_cast<std::uint32_t>(s.shape->triangles.size()), 0, 0, s.colour, s.back.value_or(s.colour), s.lit, s.nearestOnly, !s.panel,
                                     &onTheCard(s.shape), s.wire, s.outlined});
            continue;
        }
        writeVertices(vertex + vertexAt, s.points, s.normals);
        std::ranges::copy(s.triangles, index + indexAt);
        into.surfaces.push_back({static_cast<std::uint32_t>(s.triangles.size()), indexAt, static_cast<std::int32_t>(vertexAt), s.colour,
                                 s.back.value_or(s.colour), s.lit, s.nearestOnly, !s.panel, nullptr, s.wire, s.outlined});
        vertexAt += static_cast<std::uint32_t>(s.points.size());
        indexAt += static_cast<std::uint32_t>(s.triangles.size());
    }
    for (const Lines& l : lines) {
        if (l.points.size() < 2) continue;
        writeVertices(vertex + vertexAt, l.points, {});  // a line's shader reads no normal
        into.lines.push_back({static_cast<std::uint32_t>(l.points.size() / 2 * 2), vertexAt, l.colour, l.width, l.lift, l.behind});
        vertexAt += static_cast<std::uint32_t>(l.points.size());
    }
}

void Renderer::Inside::send(const std::shared_ptr<const Scene>& shown, std::span<const Surface> front) {
    // A shape nothing holds is in no scene that will be drawn from here on.
    std::erase_if(shapes, [](const std::unique_ptr<OnTheCard>& one) { return one->of.expired(); });
    if (sceneSent.lock() != shown) {
        sceneSent.reset();  // not held until all of it is there
        fill(scene, shown->surfaces, shown->lines);
        scene.outline = shown->outline;
        sceneSent = shown;
    }
    fill(overlay, front, {});
}

//----------------------------------------------------------------------------
// Drawing into a window: its swapchain's pictures, one drawn and shown by each
// present().

namespace {

// Older Vulkan-Hpp gives a std::pair, newer a vk::ResultValue: either, as a pair.
template <class Given>
constexpr std::pair<vk::Result, std::uint32_t> resultAndValue(const Given& given) {
    if constexpr (requires { given.first; }) return {given.first, given.second};
    else return {given.result, given.value};
}

} // namespace

struct Swapchain::Inside {
    Inside(Renderer::Inside& drawing, vk::SurfaceKHR window) : renderer(drawing), chain{.surface = window} {}
    Renderer::Inside& renderer;
    WindowChain chain;
    // What draws into the chain's pictures; it goes before the chain does.
    Image depth;
    std::vector<vk::raii::ImageView> views;
    std::vector<vk::raii::Framebuffer> framebuffers;
    vk::raii::Semaphore imageReady{nullptr};
    std::vector<vk::raii::Semaphore> drawn;  // one per image: it is free again once that image is shown

    void remake(vk::Extent2D wanted);
};

Swapchain::Swapchain(Renderer& renderer, VkSurfaceKHR_T* surface) : inside_(std::make_unique<Inside>(*renderer.inside_, vk::SurfaceKHR(surface))) {}

Swapchain::~Swapchain() {
    if (!inside_) return;
    waitBeforeGoing(inside_->renderer.card.device);
}

std::expected<std::unique_ptr<Swapchain>, std::string> Renderer::swapchainFor(VkSurfaceKHR_T* surface) try {
    const Card& card = inside_->card;
    // Vulkan's functions for windows are there only then: calling one would end the program.
    if (!card.drawsIntoWindows)
        return std::unexpected("This renderer cannot draw into windows: it was made without them, or the graphics driver offers none. "
                               "Update the graphics driver.");
    if (!card.physical.getSurfaceSupportKHR(card.family, vk::SurfaceKHR(surface)))
        return std::unexpected("The graphics card cannot show pictures in this window. Update the graphics driver.");
    std::unique_ptr<Swapchain> made(new Swapchain(*this, surface));
    const std::vector<vk::SurfaceFormatKHR> formats = card.physical.getSurfaceFormatsKHR(vk::SurfaceKHR(surface));
    if (formats.empty()) return std::unexpected("The window offers no picture format to draw in.");
    vk::Format& format = made->inside_->chain.format;
    format = formats.front().format == vk::Format::eUndefined ? vk::Format::eB8G8R8A8Unorm : formats.front().format;
    // Colours are given as they are to be seen: a plain (not sRGB) format keeps them so.
    for (const vk::SurfaceFormatKHR& f : formats)
        if (f.format == vk::Format::eB8G8R8A8Unorm || f.format == vk::Format::eR8G8B8A8Unorm) format = f.format;
    made->inside_->imageReady = vk::raii::Semaphore(card.device, vk::SemaphoreCreateInfo());
    return made;
} catch (const std::exception& problem) {
    return std::unexpected(std::format("The 3D view could not use the window: {}", problem.what()));
}

void Swapchain::Inside::remake(vk::Extent2D wanted) {
    const Card& card = renderer.card;
    card.device.waitIdle();
    framebuffers.clear();
    views.clear();
    drawn.clear();
    chain.make(card, wanted);
    if (chain.images.empty()) return;
    const Pass& pass = renderer.passFor(chain.format, vk::ImageLayout::ePresentSrcKHR);
    depth = Image(card, chain.extent, card.depthFormat, vk::ImageUsageFlagBits::eDepthStencilAttachment, vk::ImageAspectFlagBits::eDepth);
    for (const vk::Image image : chain.images) {
        views.push_back(viewOf(card, image, chain.format, vk::ImageAspectFlagBits::eColor));
        const std::array attached{*views.back(), *depth.view};
        framebuffers.emplace_back(card.device, vk::FramebufferCreateInfo({}, *pass.renderPass, attached, chain.extent.width, chain.extent.height, 1));
        drawn.emplace_back(card.device, vk::SemaphoreCreateInfo());
    }
}

std::expected<void, std::string> Swapchain::present(const std::shared_ptr<const Scene>& scene, const View& view, std::span<const Surface> overlay) try {
    Inside& in = *inside_;
    Renderer::Inside& r = in.renderer;
    if (view.size.width <= 0 || view.size.height <= 0) return {};
    const vk::Extent2D wanted(static_cast<std::uint32_t>(view.size.width), static_cast<std::uint32_t>(view.size.height));
    r.card.waitUntilDone();
    if (in.chain.outgrown(wanted)) in.remake(wanted);
    if (in.framebuffers.empty()) return {};
    // What may fail for want of memory comes before a picture is taken from the window.
    const Pass& pass = r.passFor(in.chain.format, vk::ImageLayout::ePresentSrcKHR);
    r.send(scene, overlay);
    if (r.scene.anyOutlined()) r.fitSeen(in.chain.extent);

    std::uint32_t image = 0;
    try {
        const auto [result, index] = resultAndValue(in.chain.swapchain.acquireNextImage(UINT64_MAX, *in.imageReady));
        image = index;
        if (result == vk::Result::eSuboptimalKHR) in.chain.stale = true;  // shown anyway; made again next time
    } catch (const vk::OutOfDateKHRError&) {
        in.chain.stale = true;
        return {};
    }
    const vk::Semaphore finished = *in.drawn[image];
    r.card.submit(
        [&](const vk::raii::CommandBuffer& commands) { r.record(commands, view, scene->background, pass, *in.framebuffers[image], in.chain.extent); },
        *in.imageReady, finished);
    try {
        const vk::SwapchainKHR chain = *in.chain.swapchain;
        if (r.card.queue.presentKHR(vk::PresentInfoKHR(finished, chain, image)) == vk::Result::eSuboptimalKHR) in.chain.stale = true;
    } catch (const vk::OutOfDateKHRError&) {
        in.chain.stale = true;
    }
    // The next acquire signals the same semaphore: wait until this one was used.
    r.card.waitUntilDone();
    return {};
} catch (const std::exception& problem) {
    inside_->chain.stale = true;
    return std::unexpected(std::format("The 3D view could not be shown: {}", problem.what()));
}

} // namespace twintailor::render
