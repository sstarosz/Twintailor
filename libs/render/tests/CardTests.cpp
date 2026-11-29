// Unit tests of Card.cpp: handing commands to the graphics card, and its
// memory. Skipped where there is no Vulkan.

#include <memory>
#include <stdexcept>

#include <catch2/catch_test_macros.hpp>

#include "Card.h"
#include "Expect.h"

using namespace twintailor::render;

namespace {

// A card to draw with; none on a machine without Vulkan.
std::unique_ptr<Card> openCard() {
    try {
        auto card = std::make_unique<Card>();
        if (!card->open(false)) return nullptr;
        return card;
    } catch (const std::exception&) {
        return nullptr;
    }
}

const auto nothing = [](const vk::raii::CommandBuffer&) {};
const auto failing = [](const vk::raii::CommandBuffer&) { throw std::runtime_error("no commands"); };

} // namespace

TEST_CASE("commands that could not be written do not leave the next ones waiting for ever")
{
    const std::unique_ptr<Card> card = openCard();
    if (!card) SKIP("No Vulkan on this machine.");
    card->submit(nothing);
    EXPECT_THROWS([&] { card->submit(failing); }, std::runtime_error, "the failure comes out");
    card->waitUntilDone();  // at once: nothing was handed over
    card->submit(nothing);
    card->waitUntilDone();
    SUCCEED("the card goes on");
}

TEST_CASE("what commands that were not handed over were to wait for is free to be signalled again")
{
    const std::unique_ptr<Card> card = openCard();
    if (!card) SKIP("No Vulkan on this machine.");
    const vk::raii::Semaphore ready(card->device, vk::SemaphoreCreateInfo());
    const auto signal = [&] {
        vk::SubmitInfo info;
        info.setSignalSemaphores(*ready);
        card->queue.submit(info);
    };
    signal();
    EXPECT_THROWS([&] { card->submit(failing, *ready); }, std::runtime_error, "the failure comes out");
    // Signalled again while still signalled, this is an error that Vulkan's
    // validation layers report (see this folder's CMakeLists.txt).
    signal();
    card->submit(nothing, *ready);
    card->waitUntilDone();
    SUCCEED("and waited for as ever");
}

// Tagged: asking for this much is an error to the validation layers too.
TEST_CASE("a buffer that cannot be had leaves none, so that the next one asked for is made", "[beyond-memory]")
{
    const std::unique_ptr<Card> card = openCard();
    if (!card) SKIP("No Vulkan on this machine.");
    Buffer buffer;
    buffer.fit(*card, 1000, vk::BufferUsageFlagBits::eVertexBuffer);
    EXPECT_THROWS([&] { buffer.fit(*card, vk::DeviceSize(1) << 42, vk::BufferUsageFlagBits::eVertexBuffer); }, std::exception, "4 TB are not to be had");
    EXPECT((buffer.size == 0 && buffer.mapped == nullptr), "there is no buffer");
    buffer.fit(*card, 1000, vk::BufferUsageFlagBits::eVertexBuffer);
    EXPECT((buffer.size >= 1000 && buffer.mapped != nullptr), "one that fits is made, and can be written");
}
