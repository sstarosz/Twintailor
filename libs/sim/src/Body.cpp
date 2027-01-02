#include "twintailor/sim/Body.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>
#include <span>

#include "Faces.h"
#include "Spread.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Units.h"

namespace twintailor::sim {

double distanceTo(const Body& body,
                  Vec3 point) {
    return body.field ? body.field->contact(point).distance : Contact{}.distance;
}

namespace {

constexpr double finestCell = 1.0_cm;  // between the points of a distance field's grid
constexpr double usualBand = 4.0_cm;   // how far from the surface its distances are exact
constexpr double mostGridPoints = 6.0e7;
constexpr std::uint32_t none = 0xFFFFFFFFU;  // as a triangle: there is none
constexpr double largestBody = 1.0e7_cm;     // 100 km. No grid is laid round anything larger.

// Between eight places of known distance, by how far along each way: k counts them, x first, then y, then z.
template <class DistanceAt>
Contact between(const DistanceAt& at,
                double fx,
                double fy,
                double fz) {
    const double c000 = at(0);
    const double c100 = at(1);
    const double c010 = at(2);
    const double c110 = at(3);
    const double c001 = at(4);
    const double c101 = at(5);
    const double c011 = at(6);
    const double c111 = at(7);
    Contact contact;
    const auto mix = [](double a, double b, double t) { return a + (b - a) * t; };
    contact.distance = mix(mix(mix(c000, c100, fx), mix(c010, c110, fx), fy), mix(mix(c001, c101, fx), mix(c011, c111, fx), fy), fz);
    // The way out is the way the distance grows.
    const Vec3 grows{mix(mix(c100 - c000, c110 - c010, fy), mix(c101 - c001, c111 - c011, fy), fz),
                     mix(mix(c010 - c000, c110 - c100, fx), mix(c011 - c001, c111 - c101, fx), fz),
                     mix(mix(c001 - c000, c101 - c100, fx), mix(c011 - c010, c111 - c110, fx), fy)};
    const double steep = length(grows);
    if (steep > 1e-6) {
        contact.outward = grows * (1.0 / steep);
    }
    return contact;
}

}  // namespace

DistanceField::DistanceField(const BodySurface& surface,
                             Progress* progress)
    : m_cell(finestCell), m_band(usualBand) {
    if (surface.points.empty() || surface.triangles.empty()) {
        return;
    }
    const Bounds3 box = boxOfFaces(surface);
    const Vec3 size = box.max - box.min;
    if (std::max({size.x, size.y, size.z}) > largestBody) {
        return;
    }
    m_box = box;
    while (true) {
        const double margin = m_band + 2.0 * m_cell;
        m_origin = box.min - Vec3{margin, margin, margin};
        m_nx = static_cast<int>(std::ceil((size.x + 2.0 * margin) / m_cell)) + 1;
        m_ny = static_cast<int>(std::ceil((size.y + 2.0 * margin) / m_cell)) + 1;
        m_nz = static_cast<int>(std::ceil((size.z + 2.0 * margin) / m_cell)) + 1;
        const double points = static_cast<double>(m_nx) * m_ny * m_nz;
        if (points <= mostGridPoints) {
            break;
        }
        // Too fine for a body this large: coarsen.
        m_cell = m_cell * std::cbrt(points / mostGridPoints) * 1.01;
        m_band = std::max(m_band, 2.0 * m_cell);
    }
    constexpr float unknown = std::numeric_limits<float>::quiet_NaN();
    m_distance.assign(static_cast<std::size_t>(m_nx) * m_ny * m_nz, unknown);
    std::vector<uint32_t> nearest(m_distance.size(), none);
    if (!measure(surface, nearest, progress)) {  // called off: nothing of it is kept
        m_distance.clear();
        return;
    }
    measureGaps(surface, nearest);

    // Everything further than the band from the surface: outside if it can be
    // reached from a corner of the grid through points that are outside,
    // inside otherwise.
    const auto calledOff = [&] { return progress && progress->stop; };
    std::size_t walked = 0;
    std::vector<char> seen(m_distance.size(), 0);
    std::vector<uint32_t> reached{0};
    seen[0] = 1;
    m_distance[0] = static_cast<float>(m_band);
    while (!reached.empty()) {
        if (++walked % 4096 == 0 && calledOff()) {
            m_distance.clear();
            return;
        }
        const uint32_t from = reached.back();
        reached.pop_back();
        const int x = static_cast<int>(from % m_nx);
        const int y = static_cast<int>((from / m_nx) % m_ny);
        const int z = static_cast<int>(from / (static_cast<std::size_t>(m_nx) * m_ny));
        const std::array<std::array<int, 3>, 6> next{
            {{x - 1, y, z}, {x + 1, y, z}, {x, y - 1, z}, {x, y + 1, z}, {x, y, z - 1}, {x, y, z + 1}}};
        for (const auto& n : next) {
            if (n[0] < 0 || n[1] < 0 || n[2] < 0 || n[0] >= m_nx || n[1] >= m_ny || n[2] >= m_nz) {
                continue;
            }
            const std::size_t i = indexOf(n[0], n[1], n[2]);
            if (seen[i]) {
                continue;
            }
            if (std::isnan(m_distance[i])) {
                m_distance[i] = static_cast<float>(m_band);
            } else if (m_distance[i] <= 0.0F) {
                continue;  // the surface: no way through
            }
            seen[i] = 1;
            reached.push_back(static_cast<uint32_t>(i));
        }
    }
    if (!measureDeep(surface, nearest, progress)) {
        m_distance.clear();
        return;
    }
    nearest = {};

    // How much the distance changes from one grid point to the next, at most.
    double most = 0.0;
    for (int z = 0; z < m_nz; ++z) {
        for (int y = 0; y < m_ny; ++y) {
            for (int x = 0; x < m_nx; ++x) {
                const double here = at(x, y, z);
                if (x + 1 < m_nx) {
                    most = std::max(most, std::abs(at(x + 1, y, z) - here));
                }
                if (y + 1 < m_ny) {
                    most = std::max(most, std::abs(at(x, y + 1, z) - here));
                }
                if (z + 1 < m_nz) {
                    most = std::max(most, std::abs(at(x, y, z + 1) - here));
                }
            }
        }
    }
    m_steepest = most / m_cell;
    findRounds(surface);
    m_skin = Skin(surface);
    findCoarseCells(surface);
    if (progress) {
        progress->done = 1.0F;
    }
}

// Deeper inside the body than the band each point asks the triangle that is nearest to the nearest point of the band, and
// those of the points beside it. Without that all of the deep would be as far from the skin, and no way out of it known.
//
// The nearest point of the band is found row by row, first along x, then of those along y, then along z (Felzenszwalb and
// Huttenlocher, Distance Transforms of Sampled Functions, 2012), so the work is the same for each point however deep it is.
// Each point is worked out from what is not being changed, so the field is the same however many threads there are.
bool DistanceField::measureDeep(const BodySurface& surface,
                                std::span<const uint32_t> nearest,
                                Progress* progress) {
    const auto width = static_cast<std::size_t>(m_nx);
    const auto height = static_cast<std::size_t>(m_ny);
    const auto depth = static_cast<std::size_t>(m_nz);
    const auto layer = width * height;
    const auto calledOff = [&] { return progress && progress->stop; };
    const auto isDeep = [&](std::size_t i) { return nearest[i] == none && !(m_distance[i] > 0.0F); };
    const auto besideOf = [&](std::size_t i, const auto& look) {
        const std::size_t x = i % width;
        const std::size_t y = i / width % height;
        const std::size_t z = i / layer;
        if (x > 0) {
            look(i - 1);
        }
        if (x + 1 < width) {
            look(i + 1);
        }
        if (y > 0) {
            look(i - width);
        }
        if (y + 1 < height) {
            look(i + width);
        }
        if (z > 0) {
            look(i - layer);
        }
        if (z + 1 < depth) {
            look(i + layer);
        }
    };
    // Of each point of the grid the nearest one at the band's inner edge, as far as the rows gone through say.
    std::vector<uint32_t> edge(m_distance.size(), none);
    std::atomic<bool> isAnyDeep{false};
    spread(depth, [&](std::size_t z) {
        for (std::size_t i = z * layer; i < (z + 1) * layer; ++i) {
            if (m_distance[i] >= 0.0F || nearest[i] == none) {
                continue;
            }
            besideOf(i, [&](std::size_t n) {
                if (isDeep(n)) {
                    edge[i] = static_cast<uint32_t>(i);
                }
            });
            if (edge[i] != none) {
                isAnyDeep = true;
            }
        }
    });
    if (!isAnyDeep) {  // or a surface that is inside out, whose band says that its inside is outside
        std::ranges::replace_if(m_distance, [](float d) { return std::isnan(d); }, static_cast<float>(-m_band));
        return true;
    }
    const auto placeOf = [&](std::size_t i) {
        const std::size_t x = i % width;
        const std::size_t y = i / width % height;
        const std::size_t z = i / layer;
        return Vec3{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)};
    };
    struct Reigns {
        double from;    // along the row, from here on it is the nearest
        double at;      // where in the row it was found
        double beside;  // how far from the row it is, squared
        uint32_t edge;
    };
    const auto alongRow = [&](std::vector<Reigns>& reign, std::size_t first, std::size_t step, std::size_t count) {
        reign.clear();
        for (std::size_t n = 0; n < count; ++n) {
            const uint32_t of = edge[first + n * step];
            if (of == none) {
                continue;
            }
            const Vec3 apart = placeOf(of) - placeOf(first + n * step);
            const auto at = static_cast<double>(n);
            const double beside = dot(apart, apart);
            double from = -std::numeric_limits<double>::max();
            while (!reign.empty()) {
                const Reigns& last = reign.back();
                from = (beside + at * at - last.beside - last.at * last.at) / (2.0 * (at - last.at));
                if (from > last.from) {
                    break;
                }
                reign.pop_back();
                from = -std::numeric_limits<double>::max();
            }
            reign.push_back({from, at, beside, of});
        }
        if (reign.empty()) {
            return;
        }
        for (std::size_t n = 0, now = 0; n < count; ++n) {
            while (now + 1 < reign.size() && reign[now + 1].from <= static_cast<double>(n)) {
                ++now;
            }
            edge[first + n * step] = reign[now].edge;
        }
    };
    spread(depth, [&](std::size_t z) {
        if (calledOff()) {
            return;
        }
        std::vector<Reigns> reign;
        for (std::size_t y = 0; y < height; ++y) {
            alongRow(reign, z * layer + y * width, 1, width);
        }
        for (std::size_t x = 0; x < width; ++x) {
            alongRow(reign, z * layer + x, width, height);
        }
    });
    spread(height, [&](std::size_t y) {
        if (calledOff()) {
            return;
        }
        std::vector<Reigns> reign;
        for (std::size_t x = 0; x < width; ++x) {
            alongRow(reign, y * width + x, layer, depth);
        }
    });
    if (calledOff()) {
        return false;
    }
    // From here on `edge` holds triangles: the nearest one found so far.
    spread(depth, [&](std::size_t z) {
        for (std::size_t i = z * layer; i < (z + 1) * layer; ++i) {
            edge[i] = isDeep(i) ? nearest[edge[i]] : nearest[i];
        }
    });
    // Every other point asks those beside it, which are then not changed, and then the rest does. The few near the middle of
    // the body that find a nearer triangle so are asked again. In a body several times a person's size some are not done after
    // eight times, by a small part of a cell: too little to wait for.
    std::atomic<bool> isChanging = true;
    for (int half = 0; half < 8 && (half < 2 || isChanging); ++half) {
        isChanging = false;
        spread(depth, [&](std::size_t z) {
            if (calledOff()) {
                return;
            }
            for (std::size_t y = 0; y < height; ++y) {
                for (std::size_t x = (y + z + static_cast<std::size_t>(half)) % 2; x < width; x += 2) {
                    const std::size_t i = z * layer + y * width + x;
                    if (!isDeep(i)) {
                        continue;
                    }
                    const Vec3 at = m_origin + Vec3{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)} * m_cell;
                    const auto awayFrom = [&](uint32_t triangle) {
                        const std::array<uint32_t, 3>& t = surface.triangles[triangle];
                        return length(at - nearestOn(at, surface.points[t[0]], surface.points[t[1]], surface.points[t[2]]));
                    };
                    double away = awayFrom(edge[i]);
                    uint32_t last = none;
                    besideOf(i, [&](std::size_t n) {
                        if (edge[n] == none || edge[n] == edge[i] || edge[n] == last || m_distance[n] > 0.0F) {
                            return;
                        }
                        last = edge[n];
                        if (const double other = awayFrom(last); other < away) {
                            away = other, edge[i] = last, isChanging = true;
                        }
                    });
                    m_distance[i] = static_cast<float>(-away);
                }
            }
        });
    }
    return !calledOff();
}

