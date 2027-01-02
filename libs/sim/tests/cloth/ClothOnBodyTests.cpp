#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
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

struct SharpBody {
    const char* what;
    BodySurface surface;
    std::function<double(Vec3)> distance;  // cm, from it, and under 0 inside
};

// A box as long as the cloth, its highest face at 50 cm, with this much cloth to both sides of it.
SharpBody boxUnder(const char* what,
                   Vec3 middleOfTop,
                   double wide) {
    const Vec3 half{wide / 2.0, 10.0_cm, 20.0_cm};
    const Vec3 middle = middleOfTop - Vec3{0, half.y, 0};
    return {what, box(middle - half, middle + half), [=](Vec3 at) {
                const Vec3 over{std::abs(at.x - middle.x) - half.x, std::abs(at.y - middle.y) - half.y, std::abs(at.z - middle.z) - half.z};
                return length(Vec3{std::max(over.x, 0.0), std::max(over.y, 0.0), std::max(over.z, 0.0)}) +
                       std::min(0.0, std::max({over.x, over.y, over.z}));
            }};
}

// A lying rod, turned so that it lies along no row of particles.
SharpBody rodUnder(const char* what,
                   Vec3 top,
                   double radius) {
    const Vec3 along{19.86_cm, 0.0_cm, 2.39_cm};
    const Vec3 from = top - Vec3{0, radius, 0} - along;
    const Vec3 whole = along * 2.0;
    return {what, twintailor::tests::limb(from, from + whole, radius, radius, 24), [=](Vec3 at) {
                const double share = std::clamp(dot(at - from, whole) / dot(whole, whole), 0.0, 1.0);
                return length(at - from - whole * share) - radius;
            }};
}

SharpBody coneUnder(const char* what,
                    Vec3 tip,
                    double radius) {
    constexpr double high = 12.0_cm;
    constexpr uint32_t around = 24;
    SharpBody cone{.what = what, .surface = {}, .distance = [=](Vec3 at) {
                       const double down = tip.y - at.y;
                       const double out = std::hypot(at.x - tip.x, at.z - tip.z);
                       const double slope = std::hypot(radius, high);
                       const double past = (out * radius + down * high) / slope;
                       return past < 0.0 ? std::hypot(out, down) : std::max((out * high - down * radius) / slope, down - high);
                   }};
    cone.surface.points = {tip, tip - Vec3{0, high, 0}};
    for (uint32_t i = 0; i < around; ++i) {
        const double turned = 2.0 * std::numbers::pi * i / around;
        cone.surface.points.push_back(tip + Vec3{radius * std::cos(turned), -high, radius * std::sin(turned)});
        const uint32_t one = 2 + i;
        const uint32_t next = 2 + (i + 1) % around;
        cone.surface.triangles.push_back({0, next, one});
        cone.surface.triangles.push_back({1, one, next});
    }
    return cone;
}

