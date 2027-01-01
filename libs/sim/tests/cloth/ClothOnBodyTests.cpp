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

constexpr double weight = 981.0_cm_per_s2;

Collider colliderOf(const BodySurface& surface) { return {.geometry = sim::bodyFrom(surface).field}; }

BodySurface ball(Vec3 middle,
                 double radius) {
    return twintailor::tests::limb(middle, middle, radius, radius, 48);
}

// A box with its sides along the axes.
BodySurface box(Vec3 low,
                Vec3 high) {
    BodySurface surface;
    for (const double x : {low.x, high.x}) {
        for (const double y : {low.y, high.y}) {
            for (const double z : {low.z, high.z}) {
                surface.points.push_back({x, y, z});
            }
        }
    }
    surface.triangles = {{0, 1, 3}, {0, 3, 2}, {4, 6, 7}, {4, 7, 5}, {0, 4, 5}, {0, 5, 1},
                         {2, 3, 7}, {2, 7, 6}, {0, 2, 6}, {0, 6, 4}, {1, 5, 7}, {1, 7, 3}};
    return surface;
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

TEST_CASE("Three layers between two bodies, or between a body and the floor, lie still too",
          "[body]") {
    constexpr double radius = 4.0_cm;
    const auto arm = [](double height, double z) {
        return colliderOf(twintailor::tests::limb({-10, height, z}, {30, height, z}, radius, radius, 48));
    };
    for (const double room : {0.8_cm, 0.5_cm}) {
        for (const bool overTheFloor : {false, true}) {
            CAPTURE(room, overTheFloor);
            std::vector<Sheet> sheets;
            for (const double off : {-0.1_cm, 0.0_cm, 0.1_cm}) {
                sheets.push_back(overTheFloor ? Sheet{.height = room / 2.0 + off}
                                              : Sheet{.height = 90.0_cm, .moved = {0.0, off}, .lies = Lies::Upright});
            }
            Sheets three(sheets, Laid::Exactly);
            three.environment.ground.enabled = overTheFloor;
            if (overTheFloor) {
                three.environment.colliders = {arm(room + radius, 10.0_cm)};
            } else {
                three.environment.colliders = {arm(100.0_cm, radius + room / 2.0), arm(100.0_cm, -radius - room / 2.0)};
            }
            three.begin();
            for (std::size_t sheet = 0; sheet < 3 && !overTheFloor; ++sheet) {
                pinTheTop(three, sheet);
            }
            const Diagnostics last = three.step(40);
            CHECK(last.partsWithPressureUnsettled == 0);
            CHECK(last.largestMove < 0.005_cm);
            CHECK(crossings(three) == 0);
            for (std::size_t sheet = 0; sheet < 3; ++sheet) {
                CHECK(nearestToSkin(three, sheet) > 0.0);
                CHECK((!overTheFloor || std::ranges::min(three.at(sheet), {}, &Vec3::y).y > 0.0));
            }
        }
    }
}

TEST_CASE("Cloth slides down the body and the floor as the friction of both lets it",
          "[body][friction]") {
    constexpr double ofFabric = 0.35, seconds = 0.5;
    for (const double ofSurface : {0.1, 0.5}) {
        const double friction = std::sqrt(ofFabric * ofSurface);
        for (const double degrees : {10.0, 15.0, 21.0, 30.0}) {
            for (const bool onFloor : {false, true}) {
                CAPTURE(ofSurface, degrees, onFloor);
                const double slope = degrees * std::numbers::pi / 180.0;
                Sheets one({{.height = 0.3_cm, .friction = ofFabric}});
                one.environment.gravity = {weight * std::sin(slope), -weight * std::cos(slope), 0};
                one.environment.air.density = 0.0;
                one.environment.ground.enabled = onFloor;
                one.environment.ground.friction = ofSurface;
                if (!onFloor) {
                    one.environment.colliders = {colliderOf(box({-20, -12, -20}, {120, 0, 40}))};
                    one.environment.colliders[0].friction = ofSurface;
                }
                one.begin();
                const double began = one.at(0)[0].x;
                one.step(30);
                const double right = std::max(0.0, weight * (std::sin(slope) - friction * std::cos(slope))) * seconds * seconds / 2.0;
                CHECK(std::abs(one.at(0)[0].x - began - right) < 0.15_cm);
            }
        }
    }
}

TEST_CASE("Cloth that flies past the body is not held back, and fast cloth that flies at it is stopped",
          "[body]") {
    for (const double speed : {1000.0_cm_per_s, 2000.0_cm_per_s}) {
        CAPTURE(speed);
        const auto thrownAt = [&](double x, int steps) {
            Sheets one({{.height = 40.0_cm, .velocity = {0, -speed, 0}, .side = 10.0_cm, .moved = {x, 0.0}}});
            one.environment.ground.enabled = false;
            one.environment.gravity = {};
            one.environment.air.density = 0.0;
            one.environment.colliders = {colliderOf(ball({0, 0, 5}, 8.0_cm))};
            one.begin();
            one.step(steps);
            return one;
        };
        constexpr int steps = 4;
        CHECK(std::abs(thrownAt(12.5_cm, steps).heightOf(0) - (40.0 - speed * steps / 60.0)) < 0.05);
        CHECK(nearestToSkin(thrownAt(-5.0_cm, steps), 0) > 0.0);
    }
}

TEST_CASE("A body that the cloth does not come near changes nothing of it",
          "[body]") {
    const auto falls = [](const std::vector<Collider>& colliders) {
        Sheets one({{.height = 50.0_cm}});
        one.environment.ground.enabled = false;
        one.environment.colliders = colliders;
        one.begin();
        one.step(20);
        return one.at(0);
    };
    CHECK(falls({}) == falls({colliderOf(ball({60, 50, 10}, 10.0_cm))}));
}
