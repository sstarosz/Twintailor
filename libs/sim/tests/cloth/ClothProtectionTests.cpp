#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "twintailor/core/Math.h"

using namespace twintailor;

namespace {

// The check that the tests of protection trust: it has no code of the solver. Every particle goes straight from where it
// was to where it is, all in the same time.
struct Moved {
    std::vector<Vec3> from, to;
    std::vector<std::array<uint32_t, 3>> triangles;
};

// What the check found. A crossing is a particle that is on the other side of the cloth after it met it, or two sides
// that went through each other. The rest is not one: it is told apart so that a test can say what it expects.
struct Met {
    std::size_t crossings = 0;
    std::size_t touches = 0;      // met and stayed on its side, ended on the cloth, or passed exactly over an open edge
    std::size_t separations = 0;  // began on the cloth and left it
    std::size_t inOnePlane = 0;   // went along in the plane of the other the whole way, and into it
    auto operator<=>(const Met&) const = default;
};

// The times in 0..1 at which a cubic that is `at` four even times (0, 1/3, 2/3, 1) is nothing, each once, also where it
// only touches nothing. None if it is nothing all the way: `allTheWayOut` says so.
std::vector<double> timesOfNothing(const std::array<double, 4>& at,
                                   bool& allTheWayOut) {
    const double largest = std::max({std::abs(at[0]), std::abs(at[1]), std::abs(at[2]), std::abs(at[3])});
    allTheWayOut = largest == 0.0;
    if (allTheWayOut) {
        return {};
    }
    // Through the four values: a + b t + c t² + d t³.
    const double a = at[0];
    const double b = (-11.0 * at[0] + 18.0 * at[1] - 9.0 * at[2] + 2.0 * at[3]) / 2.0;
    const double c = (18.0 * at[0] - 45.0 * at[1] + 36.0 * at[2] - 9.0 * at[3]) / 2.0;
    const double d = (-9.0 * at[0] + 27.0 * at[1] - 27.0 * at[2] + 9.0 * at[3]) / 2.0;
    const double nothing = 1e-12 * largest;
    const auto valueAt = [&](double t) {
        const double value = a + t * (b + t * (c + t * d));
        return std::abs(value) <= nothing ? 0.0 : value;
    };
    // Between the times at which it turns it goes one way: there a change of sign is one time, found by halving.
    std::vector<double> ends{0.0};
    if (const double under = 4.0 * c * c - 12.0 * b * d; d != 0.0 && under >= 0.0) {
        for (const double sign : {-1.0, 1.0}) {
            if (const double t = (-2.0 * c + sign * std::sqrt(under)) / (6.0 * d); t > 0.0 && t < 1.0) {
                ends.push_back(t);
            }
        }
    } else if (d == 0.0 && c != 0.0) {
        if (const double t = -b / (2.0 * c); t > 0.0 && t < 1.0) {
            ends.push_back(t);
        }
    }
    ends.push_back(1.0);
    std::ranges::sort(ends);
    std::vector<double> times;
    const auto add = [&](double t) {
        if (times.empty() || t - times.back() > 1e-12) {
            times.push_back(t);
        }
    };
    for (std::size_t i = 0; i + 1 < ends.size(); ++i) {
        double low = ends[i], high = ends[i + 1];
        const double atLow = valueAt(low), atHigh = valueAt(high);
        if (atLow == 0.0) {
            add(low);
        }
        if (atLow * atHigh < 0.0) {
            for (int halving = 0; halving < 80; ++halving) {
                const double middle = (low + high) / 2.0;
                (atLow * valueAt(middle) > 0.0 ? low : high) = middle;
            }
            add(high);
        }
        if (atHigh == 0.0 && i + 2 == ends.size()) {
            add(1.0);
        }
    }
    return times;
}

// The place of a triangle that is nearest to `p`.
Vec3 nearestOn(Vec3 p,
               Vec3 a,
               Vec3 b,
               Vec3 c) {
    const Vec3 ab = b - a, ac = c - a, ap = p - a;
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) {
        return a;
    }
    const Vec3 bp = p - b;
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) {
        return b;
    }
    if (const double vc = d1 * d4 - d3 * d2; vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        return a + ab * (d1 / (d1 - d3));
    }
    const Vec3 cp = p - c;
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) {
        return c;
    }
    if (const double vb = d5 * d2 - d1 * d6; vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        return a + ac * (d2 / (d2 - d6));
    }
    if (const double va = d3 * d6 - d5 * d4; va <= 0.0 && d4 - d3 >= 0.0 && d5 - d6 >= 0.0) {
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    }
    const double va = d3 * d6 - d5 * d4, vb = d5 * d2 - d1 * d6, vc = d1 * d4 - d3 * d2;
    return a + ab * (vb / (va + vb + vc)) + ac * (vc / (va + vb + vc));
}

