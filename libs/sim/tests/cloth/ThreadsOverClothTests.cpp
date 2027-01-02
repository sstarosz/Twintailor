#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "Expect.h"
#include "twintailor/cloth/NearCloth.h"
#include "twintailor/cloth/ThreadsOverCloth.h"
#include "twintailor/core/Units.h"

using namespace twintailor;
using namespace twintailor::cloth;

namespace {

constexpr double thickness = 0.1_cm;

struct Cloth {
    std::vector<Vec3> positions;
    std::vector<std::array<uint32_t, 3>> triangles;
    std::vector<std::array<Vec2, 3>> inPattern;

    ClothSurface surface() const {
        return {.positions = positions,
                .triangles = triangles,
                .pieceOfTriangle = {},
                .thicknessOfPiece = {&thickness, 1},
                .cornersOfTriangleInPattern = inPattern};
    }
};

// Cloth that is bent along lines across it only: `profile` is how it runs in x and y, and it is the same at every z. It has
// a particle at each place of the profile for each of z = -2, -1, 0, 1 and 2 cm.
Cloth bentAlong(const std::vector<Vec2>& profile) {
    constexpr uint32_t rows = 5;
    Cloth cloth;
    const auto columns = static_cast<uint32_t>(profile.size());
    std::vector<Vec2> pattern;
    for (uint32_t row = 0; row < rows; ++row) {
        double along = 0.0;
        for (uint32_t i = 0; i < columns; ++i) {
            along += i > 0 ? length(profile[i] - profile[i - 1]) : 0.0;
            pattern.push_back({along, row * 1_cm});
            cloth.positions.push_back({profile[i].x, profile[i].y, row * 1_cm - 2_cm});
        }
    }
    const auto add = [&](uint32_t a, uint32_t b, uint32_t c) {
        cloth.triangles.push_back({a, b, c});
        cloth.inPattern.push_back({pattern[a], pattern[b], pattern[c]});
    };
    for (uint32_t row = 0; row + 1 < rows; ++row) {
        for (uint32_t i = 0; i + 1 < columns; ++i) {
            const uint32_t at = row * columns + i;
            add(at, at + 1, at + columns + 1);
            add(at, at + columns + 1, at + columns);
        }
    }
    return cloth;
}

// A thread from x = -4 to 4 cm, between two pieces of a cloth of its own that lie outside it, and another cloth.
struct ThreadAndCloth {
    Cloth sewn, other;
    NearCloth near;
    ThreadsOverCloth threads;

    ThreadAndCloth(double height,
                   Cloth under,
                   double z = 0.0_cm)
        : other(std::move(under)) {
        sewn.positions = {{-4, height, z}, {-5, height, z - 1}, {-5, height, z + 1},
                          {4, height, z},  {5, height, z - 1},  {5, height, z + 1}};
        sewn.triangles = {{0, 1, 2}, {3, 5, 4}};
        for (const auto& [a, b, c] : sewn.triangles) {
            const auto flat = [&](uint32_t corner) { return Vec2{sewn.positions[corner].x, sewn.positions[corner].z}; };
            sewn.inPattern.push_back({flat(a), flat(b), flat(c)});
        }
        const std::array<ClothSurface, 2> surfaces{sewn.surface(), other.surface()};
        near.find(surfaces, 0.5_cm);
        threads.find(surfaces, near, std::array{ThreadEnds{.surface = 0, .from = 0, .to = 3, .thickness = thickness}});
    }
    std::span<const ThreadCrest> crests() const {
        return threads.bent().empty() ? std::span<const ThreadCrest>{} : std::span(threads.bent()[0].crest).first(threads.bent()[0].crests);
    }
    Vec3 at(const ThreadCrest& crest) const {
        return other.positions[crest.particles[0]] * (1.0 - crest.shareOfSecond) +
               other.positions[crest.particles[1]] * crest.shareOfSecond;
    }
};

bool isNear(double a,
            double b) {
    return std::abs(a - b) < 1e-9;
}

}  // namespace

