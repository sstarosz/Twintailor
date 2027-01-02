#pragma once
// The triangles of a body's surface, found by place.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor {
struct BodySurface;
}  // namespace twintailor

namespace twintailor::sim {

// How far a point is from a surface (negative inside) and which way is out.
struct Contact {
    double distance = 1e30;
    Vec3 outward{0.0, 1.0, 0.0};
};

// The point of triangle abc nearest to p.
Vec3 nearestOn(Vec3 p,
               Vec3 a,
               Vec3 b,
               Vec3 c);

class Skin {
public:
    struct Triangle {
        static constexpr uint32_t notBentOut = std::numeric_limits<uint32_t>::max();
        std::array<uint32_t, 3> corners{};
        // Of each side, the next corner its end, where the skin is bent outwards along it: the third corner of the triangle beyond.
        // Each such side is at one of its two triangles only.
        std::array<uint32_t, 3> across{notBentOut, notBentOut, notBentOut};
        std::uint8_t cornersItIsFirstOf = 0;  // a bit for each
    };
    // The places whose height along `normal` is between `low` and `high`.
    struct Slab {
        Vec3 normal;
        double low = 0.0_cm, high = 0.0_cm;
    };

    Skin() = default;
    // Sides of one triangle alone, or of more than two, are not taken to be bent outwards. O(triangles x log).
    explicit Skin(const BodySurface& surface);

    Vec3 at(uint32_t corner) const { return m_corners[corner]; }
    // Whether a plane with this normal can lie on a side that is bent outwards, or on a corner, from outside, and touch the skin
    // round it nowhere else. Square to the side, for a side. O(1), and O(its sides) for a corner.
    bool carriesOnSide(const Triangle& triangle,
                       std::size_t side,
                       Vec3 normal) const;
    bool carriesOnCorner(uint32_t corner,
                         Vec3 normal) const;

    // The nearest skin, where there is some within `reach`. O(log triangles) and those that are as near.
    std::optional<Contact> nearest(Vec3 point,
                                   double reach) const;
    // Each triangle whose box meets `box` and that meets the slab. O(log triangles) and what is found.
    template <class See>
    void eachNear(const Bounds3& box,
                  const Slab& slab,
                  See&& see) const;

private:
    struct Node {
        Vec3 middle, half;              // of its box
        uint32_t first = 0, count = 0;  // in m_triangles; none for a node with two below it
        uint32_t other = 0;             // the second of those; the first is the next node
    };
    using NodesToDo = std::array<uint32_t, 64>;  // more than a tree of 2^32 triangles is deep

    void build(uint32_t first,
               uint32_t count);
    void findSidesBentOut();

    std::vector<Vec3> m_corners;
    std::vector<Triangle> m_triangles;
    // Of each corner: the corners round it, and the way its triangles face together.
    std::vector<uint32_t> m_firstRound, m_round;
    std::vector<Vec3> m_facing;
    std::vector<Node> m_nodes;
};

template <class See>
void Skin::eachNear(const Bounds3& box,
                    const Slab& slab,
                    See&& see) const {
    const Vec3 middle = box.middle();
    const Vec3 half = box.max - middle;
    const double height = (slab.low + slab.high) / 2.0;
    const double reach = (slab.high - slab.low) / 2.0;
    const auto misses = [&](const Node& node) {
        const Vec3 apart = node.middle - middle;
        return std::abs(apart.x) > half.x + node.half.x || std::abs(apart.y) > half.y + node.half.y ||
               std::abs(apart.z) > half.z + node.half.z ||
               std::abs(dot(slab.normal, node.middle) - height) > reach + std::abs(slab.normal.x) * node.half.x +
                                                                      std::abs(slab.normal.y) * node.half.y +
                                                                      std::abs(slab.normal.z) * node.half.z;
    };
    NodesToDo toDo{};
    std::size_t waiting = m_nodes.empty() ? 0 : 1;
    while (waiting > 0) {
        const uint32_t which = toDo[--waiting];
        const Node& node = m_nodes[which];
        if (misses(node)) {
            continue;
        }
        if (node.count == 0) {
            toDo[waiting++] = node.other;
            toDo[waiting++] = which + 1;
            continue;
        }
        for (const Triangle& triangle : std::span(m_triangles).subspan(node.first, node.count)) {
            const auto& [a, b, c] = triangle.corners;
            const Vec3 from = m_corners[a] - middle;
            const Vec3 to = m_corners[b] - middle;
            const Vec3 over = m_corners[c] - middle;
            const auto isBeside = [](double one, double other, double third, double within) {
                return std::min({one, other, third}) > within || std::max({one, other, third}) < -within;
            };
            const double lower = height - dot(slab.normal, middle);
            if (!isBeside(from.x, to.x, over.x, half.x) && !isBeside(from.y, to.y, over.y, half.y) &&
                !isBeside(from.z, to.z, over.z, half.z) &&
                !isBeside(dot(slab.normal, from) - lower, dot(slab.normal, to) - lower, dot(slab.normal, over) - lower, reach)) {
                see(triangle);
            }
        }
    }
}

}  // namespace twintailor::sim