// What goes through what on the straight way of `moved`, of all particles, triangles and sides that share no particle.
// A particle that meets several triangles at once, at a side or a corner they share, has met the cloth once.
// O(particles x triangles + sides²).
Met whatMet(const Moved& moved) {
    const auto at = [&](uint32_t k, double t) { return moved.from[k] + (moved.to[k] - moved.from[k]) * t; };
    constexpr std::array<double, 4> even{0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0};
    constexpr double within = 1e-9;
    constexpr int looks = 64;  // at a way that stays in one plane
    using Side = std::array<uint32_t, 2>;
    const auto sideOf = [](uint32_t a, uint32_t b) { return Side{std::min(a, b), std::max(a, b)}; };
    // The triangles of each side, and the triangles turned so that neighbours face the same way.
    std::vector<std::pair<Side, uint32_t>> trianglesOfSides;
    for (uint32_t t = 0; t < moved.triangles.size(); ++t) {
        for (std::size_t i = 0; i < 3; ++i) {
            trianglesOfSides.push_back({sideOf(moved.triangles[t][i], moved.triangles[t][(i + 1) % 3]), t});
        }
    }
    std::ranges::sort(trianglesOfSides);
    const auto trianglesOf = [&](Side side) { return std::ranges::equal_range(trianglesOfSides, side, {}, &std::pair<Side, uint32_t>::first); };
    const auto goesAlong = [&](uint32_t t, Side side) {  // whether the triangle has the side from its lower particle to its higher
        for (std::size_t i = 0; i < 3; ++i) {
            if (moved.triangles[t][i] == side[0] && moved.triangles[t][(i + 1) % 3] == side[1]) {
                return true;
            }
        }
        return false;
    };
    std::vector<int> faces(moved.triangles.size(), 0);  // 1 as it is written, -1 the other way
    for (uint32_t first = 0; first < faces.size(); ++first) {
        if (faces[first] != 0) {
            continue;
        }
        faces[first] = 1;
        std::vector<uint32_t> toDo{first};
        while (!toDo.empty()) {
            const uint32_t t = toDo.back();
            toDo.pop_back();
            for (std::size_t i = 0; i < 3; ++i) {
                const Side side = sideOf(moved.triangles[t][i], moved.triangles[t][(i + 1) % 3]);
                for (const auto& [same, other] : trianglesOf(side)) {
                    if (faces[other] == 0) {
                        faces[other] = goesAlong(t, side) != goesAlong(other, side) ? faces[t] : -faces[t];
                        toDo.push_back(other);
                    }
                }
            }
        }
    }
    std::vector<std::uint8_t> onOpenEdge(moved.from.size(), 0);
    for (const auto& [side, t] : trianglesOfSides) {
        if (std::ranges::distance(trianglesOf(side)) == 1) {
            onOpenEdge[side[0]] = onOpenEdge[side[1]] = 1;
        }
    }
    Met met;
    struct Hit {
        double time = 0.0;
        uint32_t triangle = 0;
        bool onOpenEdge = false;
    };
    std::vector<Hit> hits;
    for (uint32_t p = 0; p < moved.from.size(); ++p) {
        hits.clear();
        for (uint32_t t = 0; t < moved.triangles.size(); ++t) {
            const auto [a, b, c] = moved.triangles[t];
            if (p == a || p == b || p == c) {
                continue;
            }
            // Where the particle is in the triangle's plane: on it if all three shares are 0 or more.
            const auto sharesAt = [&](double time) {
                const Vec3 ab = at(b, time) - at(a, time), ac = at(c, time) - at(a, time), ap = at(p, time) - at(a, time);
                const Vec3 normal = cross(ab, ac);
                const double whole = dot(normal, normal);
                const double u = dot(cross(ap, ac), normal) / whole, v = dot(cross(ab, ap), normal) / whole;
                return std::array<double, 3>{whole > 0.0 ? 1.0 - u - v : -1.0, u, v};
            };
            const auto onIt = [&](const std::array<double, 3>& shares) { return std::ranges::all_of(shares, [&](double share) { return share >= -within; }); };
            std::array<double, 4> flat{};
            for (std::size_t i = 0; i < 4; ++i) {
                flat[i] = dot(at(p, even[i]) - at(a, even[i]), cross(at(b, even[i]) - at(a, even[i]), at(c, even[i]) - at(a, even[i])));
            }
            bool allTheWay = false;
            const std::vector<double> times = timesOfNothing(flat, allTheWay);
            if (allTheWay) {
                bool into = false;
                for (int look = 0; look <= looks; ++look) {
                    into = into || onIt(sharesAt(static_cast<double>(look) / looks));
                }
                met.inOnePlane += into ? 1 : 0;
                continue;
            }
            for (const double time : times) {
                const std::array<double, 3> shares = sharesAt(time);
                if (!onIt(shares)) {
                    continue;
                }
                // On an open edge: on a side that no other triangle has, or at a corner that is on one.
                bool open = false;
                for (std::size_t i = 0; i < 3; ++i) {
                    const uint32_t from = moved.triangles[t][(i + 1) % 3], to = moved.triangles[t][(i + 2) % 3];
                    if (shares[i] <= within) {  // on the side across corner i
                        open = open || std::ranges::distance(trianglesOf(sideOf(from, to))) == 1;
                    }
                    if (shares[i] >= 1.0 - within) {
                        open = open || onOpenEdge[moved.triangles[t][i]] != 0;
                    }
                }
                hits.push_back({time, t, open});
            }
        }
        std::ranges::sort(hits, {}, &Hit::time);
        // On which side of the triangles it met at once the particle is at another time: by the nearest of them.
        const auto sideAt = [&](std::span<const Hit> together, double time) {
            double nearest = std::numeric_limits<double>::infinity(), side = 0.0;
            for (const Hit& hit : together) {
                const auto [a, b, c] = moved.triangles[hit.triangle];
                const Vec3 on = nearestOn(at(p, time), at(a, time), at(b, time), at(c, time));
                const Vec3 off = at(p, time) - on;
                const double over = dot(off, cross(at(b, time) - at(a, time), at(c, time) - at(a, time))) * faces[hit.triangle];
                if (const double far = dot(off, off); far < nearest - within || (far < nearest + within && std::abs(over) > std::abs(side))) {
                    nearest = std::min(nearest, far);
                    side = over;
                }
            }
            return side > 0.0 ? 1 : side < 0.0 ? -1 : 0;
        };
        for (std::size_t first = 0; first < hits.size();) {
            std::size_t last = first + 1;
            while (last < hits.size() && hits[last].time - hits[last - 1].time <= within) {
                ++last;
            }
            const std::span<const Hit> together(hits.data() + first, last - first);
            const double time = hits[first].time;
            const double before = (time + (first > 0 ? hits[first - 1].time : 0.0)) / 2.0;
            const double after = (hits[last - 1].time + (last < hits.size() ? hits[last].time : 1.0)) / 2.0;
            const int was = time <= within ? 0 : sideAt(together, before);
            const int is = hits[last - 1].time >= 1.0 - within ? 0 : sideAt(together, after);
            if (std::ranges::any_of(together, &Hit::onOpenEdge) || is == 0 || was == is) {
                ++met.touches;
            } else if (was == 0) {
                ++met.separations;
            } else {
                ++met.crossings;
            }
            first = last;
        }
    }
    // Two sides go through each other where they meet inside both. Where an end of one is on the other, a particle is
    // on a triangle, which is counted above.
    std::vector<Side> sides;
    for (const auto& [side, t] : trianglesOfSides) {
        if (sides.empty() || sides.back() != side) {
            sides.push_back(side);
        }
    }
    for (std::size_t i = 0; i < sides.size(); ++i) {
        for (std::size_t j = i + 1; j < sides.size(); ++j) {
            const auto [a, b] = sides[i];
            const auto [c, d] = sides[j];
            if (a == c || a == d || b == c || b == d) {
                continue;
            }
            // Where the two lines meet in their plane, as shares of each: a + s ab = c + r cd. Inside both or not.
            const auto insideBothAt = [&](double time) {
                const Vec3 ab = at(b, time) - at(a, time), cd = at(d, time) - at(c, time), ac = at(c, time) - at(a, time);
                const Vec3 normal = cross(ab, cd);
                const double whole = dot(normal, normal);
                const double s = dot(cross(ac, cd), normal) / whole, r = dot(cross(ac, ab), normal) / whole;
                return whole > within * dot(ab, ab) * dot(cd, cd) && s > within && s < 1.0 - within && r > within && r < 1.0 - within;
            };
            const auto flatAt = [&](double time) {
                return dot(at(c, time) - at(a, time), cross(at(b, time) - at(a, time), at(d, time) - at(c, time)));
            };
            const std::array<double, 4> flat{flatAt(even[0]), flatAt(even[1]), flatAt(even[2]), flatAt(even[3])};
            bool allTheWay = false;
            const std::vector<double> times = timesOfNothing(flat, allTheWay);
            if (allTheWay) {
                bool into = false;
                for (int look = 0; look <= looks; ++look) {
                    into = into || insideBothAt(static_cast<double>(look) / looks);
                }
                met.inOnePlane += into ? 1 : 0;
                continue;
            }
            for (std::size_t k = 0; k < times.size(); ++k) {
                if (!insideBothAt(times[k])) {
                    continue;
                }
                const double was = times[k] <= within ? 0.0 : flatAt((times[k] + (k > 0 ? times[k - 1] : 0.0)) / 2.0);
                const double is = times[k] >= 1.0 - within ? 0.0 : flatAt((times[k] + (k + 1 < times.size() ? times[k + 1] : 1.0)) / 2.0);
                if (is == 0.0 || was * is > 0.0) {
                    ++met.touches;
                } else if (was == 0.0) {
                    ++met.separations;
                } else {
                    ++met.crossings;
                }
            }
        }
    }
    return met;
}

