#include "twintailor/sim/Skin.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <utility>

#include "Limb.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Units.h"
#include "twintailor/sim/Body.h"

using namespace twintailor;
using namespace twintailor::sim;

namespace {

// A roof of two slopes of 45 degrees, its ridge along z at 1 cm, closed below.
BodySurface roof() {
    return {.points = {{0, 1, 0}, {0, 1, 4}, {-1, 0, 0}, {-1, 0, 4}, {1, 0, 0}, {1, 0, 4}},
            .triangles = {{0, 2, 1}, {1, 2, 3}, {0, 1, 4}, {1, 5, 4}, {0, 4, 2}, {1, 3, 5}, {2, 4, 3}, {3, 4, 5}}};
}

// How many of its sides are bent outwards, square to this normal, and can carry cloth that lies with it.
int sidesThatCarry(const Skin& skin,
                   Vec3 normal) {
    int count = 0;
    skin.eachNear({{-10, -10, -10}, {10, 10, 10}}, {{0, 1, 0}, -10.0_cm, 10.0_cm}, [&](const Skin::Triangle& triangle) {
        for (std::size_t side = 0; side < 3; ++side) {
            const Vec3 along = skin.at(triangle.corners[(side + 1) % 3]) - skin.at(triangle.corners[side]);
            const bool isEdge = triangle.across[side] != Skin::Triangle::notBentOut && std::abs(dot(along, normal)) < 1e-9;
            count += isEdge && skin.carriesOnSide(triangle, side, normal) ? 1 : 0;
        }
    });
    return count;
}

}  // namespace

TEST_CASE("The ridge of a roof carries what lies between its slopes, and nothing steeper",
          "[skin]") {
    const Skin skin(roof());
    CHECK(sidesThatCarry(skin, {0, 1, 0}) == 1);
    CHECK(sidesThatCarry(skin, normalized({0.9, 1, 0})) == 1);
    CHECK(sidesThatCarry(skin, normalized({1.1, 1, 0})) == 1);  // now the edge at its foot
    CHECK(sidesThatCarry(skin, normalized({0, 1, 0.5})) == 0);  // only the corner at its end does
    CHECK(skin.carriesOnCorner(1, normalized({0, 1, 0.5})));
    CHECK_FALSE(skin.carriesOnCorner(1, normalized({0, 1, -0.5})));
    CHECK_FALSE(skin.carriesOnCorner(1, {0, -1, 0}));
}

TEST_CASE("The cut across a flat face is no edge, and neither is a valley or the rim of an open skin",
          "[skin]") {
    BodySurface valley = roof();
    for (std::array<uint32_t, 3>& triangle : valley.triangles) {
        std::swap(triangle[1], triangle[2]);
    }
    const auto edgesOf = [](const BodySurface& surface) {
        int edges = 0;
        Skin(surface).eachNear({{-10, -10, -10}, {10, 10, 10}}, {{0, 1, 0}, -10.0_cm, 10.0_cm}, [&](const Skin::Triangle& triangle) {
            edges += static_cast<int>(std::ranges::count_if(triangle.across, [](uint32_t k) { return k != Skin::Triangle::notBentOut; }));
        });
        return edges;
    };
    CHECK(edgesOf(roof()) == 9);  // of its 12 sides 3 are cuts across a face
    CHECK(edgesOf(valley) == 0);
    CHECK(edgesOf({.points = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, .triangles = {{0, 2, 1}}}) == 0);
}

TEST_CASE("The distance to a wire thinner than the grid is right on all of its sides",
          "[skin]") {
    constexpr double radius = 0.2_cm;
    const Vec3 from{-5, 0.3, 0.4};
    const Vec3 to{5, 0.7, -0.2};
    const DistanceField wire(twintailor::tests::limb(from, to, radius, radius, 48));
    const Vec3 middle = (from + to) * 0.5;
    for (int i = 0; i < 24; ++i) {
        const double turned = 2.0 * std::numbers::pi * i / 24.0;
        for (const double away : {0.1_cm, 0.25_cm, 0.5_cm, 1.0_cm}) {
            CAPTURE(i, away);
            const Vec3 along = normalized(to - from);
            const Vec3 up = normalized(cross(along, {0, 0, 1}));
            const Vec3 out = up * std::cos(turned) + cross(along, up) * std::sin(turned);
            const Contact skin = wire.nearestSkin(middle + out * away);
            CHECK(std::abs(skin.distance - (away - radius)) < 0.002);  // 48 flat sides round it
            CHECK(dot(skin.outward, out) > 0.99);
        }
    }
}

TEST_CASE("On a smooth body the exact distance and the grid's are one",
          "[skin]") {
    const DistanceField ball(twintailor::tests::limb({0, 0, 0}, {0, 0, 0}, 10.0_cm, 10.0_cm, 48));
    for (const double away : {9.0_cm, 10.0_cm, 10.5_cm, 12.0_cm, 40.0_cm}) {
        const Vec3 place = normalized({1, 2, 3}) * away;
        CHECK(std::abs(ball.nearestSkin(place).distance - ball.contact(place).distance) < 0.1);
    }
}

TEST_CASE("Nothing is near a body that is not there",
          "[skin]") {
    const Skin none{BodySurface{}};
    CHECK_FALSE(none.nearest({0, 0, 0}, 1000.0_cm));
    CHECK_FALSE(Skin(roof()).nearest({0, 10, 0}, 5.0_cm));
}