// Between its points the grid's distances run straight, so that over a narrow round of the skin they say that cloth just
// under it is outside. Taken off the grid's distances there, m_rounds puts none of the skin's corners outside.
void DistanceField::findRounds(const BodySurface& surface) {
    // More than half a cell off is not a round but skin inside the body, or beside other skin.
    const double most = m_cell / 2.0;
    std::vector<float> outBy(m_distance.size(), 0.0F);  // of each point of the grid, the most that a corner asks for
    const auto look = [&](Vec3 point) {
        const double off = contact(point).distance;
        if (off <= 1e-4 || off > most) {
            return;
        }
        const Vec3 local = (point - m_origin) * (1.0 / m_cell);
        const int x = static_cast<int>(local.x);
        const int y = static_cast<int>(local.y);
        const int z = static_cast<int>(local.z);
        const double fx = local.x - x;
        const double fy = local.y - y;
        const double fz = local.z - z;
        std::array<double, 8> share{};
        double squares = 0.0;
        for (int k = 0; k < 8; ++k) {
            share[k] = ((k & 1) ? fx : 1.0 - fx) * ((k & 2) ? fy : 1.0 - fy) * ((k & 4) ? fz : 1.0 - fz), squares += share[k] * share[k];
        }
        for (int k = 0; k < 8; ++k) {
            float& by = outBy[indexOf(x + (k & 1), y + ((k >> 1) & 1), z + (k >> 2))];
            by = std::max(by, static_cast<float>(off * share[k] / squares));
        }
    };
    for (const Vec3& point : surface.points) {
        look(point);
    }
    // And between its corners, no further apart than half a cell: a large triangle may lie along the whole of a thin limb.
    for (const std::array<uint32_t, 3>& t : surface.triangles) {
        const Vec3 a = surface.points[t[0]];
        const Vec3 b = surface.points[t[1]];
        const Vec3 c = surface.points[t[2]];
        const double longest = std::max({length(b - a), length(c - b), length(a - c)});
        const int parts = static_cast<int>(std::ceil(longest / (m_cell / 2.0)));
        for (int i = 0; parts > 1 && i <= parts; ++i) {
            for (int j = 0; i + j <= parts; ++j) {
                if (i != parts && j != parts && i + j != 0) {
                    look(a + (b - a) * (static_cast<double>(i) / parts) + (c - a) * (static_cast<double>(j) / parts));
                }
            }
        }
    }
    m_isRound.assign(outBy.size() / 64 + 1, 0), m_roundsBefore.assign(m_isRound.size(), 0);
    for (std::size_t i = 0; i < outBy.size(); ++i) {
        if (i % 64 == 0) {
            m_roundsBefore[i / 64] = static_cast<uint32_t>(m_rounds.size());
        }
        if (outBy[i] > 0.0F) {
            m_isRound[i / 64] |= uint64_t{1} << (i % 64), m_rounds.push_back(outBy[i]);
        }
    }
}

