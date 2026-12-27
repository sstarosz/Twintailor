#include "WindowChain.h"

#include <algorithm>

namespace twintailor::render {

void WindowChain::make(const Card& card, vk::Extent2D wanted) {
    card.device.waitIdle();
    stale = true;
    images.clear();
    const vk::SurfaceCapabilitiesKHR can = card.physical.getSurfaceCapabilitiesKHR(surface);
    extent = can.currentExtent.width != UINT32_MAX ? can.currentExtent
                                                   : vk::Extent2D(std::clamp(wanted.width, can.minImageExtent.width, can.maxImageExtent.width),
                                                                  std::clamp(wanted.height, can.minImageExtent.height, can.maxImageExtent.height));
    if (extent.width == 0 || extent.height == 0) {
        return;  // minimised: nothing to draw into
    }
    std::uint32_t count = can.minImageCount + 1;
    if (can.maxImageCount > 0) {
        count = std::min(count, can.maxImageCount);
    }
    vk::CompositeAlphaFlagBitsKHR alpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
    for (const vk::CompositeAlphaFlagBitsKHR a : {vk::CompositeAlphaFlagBitsKHR::eOpaque, vk::CompositeAlphaFlagBitsKHR::eInherit,
                                                  vk::CompositeAlphaFlagBitsKHR::ePreMultiplied, vk::CompositeAlphaFlagBitsKHR::ePostMultiplied}) {
        if (can.supportedCompositeAlpha & a) {
            alpha = a;
            break;
        }
    }
    // Making a swapchain retires the one it is made from, even when it fails,
    // and a retired one makes no other: the old one is let go of either way.
    const vk::raii::SwapchainKHR old = std::move(swapchain);
    const vk::SwapchainCreateInfoKHR info({}, surface, count, format, vk::ColorSpaceKHR::eSrgbNonlinear, extent, 1, vk::ImageUsageFlagBits::eColorAttachment,
                                          vk::SharingMode::eExclusive, {}, can.currentTransform, alpha, vk::PresentModeKHR::eFifo, VK_TRUE, *old);
    swapchain = vk::raii::SwapchainKHR(card.device, info);
    for (const auto image : swapchain.getImages()) {
        images.emplace_back(image);
    }
    asked = wanted;
    stale = false;
}

} // namespace twintailor::render
