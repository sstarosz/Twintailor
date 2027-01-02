#include "twintailor/sim/Skin.h"

#include <algorithm>
#include <numeric>
#include <tuple>

#include "twintailor/core/Avatar.h"

namespace twintailor::sim {

Vec3 nearestOn(Vec3 p,
               Vec3 a,
               Vec3 b,
               Vec3 c) {
    const Vec3 ab = b - a;
    const Vec3 ac = c - a;
    const Vec3 ap = p - a;
    const double d1 = dot(ab, ap);
    const double d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) {
        return a;
    }
    const Vec3 bp = p - b;
    const double d3 = dot(ab, bp);
    const double d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) {
        return b;
    }
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        return a + ab * (d1 / (d1 - d3));
    }
    const Vec3 cp = p - c;
    const double d5 = dot(ab, cp);
    const double d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) {
        return c;
    }
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        return a + ac * (d2 / (d2 - d6));
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    }
    const double scale = 1.0 / (va + vb + vc);
    return a + ab * (vb * scale) + ac * (vc * scale);
}

Skin::Skin(const BodySurface& surface) : m_corners(surface.points) {
    if (surface.triangles.empty()) {
        return;
    }
    m_triangles.reserve(surface.triangles.size());
    for (const std::array<uint32_t, 3>& corners : surface.triangles) {
        m_triangles.push_back({.corners = corners});
    }
    m_nodes.reserve(m_triangles.size());
    build(0, static_cast<uint32_t>(m_triangles.size()));
    findSidesBentOut();
}

// Halved by the triangles' middles along the longest side of their box. O(triangles x log).
void Skin::build(uint32_t first,
                 uint32_t count) {
    constexpr uint32_t mostInALeaf = 4;
    const auto triangles = std::span(m_triangles).subspan(first, count);
    Bounds3 box{m_corners[triangles[0].corners[0]], m_corners[triangles[0].corners[0]]};
    for (const Triangle& triangle : triangles) {
        for (const uint32_t corner : triangle.corners) {
            box.include(m_corners[corner]);
        }
    }
    const std::size_t which = m_nodes.size();
    const Vec3 half = box.max - box.middle();
    m_nodes.push_back({.middle = box.middle(), .half = half});
    if (count <= mostInALeaf) {
        m_nodes[which].first = first;
        m_nodes[which].count = count;
        return;
    }
    const double Vec3::* longest = half.x >= std::max(half.y, half.z) ? &Vec3::x : half.y >= half.z ? &Vec3::y : &Vec3::z;
    const uint32_t below = count / 2;
    std::ranges::nth_element(triangles, triangles.begin() + below, {}, [&](const Triangle& triangle) {
        const auto& [a, b, c] = triangle.corners;
        return std::tuple(m_corners[a].*longest + m_corners[b].*longest + m_corners[c].*longest, triangle.corners);
    });
    build(first, below);
    m_nodes[which].other = static_cast<uint32_t>(m_nodes.size());
    build(first + below, count - below);
}

void Skin::findSidesBentOut() {
    constexpr double flat = 1e-3_rad;
    struct Side {
        uint32_t low = 0, high = 0, triangle = 0;
        std::uint8_t side = 0;
    };
    std::vector<Side> sides;
    sides.reserve(3 * m_triangles.size());
    std::vector<std::uint8_t> isKnown(m_corners.size(), 0);
    m_facing.resize(m_corners.size());
    for (uint32_t t = 0; t < m_triangles.size(); ++t) {
        const auto& corners = m_triangles[t].corners;
        const Vec3 facing = cross(m_corners[corners[1]] - m_corners[corners[0]], m_corners[corners[2]] - m_corners[corners[0]]);
        for (std::uint8_t k = 0; k < 3; ++k) {
            const uint32_t from = corners[k];
            const uint32_t to = corners[(k + 1) % 3];
            sides.push_back({std::min(from, to), std::max(from, to), t, k});
            m_facing[from] = m_facing[from] + facing;
            if (isKnown[from] == 0) {
                isKnown[from] = 1;
                m_triangles[t].cornersItIsFirstOf |= static_cast<std::uint8_t>(1U << k);
            }
        }
    }
    std::ranges::sort(sides, {}, [](const Side& side) { return std::tuple(side.low, side.high, side.triangle); });
    std::vector<std::array<uint32_t, 2>> round;
    for (std::size_t first = 0, next = 0; first < sides.size(); first = next) {
        const auto& [low, high, one, side] = sides[first];
        for (next = first + 1; next < sides.size() && sides[next].low == low && sides[next].high == high;) {
            ++next;
        }
        round.push_back({low, high});
        round.push_back({high, low});
        if (next - first != 2) {
            continue;
        }
        const Side& other = sides[first + 1];
        const auto& corners = m_triangles[one].corners;
        const uint32_t beyond = m_triangles[other.triangle].corners[(other.side + 2) % 3];
        const Vec3 from = m_corners[corners[side]];
        const Vec3 along = m_corners[corners[(side + 1) % 3]] - from;
        const Vec3 facesOne = cross(along, m_corners[corners[(side + 2) % 3]] - from);
        const Vec3 facesOther = cross(m_corners[beyond] - from, along);
        const bool runBack = m_triangles[other.triangle].corners[other.side] != corners[side];
        if (runBack && dot(cross(facesOne, facesOther), along) > flat * length(facesOne) * length(facesOther) * length(along)) {
            m_triangles[one].across[side] = beyond;
        }
    }
    std::ranges::sort(round);
    m_firstRound.assign(m_corners.size() + 1, 0);
    m_round.reserve(round.size());
    for (const auto& [corner, beside] : round) {
        ++m_firstRound[corner + 1];
        m_round.push_back(beside);
    }
    std::partial_sum(m_firstRound.begin(), m_firstRound.end(), m_firstRound.begin());
}