// Every grid point within the band of a triangle gets its distance to the
// nearest one. The grid is cut into slabs along y, which threads take one at a
// time: each point is worked out by one thread, from the triangles in the
// order the surface has them, so the field is the same however many there are.
bool DistanceField::measure(const BodySurface& surface,
                            std::vector<uint32_t>& nearest,
                            Progress* progress) {
    // How squarely each grid point faces its nearest triangle so far: between
    // two triangles equally near (across their shared edge), the one faced
    // more squarely tells the side correctly.
    std::vector<float> facing(m_distance.size(), 0.0F);

    const int height =
        std::max(1, m_ny / static_cast<int>(threadsToUse() * 4));  // of a slab, in grid points; several per thread, as some take longer
    const int slabs = (m_ny + height - 1) / height;
    const auto index = [&](double v, double from, int most) {
        return std::clamp(static_cast<int>(std::floor((v - from) / m_cell)), 0, most - 1);
    };
    // Which triangles reach into each slab.
    std::vector<std::vector<uint32_t>> inSlab(static_cast<std::size_t>(slabs));
    std::size_t listed = 0;
    for (std::size_t n = 0; n < surface.triangles.size(); ++n) {
        const std::array<uint32_t, 3>& t = surface.triangles[n];
        const double a = surface.points[t[0]].y;
        const double b = surface.points[t[1]].y;
        const double c = surface.points[t[2]].y;
        const int y0 = index(std::min({a, b, c}) - m_band, m_origin.y, m_ny);
        const int y1 = std::min(index(std::max({a, b, c}) + m_band, m_origin.y, m_ny) + 1, m_ny - 1);
        for (int slab = y0 / height; slab <= y1 / height; ++slab, ++listed) {
            inSlab[static_cast<std::size_t>(slab)].push_back(static_cast<uint32_t>(n));
        }
    }

    std::atomic<std::size_t> finished{0};
    spread(static_cast<std::size_t>(slabs), [&](std::size_t slab) {
        const int first = static_cast<int>(slab) * height;
        const int last = std::min(first + height, m_ny) - 1;
        std::size_t counted = 0;
        // The last twentieth of the whole is what follows the triangles.
        const auto report = [&] {
            const float now = 0.95F * static_cast<float>(finished += counted) / static_cast<float>(listed);
            counted = 0;
            // Threads report side by side: only ever forwards.
            for (float was = progress->done; was < now && !progress->done.compare_exchange_weak(was, now);) {
            }
        };
        for (const uint32_t n : inSlab[slab]) {
            if (progress) {
                if (progress->stop) {
                    return;
                }
                if (++counted == 512) {
                    report();
                }
            }
            const std::array<uint32_t, 3>& t = surface.triangles[n];
            const Vec3 a = surface.points[t[0]];
            const Vec3 b = surface.points[t[1]];
            const Vec3 c = surface.points[t[2]];
            const Vec3 normal = normalized(cross(b - a, c - a));
            if (length(normal) < 0.5) {
                continue;  // a triangle with no area
            }
            // A ball round the triangle: no point of it is nearer to a grid
            // point than the ball is, which is quick to ask.
            const Vec3 middle = (a + b + c) * (1.0 / 3.0);
            const double radius = std::max({length(a - middle), length(b - middle), length(c - middle)});
            constexpr double slack = 1e-5;  // more than the stored distances' rounding and the tie's 1e-6
            const double farthest = m_band + radius + slack;
            const int x0 = index(std::min({a.x, b.x, c.x}) - m_band, m_origin.x, m_nx);
            const int x1 = index(std::max({a.x, b.x, c.x}) + m_band, m_origin.x, m_nx) + 1;
            const int y0 = index(std::min({a.y, b.y, c.y}) - m_band, m_origin.y, m_ny);
            const int y1 = index(std::max({a.y, b.y, c.y}) + m_band, m_origin.y, m_ny) + 1;
            const int z0 = index(std::min({a.z, b.z, c.z}) - m_band, m_origin.z, m_nz);
            const int z1 = index(std::max({a.z, b.z, c.z}) + m_band, m_origin.z, m_nz) + 1;
            for (int z = z0; z <= std::min(z1, m_nz - 1); ++z) {
                for (int y = std::max(y0, first); y <= std::min(y1, last); ++y) {
                    const double dy = m_origin.y + y * m_cell - middle.y;
                    const double dz = m_origin.z + z * m_cell - middle.z;
                    const double across = dy * dy + dz * dz;
                    const double room = farthest * farthest - across;
                    if (room < 0.0) {
                        continue;
                    }
                    // Only the stretch of the row that the band round the ball reaches.
                    const double half = std::sqrt(room);
                    const int from = std::max(x0, static_cast<int>(std::ceil((middle.x - half - m_origin.x) / m_cell)));
                    const int to = std::min({x1, m_nx - 1, static_cast<int>(std::floor((middle.x + half - m_origin.x) / m_cell))});
                    for (int x = from; x <= to; ++x) {
                        const std::size_t i = indexOf(x, y, z);
                        const bool unset = std::isnan(m_distance[i]);
                        const double sofar = std::abs(m_distance[i]);
                        // The ball is farther than the distance found already: nothing here can change it.
                        const double reach = (unset ? m_band : std::min(m_band, sofar)) + radius + slack;
                        const double dx = m_origin.x + x * m_cell - middle.x;
                        if (dx * dx + across > reach * reach) {
                            continue;
                        }
                        const Vec3 p = m_origin + Vec3{x * m_cell, y * m_cell, z * m_cell};
                        const Vec3 apart = p - nearestOn(p, a, b, c);
                        const double away = length(apart);
                        if (away > m_band) {
                            continue;
                        }
                        const double squarely = std::abs(dot(apart, normal));
                        const bool nearer = unset || away < sofar - 1e-6;
                        const bool asNear = !nearer && away < sofar + 1e-6;
                        if (nearer || (asNear && squarely > facing[i])) {
                            m_distance[i] = static_cast<float>(dot(apart, normal) >= 0.0 ? away : -away);
                            facing[i] = static_cast<float>(squarely);
                            nearest[i] = n;
                        }
                    }
                }
            }
        }
        if (progress) {
            report();
        }
    });
    return progress == nullptr || !progress->stop;
}

