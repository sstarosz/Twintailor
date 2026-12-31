#include "twintailor/cloth/NearCloth.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <tuple>

namespace twintailor::cloth {

namespace {

constexpr uint32_t ofNone = 0xffffffff;

using Clock = std::chrono::steady_clock;
void addTime(double& millisecondsInOut,
             Clock::time_point& last) {
    const Clock::time_point now = Clock::now();
    millisecondsInOut += std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
}

double thicknessOf(const ClothSurface& surface,
                   uint32_t triangle) {
    return surface.thicknessOfPiece[surface.pieceOfTriangle.empty() ? 0 : surface.pieceOfTriangle[triangle]];
}

// Where a triangle is nearest to a place: how much of each corner that point is. (Ericson, Real-Time Collision
// Detection, 5.1.5.)
std::array<double, 3> nearestOnTriangle(Vec3 place,
                                        Vec3 a,
                                        Vec3 b,
                                        Vec3 c) {
    const Vec3 ab = b - a;
    const Vec3 ac = c - a;
    const Vec3 ap = place - a;
    const double d1 = dot(ab, ap);
    const double d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) {
        return {1.0, 0.0, 0.0};
    }
    const Vec3 bp = place - b;
    const double d3 = dot(ab, bp);
    const double d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) {
        return {0.0, 1.0, 0.0};
    }
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        const double v = d1 / (d1 - d3);
        return {1.0 - v, v, 0.0};
    }
    const Vec3 cp = place - c;
    const double d5 = dot(ab, cp);
    const double d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) {
        return {0.0, 0.0, 1.0};
    }
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        const double w = d2 / (d2 - d6);
        return {1.0 - w, 0.0, w};
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
        const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return {0.0, 1.0 - w, w};
    }
    const double whole = va + vb + vc;
    return {va / whole, vb / whole, vc / whole};
}

// Where two sides are nearest to each other, if that is between the ends of both: how far along each, from 0 to 1.
// Sides that run the same way, and those nearest at an end, give nothing: there a particle and a triangle are the pair.
struct AlongBoth {
    double first = 0.0, second = 0.0;
    bool between = false;
};
AlongBoth nearestOfSides(Vec3 a0,
                         Vec3 a1,
                         Vec3 b0,
                         Vec3 b1) {
    const Vec3 alongA = a1 - a0;
    const Vec3 alongB = b1 - b0;
    const Vec3 apart = a0 - b0;
    const double aa = dot(alongA, alongA);
    const double bb = dot(alongB, alongB);
    const double ab = dot(alongA, alongB);
    const double whole = aa * bb - ab * ab;
    if (whole <= 1e-12 * aa * bb) {
        return {};
    }
    const double ofA = dot(alongA, apart);
    const double ofB = dot(alongB, apart);
    const double first = (ab * ofB - ofA * bb) / whole;
    const double second = (aa * ofB - ab * ofA) / whole;
    return {first, second, first > 0.0 && first < 1.0 && second > 0.0 && second < 1.0};
}

bool meet(const Vec3& lowA,
          const Vec3& highA,
          const Vec3& lowB,
          const Vec3& highB) {
    return lowA.x <= highB.x && lowB.x <= highA.x && lowA.y <= highB.y && lowB.y <= highA.y && lowA.z <= highB.z && lowB.z <= highA.z;
}

}  // namespace

