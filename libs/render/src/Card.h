#pragma once
// What fails throws, as Vulkan-Hpp does.

#include <cstdint>
#include <expected>
#include <string>
#include <utility>  // before Vulkan-Hpp: some of its versions use std::exchange without it

#include <vulkan/vulkan_raii.hpp>

namespace twintailor::render {

class Card {
public:
    const vk::raii::Instance& instance() const { return m_instance; }
    const vk::raii::PhysicalDevice& physical() const { return m_physical; }
    const vk::raii::Device& device() const { return m_device; }
    const vk::raii::Queue& queue() const { return m_queue; }
    std::uint32_t family() const { return m_family; }
    vk::Format depthFormat() const { return m_depthFormat; }
    float widestLine() const { return m_widestLine; }  // pixels
    bool drawsWires() const { return m_drawsWires; }   // a triangle as its three sides
    // It was opened for windows, and the driver offers what that needs.
    bool drawsIntoWindows() const { return m_drawsIntoWindows; }

    // Chooses a card, a real one before a software one, and gets it ready; with
    // `forWindows`, for drawing into windows too. On failure, why.
    std::expected<void, std::string> open(bool forWindows);

    // Writes a list of commands with `write` and hands it to the card, which
    // starts on it once `after` is signalled and signals `then` when it is done.
    // The list before is waited for first. When this one cannot be written or
    // handed over, `after` is waited for all the same, so that it is free to be
    // signalled again.
    template <class Write>
    void submit(Write write,
                vk::Semaphore after = {},
                vk::Semaphore then = {}) {
        try {
            waitUntilDone();
            m_commands.reset();
            m_commands.begin(vk::CommandBufferBeginInfo(vk::CommandBufferUsageFlagBits::eOneTimeSubmit));
            write(std::as_const(m_commands));
            m_commands.end();
            handOver(after, then);
        } catch (...) {
            if (after) {
                waitFor(after);
            }
            throw;
        }
    }
    // Until the card has done what it was handed; at once when it has nothing.
    void waitUntilDone();

private:
    void handOver(vk::Semaphore after,
                  vk::Semaphore then);
    void waitFor(vk::Semaphore signalled) const;  // takes a signal, with no commands

    vk::raii::Context m_context;  // making a Card loads Vulkan, and throws where there is none
    vk::raii::Instance m_instance{nullptr};
    vk::raii::PhysicalDevice m_physical{nullptr};
    vk::raii::Device m_device{nullptr};
    vk::raii::Queue m_queue{nullptr};
    std::uint32_t m_family = 0;
    vk::Format m_depthFormat = vk::Format::eUndefined;
    float m_widestLine = 1.0F;
    bool m_drawsWires = false;
    bool m_drawsIntoWindows = false;
    vk::raii::CommandPool m_pool{nullptr};
    vk::raii::CommandBuffer m_commands{nullptr};
    vk::raii::Fence m_done{nullptr};
    bool m_atWork = false;  // it has commands that have not been waited for
};

// Waits for the card to be done with what is about to be destroyed. A card that
// is lost has nothing left to wait for, and an error out of a destructor would
// end the program.
void waitBeforeGoing(const vk::raii::Device& device);

// A buffer the processor writes and the card reads, or one in the card's own memory.
struct Buffer {
    vk::raii::Buffer buffer{nullptr};
    vk::raii::DeviceMemory memory{nullptr};
    vk::DeviceSize size = 0;  // 0: there is none
    void* mapped = nullptr;   // where the processor writes and reads it, if it can

    // A buffer of just this size in memory of this kind; nothing is mapped.
    static Buffer of(const Card& card,
                     vk::DeviceSize bytes,
                     vk::BufferUsageFlags usage,
                     vk::MemoryPropertyFlags kind);
    // Room for `needed` bytes that the processor can write: a bigger buffer
    // takes this one's place when it is too small. When none can be had it
    // throws, and there is no buffer.
    void fit(const Card& card,
             vk::DeviceSize needed,
             vk::BufferUsageFlags usage);
};

// A picture in the card's own memory, and the view it is drawn through.
struct Image {
    vk::raii::Image image{nullptr};
    vk::raii::DeviceMemory memory{nullptr};
    vk::raii::ImageView view{nullptr};

    Image() = default;
    Image(const Card& card,
          vk::Extent2D extent,
          vk::Format format,
          vk::ImageUsageFlags usage,
          vk::ImageAspectFlags aspect);
};

// A view of the whole of a picture of one layer.
vk::raii::ImageView viewOf(const Card& card,
                           vk::Image image,
                           vk::Format format,
                           vk::ImageAspectFlags aspect);

}  // namespace twintailor::render
