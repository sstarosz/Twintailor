// Starting Vulkan for the renderer, its render passes, and drawing a picture
// that is read back.

#include "twintailor/render/Renderer.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <utility>

#include "Geometry.h"
#include "RendererShared.h"

namespace twintailor::render {

namespace {

// The shaders, compiled to SPIR-V when the project is built.
#include "shaders/surface.vert.h"
#include "shaders/surface.frag.h"
#include "shaders/line.vert.h"
#include "shaders/line.frag.h"

constexpr vk::Format pictureFormat = vk::Format::eR8G8B8A8Unorm;

constexpr vk::ColorComponentFlags everyColour = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG | vk::ColorComponentFlagBits::eB |
                                                vk::ColorComponentFlagBits::eA;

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
    const vk::PushConstantRange push(vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0, sizeof(Push));
    in.layout = vk::raii::PipelineLayout(in.card.device, vk::PipelineLayoutCreateInfo({}, {}, push));
    return made;
} catch (const std::exception& problem) {
    return std::unexpected(std::format("Vulkan could not start: {}. Update the graphics driver.", problem.what()));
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

    const vk::VertexInputBindingDescription binding(0, sizeof(Vertex), vk::VertexInputRate::eVertex);
    const std::array inputs{vk::VertexInputAttributeDescription(0, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, position)),
                            vk::VertexInputAttributeDescription(1, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, normal))};
    const vk::PipelineVertexInputStateCreateInfo vertexInput({}, binding, inputs);
    const vk::PipelineViewportStateCreateInfo viewport({}, 1, nullptr, 1, nullptr);
    const vk::PipelineMultisampleStateCreateInfo samples({}, vk::SampleCountFlagBits::e1);
    const auto pipeline = [&](vk::PrimitiveTopology topology, const vk::raii::ShaderModule& vertex, const vk::raii::ShaderModule& fragment,
                              bool leavesDepth = true, vk::ColorComponentFlags writes = everyColour) {
        const vk::PipelineDepthStencilStateCreateInfo depth({}, VK_TRUE, leavesDepth ? VK_TRUE : VK_FALSE, vk::CompareOp::eLessOrEqual);
        const vk::PipelineColorBlendAttachmentState blend(VK_TRUE, vk::BlendFactor::eSrcAlpha, vk::BlendFactor::eOneMinusSrcAlpha, vk::BlendOp::eAdd,
                                                          vk::BlendFactor::eOne, vk::BlendFactor::eOneMinusSrcAlpha, vk::BlendOp::eAdd, writes);
        const vk::PipelineColorBlendStateCreateInfo blending({}, VK_FALSE, vk::LogicOp::eCopy, blend);
        std::vector<vk::DynamicState> dynamic{vk::DynamicState::eViewport, vk::DynamicState::eScissor};
        if (topology == vk::PrimitiveTopology::eLineList) dynamic.push_back(vk::DynamicState::eLineWidth);
        const vk::PipelineDynamicStateCreateInfo dynamicState({}, dynamic);
        const std::array stages{vk::PipelineShaderStageCreateInfo({}, vk::ShaderStageFlagBits::eVertex, *vertex, "main"),
                                vk::PipelineShaderStageCreateInfo({}, vk::ShaderStageFlagBits::eFragment, *fragment, "main")};
        const vk::PipelineInputAssemblyStateCreateInfo assembly({}, topology);
        // Cloth has two sides: nothing is culled.
        const vk::PipelineRasterizationStateCreateInfo raster({}, VK_FALSE, VK_FALSE, vk::PolygonMode::eFill, vk::CullModeFlagBits::eNone,
                                                              vk::FrontFace::eCounterClockwise, VK_FALSE, 0.0F, 0.0F, 0.0F, 1.0F);
        return vk::raii::Pipeline(card.device, nullptr,
                                  vk::GraphicsPipelineCreateInfo({}, stages, &vertexInput, &assembly, nullptr, &viewport, &raster, &samples, &depth, &blending,
                                                                 &dynamicState, *layout, *pass.renderPass, 0));
    };
    pass.surfaces = pipeline(vk::PrimitiveTopology::eTriangleList, surfaceVertex, surfaceFragment);
    pass.seeThrough = pipeline(vk::PrimitiveTopology::eTriangleList, surfaceVertex, surfaceFragment, false);
    pass.depthOnly = pipeline(vk::PrimitiveTopology::eTriangleList, surfaceVertex, surfaceFragment, true, {});
    pass.lines = pipeline(vk::PrimitiveTopology::eLineList, lineVertex, lineFragment);
    passes.push_back(std::move(pass));
    return passes.back();
}