// cm, of the place anywhere on a sheet's triangles that is nearest to the body; under 0 inside.
double nearestPlace(const Sheets& sheets,
                    std::size_t sheet,
                    const SharpBody& body) {
    constexpr int apart = 10;
    double nearest = std::numeric_limits<double>::infinity();
    const std::vector<Vec3> at = sheets.at(sheet);
    for (const auto& [a, b, c] : sheets.restShape.panels[sheet].mesh->triangles) {
        for (int i = 0; i <= apart; ++i) {
            for (int j = 0; i + j <= apart; ++j) {
                nearest = std::min(nearest, body.distance((at[a] * i + at[b] * j + at[c] * (apart - i - j)) * (1.0 / apart)));
            }
        }
    }
    return nearest;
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

TEST_CASE("No edge, rod or tip of the body shows through the cloth on it, whatever its particle distance",
          "[body][sharp]") {
    const Vec3 top{12.13_cm, 50.0_cm, 12.07_cm};  // over no particle
    const std::vector<SharpBody> bodies{boxUnder("a box", top, 10.0_cm),         boxUnder("an upright plate", top, 0.4_cm),
                                        rodUnder("a rod", top, 0.5_cm),          rodUnder("a wire", top, 0.2_cm),
                                        coneUnder("a narrow cone", top, 2.0_cm), coneUnder("a wide cone", top, 5.0_cm)};
    for (const double particleDistance : {2.0_cm, 1.0_cm}) {
        for (const SharpBody& body : bodies) {
            CAPTURE(particleDistance, body.what);
            Sheets one({{.height = 50.8_cm, .side = 24.0_cm, .particleDistance = particleDistance}});
            one.environment.ground.enabled = false;
            one.environment.colliders = {colliderOf(body.surface)};
            one.begin();
            // It lands, its corners fall, and it hangs.
            for (int i = 0; i < 60; ++i) {
                one.step(1);
                const double nearest = nearestPlace(one, 0, body);
                CAPTURE(i);
                CHECK(nearest > (i > 30 ? 0.0_cm : -0.06_cm));
            }
            CHECK(one.heightOf(0) > 38.0_cm);
        }
    }
}

TEST_CASE("Cloth lies still on a sharp edge",
          "[body][sharp]") {
    Sheets one({{.height = 50.8_cm, .side = 24.0_cm}});
    const SharpBody body = boxUnder("a box", {12.13_cm, 50.0_cm, 12.07_cm}, 10.0_cm);
    one.environment.ground.enabled = false;
    one.environment.colliders = {colliderOf(body.surface)};
    one.begin();
    one.step(240);
    const std::vector<Vec3> before = one.at(0);
    one.step(60);
    const std::vector<Vec3> after = one.at(0);
    double farthest = 0.0;
    for (std::size_t k = 0; k < before.size(); ++k) {
        farthest = std::max(farthest, length(after[k] - before[k]));
    }
    CHECK(farthest < 0.05_cm);
    CHECK(nearestPlace(one, 0, body) > 0.0_cm);
}

TEST_CASE("Three layers on an edge or a rod stay outside it and do not go through each other",
          "[body][sharp]") {
    const Vec3 top{12.13_cm, 50.0_cm, 12.07_cm};
    for (const SharpBody& body : {boxUnder("a box", top, 10.0_cm), rodUnder("a rod", top, 0.5_cm)}) {
        CAPTURE(body.what);
        Sheets three({{.height = 50.8_cm, .side = 24.0_cm}, {.height = 51.2_cm, .side = 24.0_cm}, {.height = 51.6_cm, .side = 24.0_cm}});
        three.environment.ground.enabled = false;
        three.environment.colliders = {colliderOf(body.surface)};
        three.begin();
        three.step(90);
        for (std::size_t sheet = 0; sheet < 3; ++sheet) {
            CHECK(nearestPlace(three, sheet, body) > 0.0_cm);
        }
        CHECK(crossings(three) == 0);
    }
}

TEST_CASE("A rod that rises carries the cloth and does not come through it",
          "[body][sharp]") {
    const auto rodAt = [](double height) { return rodUnder("a rod", {12.13_cm, height, 12.07_cm}, 0.5_cm); };
    Sheets one({{.height = 50.8_cm, .side = 24.0_cm}});
    one.environment.ground.enabled = false;
    one.environment.colliders = {colliderOf(rodAt(50.0_cm).surface)};
    one.begin();
    one.step(60);
    constexpr double speed = 10.0_cm_per_s;
    for (int i = 1; i <= 60; ++i) {
        const SharpBody body = rodAt(50.0_cm + speed * i / 60.0);
        one.environment.colliders = {colliderOf(body.surface)};
        one.world.apply({std::make_shared<const ClothRestShape>(one.restShape), one.environment});
        one.step(1);
        CAPTURE(i);
        CHECK(nearestPlace(one, 0, body) > 0.0_cm);
    }
}

namespace {

// A sheet on the flat top of a wide box that goes its way: poseAt(seconds) has where the box stands.
struct Carried {
    Sheets sheet;
    int steps = 0;

    explicit Carried(double particleDistance = 2.0_cm)
        : sheet({{.height = 0.3_cm, .moved = {-10.0, -10.0}, .particleDistance = particleDistance}}) {
        sheet.environment.air.density = 0.0;
        sheet.environment.ground.enabled = false;
        sheet.environment.colliders = {colliderOf(box({-60, -12, -60}, {60, 0, 60}))};
        sheet.begin();
        sheet.step(10);
    }
    template <class PoseAt>
    void step(int times,
              const PoseAt& poseAt) {
        for (int i = 0; i < times; ++i) {
            ++steps;
            sheet.environment.colliders[0].pose = poseAt(steps / 60.0);
            sheet.world.apply({sheet.world.scene().restShape, sheet.environment});
            sheet.step(1);
        }
    }
    // Each particle as the box has it.
    std::vector<Vec3> onTheBox() const {
        std::vector<Vec3> at = sheet.at(0);
        for (Vec3& each : at) {
            each = sheet.environment.colliders[0].pose.back()(each);
        }
        return at;
    }
};

double farthestBetween(const std::vector<Vec3>& some,
                       const std::vector<Vec3>& others) {
    double farthest = 0.0;
    for (std::size_t k = 0; k < some.size(); ++k) {
        farthest = std::max(farthest, length(some[k] - others[k]));
    }
    return farthest;
}

}  // namespace

TEST_CASE("Cloth rides on a body that gains speed more slowly than friction can give it",
          "[body][friction]") {
    constexpr double most = Fabric{}.friction * weight;  // cm/s², what friction gives
    for (const double particleDistance : {1.0_cm, 2.0_cm}) {
        for (const double part : {0.3, 0.8}) {
            CAPTURE(particleDistance, part);
            constexpr double often = 2.0 * std::numbers::pi;  // once a second, to and fro
            const double way = part * most / (often * often);
            Carried carried(particleDistance);
            const std::vector<Vec3> lay = carried.onTheBox();
            carried.step(60, [&](double seconds) { return Pose{.origin = {way * (1.0 - std::cos(often * seconds)), 0, 0}}; });
            CHECK(farthestBetween(carried.onTheBox(), lay) < 0.02_cm);
        }
    }
}

TEST_CASE("Cloth stays behind on a body that gains speed faster than friction can give it",
          "[body][friction]") {
    constexpr double most = Fabric{}.friction * weight;
    for (const double times : {1.5, 3.0}) {
        CAPTURE(times);
        Carried carried;
        const double began = carried.sheet.at(0)[0].x;
        constexpr int steps = 15;
        carried.step(steps, [&](double seconds) { return Pose{.origin = {times * most * seconds * seconds / 2.0, 0, 0}}; });
        const double seconds = steps / 60.0;
        const double right = most * seconds * seconds / 2.0;
        CAPTURE(right, carried.sheet.at(0)[0].x - began);
        CHECK(std::abs(carried.sheet.at(0)[0].x - began - right) < 0.05 * right);
        CHECK(std::abs(carried.sheet.velocityOf(0).x - most * seconds) < 0.05 * most * seconds);
    }
}

TEST_CASE("Cloth turns with a body that turns, as long as friction holds it on its round",
          "[body][friction]") {
    // At 4 radians a second the corners need 16 x 14.1 = 226 cm/s² towards the middle; friction gives 343.
    Carried carried;
    const std::vector<Vec3> lay = carried.onTheBox();
    constexpr double gains = 4.0, longest = 1.0_s;  // rad/s², until 4 rad/s
    carried.step(120, [&](double seconds) {
        const double angle = seconds < longest ? gains * seconds * seconds / 2.0 : gains * longest * (seconds - longest / 2.0);
        return Pose{.turn = Turn::about({0, 1, 0}, angle), .origin = {}};
    });
    CHECK(farthestBetween(carried.onTheBox(), lay) < 0.02_cm);
}

TEST_CASE("A body that stops moving leaves the cloth on it at rest",
          "[body][friction]") {
    // It rises 15 cm in 0.6 s and slows by less than the weight, so the cloth never leaves it.
    Carried carried;
    const std::vector<Vec3> lay = carried.onTheBox();
    constexpr double rises = 0.6_s, lifted = 15.0_cm;
    carried.step(66, [&](double seconds) {
        const double share = std::min(1.0, seconds / rises);
        return Pose{.origin = {0, lifted * (1.0 - std::cos(std::numbers::pi * share)) / 2.0, 0}};
    });
    CHECK(farthestBetween(carried.onTheBox(), lay) < 0.01_cm);
    CHECK(carried.sheet.step(1).largestMove < 0.0001_cm);
}

TEST_CASE("No edge, rod or tip of a body that goes its way shows through the cloth on it, and the cloth goes with it",
          "[body][sharp][friction]") {
    const Vec3 top{12.13_cm, 50.0_cm, 12.07_cm};
    // Slowly enough for friction, which gives 343 cm/s²: to the side, up, and round.
    const auto smooth = [](double share) { return (1.0 - std::cos(std::numbers::pi * std::min(1.0, share))) / 2.0; };
    const std::vector<std::pair<const char*, std::function<Pose(double)>>> ways{
        {"to the side", [&](double share) { return Pose{.origin = {20.0_cm * smooth(share), 0, 0}}; }},
        {"up", [&](double share) { return Pose{.origin = {0, 20.0_cm * smooth(share), 0}}; }},
        {"round", [&](double share) {
             const Turn turn = Turn::about({0, 1, 0}, smooth(share));
             return Pose{.turn = turn, .origin = top - turn(top)};
         }}};
    for (const SharpBody& body :
         {boxUnder("a box", top, 10.0_cm), boxUnder("an upright plate", top, 0.4_cm), rodUnder("a rod", top, 0.5_cm)}) {
        for (const auto& [way, poseAt] : ways) {
            CAPTURE(body.what, way);
            Sheets one({{.height = 50.8_cm, .side = 24.0_cm}});
            one.environment.air.density = 0.0;
            one.environment.ground.enabled = false;
            one.environment.colliders = {colliderOf(body.surface)};
            one.begin();
            one.step(90);
            const auto asTheBodyHasIt = [&] {
                std::vector<Vec3> at = one.at(0);
                for (Vec3& each : at) {
                    each = one.environment.colliders[0].pose.back()(each);
                }
                return at;
            };
            const std::vector<Vec3> lay = asTheBodyHasIt();
            SharpBody gone = body;
            gone.distance = [&](Vec3 at) { return body.distance(one.environment.colliders[0].pose.back()(at)); };
            double lowest = std::numeric_limits<double>::infinity();
            for (int i = 1; i <= 90; ++i) {
                one.environment.colliders[0].pose = poseAt(i / 60.0);
                one.world.apply({one.world.scene().restShape, one.environment});
                one.step(1);
                lowest = std::min(lowest, nearestPlace(one, 0, gone));
            }
            CHECK(lowest > 0.0_cm);
            // What lies on the body, and does not hang and swing.
            const std::vector<Vec3> now = asTheBodyHasIt();
            double farthest = 0.0;
            for (std::size_t k = 0; k < lay.size(); ++k) {
                farthest = std::max(farthest, lay[k].y > top.y ? length(now[k] - lay[k]) : 0.0);
            }
            CHECK(farthest < 0.5_cm);
        }
    }
}