// Which triangle each particle and each side is measured for: the lowest it is of. Only when a surface's triangles are
// not those of the last time, as after a seam shut. O(triangles x log triangles) then, O(triangles) to see that
// nothing changed.
void NearCloth::know(std::span<const ClothSurface> surfaces) {
    m_known.resize(surfaces.size());
    m_rooms.resize(surfaces.size());
    std::vector<std::tuple<uint32_t, uint32_t, uint32_t, std::uint8_t>> sides;  // its two particles, its triangle, which side
    for (std::size_t s = 0; s < surfaces.size(); ++s) {
        const ClothSurface& surface = surfaces[s];
        Known& known = m_known[s];
        if (known.firstTriangleOfParticle.size() == surface.positions.size() && std::ranges::equal(known.triangles, surface.triangles)) {
            continue;
        }
        known.triangles.assign(surface.triangles.begin(), surface.triangles.end());
        known.firstTriangleOfParticle.assign(surface.positions.size(), ofNone);
        known.sidesItIsFirstOf.assign(surface.triangles.size(), 0);
        known.particlesItIsFirstOf.assign(surface.triangles.size(), 0);
        sides.clear();
        for (uint32_t t = 0; t < surface.triangles.size(); ++t) {
            for (std::uint8_t k = 0; k < 3; ++k) {
                const uint32_t from = surface.triangles[t][k];
                const uint32_t to = surface.triangles[t][(k + 1) % 3];
                known.firstTriangleOfParticle[from] = std::min(known.firstTriangleOfParticle[from], t);
                sides.emplace_back(std::min(from, to), std::max(from, to), t, k);
            }
        }
        for (uint32_t t = 0; t < surface.triangles.size(); ++t) {
            for (std::uint8_t k = 0; k < 3; ++k) {
                if (known.firstTriangleOfParticle[surface.triangles[t][k]] == t) {
                    known.particlesItIsFirstOf[t] |= static_cast<std::uint8_t>(1U << k);
                }
            }
        }
        std::ranges::sort(sides);
        for (std::size_t i = 0; i < sides.size(); ++i) {
            const auto& [low, high, triangle, side] = sides[i];
            if (i == 0 || std::get<0>(sides[i - 1]) != low || std::get<1>(sides[i - 1]) != high) {
                known.sidesItIsFirstOf[triangle] |= static_cast<std::uint8_t>(1U << side);
            }
        }
    }
}

// A tree of boxes over the triangles m_order[first] and the `count` after it: halved across the longest way of their
// box until four or fewer are left.
uint32_t NearCloth::build(uint32_t first,
                          uint32_t count) {
    const auto made = static_cast<uint32_t>(m_nodes.size());
    Box box = m_boxes[m_order[first]];
    Vec3 low = m_middles[m_order[first]];
    Vec3 high = low;
    for (uint32_t i = first + 1; i < first + count; ++i) {
        const Box& each = m_boxes[m_order[i]];
        box.low = {std::min(box.low.x, each.low.x), std::min(box.low.y, each.low.y), std::min(box.low.z, each.low.z)};
        box.high = {std::max(box.high.x, each.high.x), std::max(box.high.y, each.high.y), std::max(box.high.z, each.high.z)};
        const Vec3& middle = m_middles[m_order[i]];
        low = {std::min(low.x, middle.x), std::min(low.y, middle.y), std::min(low.z, middle.z)};
        high = {std::max(high.x, middle.x), std::max(high.y, middle.y), std::max(high.z, middle.z)};
    }
    m_nodes.push_back({.box = box, .first = first, .count = count});
    if (count <= 4) {
        return made;
    }
    const Vec3 size = high - low;
    const auto along = size.x >= size.y && size.x >= size.z ? &Vec3::x : size.y >= size.z ? &Vec3::y : &Vec3::z;
    const uint32_t half = count / 2;
    // The triangle's own number decides between two at the same place, so the tree is the same on every computer.
    std::nth_element(m_order.begin() + first, m_order.begin() + first + half, m_order.begin() + first + count,
                     [&](uint32_t one, uint32_t other) {
                         return std::pair{m_middles[one].*along, one} < std::pair{m_middles[other].*along, other};
                     });
    m_nodes[made].count = 0;
    const uint32_t left = build(first, half);
    const uint32_t right = build(first + half, count - half);
    m_nodes[made].left = left;
    m_nodes[made].right = right;
    return made;
}

void NearCloth::keep(NearPair pair,
                     Vec3 nearestOfA,
                     Vec3 nearestOfB,
                     const Item& b,
                     double thickness) {
    const Vec3 between = nearestOfA - nearestOfB;
    pair.distance = length(between);
    if (pair.distance > 1e-12) {
        pair.fromBToA = between * (1.0 / pair.distance);
    } else {
        const Vec3 normal = cross(b.at[1] - b.at[0], b.at[2] - b.at[0]);
        const double size = length(normal);
        pair.fromBToA = size > 0.0 ? normal * (1.0 / size) : Vec3{0, 1, 0};
    }
    pair.thickness = thickness;
    const auto room = static_cast<float>(pair.distance - thickness);
    for (std::size_t i = 0; i < 4; ++i) {
        const bool ofA = pair.kind == NearPair::Kind::ParticleAndTriangle ? i == 0 : i < 2;
        float& its = m_rooms[ofA ? pair.surfaceA : pair.surfaceB][pair.particles[i]];
        its = std::min(its, room);
    }
    m_pairs.push_back(pair);
}

