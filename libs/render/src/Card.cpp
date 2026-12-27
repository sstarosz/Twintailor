#include "Card.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace twintailor::render {

namespace {

// The surface extensions a window may need, whichever system this is.
constexpr std::array windowExtensions{"VK_KHR_surface",      "VK_KHR_win32_surface",   "VK_KHR_xcb_surface",
                                      "VK_KHR_xlib_surface", "VK_KHR_wayland_surface", "VK_EXT_metal_surface"};

// Those of `wanted` that are among the extensions offered.
std::vector<const char*> offered(const std::vector<vk::ExtensionProperties>& have,
                                 std::span<const char* const> wanted) {
    std::vector<const char*> found;
    for (const char* name : wanted) {
        if (std::ranges::any_of(have, [&](const vk::ExtensionProperties& one) { return std::strcmp(one.extensionName, name) == 0; })) {
            found.push_back(name);
        }
    }
    return found;
}

std::uint32_t memoryType(const Card& card,
                         std::uint32_t allowed,
                         vk::MemoryPropertyFlags wanted) {
    const vk::PhysicalDeviceMemoryProperties memory = card.physical().getMemoryProperties();
    for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        if (((allowed & (1U << i)) != 0U) && (memory.memoryTypes[i].propertyFlags & wanted) == wanted) {
            return i;
        }
    }
    throw std::runtime_error("The graphics card has no memory of the kind needed.");
}

}  // namespace