// A fingertip, an edge or a thin rod that lies between the grid's points is not where they say: the skin itself, which should be at
// no distance, comes out far from it. Those cells, and the cells beside them, ask the skin. O(area of the skin / cell²).
void DistanceField::findCoarseCells(const BodySurface& surface) {
    const double off = m_cell / 10.0;
    m_isCoarse.assign(m_distance.size() / 64 + 1, 0);
    for (const auto& [a, b, c] : surface.triangles) {
        const Vec3 from = surface.points[a];
        const Vec3 one = surface.points[b] - from;
        const Vec3 other = surface.points[c] - from;
        const int rows = 1 + static_cast<int>(2.0 * std::max({length(one), length(other), length(other - one)}) / m_cell);
        for (int i = 0; i <= rows; ++i) {
            for (int j = 0; i + j <= rows; ++j) {
                const Vec3 place = from + one * (static_cast<double>(i) / rows) + other * (static_cast<double>(j) / rows);
                const std::optional<std::size_t> cell = cellOf(place);
                if (!cell || std::abs(contact(place).distance) <= off) {
                    continue;
                }
                for (const int z : {-1, 0, 1}) {
                    for (const int y : {-1, 0, 1}) {
                        for (const int x : {-1, 0, 1}) {
                            const std::size_t beside = *cell + x + (static_cast<std::ptrdiff_t>(z) * m_ny + y) * m_nx;
                            m_isCoarse[beside / 64] |= uint64_t{1} << (beside % 64);
                        }
                    }
                }
            }
        }
    }
}