// Two triangles whose boxes meet: each particle of one with the other triangle, and each side of one with each side
// of the other. A particle or a side that several triangles share is measured for the first of them only. What is
// farther from the other's box than they see each other is not measured: it cannot be a pair.
void NearCloth::measure(const Item& one,
                        const Item& other,
                        double beyondThickness) {
    if (!(one.particlesItIsFirstOf | other.particlesItIsFirstOf) && !(one.sidesItIsFirstOf && other.sidesItIsFirstOf)) {
        return;
    }
    const bool ofOneSurface = one.surface == other.surface;
    const double thickness = (one.thickness + other.thickness) / 2.0;
    const double seen = thickness + beyondThickness;
    const double seenSquared = seen * seen;
    for (const auto& [a, b] : {std::pair{&one, &other}, std::pair{&other, &one}}) {
        for (std::size_t k = 0; k < 3; ++k) {
            const uint32_t particle = a->corners[k];
            const Vec3& at = a->at[k];
            if (!(a->particlesItIsFirstOf >> k & 1U) ||
                (ofOneSurface && (particle == b->corners[0] || particle == b->corners[1] || particle == b->corners[2])) ||
                at.x < b->low.x - seen || at.x > b->high.x + seen || at.y < b->low.y - seen || at.y > b->high.y + seen ||
                at.z < b->low.z - seen || at.z > b->high.z + seen) {
                continue;
            }
            ++m_measured;
            const std::array<double, 3> shares = nearestOnTriangle(at, b->at[0], b->at[1], b->at[2]);
            const Vec3 nearest = b->at[0] * shares[0] + b->at[1] * shares[1] + b->at[2] * shares[2];
            if (const Vec3 between = at - nearest; dot(between, between) < seenSquared) {
                keep({.kind = NearPair::Kind::ParticleAndTriangle,
                      .surfaceA = a->surface,
                      .surfaceB = b->surface,
                      .particles = {particle, b->corners[0], b->corners[1], b->corners[2]},
                      .shares = {1.0, shares[0], shares[1], shares[2]},
                      .featureA = particle,
                      .featureB = b->triangle},
                     at, nearest, *b, thickness);
            }
        }
    }
    if (!(one.sidesItIsFirstOf && other.sidesItIsFirstOf)) {
        return;
    }
    for (uint32_t i = 0; i < 3; ++i) {
        if (!(one.sidesItIsFirstOf >> i & 1U)) {
            continue;
        }
        const uint32_t a0 = one.corners[i];
        const uint32_t a1 = one.corners[(i + 1) % 3];
        const Vec3& fromA = one.at[i];
        const Vec3& toA = one.at[(i + 1) % 3];
        const Vec3 lowA{std::min(fromA.x, toA.x) - seen, std::min(fromA.y, toA.y) - seen, std::min(fromA.z, toA.z) - seen};
        const Vec3 highA{std::max(fromA.x, toA.x) + seen, std::max(fromA.y, toA.y) + seen, std::max(fromA.z, toA.z) + seen};
        for (uint32_t j = 0; j < 3; ++j) {
            const uint32_t b0 = other.corners[j];
            const uint32_t b1 = other.corners[(j + 1) % 3];
            const Vec3& fromB = other.at[j];
            const Vec3& toB = other.at[(j + 1) % 3];
            if (!(other.sidesItIsFirstOf >> j & 1U) || (ofOneSurface && (a0 == b0 || a0 == b1 || a1 == b0 || a1 == b1)) ||
                std::min(fromB.x, toB.x) > highA.x || std::max(fromB.x, toB.x) < lowA.x || std::min(fromB.y, toB.y) > highA.y ||
                std::max(fromB.y, toB.y) < lowA.y || std::min(fromB.z, toB.z) > highA.z || std::max(fromB.z, toB.z) < lowA.z) {
                continue;
            }
            ++m_measured;
            const AlongBoth along = nearestOfSides(fromA, toA, fromB, toB);
            if (!along.between) {
                continue;
            }
            const Vec3 ofA = fromA + (toA - fromA) * along.first;
            const Vec3 ofB = fromB + (toB - fromB) * along.second;
            if (const Vec3 between = ofA - ofB; dot(between, between) < seenSquared) {
                keep({.kind = NearPair::Kind::SideAndSide,
                      .surfaceA = one.surface,
                      .surfaceB = other.surface,
                      .particles = {a0, a1, b0, b1},
                      .shares = {1.0 - along.first, along.first, 1.0 - along.second, along.second},
                      .featureA = one.triangle * 3 + i,
                      .featureB = other.triangle * 3 + j},
                     ofA, ofB, other, thickness);
            }
        }
    }
}