void Renderer::Inside::record(const vk::raii::CommandBuffer& commands, const View& view, Colour background, const Pass& pass, vk::Framebuffer framebuffer,
                              vk::Extent2D extent) const {
    const std::array clear{vk::ClearValue(vk::ClearColorValue(std::array<float, 4>{background.red, background.green, background.blue, 1.0F})),
                           vk::ClearValue(vk::ClearDepthStencilValue(1.0F, 0))};
    commands.beginRenderPass(vk::RenderPassBeginInfo(*pass.renderPass, framebuffer, vk::Rect2D({0, 0}, extent), clear), vk::SubpassContents::eInline);
    commands.setViewport(0, vk::Viewport(0.0F, 0.0F, static_cast<float>(extent.width), static_cast<float>(extent.height), 0.0F, 1.0F));
    commands.setScissor(0, vk::Rect2D({0, 0}, extent));
    const Point toLight = pointOf(view.toLight), eye = pointOf(view.eye);
    Push push{view.matrix, {}, {toLight.x, toLight.y, toLight.z, 0.0F}, {}, {eye.x, eye.y, eye.z, 0.0F}};
    const vk::ShaderStageFlags stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    const auto drawSurface = [&](const vk::raii::Pipeline& pipeline, const Sent& from, const Indexed& d) {
        commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *pipeline);
        push.colour = d.colour;
        push.back = d.back;
        push.toLight[3] = d.lit ? 0.0F : 1.0F;  // the light's w: lit (0), or drawn in its colour alone (1)
        push.eyeAndSunk[3] = d.sunk;
        commands.pushConstants<Push>(*layout, stages, 0, push);
        commands.bindVertexBuffers(0, {d.shape ? *d.shape->vertices.buffer : *from.vertices.buffer}, {vk::DeviceSize{0}});
        commands.bindIndexBuffer(d.shape ? *d.shape->indices.buffer : *from.indices.buffer, 0, vk::IndexType::eUint32);
        commands.drawIndexed(d.count, 1, d.first, d.base, 0);
    };
    for (const Indexed& d : scene.surfaces)
        if (d.colour.alpha >= 1.0F) drawSurface(pass.surfaces, scene, d);
    commands.bindPipeline(vk::PipelineBindPoint::eGraphics, *pass.lines);
    commands.bindVertexBuffers(0, {*scene.vertices.buffer}, {vk::DeviceSize{0}});  // the scene's lines are all in its shared buffer
    Push forLines = push;
    for (const Plain& d : scene.lines) {
        forLines.colour = d.colour;
        forLines.toLight = {eye.x, eye.y, eye.z, d.lift};
        commands.setLineWidth(std::clamp(d.width, 1.0F, card.widestLine));
        commands.pushConstants<Push>(*layout, stages, 0, forLines);
        commands.draw(d.count, 1, d.first, 0);
    }
    // Then what lets light through, over everything it is in front of.
    for (const Indexed& d : scene.surfaces)
        if (d.colour.alpha < 1.0F && !d.nearestOnly) drawSurface(pass.seeThrough, scene, d);
    // Of these the depth first, so that only the nearest side is then blended in.
    for (const Indexed& d : scene.surfaces)
        if (d.colour.alpha < 1.0F && d.nearestOnly) {
            drawSurface(pass.depthOnly, scene, d);
            drawSurface(pass.surfaces, scene, d);
        }
    if (!overlay.surfaces.empty()) {
        // In front of everything drawn so far: the depth starts again, so the
        // overlay hides only its own parts behind each other.
        commands.clearAttachments(vk::ClearAttachment(vk::ImageAspectFlagBits::eDepth, 0, vk::ClearValue(vk::ClearDepthStencilValue(1.0F, 0))),
                                  vk::ClearRect(vk::Rect2D({0, 0}, extent), 0, 1));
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

} // namespace twintailor::render
