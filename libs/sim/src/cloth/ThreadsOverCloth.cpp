#include "twintailor/cloth/ThreadsOverCloth.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <optional>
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
// where no cloth connects the two. How long that way is, cm.
double ThreadsOverCloth::followCloth(std::span<const ClothSurface> surfaces,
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
        m_under.push_back({.at = {.surface = surface, .particles = {particle, particle}}});
    }
    const double far = arrived != none ? cloth.far[arrived] : 0.0;
    for (const uint32_t particle : m_touched) {
        cloth.far[particle] = notReached;
    }
    return far;
}

// Where a plane through a place, across `sideways`, cuts the cloth from one triangle to another: a place on each side of a
// triangle that it goes over, added to m_under. Of the two sides that it can leave the first triangle by, the one that the
// shorter way goes over. Whether it came there by less than `longest` cm: round a tube it would from behind too, where the
// way in front ends at an edge. O(the triangles it cuts).
bool ThreadsOverCloth::cutAcross(std::span<const ClothSurface> surfaces,
                                 uint32_t surface,
                                 uint32_t fromTriangle,
                                 uint32_t toTriangle,
                                 Vec3 from,
                                 Vec3 sideways,
                                 double longest) {
    const Connected& cloth = connected(surfaces, surface);
    const std::span<const Vec3> positions = surfaces[surface].positions;
    const auto beside = [&](uint32_t particle) { return dot(sideways, positions[particle] - from); };
    const auto placeOn = [&](uint32_t a, uint32_t b) {
        const double ofA = beside(a), ofB = beside(b);
        return ThreadCrest{.surface = surface, .particles = {a, b}, .shareOfSecond = ofA / (ofA - ofB)};
    };
    const auto at = [&](const ThreadCrest& place) {
        const auto& [a, b] = place.particles;
        return positions[a] + (positions[b] - positions[a]) * place.shareOfSecond;
    };
    // The sides of a triangle that the plane goes through: two, or none.
    const auto sidesCut = [&](uint32_t triangle) {
        std::array<std::array<uint32_t, 2>, 2> sides{};
        std::size_t cut = 0;
        const auto& corners = cloth.triangles[triangle];
        for (std::size_t k = 0; k < 3; ++k) {
            const auto [a, b] = std::minmax({corners[k], corners[(k + 1) % 3]});
            if ((beside(a) < 0.0) != (beside(b) < 0.0)) {
                sides[cut++] = {a, b};
            }
        }
        return cut == 2 ? std::optional(sides) : std::nullopt;
    };
    const auto first = sidesCut(fromTriangle);
    if (!first) {
        return false;
    }
    const auto before = static_cast<std::ptrdiff_t>(m_under.size());
    bool arrived = false;
    for (std::array<uint32_t, 2> side : *first) {
        const auto thisWay = static_cast<std::ptrdiff_t>(m_under.size());
        double goes = 0.0;
        uint32_t triangle = fromTriangle;
        while (triangle != toTriangle && goes < longest) {
            const ThreadCrest place = placeOn(side[0], side[1]);
            goes += std::cmp_greater(m_under.size(), thisWay) ? length(at(place) - at(m_under.back().at)) : 0.0;
            m_under.push_back({.at = place});
            const auto around =
                std::span(cloth.around).subspan(cloth.firstAround[side[0]], cloth.firstAround[side[0] + 1] - cloth.firstAround[side[0]]);
            const auto next = std::ranges::find_if(
                around, [&](uint32_t each) { return each != triangle && std::ranges::contains(cloth.triangles[each], side[1]); });
            if (next == around.end() || *next == fromTriangle) {
                break;  // the cloth ends there, or it was all round it
            }
            triangle = *next;
            const auto sides = *sidesCut(triangle);
            side = sides[0] == side ? sides[1] : sides[0];
        }
        if (triangle == toTriangle && goes < longest) {
            m_under.erase(m_under.begin() + before, m_under.begin() + thisWay);
            longest = goes;
            arrived = true;
        } else {
            m_under.erase(m_under.begin() + thisWay, m_under.end());
        }
    }
    return arrived;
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
    m_bent.clear();
    m_connected.resize(surfaces.size());
    for (Connected& each : m_connected) {
        each.isKnown = false;
    }
    for (uint32_t thread = 0; thread < threads.size(); ++thread) {
        const ThreadEnds& ends = threads[thread];
        const Vec3 from = surfaces[ends.surface].positions[ends.from];
        const Vec3 between = surfaces[ends.surface].positions[ends.to] - from;
        const double straight = length(between);
        if (!(straight > 0.0)) {
            continue;
        }
        const Vec3 along = between * (1.0 / straight);
        const auto across = [&](Vec3 way) { return way - along * dot(way, along); };
        const std::span<const Vec3> facing = nearInOut.facing(ends.surface);
        const Vec3 endsFace = across(facing[ends.from] + facing[ends.to]);
        const Vec3 aside = length(endsFace) > 0.0 ? endsFace * (ends.thickness / length(endsFace)) : Vec3{};
        // Cloth that the thread goes past by less than the thickness is under it too, on the one side of its ends or the other.
        m_under.clear();
        Vec3 up;
        for (const Vec3& moved : {Vec3{}, aside, aside * -1.0}) {
            const std::span<const NearCloth::TriangleBetween> met = nearInOut.trianglesBetween(from + moved, from + moved + between);
            for (auto first = met.begin(); first != met.end();) {
                const auto next = std::ranges::find_if(first, met.end(), [&](const auto& each) { return each.surface != first->surface; });
                const auto last = next - 1;
                const uint32_t surface = first->surface;
                const auto facesAlong = [&](uint32_t triangle) {
                    const auto& [a, b, c] = surfaces[surface].triangles[triangle];
                    const std::span<const Vec3> at = surfaces[surface].positions;
                    return dot(cross(at[b] - at[a], at[c] - at[a]), along) > 0.0;
                };
                const auto roundOf = [&](uint32_t triangle) {
                    const auto& [a, b, c] = surfaces[surface].triangles[triangle];
                    const std::span<const Vec3> at = surfaces[surface].positions;
                    return length(at[b] - at[a]) + length(at[c] - at[b]) + length(at[a] - at[c]);
                };
                // If not, its ends are on the two sides of that cloth, and no thread lies over it from one to the other.
                const bool comesBack = facesAlong(first->triangle) != facesAlong(last->triangle);
                if (surface != ends.surface && comesBack) {
                    const std::size_t before = m_under.size();
                    const double far = followCloth(surfaces, surface, first->triangle, last->triangle);
                    // The way that cloth faces on the side of the thread's ends.
                    Vec3 faces;
                    for (const Under& each : m_under | std::views::drop(before)) {
                        faces = faces + nearInOut.facing(surface)[each.at.particles[0]];
                    }
                    faces = across(faces) * (facesAlong(first->triangle) ? -1.0 : 1.0);
                    up = up + faces;
                    const auto ofParticles = static_cast<std::ptrdiff_t>(m_under.size());
                    const double longest = far + roundOf(first->triangle) + roundOf(last->triangle);
                    if (length(faces) > 0.0 && cutAcross(surfaces, surface, first->triangle, last->triangle, from + moved,
                                                         cross(along, faces * (1.0 / length(faces))), longest)) {
                        m_under.erase(m_under.begin() + static_cast<std::ptrdiff_t>(before), m_under.begin() + ofParticles);
                    }
                    for (Under& each : m_under | std::views::drop(before)) {
                        each.at.thickness = (ends.thickness + first->thickness) / 2.0;
                    }
                }
                first = next;
            }
            if (!m_under.empty() || length(aside) == 0.0) {
                break;
            }
        }
        if (m_under.empty() || length(up) == 0.0) {
            continue;
        }
        up = up * (1.0 / length(up));
        for (Under& each : m_under) {
            const std::span<const Vec3> positions = surfaces[each.at.surface].positions;
            const Vec3 at =
                positions[each.at.particles[0]] * (1.0 - each.at.shareOfSecond) + positions[each.at.particles[1]] * each.at.shareOfSecond;
            each.along = dot(at - from, along);
            each.high = dot(at - from, up) + each.at.thickness;
        }
        layOver(straight);
        const auto bendsBy = [&](std::size_t i) {
            const auto steep = [&](const Under& other) {
                const double down = m_lies[i].high - other.high;
                return down / std::hypot(down, m_lies[i].along - other.along);
            };
            return steep(m_lies[i - 1]) + steep(m_lies[i + 1]);
        };
        while (m_lies.size() > ThreadOverCloth::mostCrests + 2) {
            std::size_t least = 1;
            for (std::size_t i = 2; i + 1 < m_lies.size(); ++i) {
                least = bendsBy(i) < bendsBy(least) ? i : least;
            }
            m_lies.erase(m_lies.begin() + static_cast<std::ptrdiff_t>(least));
        }
        if (m_lies.size() > 2) {
            ThreadOverCloth& bent =
                m_bent.emplace_back(ThreadOverCloth{.thread = thread, .crests = static_cast<uint32_t>(m_lies.size() - 2), .outward = up});
            for (std::size_t i = 0; i < bent.crests; ++i) {
                bent.crest[i] = m_lies[i + 1].at;
            }
        }
    }
}

}  // namespace twintailor::cloth
