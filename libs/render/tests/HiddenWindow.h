#pragma once
// A window that is never shown, and Vulkan's surface on it, for the tests that
// draw into a window. Windows only.
//
//   const tests::HiddenWindow window(instance, 400, 300);  // goes after what draws into it
//   renderer.swapchainFor(window.surface());
//   window.resize(500, 300);

#include "Card.h"

namespace twintailor::tests {

class HiddenWindow {
public:
    HiddenWindow(VkInstance instance, int width, int height);
    ~HiddenWindow();
    HiddenWindow(const HiddenWindow&) = delete;
    HiddenWindow& operator=(const HiddenWindow&) = delete;

    VkSurfaceKHR surface() const { return surface_; }
    void resize(int width, int height) const;

private:
    PFN_vkVoidFunction function(const char* name) const;

    vk::raii::Context context_;  // finds Vulkan's functions
    VkInstance instance_;
    void* window_ = nullptr;     // Windows' HWND; its header is kept out of the tests
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
};

} // namespace twintailor::tests