bool Skin::carriesOnSide(const Triangle& triangle,
                         std::size_t side,
                         Vec3 normal) const {
    const Vec3 from = m_corners[triangle.corners[side]];
    return dot(normal, m_corners[triangle.corners[(side + 2) % 3]] - from) <= 0.0 &&
           dot(normal, m_corners[triangle.across[side]] - from) <= 0.0;
}

bool Skin::carriesOnCorner(uint32_t corner,
                           Vec3 normal) const {
    const Vec3 at = m_corners[corner];
    return dot(normal, m_facing[corner]) > 0.0 &&
           std::ranges::all_of(std::span(m_round).subspan(m_firstRound[corner], m_firstRound[corner + 1] - m_firstRound[corner]),
                               [&](uint32_t beside) { return dot(normal, m_corners[beside] - at) <= 0.0; });
}

std::optional<Contact> Skin::nearest(Vec3 point,
                                     double reach) const {
    const auto isWithin = [&](const Node& node, double within) {
        const Vec3 apart = point - node.middle;
        const Vec3 outside{std::max(0.0, std::abs(apart.x) - node.half.x), std::max(0.0, std::abs(apart.y) - node.half.y),
                           std::max(0.0, std::abs(apart.z) - node.half.z)};
        return dot(outside, outside) <= within * within;
    };
    constexpr double asNear = 1e-9_cm;
    std::optional<Contact> found;
    double away = reach;
    // Of two triangles that are as near, across their side, the one that is faced more squarely tells the side of the skin.
    double squarely = -1.0;
    NodesToDo toDo{};
    std::size_t waiting = m_nodes.empty() ? 0 : 1;
    while (waiting > 0) {
        const uint32_t which = toDo[--waiting];
        const Node& node = m_nodes[which];
        if (!isWithin(node, away + asNear)) {
            continue;
        }
        if (node.count == 0) {
            const bool nextIsNearer = length(point - m_nodes[which + 1].middle) < length(point - m_nodes[node.other].middle);
            toDo[waiting++] = nextIsNearer ? node.other : which + 1;
            toDo[waiting++] = nextIsNearer ? which + 1 : node.other;
            continue;
        }
        for (const Triangle& triangle : std::span(m_triangles).subspan(node.first, node.count)) {
            const Vec3 a = m_corners[triangle.corners[0]];
            const Vec3 b = m_corners[triangle.corners[1]];
            const Vec3 c = m_corners[triangle.corners[2]];
            const Vec3 normal = normalized(cross(b - a, c - a));
            const Vec3 apart = point - nearestOn(point, a, b, c);
            const double far = length(apart);
            const double facing = std::abs(dot(apart, normal));
            if (far > away + asNear || (far > away - asNear && facing <= squarely) || length(normal) < 0.5) {
                continue;
            }
            const double side = dot(apart, normal) >= 0.0 ? 1.0 : -1.0;
            away = std::min(away, far);
            squarely = facing;
            found = Contact{.distance = side * far, .outward = far > asNear ? apart * (side / far) : normal};
        }
    }
    return found;
}

}  // namespace twintailor::sim