// A triangle that lies flat at height 0, and one particle.
Moved particleAndTriangle(Vec3 from,
                          Vec3 to) {
    return {.from = {{0, 0, 0}, {4, 0, 0}, {0, 0, 4}, from}, .to = {{0, 0, 0}, {4, 0, 0}, {0, 0, 4}, to}, .triangles = {{0, 1, 2}}};
}

// A side along x at height 0 and one along z, each with a third particle far off to make a triangle.
Moved sideAndSide(Vec3 from,
                  Vec3 to) {
    const Vec3 far{0, -50, 0}, farToo{0, 80, 0};
    Moved moved{.from = {{-2, 0, 0}, {2, 0, 0}, far, from + Vec3{0, 0, -2}, from + Vec3{0, 0, 2}, from + farToo},
                .to = {{-2, 0, 0}, {2, 0, 0}, far, to + Vec3{0, 0, -2}, to + Vec3{0, 0, 2}, to + farToo},
                .triangles = {{0, 1, 2}, {3, 4, 5}}};
    return moved;
}

// A square of two triangles that lies flat at height 0, and one particle.
Moved particleAndSquare(Vec3 from,
                        Vec3 to) {
    return {.from = {{0, 0, 0}, {4, 0, 0}, {0, 0, 4}, {4, 0, 4}, from},
            .to = {{0, 0, 0}, {4, 0, 0}, {0, 0, 4}, {4, 0, 4}, to},
            .triangles = {{0, 1, 2}, {1, 3, 2}}};
}

