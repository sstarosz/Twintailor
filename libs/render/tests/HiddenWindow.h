#pragma once

#include "Card.h"

namespace twintailor::tests {

class HiddenWindow {
public:
    HiddenWindow(VkInstance instance,
                 int width,
                 int height);
    ~HiddenWindow();
    HiddenWindow(const HiddenWindow&) = delete;
    HiddenWindow& operator=(const HiddenWindow&) = delete;

    VkSurfaceKHR surface() const { return m_surface; }
    void resize(int width,
                int height) const;

private:
    PFN_vkVoidFunction function(const char* name) const;

    vk::raii::Context m_context;  // finds Vulkan's functions
    VkInstance m_instance;
    void* m_window = nullptr;  // Windows' HWND; its header is kept out of the tests
    VkSurfaceKHR m_surface = VK_NULL_HANDLE;
};

}  // namespace twintailor::tests
