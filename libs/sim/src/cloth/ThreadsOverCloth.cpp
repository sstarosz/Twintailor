#include "twintailor/cloth/ThreadsOverCloth.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <ranges>

#include "twintailor/core/Units.h"

namespace twintailor::cloth {

namespace {

constexpr uint32_t none = 0xffffffff;
constexpr double notReached = std::numeric_limits<double>::infinity();

// How high a place is over the straight way from one to the next, as both are seen from aside: under 0 beneath it.
template <typename Place>
double heightOver(const Place& from,
                  const Place& to,
                  const Place& place) {
    const double along = to.along - from.along, up = to.high - from.high;
    return (along * (place.high - from.high) - up * (place.along - from.along)) / std::hypot(along, up);
}

}  // namespace

ThreadsOverCloth::Connected& ThreadsOverCloth::connected(std::span<const ClothSurface> surfaces,
                                                         uint32_t surface) {
    Connected& cloth = m_connected[surface];
    if (cloth.isKnown) {
        return cloth;
    }
    cloth.isKnown = true;
    const std::span<const std::array<uint32_t, 3>> triangles = surfaces[surface].triangles;
    const std::size_t particles = surfaces[surface].positions.size();
    if (std::ranges::equal(cloth.triangles, triangles) && cloth.far.size() == particles) {
        return cloth;
    }
    cloth.triangles.assign(triangles.begin(), triangles.end());
    cloth.far.assign(particles, notReached);
    cloth.before.assign(particles, none);
    cloth.firstAround.assign(particles + 1, 0);
    for (const auto& corners : triangles) {
        for (const uint32_t corner : corners) {
            ++cloth.firstAround[corner + 1];
        }
    }
    for (std::size_t k = 0; k < particles; ++k) {
        cloth.firstAround[k + 1] += cloth.firstAround[k];
    }
    cloth.around.resize(cloth.firstAround.back());
    for (uint32_t t = 0; t < triangles.size(); ++t) {
        for (const uint32_t corner : triangles[t]) {
            cloth.around[cloth.firstAround[corner]++] = t;
        }
    }
    // Each has moved on to where the next begins.
    std::shift_right(cloth.firstAround.begin(), cloth.firstAround.end(), 1);
    cloth.firstAround.front() = 0;
    m_reached.reserve(cloth.around.size());
    m_touched.reserve(particles);
    m_under.reserve(particles);
    return cloth;
}

// The particles on the shortest way over the cloth, from side to side, from one triangle to another: added to m_under. None
// where no cloth connects the two.
void ThreadsOverCloth::followCloth(std::span<const ClothSurface> surfaces,
                                   uint32_t surface,
                                   uint32_t fromTriangle,
                                   uint32_t toTriangle) {
    Connected& cloth = connected(surfaces, surface);
    const std::span<const Vec3> positions = surfaces[surface].positions;
    m_reached.clear();
    m_touched.clear();
    const auto reach = [&](uint32_t particle, double far, uint32_t before) {
        if (far < cloth.far[particle]) {
            if (cloth.far[particle] == notReached) {
                m_touched.push_back(particle);
            }
            cloth.far[particle] = far;
            cloth.before[particle] = before;
            m_reached.push_back({far, particle});
            std::ranges::push_heap(m_reached, std::greater<>{});
        }
    };
    for (const uint32_t corner : cloth.triangles[fromTriangle]) {
        reach(corner, 0.0, none);
    }
    uint32_t arrived = none;
    while (!m_reached.empty()) {
        std::ranges::pop_heap(m_reached, std::greater<>{});
        const Reached next = m_reached.back();
        m_reached.pop_back();
        if (next.far > cloth.far[next.particle]) {
            continue;  // it was reached by a shorter way since
        }
        if (std::ranges::contains(cloth.triangles[toTriangle], next.particle)) {
            arrived = next.particle;
            break;
        }
        for (uint32_t i = cloth.firstAround[next.particle]; i < cloth.firstAround[next.particle + 1]; ++i) {
            for (const uint32_t corner : cloth.triangles[cloth.around[i]]) {
                reach(corner, next.far + length(positions[corner] - positions[next.particle]), next.particle);
            }
        }
    }
    for (uint32_t particle = arrived; particle != none; particle = cloth.before[particle]) {
        m_under.push_back({.surface = surface, .particle = particle});
    }
    for (const uint32_t particle : m_touched) {
        cloth.far[particle] = notReached;
    }
}

// The shortest way over all that is under the thread: between each two places it touches, over whatever is highest over
// the straight way there, until nothing is. That is the upper side of their convex hull (Quickhull, Barber and others,
// 1996).
void ThreadsOverCloth::layOver(double straight) {
    constexpr double least = 1e-3_cm;
    m_lies.assign({Under{}, Under{.along = straight}});
    for (std::size_t i = 0; i + 1 < m_lies.size();) {
        const Under from = m_lies[i], to = m_lies[i + 1];
        const auto height = [&](const Under& each) { return each.high > least ? heightOver(from, to, each) : 0.0; };
        if (const auto highest = std::ranges::max_element(m_under, {}, height); highest != m_under.end() && height(*highest) > least) {
            m_lies.insert(m_lies.begin() + static_cast<std::ptrdiff_t>(i) + 1, *highest);
        } else {
            ++i;
        }
    }
}

void ThreadsOverCloth::find(std::span<const ClothSurface> surfaces,
                            NearCloth& nearInOut,
                            std::span<const ThreadEnds> threads) {
    m_bends.clear();
    m_threadsBent = 0;
    m_pullsStraight.assign(threads.size(), 1.0);
    m_connected.resize(surfaces.size());
    for (Connected& each : m_connected) {
        each.isKnown = false;
    }
    for (uint32_t thread = 0; thread < threads.size(); ++thread) {
        const ThreadEnds& ends = threads[thread];
        const Vec3 from = surfaces[ends.surface].positions[ends.from];
        const Vec3 between = surfaces[ends.surface].positions[ends.to] - from;
        const double straight = length(between);
        const std::span<const NearCloth::TriangleBetween> met = nearInOut.trianglesBetween(from, from + between);
        const Vec3 along = between * (1.0 / straight);
        const auto across = [&](Vec3 way) { return way - along * dot(way, along); };
        m_under.clear();
        Vec3 up;  // the way the cloth under the thread faces on the side of its ends
        for (auto first = met.begin(); first != met.end();) {
            const auto next = std::ranges::find_if(first, met.end(), [&](const auto& each) { return each.surface != first->surface; });
            const auto last = next - 1;
            const uint32_t surface = first->surface;
            const auto facesAlong = [&](uint32_t triangle) {
                const auto& [a, b, c] = surfaces[surface].triangles[triangle];
                const std::span<const Vec3> at = surfaces[surface].positions;
                return dot(cross(at[b] - at[a], at[c] - at[a]), along) > 0.0;
            };
            // Nearer than that it is one place: where the thread goes through a side of two triangles.
            const bool isTwice = (last->shareOfWay - first->shareOfWay) * straight > first->thickness / 2.0;
            // Else its ends are on the two sides of that cloth, and no thread lies over it from one to the other.
            const bool comesBack = isTwice && facesAlong(first->triangle) != facesAlong(last->triangle);
            if (surface != ends.surface && comesBack) {
                const std::size_t before = m_under.size();
                followCloth(surfaces, surface, first->triangle, last->triangle);
                Vec3 faces;
                for (const Under& each : m_under | std::views::drop(before)) {
                    faces = faces + nearInOut.facing(surface)[each.particle];
                }
                up = up + across(faces) * (facesAlong(first->triangle) ? -1.0 : 1.0);
            }
            first = next;
        }
        if (m_under.empty() || length(up) == 0.0) {
            continue;
        }
        up = up * (1.0 / length(up));
        for (Under& each : m_under) {
            const Vec3 at = surfaces[each.surface].positions[each.particle] - from;
            each.along = dot(at, along);
            each.high = dot(at, up);
        }
        layOver(straight);
        const auto way = [](const Under& one, const Under& other) {
            const double alongIt = other.along - one.along, upIt = other.high - one.high;
            return Under{.along = alongIt / std::hypot(alongIt, upIt), .high = upIt / std::hypot(alongIt, upIt)};
        };
        for (std::size_t i = 1; i + 1 < m_lies.size(); ++i) {
            const Under& crest = m_lies[i];
            const Connected& cloth = m_connected[crest.surface];
            const auto& corners = cloth.triangles[cloth.around[cloth.firstAround[crest.particle]]];
            m_bends.push_back({.thread = thread,
                               .surface = crest.surface,
                               .particle = crest.particle,
                               .besideIt = corners[0] == crest.particle ? corners[1] : corners[0],
                               .shareOfWay = std::clamp(crest.along / straight, 0.0, 1.0),
                               .outward = up,
                               .sharesOfPull = -way(crest, m_lies[i - 1]).high - way(crest, m_lies[i + 1]).high});
        }
        m_threadsBent += m_lies.size() > 2 ? 1 : 0;
        const double ofFirst = way(m_lies.front(), m_lies[1]).along, ofLast = way(m_lies[m_lies.size() - 2], m_lies.back()).along;
        m_pullsStraight[thread] = std::max(0.0, std::min(ofFirst, ofLast));
    }
}

}  // namespace twintailor::cloth