std::expected<void, std::string> Card::open(bool forWindows) {
    std::vector<const char*> extensions;
    if (forWindows) {
        extensions = offered(m_context.enumerateInstanceExtensionProperties(), windowExtensions);
    }
    const vk::ApplicationInfo application("Twintailor", 1, "Twintailor", 1, VK_API_VERSION_1_1);
    m_instance = vk::raii::Instance(m_context, vk::InstanceCreateInfo({}, &application, {}, extensions));

    // The first card that draws; a real one before a software one.
    vk::raii::PhysicalDevices cards(m_instance);
    if (cards.empty()) {
        return std::unexpected("Vulkan found no graphics card. Update the graphics driver.");
    }
    std::ranges::stable_sort(cards, {}, [](const vk::raii::PhysicalDevice& card) {
        const vk::PhysicalDeviceType type = card.getProperties().deviceType;
        return type == vk::PhysicalDeviceType::eDiscreteGpu ? 0 : type == vk::PhysicalDeviceType::eIntegratedGpu ? 1 : 2;
    });
    bool found = false;
    for (vk::raii::PhysicalDevice& card : cards) {
        const std::vector<vk::QueueFamilyProperties> families = card.getQueueFamilyProperties();
        const auto drawing = std::ranges::find_if(families, [](const vk::QueueFamilyProperties& one) {
            return static_cast<bool>(one.queueFlags & vk::QueueFlagBits::eGraphics);
        });
        if (drawing == families.end()) {
            continue;
        }
        m_family = static_cast<std::uint32_t>(drawing - families.begin());
        m_physical = std::move(card);
        found = true;
        break;
    }
    if (!found) {
        return std::unexpected("The graphics card cannot draw with Vulkan. Update the graphics driver.");
    }

    for (const vk::Format format : {vk::Format::eD32Sfloat, vk::Format::eD24UnormS8Uint, vk::Format::eD16Unorm}) {
        if (m_physical.getFormatProperties(format).optimalTilingFeatures & vk::FormatFeatureFlagBits::eDepthStencilAttachment) {
            m_depthFormat = format;
            break;
        }
    }

    std::vector<const char*> deviceExtensions;
    if (forWindows) {
        constexpr std::array swapchain{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        deviceExtensions = offered(m_physical.enumerateDeviceExtensionProperties(), swapchain);
    }
    const float priority = 1.0F;
    const vk::DeviceQueueCreateInfo oneQueue({}, m_family, 1, &priority);
    // Wider lines where the card draws them (the seams); one pixel where it does not.
    vk::PhysicalDeviceFeatures features;
    if (m_physical.getFeatures().wideLines != 0U) {
        features.wideLines = VK_TRUE;
        m_widestLine = m_physical.getProperties().limits.lineWidthRange[1];
    }
    m_drawsWires = m_physical.getFeatures().fillModeNonSolid == VK_TRUE;
    features.fillModeNonSolid = m_drawsWires ? VK_TRUE : VK_FALSE;
    m_device = vk::raii::Device(m_physical, vk::DeviceCreateInfo({}, oneQueue, {}, deviceExtensions, &features));
    m_drawsIntoWindows = !extensions.empty() && !deviceExtensions.empty();
    m_queue = vk::raii::Queue(m_device, m_family, 0);
    m_pool = vk::raii::CommandPool(m_device, vk::CommandPoolCreateInfo(vk::CommandPoolCreateFlagBits::eResetCommandBuffer, m_family));
    m_commands =
        std::move(vk::raii::CommandBuffers(m_device, vk::CommandBufferAllocateInfo(*m_pool, vk::CommandBufferLevel::ePrimary, 1)).front());
    m_done = vk::raii::Fence(m_device, vk::FenceCreateInfo());
    return {};
}

void Card::handOver(vk::Semaphore after,
                    vk::Semaphore then) {
    // What waits for a picture of a window is the drawing into it.
    const vk::PipelineStageFlags waitAt = vk::PipelineStageFlagBits::eColorAttachmentOutput;
    const vk::CommandBuffer list = *m_commands;
    vk::SubmitInfo info;
    info.setCommandBuffers(list);
    if (after) {
        info.setWaitSemaphores(after).setWaitDstStageMask(waitAt);
    }
    if (then) {
        info.setSignalSemaphores(then);
    }
    m_device.resetFences({*m_done});
    m_queue.submit(info, *m_done);
    m_atWork = true;
}

void Card::waitFor(vk::Semaphore signalled) const {
    const vk::PipelineStageFlags waitAt = vk::PipelineStageFlagBits::eAllCommands;
    vk::SubmitInfo info;
    info.setWaitSemaphores(signalled).setWaitDstStageMask(waitAt);
    m_queue.submit(info);
    m_queue.waitIdle();
}

void Card::waitUntilDone() {
    if (!m_atWork) {
        return;
    }
    if (m_device.waitForFences({*m_done}, VK_TRUE, UINT64_MAX) != vk::Result::eSuccess) {
        throw std::runtime_error("The graphics card did not finish drawing.");
    }
    m_atWork = false;
}

void waitBeforeGoing(const vk::raii::Device& device) {
    try {
        device.waitIdle();
    } catch (const std::exception&) {  // NOLINT(bugprone-empty-catch): the card is lost, and nothing is left to wait for (Card.h)
    }
}

Buffer Buffer::of(const Card& card,
                  vk::DeviceSize bytes,
                  vk::BufferUsageFlags usage,
                  vk::MemoryPropertyFlags kind) {
    Buffer made;
    made.buffer = vk::raii::Buffer(card.device(), vk::BufferCreateInfo({}, bytes, usage, vk::SharingMode::eExclusive));
    const vk::MemoryRequirements needs = made.buffer.getMemoryRequirements();
    made.memory = vk::raii::DeviceMemory(card.device(), vk::MemoryAllocateInfo(needs.size, memoryType(card, needs.memoryTypeBits, kind)));
    made.buffer.bindMemory(*made.memory, 0);
    made.size = bytes;
    return made;
}

void Buffer::fit(const Card& card,
                 vk::DeviceSize needed,
                 vk::BufferUsageFlags usage) {
    if (needed <= size) {
        return;
    }
    *this = Buffer{};  // the old one goes first: two big ones at once may be too many
    Buffer made = of(card, std::max(needed + needed / 2, vk::DeviceSize{64} * 1024), usage,
                     vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
    made.mapped = made.memory.mapMemory(0, made.size);
    *this = std::move(made);
}

Image::Image(const Card& card,
             vk::Extent2D extent,
             vk::Format format,
             vk::ImageUsageFlags usage,
             vk::ImageAspectFlags aspect) {
    image = vk::raii::Image(card.device(), vk::ImageCreateInfo({}, vk::ImageType::e2D, format, vk::Extent3D(extent, 1), 1, 1,
                                                               vk::SampleCountFlagBits::e1, vk::ImageTiling::eOptimal, usage,
                                                               vk::SharingMode::eExclusive, {}, vk::ImageLayout::eUndefined));
    const vk::MemoryRequirements needs = image.getMemoryRequirements();
    memory = vk::raii::DeviceMemory(
        card.device(),
        vk::MemoryAllocateInfo(needs.size, memoryType(card, needs.memoryTypeBits, vk::MemoryPropertyFlagBits::eDeviceLocal)));
    image.bindMemory(*memory, 0);
    view = viewOf(card, *image, format, aspect);
}

vk::raii::ImageView viewOf(const Card& card,
                           vk::Image image,
                           vk::Format format,
                           vk::ImageAspectFlags aspect) {
    return {card.device(),
            vk::ImageViewCreateInfo({}, image, vk::ImageViewType::e2D, format, {}, vk::ImageSubresourceRange(aspect, 0, 1, 0, 1))};
}

}  // namespace twintailor::render
