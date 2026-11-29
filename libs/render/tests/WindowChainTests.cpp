// Unit tests of WindowChain.cpp: when a window's swapchain is made anew. On a
// window that is never shown; Windows only, and skipped where there is no Vulkan.

#ifdef _WIN32

#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "HiddenWindow.h"
#include "WindowChain.h"

using namespace twintailor::render;

namespace {

std::unique_ptr<Card> openWindowCard() {
    try {
        auto card = std::make_unique<Card>();
        if (!card->open(true)) return nullptr;
        return card;
    } catch (const std::exception&) {
        return nullptr;
    }
}

} // namespace

TEST_CASE("a window asked for a size it does not quite have is not made anew with every picture")
{
    const std::unique_ptr<Card> card = openWindowCard();
    if (!card) SKIP("No Vulkan on this machine.");
    const twintailor::tests::HiddenWindow window(static_cast<VkInstance>(*card->instance), 400, 300);
    if (!card->physical.getSurfaceSupportKHR(card->family, vk::SurfaceKHR(window.surface()))) SKIP("This card draws into no window.");
    WindowChain chain{.surface = window.surface(), .format = vk::Format::eB8G8R8A8Unorm};

    const vk::Extent2D asked(401, 300);
    EXPECT(chain.outgrown(asked), "there is none yet");
    chain.make(*card, asked);
    EXPECT((!chain.images.empty() && chain.extent == vk::Extent2D(400, 300)), "made, of the window's own size");
    EXPECT(!chain.outgrown(asked), "the same size asked for again: it serves");
    EXPECT(chain.outgrown({500, 300}), "another size asked for: made anew");
    chain.stale = true;  // as the card says when the pictures no longer fit the window
    EXPECT(chain.outgrown(asked), "made anew whatever is asked for");

    window.resize(500, 300);
    chain.make(*card, {500, 300});
    EXPECT((chain.extent == vk::Extent2D(500, 300) && !chain.outgrown({500, 300})), "the window's new size");
}

TEST_CASE("a window's pictures that could not be made are made afresh the next time", "[breaks-rules]")
{
    const std::unique_ptr<Card> card = openWindowCard();
    if (!card) SKIP("No Vulkan on this machine.");
    const twintailor::tests::HiddenWindow window(static_cast<VkInstance>(*card->instance), 400, 300);
    if (!card->physical.getSurfaceSupportKHR(card->family, vk::SurfaceKHR(window.surface()))) SKIP("This card draws into no window.");
    WindowChain chain{.surface = window.surface(), .format = vk::Format::eB8G8R8A8Unorm};
    chain.make(*card, {400, 300});

    chain.format = vk::Format::eUndefined;  // no swapchain can be made of it
    try {
        chain.make(*card, {400, 300});
        SKIP("This driver makes one all the same.");
    } catch (const vk::SystemError&) {
    }
    // Making the new one retired the old one, which Vulkan takes for no other.
    EXPECT((!*chain.swapchain && chain.outgrown({400, 300})), "nothing is kept of the one before, and the next is made anew");
    chain.format = vk::Format::eB8G8R8A8Unorm;
    chain.make(*card, {400, 300});
    EXPECT(!chain.images.empty(), "made");
}

#endif
