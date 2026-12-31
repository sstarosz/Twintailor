#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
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

// The times in 0..1 at which a cubic that is `at` four even times (0, 1/3, 2/3, 1) is nothing.
std::vector<double> timesOfNothing(const std::array<double, 4>& at) {
    // Through the four values: a + b t + c t² + d t³.
    const double a = at[0];
    const double b = (-11.0 * at[0] + 18.0 * at[1] - 9.0 * at[2] + 2.0 * at[3]) / 2.0;
    const double c = (18.0 * at[0] - 45.0 * at[1] + 36.0 * at[2] - 9.0 * at[3]) / 2.0;
    const double d = (-9.0 * at[0] + 27.0 * at[1] - 27.0 * at[2] + 9.0 * at[3]) / 2.0;
    const auto valueAt = [&](double t) { return a + t * (b + t * (c + t * d)); };
    // Between the times at which it turns it goes one way, so a change of sign there is one time, found by halving.
    std::vector<double> ends{0.0};
    if (const double under = 4.0 * c * c - 12.0 * b * d; std::abs(d) > 0.0 && under > 0.0) {
        for (const double sign : {-1.0, 1.0}) {
            if (const double t = (-2.0 * c + sign * std::sqrt(under)) / (6.0 * d); t > 0.0 && t < 1.0) {
                ends.push_back(t);
            }
        }
    } else if (std::abs(d) == 0.0 && std::abs(c) > 0.0) {
        if (const double t = -b / (2.0 * c); t > 0.0 && t < 1.0) {
            ends.push_back(t);
        }
    }
    ends.push_back(1.0);
    std::ranges::sort(ends);
    std::vector<double> times;
    for (std::size_t i = 0; i + 1 < ends.size(); ++i) {
        double low = ends[i], high = ends[i + 1];
        const double atLow = valueAt(low);
        if (atLow == 0.0) {
            times.push_back(low);
            continue;
        }
        if (atLow * valueAt(high) > 0.0) {
            continue;
        }
        for (int halving = 0; halving < 80; ++halving) {
            const double middle = (low + high) / 2.0;
            (atLow * valueAt(middle) > 0.0 ? low : high) = middle;
        }
        times.push_back(high);
    }
    return times;
}

// How often a particle goes through a triangle and a side through a side, of all that share no particle. What only
// touches at an end or goes along in one plane the whole way is not counted. O(particles x triangles + sides²).
std::size_t crossingsOf(const Moved& moved) {
    const auto at = [&](uint32_t k, double t) { return moved.from[k] + (moved.to[k] - moved.from[k]) * t; };
    constexpr std::array<double, 4> even{0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0};
    constexpr double within = 1e-9;
    std::size_t crossings = 0;
    for (uint32_t p = 0; p < moved.from.size(); ++p) {
        for (const auto& [a, b, c] : moved.triangles) {
            if (p == a || p == b || p == c) {
                continue;
            }
            std::array<double, 4> flat{};
            for (std::size_t i = 0; i < 4; ++i) {
                flat[i] = dot(at(p, even[i]) - at(a, even[i]), cross(at(b, even[i]) - at(a, even[i]), at(c, even[i]) - at(a, even[i])));
            }
            for (const double t : timesOfNothing(flat)) {
                const Vec3 ab = at(b, t) - at(a, t), ac = at(c, t) - at(a, t), ap = at(p, t) - at(a, t);
                const Vec3 normal = cross(ab, ac);
                const double whole = dot(normal, normal);
                const double u = dot(cross(ap, ac), normal) / whole, v = dot(cross(ab, ap), normal) / whole;
                crossings += whole > 0.0 && u > within && v > within && u + v < 1.0 - within ? 1 : 0;
            }
        }
    }
    std::vector<std::array<uint32_t, 2>> sides;
    for (const auto& triangle : moved.triangles) {
        for (std::size_t i = 0; i < 3; ++i) {
            sides.push_back({std::min(triangle[i], triangle[(i + 1) % 3]), std::max(triangle[i], triangle[(i + 1) % 3])});
        }
    }
    std::ranges::sort(sides);
    sides.erase(std::ranges::unique(sides).begin(), sides.end());
    for (std::size_t i = 0; i < sides.size(); ++i) {
        for (std::size_t j = i + 1; j < sides.size(); ++j) {
            const auto [a, b] = sides[i];
            const auto [c, d] = sides[j];
            if (a == c || a == d || b == c || b == d) {
                continue;
            }
            std::array<double, 4> flat{};
            for (std::size_t k = 0; k < 4; ++k) {
                flat[k] = dot(at(c, even[k]) - at(a, even[k]), cross(at(b, even[k]) - at(a, even[k]), at(d, even[k]) - at(c, even[k])));
            }
            for (const double t : timesOfNothing(flat)) {
                // Where the two lines meet in their plane: a + s ab = c + r cd.
                const Vec3 ab = at(b, t) - at(a, t), cd = at(d, t) - at(c, t), ac = at(c, t) - at(a, t);
                const Vec3 normal = cross(ab, cd);
                const double whole = dot(normal, normal);
                const double s = dot(cross(ac, cd), normal) / whole, r = dot(cross(ac, ab), normal) / whole;
                crossings += whole > 0.0 && s > within && s < 1.0 - within && r > within && r < 1.0 - within ? 1 : 0;
            }
        }
    }
    return crossings;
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

}  // namespace

TEST_CASE("The check of the tests counts what goes through, and nothing else",
          "[protection]") {
    SECTION("a particle through a triangle, and past it, and not as far as it") {
        CHECK(crossingsOf(particleAndTriangle({1, 1, 1}, {1, -1, 1})) == 1);
        CHECK(crossingsOf(particleAndTriangle({1, 1, 1}, {1.5, -3, 0.5})) == 1);
        CHECK(crossingsOf(particleAndTriangle({3, 1, 3}, {3, -1, 3})) == 0);  // beside the long side
        CHECK(crossingsOf(particleAndTriangle({1, 1, 1}, {1, 0.01, 1})) == 0);
        CHECK(crossingsOf(particleAndTriangle({1, 1, 1}, {9, 1, 1})) == 0);  // along it
    }
    SECTION("a particle and a triangle that go the same way, and one that is overtaken") {
        Moved together = particleAndTriangle({1, 1, 1}, {1, 301, 1});
        for (std::size_t k = 0; k < 3; ++k) {
            together.to[k] = together.from[k] + Vec3{0, 300, 0};
        }
        CHECK(crossingsOf(together) == 0);
        together.to[3] = {1, 200, 1};
        CHECK(crossingsOf(together) == 1);
    }
    SECTION("a triangle that turns through a particle") {
        Moved turns = particleAndTriangle({1, 0.5, 1}, {1, 0.5, 1});
        turns.to[1] = {4, 3, 0};  // one corner lifts, the triangle sweeps up through the particle
        turns.to[2] = {0, 3, 4};
        CHECK(crossingsOf(turns) == 1);
    }
    SECTION("a side through a side, and past its end, and not as far as it") {
        CHECK(crossingsOf(sideAndSide({0, 1, 0}, {0, -1, 0})) == 1);
        CHECK(crossingsOf(sideAndSide({3, 1, 0}, {3, -1, 0})) == 0);
        CHECK(crossingsOf(sideAndSide({0, 1, 0}, {0, 0.01, 0})) == 0);
        CHECK(crossingsOf(sideAndSide({0, 1, 0}, {1, 1, 5})) == 0);
    }
}