// Where two parts of the skin face each other across less than about a cell, an arm beside the side, the grid's points on
// either side of the gap lie under one of the two, and between them it says that all of the gap is inside. Such a cell gets
// the distances to each of the two by itself, at its corners: either skin is smooth there, and only the nearer one is not.
void DistanceField::measureGaps(const BodySurface& surface,
                                std::span<const uint32_t> nearest) {
    struct Found {
        Vec3 across{}, middle{};              // from the one skin to the other, and a place between them
        std::array<uint32_t, 2> triangles{};  // one of each
        Vec3 cell{};                          // the cell's middle
        double reach = 0.0;                   // from there: no place in the cell is further from the skin's nearest triangle
    };
    struct Place {
        std::size_t point = 0;          // of the grid, a corner of such a cell
        uint32_t gap = 0;               // the first of its cells
        std::array<double, 2> skins{};  // how far each of the two is
        bool many = false;              // more than two parts of the skin meet there
    };
    const auto placeOf = [&](std::size_t point) {
        const std::size_t x = point % m_nx;
        const std::size_t y = point / m_nx % m_ny;
        const std::size_t z = point / m_nx / m_ny;
        return m_origin + Vec3{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)} * m_cell;
    };
    const auto middleOf = [&](std::size_t cell) { return placeOf(cell) + Vec3{m_cell, m_cell, m_cell} * 0.5; };
    const auto cornersOf = [&](uint32_t n) {
        const std::array<uint32_t, 3>& t = surface.triangles[n];
        return std::array{surface.points[t[0]], surface.points[t[1]], surface.points[t[2]]};
    };
    const auto nearestIn = [&](Vec3 point, uint32_t n) {
        const auto [a, b, c] = cornersOf(n);
        return nearestOn(point, a, b, c);
    };
    std::vector<Found> found;
    std::vector<Place> places;
    for (int z = 0; z + 1 < m_nz; ++z) {
        for (int y = 0; y + 1 < m_ny; ++y) {
            for (int x = 0; x + 1 < m_nx; ++x) {
                std::array<Vec3, 8> corner{};
                std::array<Vec3, 8> out{};
                std::array<uint32_t, 8> triangle{};
                double furthest = 0.0;
                std::size_t known = 0;
                for (int k = 0; k < 8; ++k) {
                    const std::size_t i = indexOf(x + (k & 1), y + ((k >> 1) & 1), z + (k >> 2));
                    if (nearest[i] == none || std::abs(m_distance[i]) > std::numbers::sqrt3 * m_cell) {
                        break;  // no part of the skin runs through the cell
                    }
                    corner[k] = m_origin + Vec3{static_cast<double>(x + (k & 1)), static_cast<double>(y + ((k >> 1) & 1)),
                                                static_cast<double>(z + (k >> 2))} *
                                               m_cell;
                    triangle[k] = nearest[i];
                    const auto [a, b, c] = cornersOf(triangle[k]);
                    out[k] = normalized(cross(b - a, c - a));
                    furthest = std::max(furthest, static_cast<double>(std::abs(m_distance[i])));
                    ++known;
                }
                if (known < 8) {
                    continue;
                }
                // The ways out at two corners come towards each other: over a round of the skin they part. Of all such two,
                // those that do so most.
                double most = 0.0;
                Found one{.reach = furthest + std::numbers::sqrt3 * m_cell};
                for (int k = 1; k < 8; ++k) {
                    for (int j = 0; j < k; ++j) {
                        const double alike = dot(out[k], out[j]);
                        if (alike >= most || dot(out[k] - out[j], corner[k] - corner[j]) >= 0.0) {
                            continue;
                        }
                        const Vec3 from = nearestIn(corner[k], triangle[k]);
                        const Vec3 to = nearestIn(corner[j], triangle[j]);
                        if (dot(to - from, out[k] - out[j]) <= 0.0) {
                            continue;  // the two go through each other
                        }
                        most = alike;
                        one.across = normalized(out[k] - out[j]), one.middle = (from + to) * 0.5,
                        one.triangles = {triangle[k], triangle[j]};
                    }
                }
                if (most >= 0.0) {
                    continue;
                }
                one.cell = middleOf(indexOf(x, y, z));
                for (int k = 0; k < 8; ++k) {
                    places.push_back({indexOf(x + (k & 1), y + ((k >> 1) & 1), z + (k >> 2)), static_cast<uint32_t>(found.size())});
                }
                found.push_back(one);
            }
        }
    }
    if (found.empty()) {
        return;
    }
    // Each corner once, however many such cells meet there: the cells say the same on their shared sides.
    std::ranges::sort(places, {}, [](const Place& place) { return std::pair{place.point, place.gap}; });
    places.erase(std::ranges::unique(places, {}, &Place::point).begin(), places.end());

    struct Ball {
        Vec3 middle, normal;
        double radius = 0.0;
        uint32_t triangle = 0;
    };
    std::vector<Ball> balls(surface.triangles.size());  // round each triangle, from the lowest up
    double largest = 0.0;
    for (uint32_t n = 0; n < balls.size(); ++n) {
        const auto [a, b, c] = cornersOf(n);
        const Vec3 middle = (a + b + c) * (1.0 / 3.0);
        balls[n] = {.middle = middle,
                    .normal = normalized(cross(b - a, c - a)),
                    .radius = std::max({length(a - middle), length(b - middle), length(c - middle)}),
                    .triangle = n};
        largest = std::max(largest, balls[n].radius);
    }
    std::ranges::sort(
        balls, [](const Ball& a, const Ball& b) { return a.middle.y != b.middle.y ? a.middle.y < b.middle.y : a.triangle < b.triangle; });
    spread(places.size(), [&](std::size_t at) {
        const Found& gap = found[places[at].gap];
        const Vec3 p = placeOf(places[at].point);
        std::array<double, 2> sofar{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
        std::array<double, 2> facing{};
        const auto heightOf = [](const Ball& ball) { return ball.middle.y; };
        const auto first = std::ranges::lower_bound(balls, p.y - gap.reach - largest, {}, heightOf);
        const auto last = std::ranges::upper_bound(balls, p.y + gap.reach + largest, {}, heightOf);
        for (const Ball& ball : std::ranges::subrange(first, last)) {
            const Vec3 from = ball.middle - p;
            const double most = gap.reach + ball.radius;
            if (dot(from, from) > most * most || length(ball.normal) < 0.5) {
                continue;
            }
            // Each skin faces the gap. The far side of a finger beside it faces away from it, and is neither.
            const std::size_t side = dot(ball.normal, gap.across) >= 0.0 ? 0 : 1;
            const double near = sofar[side] + ball.radius + 1e-5;
            if (dot(from, from) > near * near) {
                continue;
            }
            const double beyond = dot(nearestIn(gap.middle, ball.triangle) - gap.middle, gap.across);
            if (ball.triangle != gap.triangles[side] && (side == 0 ? beyond > 0.0 : beyond < 0.0)) {
                continue;
            }
            const Vec3 apart = p - nearestIn(p, ball.triangle);
            const double away = length(apart);
            const double squarely = std::abs(dot(apart, ball.normal));
            if (away > sofar[side] + 1e-6 || (away > sofar[side] - 1e-6 && squarely <= facing[side])) {
                continue;
            }
            sofar[side] = away, facing[side] = squarely;
            places[at].skins[side] = dot(apart, ball.normal) >= 0.0 ? away : -away;
        }
        // On the far side of a finger beside the gap its near side is not what counts.
        for (double& skin : places[at].skins) {
            skin = std::max(skin, static_cast<double>(m_distance[places[at].point]));
        }
    });

    // The cells round these corners, the gap's own and those beside them. Where such a cell meets one that has only the
    // grid's distances its corners have those too, so that the distance runs on from the one to the other.
    m_isGap.assign(m_distance.size() / 64 + 1, 0);
    const auto row = static_cast<std::size_t>(m_nx);
    const std::size_t layer = row * m_ny;
    const auto cornerOf = [&](std::size_t cell, std::size_t k) { return cell + (k & 1) + ((k >> 1) & 1) * row + (k >> 2) * layer; };
    for (const Place& place : places) {
        for (std::size_t k = 0; k < 8; ++k) {
            const std::size_t cell = place.point - cornerOf(0, k);
            if ((m_isGap[cell / 64] >> (cell % 64) & 1U) != 0) {
                continue;
            }
            m_isGap[cell / 64] |= uint64_t{1} << (cell % 64);
            m_gapCells.push_back(cell);
        }
    }
    std::ranges::sort(m_gapCells);
    const auto placesOf = [&](std::size_t cell) {
        std::array<uint32_t, 8> of{};
        of.fill(none);
        for (std::size_t k = 0; k < 8; ++k) {
            const auto place = std::ranges::lower_bound(places, cornerOf(cell, k), {}, &Place::point);
            if (place != places.end() && place->point == cornerOf(cell, k) && !place->many) {
                of[k] = static_cast<uint32_t>(place - places.begin());
            }
        }
        return of;
    };
    // Which of the two skins is the first is another at each place. Where three parts of the skin meet, as at the crotch,
    // the places of a cell do not agree which is which: there the grid's distances stay.
    const auto swapped = [&](uint32_t one, uint32_t other) {
        return dot(found[places[one].gap].across, found[places[other].gap].across) < 0.0;
    };
    std::vector<uint32_t> many;
    for (const std::size_t cell : m_gapCells) {
        const std::array<uint32_t, 8> of = placesOf(cell);
        const auto disagree = [&] {
            for (const uint32_t a : of) {
                for (const uint32_t b : of) {
                    for (const uint32_t c : of) {
                        if (a != none && b != none && c != none && (swapped(a, b) != swapped(b, c)) != swapped(a, c)) {
                            return true;
                        }
                    }
                }
            }
            return false;
        };
        if (disagree()) {
            for (const uint32_t place : of) {
                if (place != none) {
                    many.push_back(place);
                }
            }
        }
    }
    for (const uint32_t place : many) {
        places[place].many = true;
    }
    m_inGaps.resize(m_gapCells.size());
    spread(m_gapCells.size(), [&](std::size_t at) {
        const std::array<uint32_t, 8> of = placesOf(m_gapCells[at]);
        const uint32_t first = std::ranges::min(of);  // none is more than any
        for (std::size_t k = 0; k < 8; ++k) {
            if (of[k] == none) {
                m_inGaps[at][0][k] = m_inGaps[at][1][k] = m_distance[cornerOf(m_gapCells[at], k)];
                continue;
            }
            const std::size_t other = swapped(first, of[k]) ? 1 : 0;
            for (std::size_t side = 0; side < 2; ++side) {
                m_inGaps[at][side][k] = static_cast<float>(places[of[k]].skins[side ^ other]);
            }
        }
    });
}