void NearCloth::find(std::span<const ClothSurface> surfaces,
                     double beyondThickness) {
    m_milliseconds = {};
    Clock::time_point clock = Clock::now();
    const auto done = [&](Stage stage) { addTime(m_milliseconds[static_cast<std::size_t>(stage)], clock); };
    know(surfaces);
    m_pairs.clear();
    m_met.clear();
    m_measured = 0;
    m_items.clear();
    m_boxes.clear();
    m_middles.clear();
    // A box round each triangle, wider by half of what it sees: two that are near enough have boxes that meet.
    // O(triangles).
    for (uint32_t s = 0; s < surfaces.size(); ++s) {
        const ClothSurface& surface = surfaces[s];
        m_rooms[s].assign(surface.positions.size(), nothingNear);
        for (uint32_t t = 0; t < surface.triangles.size(); ++t) {
            const auto& [a, b, c] = surface.triangles[t];
            const Vec3& p = surface.positions[a];
            const Vec3& q = surface.positions[b];
            const Vec3& r = surface.positions[c];
            const double thickness = thicknessOf(surface, t);
            const Vec3 wider = Vec3{1, 1, 1} * ((thickness + beyondThickness) / 2.0);
            const Vec3 low{std::min({p.x, q.x, r.x}), std::min({p.y, q.y, r.y}), std::min({p.z, q.z, r.z})};
            const Vec3 high{std::max({p.x, q.x, r.x}), std::max({p.y, q.y, r.y}), std::max({p.z, q.z, r.z})};
            m_items.push_back({.surface = s,
                               .triangle = t,
                               .corners = {a, b, c},
                               .at = {p, q, r},
                               .low = low,
                               .high = high,
                               .thickness = thickness,
                               .particlesItIsFirstOf = m_known[s].particlesItIsFirstOf[t],
                               .sidesItIsFirstOf = m_known[s].sidesItIsFirstOf[t]});
            m_boxes.push_back({low - wider, high + wider});
            m_middles.push_back((low + high) * 0.5);
        }
    }
    done(Stage::Boxes);
    if (m_items.size() < 2) {
        return;
    }
    m_order.resize(m_items.size());
    std::ranges::iota(m_order, 0U);
    m_nodes.clear();
    build(0, static_cast<uint32_t>(m_items.size()));
    done(Stage::Tree);
    // The tree against itself: two branches whose boxes do not meet hold no pair. Each two triangles are met once.
    m_toDo.assign(1, {0U, 0U});
    while (!m_toDo.empty()) {
        const auto [a, b] = m_toDo.back();
        m_toDo.pop_back();
        const Node& one = m_nodes[a];
        const Node& other = m_nodes[b];
        if (a != b && !meet(one.box.low, one.box.high, other.box.low, other.box.high)) {
            continue;
        }
        if (one.count > 0 && other.count > 0) {
            for (uint32_t i = one.first; i < one.first + one.count; ++i) {
                for (uint32_t j = a == b ? i + 1 : other.first; j < other.first + other.count; ++j) {
                    const uint32_t first = std::min(m_order[i], m_order[j]);
                    const uint32_t second = std::max(m_order[i], m_order[j]);
                    if (meet(m_boxes[first].low, m_boxes[first].high, m_boxes[second].low, m_boxes[second].high)) {
                        m_met.push_back({first, second});
                    }
                }
            }
        } else if (a == b) {
            m_toDo.push_back({one.right, one.right});
            m_toDo.push_back({one.left, one.right});
            m_toDo.push_back({one.left, one.left});
        } else if (one.count == 0) {
            m_toDo.push_back({one.right, b});
            m_toDo.push_back({one.left, b});
        } else {
            m_toDo.push_back({a, other.right});
            m_toDo.push_back({a, other.left});
        }
    }
    done(Stage::Meeting);
    for (const auto& [first, second] : m_met) {
        measure(m_items[first], m_items[second], beyondThickness);
    }
    done(Stage::Measuring);
}

}  // namespace twintailor::cloth
