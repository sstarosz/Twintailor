#include "Locator.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "twintailor/core/Math.h"

namespace twintailor::sim {

Locator::Locator(const PanelMesh& mesh) : m_mesh(mesh) {
    if (mesh.points.empty() || mesh.triangles.empty()) {
        return;
    }
    m_box = bounds(mesh.points).value_or(Bounds{});
    // About two triangles to a cell.
    const Vec2 size = m_box.max - m_box.min;
    const double area = std::max(size.x * size.y, 1e-9);
    m_cell = std::max(std::sqrt(area / static_cast<double>(mesh.triangles.size())) * 1.5, 1e-6);
    m_columns = std::clamp(static_cast<int>(size.x / m_cell) + 1, 1, 2000);
    m_rows = std::clamp(static_cast<int>(size.y / m_cell) + 1, 1, 2000);
    m_cells.resize(static_cast<std::size_t>(m_columns) * m_rows);
    for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
        const auto& corners = mesh.triangles[t];
        Bounds around{mesh.points[corners[0]], mesh.points[corners[0]]};
        for (const uint32_t c : corners) {
            around.include(mesh.points[c]);
        }
        for (int row = rowOf(around.min.y); row <= rowOf(around.max.y); ++row) {
            for (int column = columnOf(around.min.x); column <= columnOf(around.max.x); ++column) {
                m_cells[static_cast<std::size_t>(row) * m_columns + column].push_back(static_cast<uint32_t>(t));
            }
        }
    }
}

Locator::Found Locator::find(Vec2 spot) const {
    if (m_cells.empty()) {
        return {};
    }
    if (spot.x >= m_box.min.x && spot.x <= m_box.max.x && spot.y >= m_box.min.y && spot.y <= m_box.max.y) {
        for (const uint32_t t : m_cells[static_cast<std::size_t>(rowOf(spot.y)) * m_columns + columnOf(spot.x)]) {
            const std::array<double, 3> weight = weights(t, spot);
            if (weight[0] >= -1e-9 && weight[1] >= -1e-9 && weight[2] >= -1e-9) {
                return {m_mesh.triangles[t], weight, true};
            }
        }
    }
    // Off the mesh (or in a hole): the triangle that comes nearest.
    double nearest = 1e300;
    uint32_t closest = 0;
    for (std::size_t t = 0; t < m_mesh.triangles.size(); ++t) {
        const auto& c = m_mesh.triangles[t];
        const double away = std::min({distanceToSegment(spot, m_mesh.points[c[0]], m_mesh.points[c[1]]),
                                      distanceToSegment(spot, m_mesh.points[c[1]], m_mesh.points[c[2]]),
                                      distanceToSegment(spot, m_mesh.points[c[2]], m_mesh.points[c[0]])});
        if (away < nearest) {
            nearest = away;
            closest = static_cast<uint32_t>(t);
        }
    }
    return {m_mesh.triangles[closest], weights(closest, spot)};
}

Locator::Found Locator::highest(Vec2 spot,
                                std::span<const double> height) const {
    Found top;
    if (m_cells.empty()) {
        return top;
    }
    for (const uint32_t t : m_cells[static_cast<std::size_t>(rowOf(spot.y)) * m_columns + columnOf(spot.x)]) {
        const Found here{m_mesh.triangles[t], weights(t, spot), true};
        if (std::ranges::min(here.weight) < -1e-9) {
            continue;
        }
        if (!top.inside || here.blend(height.data()) > top.blend(height.data())) {
            top = here;
        }
    }
    return top;
}

Locator::Beyond Locator::beyond(const Found& nearest,
                                Vec2 spot) const {
    Found on{.corners = nearest.corners};
    Vec2 there = spot;
    double apart = 1e300;
    for (std::size_t k = 0; k < 3; ++k) {
        const std::size_t next = (k + 1) % 3;
        const Vec2 a = m_mesh.points[nearest.corners[k]];
        const Vec2 along = m_mesh.points[nearest.corners[next]] - a;
        const double squared = dot(along, along);
        const double share = squared > 0.0 ? std::clamp(dot(spot - a, along) / squared, 0.0, 1.0) : 0.0;
        const Vec2 at = a + along * share;
        if (length(spot - at) >= apart) {
            continue;
        }
        apart = length(spot - at);
        there = at;
        on.weight = {};
        on.weight[k] = 1.0 - share;
        on.weight[next] = share;
    }
    return {on, find(there * 2.0 - spot)};
}

int Locator::columnOf(double x) const { return std::clamp(static_cast<int>((x - m_box.min.x) / m_cell), 0, m_columns - 1); }

int Locator::rowOf(double y) const { return std::clamp(static_cast<int>((y - m_box.min.y) / m_cell), 0, m_rows - 1); }

std::array<double, 3> Locator::weights(uint32_t triangle,
                                       Vec2 spot) const {
    const auto& c = m_mesh.triangles[triangle];
    const Vec2 a = m_mesh.points[c[0]];
    const Vec2 b = m_mesh.points[c[1]];
    const Vec2 d = m_mesh.points[c[2]];
    const double whole = cross(b - a, d - a);
    if (std::abs(whole) < 1e-14 || spot == a) {
        return {1.0, 0.0, 0.0};
    }
    // Exactly the corner's own value: worked out below, a compiler that rounds a product and a sum at once is a little off,
    // and a drape brought back by undo is not quite the drape there was.
    if (spot == b) {
        return {0.0, 1.0, 0.0};
    }
    if (spot == d) {
        return {0.0, 0.0, 1.0};
    }
    const double second = cross(spot - a, d - a) / whole;
    const double third = cross(b - a, spot - a) / whole;
    return {1.0 - second - third, second, third};
}

}  // namespace twintailor::sim