Contact DistanceField::contact(Vec3 point) const {
    return contactBy(point, [this](std::size_t i) { return static_cast<double>(m_distance[i]); });
}

Contact DistanceField::nearestSkin(Vec3 point) const {
    const std::optional<std::size_t> cell = cellOf(point);
    if (cell && (m_isCoarse[*cell / 64] >> (*cell % 64) & 1U) != 0) {
        if (const std::optional<Contact> skin = m_skin.nearest(point, 2.0 * m_cell)) {
            return *skin;
        }
    }
    return contact(point);
}

std::optional<std::size_t> DistanceField::cellOf(Vec3 point) const {
    const Vec3 local = (point - m_origin) * (1.0 / m_cell);
    // A point that is no number fails every comparison.
    const bool within = !m_distance.empty() && local.x >= 0.0 && local.y >= 0.0 && local.z >= 0.0 && local.x < m_nx - 1 &&
                        local.y < m_ny - 1 && local.z < m_nz - 1;
    return within ? std::optional(indexOf(static_cast<int>(local.x), static_cast<int>(local.y), static_cast<int>(local.z))) : std::nullopt;
}

Contact DistanceField::contactOnRounds(Vec3 point) const {
    return contactBy(point, [this](std::size_t i) {
        if (m_isRound.empty()) {
            return static_cast<double>(m_distance[i]);
        }
        const uint64_t bits = m_isRound[i / 64];
        const uint64_t bit = uint64_t{1} << (i % 64);
        return static_cast<double>(m_distance[i]) -
               ((bits & bit) != 0 ? m_rounds[m_roundsBefore[i / 64] + static_cast<std::size_t>(std::popcount(bits & (bit - 1)))] : 0.0F);
    });
}

