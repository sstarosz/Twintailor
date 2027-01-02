#include "twintailor/cloth/NearSkin.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

#include "Limb.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/sim/Body.h"

using namespace twintailor;
using namespace twintailor::cloth;

namespace {

constexpr double seenFrom = 0.1_cm;
constexpr std::array<std::uint8_t, 1> allSides{0b111};

// One triangle, 4 cm large, flat at a height over the origin.
struct OneTriangle {
    std::vector<Vec3> positions;
    std::vector<Vec3> moves = std::vector<Vec3>(3);
    std::vector<std::array<uint32_t, 3>> triangles{{0, 1, 2}};

    explicit OneTriangle(double height,
                         double aside = 0.0_cm)
        : positions{{aside - 2, height, -1}, {aside + 0.1, height, 2}, {aside + 2, height, -1.2}} {}
    std::vector<OverSkin> over(const sim::DistanceField& body) const {
        NearSkin near;
        const std::span<const OverSkin> found = near.find({positions, triangles, {}, {}, {}, moves}, allSides, body, seenFrom);
        return {found.begin(), found.end()};
    }
};

// A pyramid of four sides with its tip at the origin.
BodySurface pyramid() {
    return {.points = {{0, 0, 0}, {-3, -6, -3}, {3, -6, -3}, {3, -6, 3}, {-3, -6, 3}},
            .triangles = {{0, 2, 1}, {0, 3, 2}, {0, 4, 3}, {0, 1, 4}, {1, 2, 3}, {1, 3, 4}}};
}

// A roof of two slopes, its ridge along z through the origin.
BodySurface roof() {
    return {.points = {{0, 0, -9}, {0, 0, 9}, {-5, -5, -9}, {-5, -5, 9}, {5, -5, -9}, {5, -5, 9}},
            .triangles = {{0, 2, 1}, {1, 2, 3}, {0, 1, 4}, {1, 5, 4}, {0, 4, 2}, {1, 3, 5}, {2, 4, 3}, {3, 4, 5}}};
}

}  // namespace

TEST_CASE("A triangle over a tip is found with its height over it, also where the tip is through",
          "[near-skin]") {
    const sim::DistanceField body(pyramid());
    for (const double height : {0.05_cm, 0.0_cm, -0.3_cm}) {
        CAPTURE(height);
        const std::vector<OverSkin> found = OneTriangle(height).over(body);
        int tips = 0;
        for (const OverSkin& over : found) {
            if (over.kind == OverSkin::Kind::TriangleOverCorner) {
                ++tips;
                CHECK(std::abs(over.height - height) < 1e-9);
                CHECK(over.outward.y > 1.0 - 1e-9);
                CHECK(std::abs(over.shares[0] + over.shares[1] + over.shares[2] - 1.0) < 1e-9);
            }
        }
        CHECK(tips == 1);
    }
}

TEST_CASE("The two sides of a triangle that cross a ridge are found",
          "[near-skin]") {
    const std::vector<OverSkin> found = OneTriangle(0.05_cm).over(sim::DistanceField(roof()));
    REQUIRE(found.size() == 2);
    for (const OverSkin& over : found) {
        CHECK(over.kind == OverSkin::Kind::SideOverEdge);
        CHECK(std::abs(over.height - 0.05) < 1e-9);
        CHECK(std::abs(over.onSkin.x) < 1e-9);
    }
}

TEST_CASE("Cloth that is too high, beside the tip, or on its way from it is not over it, and cloth that comes to it is",
          "[near-skin]") {
    const sim::DistanceField body(pyramid());
    CHECK(OneTriangle(0.5_cm).over(body).empty());
    CHECK(OneTriangle(0.05_cm, 5.0_cm).over(body).empty());
    OneTriangle moving(0.5_cm);
    moving.moves.assign(3, {0, 1, 0});
    CHECK(moving.over(body).empty());
    moving.moves.assign(3, {0, -1, 0});
    CHECK_FALSE(moving.over(body).empty());
    moving.moves.assign(3, {20, -1, 0});  // passes beside it
    CHECK(moving.over(body).empty());
}

TEST_CASE("Of a box only the edge that is under the cloth counts, however large it is",
          "[near-skin]") {
    BodySurface box;
    for (const double x : {0.0, 10.0}) {
        for (const double y : {-20.0, 0.0}) {
            for (const double z : {-15.0, 15.0}) {
                box.points.push_back({x, y, z});
            }
        }
    }
    box.triangles = {{0, 1, 3}, {0, 3, 2}, {4, 6, 7}, {4, 7, 5}, {0, 4, 5}, {0, 5, 1},
                     {2, 3, 7}, {2, 7, 6}, {0, 2, 6}, {0, 6, 4}, {1, 5, 7}, {1, 7, 3}};
    const std::vector<OverSkin> found = OneTriangle(0.05_cm).over(sim::DistanceField(box));
    REQUIRE(found.size() == 2);
    for (const OverSkin& over : found) {
        CHECK(std::abs(over.height - 0.05) < 1e-9);
        CHECK(over.outward.y > 1.0 - 1e-9);
    }
}