// Two triangles with the side from (0, 0, 0) to (0, 0, 4) between them, their far corners `height` up: a roof for less
// than 0, a valley for more. And one particle.
Moved particleAndFold(double height,
                      Vec3 from,
                      Vec3 to) {
    return {.from = {{0, 0, 0}, {0, 0, 4}, {-3, height, 2}, {3, height, 2}, from},
            .to = {{0, 0, 0}, {0, 0, 4}, {-3, height, 2}, {3, height, 2}, to},
            .triangles = {{0, 1, 2}, {1, 0, 3}}};
}

}  // namespace

TEST_CASE("The check of the tests tells what goes through from what touches and what leaves",
          "[protection]") {
    const Met nothing{}, through{.crossings = 1}, touched{.touches = 1}, left{.separations = 1};
    SECTION("a particle through a triangle, and past it, and not as far as it") {
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {1, -1, 1})) == through);
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {1.5, -3, 0.5})) == through);
        CHECK(whatMet(particleAndTriangle({3, 1, 3}, {3, -1, 3})) == nothing);  // beside the long side
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {1, 0.01, 1})) == nothing);
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {9, 1, 1})) == nothing);  // along it
    }
    SECTION("a particle that begins on a triangle and leaves it, and one that ends on it") {
        CHECK(whatMet(particleAndTriangle({1, 0, 1}, {1, 1, 1})) == left);
        CHECK(whatMet(particleAndTriangle({1, 0, 1}, {1, -1, 1})) == left);
        CHECK(whatMet(particleAndTriangle({1, 1, 1}, {1, 0, 1})) == touched);
    }
    SECTION("a particle through the side that two triangles share is through once") {
        CHECK(whatMet(particleAndSquare({2, 1, 2}, {2, -1, 2})) == through);
        CHECK(whatMet(particleAndSquare({2.01, 1, 2}, {2.01, -1, 2})) == through);
        CHECK(whatMet(particleAndSquare({1, 1, 3}, {3, -1, 1})) == through);  // slanting, through the same side
    }
    SECTION("a particle through a corner that four triangles share is through once") {
        Moved fan{.from = {{0, 0, 0}, {2, 0, 0}, {0, 0, 2}, {-2, 0, 0}, {0, 0, -2}, {0, 1, 0}},
                  .to = {{0, 0, 0}, {2, 0, 0}, {0, 0, 2}, {-2, 0, 0}, {0, 0, -2}, {0, -1, 0}},
                  .triangles = {{0, 1, 2}, {0, 2, 3}, {0, 3, 4}, {0, 4, 1}}};
        CHECK(whatMet(fan) == through);
    }
    SECTION("a particle over the ridge of a roof touches it; down through the ridge it is through") {
        CHECK(whatMet(particleAndFold(-2, {-1, 0, 2}, {1, 0, 2})) == touched);
        CHECK(whatMet(particleAndFold(-2, {0, 1, 2}, {0, -1, 2})) == through);
        CHECK(whatMet(particleAndFold(2, {0, 1, 2}, {0, -1, 2})) == through);  // into the bottom of a valley and out below
    }
    SECTION("a particle exactly over an open edge or an open corner touches it") {
        CHECK(whatMet(particleAndTriangle({2, 1, 0}, {2, -1, 0})) == touched);
        CHECK(whatMet(particleAndTriangle({4, 1, 0}, {4, -1, 0})) == touched);
    }
    SECTION("a particle that goes along in the plane of a triangle and into it") {
        CHECK(whatMet(particleAndTriangle({-1, 0, 1}, {1, 0, 1})) == Met{.inOnePlane = 1});
        CHECK(whatMet(particleAndTriangle({-3, 0, 1}, {-1, 0, 1})) == nothing);
    }
    SECTION("a particle and a triangle that go the same way, and one that is overtaken") {
        Moved together = particleAndTriangle({1, 1, 1}, {1, 301, 1});
        for (std::size_t k = 0; k < 3; ++k) {
            together.to[k] = together.from[k] + Vec3{0, 300, 0};
        }
        CHECK(whatMet(together) == nothing);
        together.to[3] = {1, 200, 1};
        CHECK(whatMet(together) == through);
    }
    SECTION("a triangle that turns through a particle") {
        Moved turns = particleAndTriangle({1, 0.5, 1}, {1, 0.5, 1});
        turns.to[1] = {4, 3, 0};  // two corners lift, the triangle sweeps up through the particle
        turns.to[2] = {0, 3, 4};
        CHECK(whatMet(turns) == through);
    }
    SECTION("a triangle with no area meets nothing") {
        Moved line = particleAndTriangle({1, 1, 0}, {1, -1, 0});
        line.from[2] = line.to[2] = {2, 0, 0};
        CHECK(whatMet(line) == nothing);
    }
    SECTION("a side through a side, and past its end, and not as far as it") {
        CHECK(whatMet(sideAndSide({0, 1, 0}, {0, -1, 0})) == through);
        CHECK(whatMet(sideAndSide({3, 1, 0}, {3, -1, 0})) == nothing);
        CHECK(whatMet(sideAndSide({0, 1, 0}, {0, 0.01, 0})) == nothing);
        CHECK(whatMet(sideAndSide({0, 1, 0}, {1, 1, 5})) == nothing);
    }
    SECTION("the end of a side that comes down on a side goes on in the plane of the other triangle") {
        CHECK(whatMet(sideAndSide({2, 1, 0}, {2, -1, 0})) == Met{.inOnePlane = 1});
    }
    SECTION("two sides that lie the same way and meet all along are in one plane, and are not counted as through") {
        Moved alike = sideAndSide({0, 1, 0}, {0, -1, 0});
        for (std::vector<Vec3>* each : {&alike.from, &alike.to}) {
            const double height = (*each)[3].y;
            (*each)[3] = {-1, height, 0};
            (*each)[4] = {1, height, 0};
            (*each)[5] = {0, height + 80, 3};
        }
        CHECK(whatMet(alike) == Met{.inOnePlane = 2});
    }
    SECTION("a side that begins on a side and leaves it, and one that ends on it") {
        CHECK(whatMet(sideAndSide({0, 0, 0}, {0, 1, 0})) == left);
        CHECK(whatMet(sideAndSide({0, 1, 0}, {0, 0, 0})) == touched);
    }
}
