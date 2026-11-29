#pragma once
// A window's swapchain: the pictures the window is shown. It is made anew when
// the window asks for another size, or when the card says it no longer fits.
//
//   WindowChain chain{.surface = surface, .format = vk::Format::eB8G8R8A8Unorm};
//   if (chain.outgrown(wanted)) {
//       ...  // let go of what draws into chain.images
//       chain.make(card, wanted);
//   }

#include <vector>

#include "Card.h"

namespace twintailor::render {

struct WindowChain {
    vk::SurfaceKHR surface;  // the toolkit's: not destroyed here
    vk::Format format = vk::Format::eUndefined;
    vk::Extent2D asked{};   // the size asked for when it was last made
    vk::Extent2D extent{};  // the size of its pictures, which the window has the last word on
    vk::raii::SwapchainKHR swapchain{nullptr};
    std::vector<vk::Image> images{};  // none while the window has no size
    bool stale = true;                // to be made anew whatever size is asked for

    // Whether it must be made before a picture of this size can be shown. A
    // window may give a size a little off the one asked for: what counts is
    // whether another is asked for.
    bool outgrown(vk::Extent2D wanted) const { return stale || asked != wanted; }
    // Waits for the card, and makes it for this size. A minimised window gives
    // no pictures: it stays stale. So it does when one cannot be made, which
    // throws; there is then no swapchain, and the next is made anew.
    void make(const Card& card, vk::Extent2D wanted);
};

} // namespace twintailor::render
