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
