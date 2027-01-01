#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

#include "Helpers.h"
#include "Limb.h"
#include "Sheets.h"
#include "twintailor/cloth/SimulationWorld.h"
#include "twintailor/sim/Body.h"

using namespace twintailor;
using namespace twintailor::cloth;
using namespace twintailor::cloth::tests;

namespace {

Collider colliderOf(const BodySurface& surface) { return {.geometry = sim::bodyFrom(surface).field}; }

BodySurface ball(Vec3 middle,
                 double radius) {
    return twintailor::tests::limb(middle, middle, radius, radius, 48);
}

// Two arms along x, side by side, with so much room between them, its middle at z = 0.
BodySurface twoArms(double height,
                    double room) {
    constexpr double radius = 4.0_cm;
    BodySurface both;
    for (const double z : {radius + room / 2.0, -radius - room / 2.0}) {
        const BodySurface arm = twintailor::tests::limb({-10, height, z}, {30, height, z}, radius, radius, 48);
        const auto first = static_cast<uint32_t>(both.points.size());
        both.points.insert(both.points.end(), arm.points.begin(), arm.points.end());
        for (const auto& [a, b, c] : arm.triangles) {
            both.triangles.push_back({a + first, b + first, c + first});
        }
    }
    return both;
}

// How often a side of a triangle goes through another triangle.
std::size_t crossings(const Sheets& sheets) {
    ClothMesh mesh;
    std::vector<std::vector<Vec3>> positions;
    for (std::size_t i = 0; i < sheets.restShape.panels.size(); ++i) {
        mesh.panels.push_back(*sheets.restShape.panels[i].mesh);
        positions.push_back(sheets.at(i));
    }
    return sim::testing::crossings(mesh, positions);
}

// cm, of the particle that is nearest to the skin; under 0 inside.
double nearestToSkin(const Sheets& sheets,
                     std::size_t sheet) {
    double nearest = std::numeric_limits<double>::infinity();
    for (const Vec3 at : sheets.at(sheet)) {
        nearest = std::min(nearest, sheets.environment.colliders[0].geometry->contact(at).distance);
    }
    return nearest;
}

void pinTheTop(Sheets& sheets,
               std::size_t sheet) {
    const std::vector<Vec3> at = sheets.at(sheet);
    const double top = std::ranges::max(at, {}, &Vec3::y).y;
    for (uint32_t k = 0; k < at.size(); ++k) {
        if (at[k].y > top - 0.01) {
            sheets.world.pin({sheets.restShape.panels[sheet].id, k});
        }
    }
}

}  // namespace

TEST_CASE("Layers that start in the body come out of it, none through another and none thrown",
          "[body]") {
    for (const double deep : {1.0_cm, 4.0_cm}) {
        CAPTURE(deep);
        Sheets two({{.height = 10.0_cm - deep}, {.height = 10.15_cm - deep}});
        two.environment.ground.enabled = false;
        two.environment.colliders = {colliderOf(ball({10.3, 0, 10.2}, 10.0_cm))};
        two.begin();
        double fastest = 0.0;
        for (int i = 0; i < 24; ++i) {
            two.step(5);
            fastest = std::max(fastest, two.world.step({}).largestMove);
            REQUIRE(crossings(two) == 0);
        }
        CHECK(nearestToSkin(two, 0) > 0.0);
        CHECK(nearestToSkin(two, 1) > nearestToSkin(two, 0));
        CHECK(fastest < 3.0_cm);
        CHECK(two.step(1).broughtOut == 0);
    }
}

TEST_CASE("Three layers between two parts of the body lie still, however little room they have",
          "[body]") {
    for (const double room : {0.8_cm, 0.5_cm, 0.3_cm}) {
        CAPTURE(room);
        std::vector<Sheet> sheets;
        for (const double z : {-0.1_cm, 0.0_cm, 0.1_cm}) {
            sheets.push_back({.height = 90.0_cm, .moved = {0.0, z}, .lies = Lies::Upright});
        }
        Sheets three(sheets, Laid::Exactly);
        three.environment.ground.enabled = false;
        three.environment.colliders = {colliderOf(twoArms(100.0_cm, room))};
        three.begin();
        for (std::size_t sheet = 0; sheet < 3; ++sheet) {
            pinTheTop(three, sheet);
        }
        const Diagnostics last = three.step(40);
        CHECK(last.partsWithPressureUnsettled == 0);
        CHECK(last.largestMove < 0.005_cm);
        CHECK(crossings(three) == 0);
        for (std::size_t sheet = 0; sheet < 3; ++sheet) {
            CHECK(nearestToSkin(three, sheet) > 0.0);
        }
    }
}
