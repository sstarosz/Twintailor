// Drawing into a window: its swapchain's pictures, one drawn and shown by each
// present().

#include <array>
#include <format>
#include <utility>

#include "RendererShared.h"
#include "WindowChain.h"

namespace twintailor::render {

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