TEST_CASE("a thread over a fold lies on its crest, above it by the thickness that the two cloths need") {
    const ThreadAndCloth over(1_cm, bentAlong({{-3, 0}, {-1, 0}, {0, 4}, {1, 0}, {3, 0}}));
    REQUIRE(over.crests().size() == 1);
    const Vec3 crest = over.at(over.crests()[0]);
    CHECK((isNear(crest.x, 0_cm) && isNear(crest.y, 4_cm) && isNear(crest.z, 0_cm)));
    CHECK(isNear(over.crests()[0].thickness, thickness));
    EXPECT((over.threads.bent()[0].outward.y > 0.999), "the thread lies on the upper side");
}

TEST_CASE("a thread bends where it goes over a fold, also between two particles of it") {
    for (const double z : {0.3_cm, -0.45_cm}) {
        CAPTURE(z);
        const ThreadAndCloth over(1_cm, bentAlong({{-3, 0}, {-1, 0}, {0, 4}, {1, 0}, {3, 0}}), z);
        REQUIRE(over.crests().size() == 1);
        const Vec3 crest = over.at(over.crests()[0]);
        CHECK((isNear(crest.x, 0_cm) && isNear(crest.y, 4_cm) && isNear(crest.z, z)));
    }
}

TEST_CASE("a thread lies over a fold until it goes past its crest by the thickness") {
    for (const double height : {3.9999_cm, 4.05_cm}) {
        CAPTURE(height);
        CHECK(ThreadAndCloth(height, bentAlong({{-3, 0}, {-1, 0}, {0, 4}, {1, 0}, {3, 0}}), 0.3_cm).crests().size() == 1);
    }
    CHECK(ThreadAndCloth(4.15_cm, bentAlong({{-3, 0}, {-1, 0}, {0, 4}, {1, 0}, {3, 0}}), 0.3_cm).crests().empty());
}

TEST_CASE("a thread over several folds lies on the highest and on those that stand over its way there, and on no other") {
    // Crests 3, 1 and 2.8 cm over the thread: from the first to the last it goes straight, and the one between is under it.
    const ThreadAndCloth over(1_cm, bentAlong({{-3, 0}, {-2, 4}, {-1, 0}, {0, 2}, {1, 0}, {2, 3.8}, {3, 0}}));
    REQUIRE(over.crests().size() == 2);
    CHECK(isNear(over.at(over.crests()[0]).x, -2_cm));
    CHECK(isNear(over.at(over.crests()[1]).x, 2_cm));
}

TEST_CASE("a thread lies on the side of the cloth that its ends are on, also where most of that cloth is beneath it") {
    // Two low folds with a deep hollow between them.
    const ThreadAndCloth over(1_cm, bentAlong({{-3, 0}, {-1, 0}, {-0.5, 1.5}, {0, -4}, {0.5, 1.5}, {1, 0}, {3, 0}}));
    REQUIRE(over.crests().size() == 2);
    CHECK(over.threads.bent()[0].outward.y > 0.999);
}

TEST_CASE("of cloth that bends a thread in more places than it can have, the places that bend it most stay") {
    // Its roof goes up steeply, is nearly flat in seven places, and goes down steeply.
    const ThreadAndCloth over(
        1_cm,
        bentAlong(
            {{-3, 0}, {-2, 4}, {-1.5, 4.05}, {-1, 4.08}, {-0.5, 4.1}, {0, 4.11}, {0.5, 4.1}, {1, 4.08}, {1.5, 4.05}, {2, 4}, {3, 0}}));
    REQUIRE(over.crests().size() == ThreadOverCloth::mostCrests);
    CHECK(isNear(over.at(over.crests().front()).x, -2_cm));
    CHECK(isNear(over.at(over.crests().back()).x, 2_cm));
}

TEST_CASE("a thread is straight that goes past cloth, or only once through it") {
    const std::vector<Vec2> wall{{0, 0}, {0, 2}, {0, 4}};
    const std::vector<Vec2> fold{{-3, 0}, {-1, 0}, {0, 4}, {1, 0}, {3, 0}};
    for (const auto& [height, cloth, z] : {std::tuple{1_cm, wall, 0.3_cm},  // through the inside of a triangle
                                           std::tuple{1_cm, wall, 0.0_cm},  // through a side, which two triangles have
                                           std::tuple{2_cm, wall, 0.0_cm},  // through a corner
                                           std::tuple{5_cm, fold, 0.0_cm}, std::tuple{1_cm, fold, 3_cm}}) {
        CAPTURE(height, z);
        CHECK(ThreadAndCloth(height, bentAlong(cloth), z).threads.bent().empty());
    }
}
