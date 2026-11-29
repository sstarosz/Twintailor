#include "HiddenWindow.h"

#include <stdexcept>

#include <windows.h>

#include <vulkan/vulkan_win32.h>  // after windows.h, whose types it uses

namespace twintailor::tests {

HiddenWindow::HiddenWindow(VkInstance instance, int width, int height) : instance_(instance) {
    const HWND window = CreateWindowExA(0, "STATIC", "", WS_POPUP, 0, 0, width, height, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
    if (!window) throw std::runtime_error("Windows made no window.");
    window_ = window;
    const auto create = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(function("vkCreateWin32SurfaceKHR"));
    const VkWin32SurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR, nullptr, 0, GetModuleHandleA(nullptr), window};
    if (!create || create(instance_, &info, nullptr, &surface_) != VK_SUCCESS) {
        DestroyWindow(window);
        throw std::runtime_error("Vulkan made no surface on the window.");
    }
}

HiddenWindow::~HiddenWindow() {
    reinterpret_cast<PFN_vkDestroySurfaceKHR>(function("vkDestroySurfaceKHR"))(instance_, surface_, nullptr);
    DestroyWindow(static_cast<HWND>(window_));
}

void HiddenWindow::resize(int width, int height) const {
    SetWindowPos(static_cast<HWND>(window_), nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

PFN_vkVoidFunction HiddenWindow::function(const char* name) const { return context_.getDispatcher()->vkGetInstanceProcAddr(instance_, name); }

} // namespace twintailor::tests
