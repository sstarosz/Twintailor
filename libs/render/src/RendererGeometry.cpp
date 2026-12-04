// What is drawn, handed to the graphics card: shapes kept in its own memory,
// and the buffers of a scene and of what is in front of it.

#include <algorithm>
#include <cstring>

#include "RendererShared.h"

namespace twintailor::render {

namespace {

// Writes points as the card reads them, each with its normal; one that has none faces +z.
void writeVertices(Vertex* into, std::span<const Point> points, std::span<const Point> normals) {
    for (std::size_t i = 0; i < points.size(); ++i) into[i] = {points[i], i < normals.size() ? normals[i] : Point{0, 0, 1}};
}

} // namespace

const OnTheCard& Renderer::Inside::onTheCard(const std::shared_ptr<const Shape>& shape) {
    for (const std::unique_ptr<OnTheCard>& one : shapes)
        if (one->of.lock() == shape) return *one;
    auto made = std::make_unique<OnTheCard>();
    made->of = shape;
    const vk::DeviceSize vertexBytes = shape->points.size() * sizeof(Vertex), indexBytes = shape->triangles.size() * sizeof(std::uint32_t);
    // Written where the processor can, then copied by the card into its own memory.
    Buffer staging;
    staging.fit(card, vertexBytes + indexBytes, vk::BufferUsageFlagBits::eTransferSrc);
    writeVertices(static_cast<Vertex*>(staging.mapped), shape->points, shape->normals);
    std::memcpy(static_cast<char*>(staging.mapped) + vertexBytes, shape->triangles.data(), indexBytes);
    made->vertices = Buffer::of(card, vertexBytes, vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eTransferDst,
                                vk::MemoryPropertyFlagBits::eDeviceLocal);
    made->indices = Buffer::of(card, indexBytes, vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst,
                               vk::MemoryPropertyFlagBits::eDeviceLocal);
    card.submit([&](const vk::raii::CommandBuffer& commands) {
        commands.copyBuffer(*staging.buffer, *made->vertices.buffer, vk::BufferCopy(0, 0, vertexBytes));
        commands.copyBuffer(*staging.buffer, *made->indices.buffer, vk::BufferCopy(vertexBytes, 0, indexBytes));
        const vk::MemoryBarrier readable(vk::AccessFlagBits::eTransferWrite, vk::AccessFlagBits::eVertexAttributeRead | vk::AccessFlagBits::eIndexRead);
        commands.pipelineBarrier(vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eVertexInput, {}, readable, {}, {});
    });
    card.waitUntilDone();  // the staging buffer goes with this call
    shapes.push_back(std::move(made));
    return *shapes.back();
}

void Renderer::Inside::fill(Sent& into, std::span<const Surface> surfaces, std::span<const Lines> lines) {
    into.surfaces.clear();
    into.lines.clear();
    std::size_t vertexCount = 0, indexCount = 0;
    for (const Surface& s : surfaces)
        if (!s.shape) vertexCount += s.points.size(), indexCount += s.triangles.size();
    for (const Lines& l : lines) vertexCount += l.points.size();
    into.vertices.fit(card, std::max<std::size_t>(vertexCount, 1) * sizeof(Vertex), vk::BufferUsageFlagBits::eVertexBuffer);
    into.indices.fit(card, std::max<std::size_t>(indexCount, 1) * sizeof(std::uint32_t), vk::BufferUsageFlagBits::eIndexBuffer);

    auto* vertex = static_cast<Vertex*>(into.vertices.mapped);
    auto* index = static_cast<std::uint32_t*>(into.indices.mapped);
    std::uint32_t vertexAt = 0, indexAt = 0;
    for (const Surface& s : surfaces) {
        if (s.shownTriangles().empty() || s.shownPoints().empty()) continue;
        if (s.shape) {
            into.surfaces.push_back({static_cast<std::uint32_t>(s.shape->triangles.size()), 0, 0, s.colour, s.back.value_or(s.colour), s.lit, s.nearestOnly,
                                     &onTheCard(s.shape), s.sunk});
            continue;
        }
        writeVertices(vertex + vertexAt, s.points, s.normals);
        std::ranges::copy(s.triangles, index + indexAt);
        into.surfaces.push_back({static_cast<std::uint32_t>(s.triangles.size()), indexAt, static_cast<std::int32_t>(vertexAt), s.colour,
                                 s.back.value_or(s.colour), s.lit, s.nearestOnly, nullptr, s.sunk});
        vertexAt += static_cast<std::uint32_t>(s.points.size());
        indexAt += static_cast<std::uint32_t>(s.triangles.size());
    }
    for (const Lines& l : lines) {
        if (l.points.size() < 2) continue;
        writeVertices(vertex + vertexAt, l.points, {});  // a line's shader reads no normal
        into.lines.push_back({static_cast<std::uint32_t>(l.points.size() / 2 * 2), vertexAt, l.colour, l.width, l.lift});
        vertexAt += static_cast<std::uint32_t>(l.points.size());
    }
}

void Renderer::Inside::send(const std::shared_ptr<const Scene>& shown, std::span<const Surface> front) {
    // A shape nothing holds is in no scene that will be drawn from here on.
    std::erase_if(shapes, [](const std::unique_ptr<OnTheCard>& one) { return one->of.expired(); });
    if (sceneSent.lock() != shown) {
        sceneSent.reset();  // not held until all of it is there
        fill(scene, shown->surfaces, shown->lines);
        sceneSent = shown;
    }
    fill(overlay, front, {});
}

} // namespace twintailor::render