template <class DistanceOf>
Contact DistanceField::contactBy(Vec3 point,
                                 const DistanceOf& distanceOf) const {
    Contact contact;
    if (m_distance.empty()) {
        return contact;
    }
    const Vec3 local = (point - m_origin) * (1.0 / m_cell);
    // Outside the grid is far away, and so is a point that is no number, which
    // fails every comparison.
    const bool within =
        local.x >= 0.0 && local.y >= 0.0 && local.z >= 0.0 && local.x < m_nx - 1 && local.y < m_ny - 1 && local.z < m_nz - 1;
    if (!within) {
        return contact;
    }
    const int x = static_cast<int>(local.x);
    const int y = static_cast<int>(local.y);
    const int z = static_cast<int>(local.z);
    const double fx = local.x - x;
    const double fy = local.y - y;
    const double fz = local.z - z;
    const std::size_t corner = indexOf(x, y, z);
    if (!m_isGap.empty() && (m_isGap[corner / 64] >> (corner % 64) & 1U) != 0) {
        const std::array<std::array<float, 8>, 2>& skins =
            m_inGaps[static_cast<std::size_t>(std::ranges::lower_bound(m_gapCells, corner) - m_gapCells.begin())];
        const auto from = [&](const std::array<float, 8>& skin) {
            return between([&](int k) { return static_cast<double>(skin[k]); }, fx, fy, fz);
        };
        const Contact one = from(skins[0]);
        const Contact other = from(skins[1]);
        return one.distance < other.distance ? one : other;
    }
    const auto row = static_cast<std::size_t>(m_nx);
    const std::size_t layer = row * m_ny;
    return between([&](int k) { return distanceOf(corner + (k & 1) + ((k >> 1) & 1) * row + (k >> 2) * layer); }, fx, fy, fz);
}

Body bodyFrom(const BodySurface& surface,
              Progress* progress) {
    Body body;
    body.field = std::make_shared<const DistanceField>(surface, progress);
    return body;
}

}  // namespace twintailor::sim
