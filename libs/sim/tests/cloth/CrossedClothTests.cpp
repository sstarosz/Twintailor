#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

#include "Sheets.h"
#include "twintailor/cloth/SimulationWorld.h"

using namespace twintailor;
using namespace twintailor::cloth;
using namespace twintailor::cloth::tests;

namespace {

// Sheets of 20 cm, each laid out by a function of the place in it, from its middle.
using Laying = std::function<Vec3(Vec2)>;
Sheets laidOut(const std::vector<Laying>& sheets,
               const std::vector<Sheet>& as) {
    Sheets made(as);
    for (std::size_t i = 0; i < sheets.size(); ++i) {
        const std::vector<Vec2>& points = made.restShape.panels[i].mesh->points;
        const Vec2 low = {std::ranges::min(points, {}, &Vec2::x).x, std::ranges::min(points, {}, &Vec2::y).y};
        for (std::size_t k = 0; k < points.size(); ++k) {
            made.start.panels[i].positions[k] = sheets[i](points[k] - low - Vec2{as[i].side / 2.0, as[i].side / 2.0});
        }
    }
    return made;
}

void pinWhere(Sheets& sheetsInOut,
              std::size_t sheet,
              const std::function<bool(Vec3)>& holds) {
    const std::vector<Vec3> at = sheetsInOut.at(sheet);
    for (uint32_t k = 0; k < at.size(); ++k) {
        if (holds(at[k])) {
            sheetsInOut.world.pin({.panel = sheetsInOut.restShape.panels[sheet].id, .particle = k});
        }
    }
}

// How many sides of triangles go through a triangle, told by trying each with each, with no code of the solver.
int crossings(const Sheets& sheets) {
    struct Triangle {
        std::size_t sheet = 0;
        std::array<uint32_t, 3> corners{};
        std::array<Vec3, 3> at;
    };
    std::vector<Triangle> all;
    for (std::size_t i = 0; i < sheets.restShape.panels.size(); ++i) {
        const std::vector<Vec3> at = sheets.at(i);
        for (const std::array<uint32_t, 3>& t : sheets.restShape.panels[i].mesh->triangles) {
            all.push_back({i, t, {at[t[0]], at[t[1]], at[t[2]]}});
        }
    }
    int found = 0;
    for (const Triangle& one : all) {
        for (const Triangle& other : all) {
            const auto isOfOther = [&](uint32_t corner) {
                return one.sheet == other.sheet && std::ranges::contains(other.corners, corner);
            };
            if (std::ranges::any_of(one.corners, isOfOther)) {
                continue;
            }
            const auto& [a, b, c] = other.at;
            const Vec3 facing = cross(b - a, c - a);
            for (std::size_t k = 0; k < 3; ++k) {
                const Vec3 p = one.at[k], q = one.at[(k + 1) % 3];
                const double over = dot(facing, p - a), under = dot(facing, q - a);
                if (over * under >= 0.0) {
                    continue;
                }
                const Vec3 place = p + (q - p) * (over / (over - under));
                found += dot(cross(b - a, place - a), facing) > 0.0 && dot(cross(c - b, place - b), facing) > 0.0 &&
                                 dot(cross(a - c, place - c), facing) > 0.0
                             ? 1
                             : 0;
            }
        }
    }
    return found;
}

// Two upright sheets that stand through each other as an X, 70 degrees between them, and nothing round them.
Sheets standingThroughEachOther() {
    const auto upright = [](double across, double aside, double up) {
        return [=](Vec2 at) { return Vec3{at.x * 0.82 + aside, 100.0 + at.y + up, at.x * across}; };
    };
    Sheets two = laidOut({upright(0.57, 0.0, 0.0), upright(-0.57, 0.3, 0.4)}, {{}, {}});
    two.environment.ground.enabled = false;
    two.environment.air.density = 0.0;
    return two;
}

// Two sheets hang from their upper edges, the second 8 mm in front; its lowest 7 cm lean back through the first.
Sheets hungThroughEachOther() {
    const auto behind = [](Vec2 at) { return Vec3{at.x, 100.0 + at.y, 0.0}; };
    const auto inFront = [](Vec2 at) {
        const double past = std::max(0.0, -3.0 - at.y);
        return Vec3{at.x + 0.37, 100.23 + at.y + past * (1.0 - std::cos(0.7)), 0.8 - past * std::sin(0.7)};
    };
    Sheets two = laidOut({behind, inFront}, {{}, {}});
    two.environment.ground.enabled = false;
    two.begin();
    pinWhere(two, 0, [](Vec3 at) { return at.y > 109.99; });
    pinWhere(two, 1, [](Vec3 at) { return at.y > 110.22; });
    return two;
}

// Two sheets hang beside each other; of the second, what is under `until` is behind the first and the rest before it.
Sheets throughUnder(double until,
                    double inFront,
                    double behind) {
    const auto first = [](Vec2 at) { return Vec3{at.x, 100.0 + at.y, 0.0}; };
    const auto second = [=](Vec2 at) { return Vec3{at.x + 0.3, 100.0 + at.y, 100.0 + at.y < until ? -behind : inFront}; };
    Sheets two = laidOut({first, second}, {{}, {}});
    two.environment.ground.enabled = false;
    return two;
}

}  // namespace

TEST_CASE("Two free sheets that begin through each other come apart, and do not move each other away",
          "[crossed]") {
    Sheets two = standingThroughEachOther();
    two.environment.gravity = {};
    two.begin();
    const Vec3 before = (two.at(0)[0] + two.at(1)[0]) * 0.5;
    REQUIRE(crossings(two) > 20);
    const Diagnostics last = two.step(60);
    CAPTURE(last.crossingLines, last.placesToPass, before);
    CHECK(crossings(two) == 0);
    CHECK(last.crossingLines == 0);
    // Nothing pushes on the two from outside: cm² of cloth times cm/s, of 800 cm².
    CHECK(length(two.momentum()) < 800.0 * 0.01);
}

TEST_CASE("Two sheets that begin through each other fall as their weight draws them while they come apart",
          "[crossed]") {
    Sheets two = standingThroughEachOther();
    two.begin();
    two.step(30);
    CHECK(crossings(two) == 0);
    const double speed = -981.0 * 0.5;
    CAPTURE(two.momentum().y / 800.0, speed);
    CHECK(std::abs(two.momentum().y / 800.0 - speed) < 0.01 * std::abs(speed));
}

TEST_CASE("Two sheets that lie through each other on the floor end one on the other, and rest",
          "[crossed]") {
    const auto leaning = [](double steep, double aside) {
        return [=](Vec2 at) { return Vec3{at.x + aside, 1.6 + steep * at.x, at.y + 0.6 * aside}; };
    };
    Sheets two = laidOut({leaning(0.1, 0.0), leaning(-0.1, 0.37)}, {{}, {}});
    two.begin();
    REQUIRE(crossings(two) > 20);
    const Diagnostics last = two.step(180);
    CAPTURE(last.largestMove, two.heightOf(0), two.heightOf(1));
    CHECK(crossings(two) == 0);
    CHECK(std::abs(std::abs(two.heightOf(1) - two.heightOf(0)) - 0.1_cm) < 0.005_cm);
    CHECK(last.largestMove < 1e-3_cm);
}

TEST_CASE("Where a part of a hung sheet is through the sheet behind it, that part comes back",
          "[crossed]") {
    Sheets two = hungThroughEachOther();
    REQUIRE(crossings(two) > 20);
    two.step(180);
    CHECK(crossings(two) == 0);
    const std::vector<Vec3> behind = two.at(0), inFront = two.at(1);
    int onTheWrongSide = 0;
    for (const Vec3 each : inFront) {
        const Vec3 beside = *std::ranges::min_element(behind, {}, [&](Vec3 at) { return std::hypot(at.x - each.x, at.y - each.y); });
        onTheWrongSide += each.z < beside.z ? 1 : 0;
    }
    CHECK(onTheWrongSide == 0);
}

TEST_CASE("A sheet whose lower edge has gone round and through the sheet hangs straight in the end",
          "[crossed]") {
    constexpr double straight = 11.0_cm, round = 2.0_cm, turned = 1.6 * std::numbers::pi, tall = 26.0_cm;
    const auto rolled = [&](Vec2 at) {
        const double down = tall / 2.0 - at.y, angle = std::clamp((down - straight) / round, 0.0, turned);
        const double past = std::max(0.0, down - straight - turned * round);
        return Vec3{at.x, 100.0 - std::min(down, straight) - round * std::sin(angle) - past * std::cos(turned),
                    round - round * std::cos(angle) + past * std::sin(turned)};
    };
    Sheets one = laidOut({rolled}, {{.side = tall}});
    one.environment.ground.enabled = false;
    one.begin();
    pinWhere(one, 0, [](Vec3 at) { return at.y > 99.99; });
    REQUIRE(crossings(one) > 20);
    one.step(240);
    CHECK(crossings(one) == 0);
    CHECK(std::abs(std::ranges::min(one.at(0), {}, &Vec3::y).y - (100.0 - tall)) < 0.1_cm);
    CHECK(std::abs(one.heightOf(0) - (100.0 - tall / 2.0)) < 0.3_cm);
}

// One sheet lies level and is held at its left and right edge; the other, held at two edges too, goes from under it to over it.
TEST_CASE("Cloth that is held so that it cannot come apart lies still",
          "[crossed]") {
    const auto level = [](Vec2 at) { return Vec3{at.x, 100.0, at.y}; };
    const auto leaning = [](Vec2 at) { return Vec3{at.x * 0.8, 100.0 + at.x * 0.6, at.y + 0.3}; };
    Sheets two = laidOut({level, leaning}, {{}, {.side = 12.0_cm}});
    two.environment.ground.enabled = false;
    two.begin();
    pinWhere(two, 0, [](Vec3 at) { return std::abs(at.x) > 9.99; });
    pinWhere(two, 1, [](Vec3 at) { return std::abs(at.y - 100.0) > 3.59; });
    const Diagnostics last = two.step(240);
    CAPTURE(last.largestMove, last.crossingLines);
    CHECK(last.crossingLines > 0);
    CHECK(last.largestMove < 1e-3_cm);
}

TEST_CASE("Cloth that is held beside where it is through other cloth is not thrown as it comes past that",
          "[crossed]") {
    Sheets two = throughUnder(100.5, 0.1_cm, 0.03_cm);
    two.environment.air.density = 0.0;
    two.begin();
    pinWhere(two, 0, [](Vec3) { return true; });
    pinWhere(two, 1, [](Vec3 at) { return at.y > 109.99; });
    double fastest = 0.0;
    for (int step = 0; step < 30; ++step) {
        two.step(1);
        fastest = std::max(fastest, two.farthestFromVelocity(1, {}));
    }
    CHECK(fastest < 4.0 * SolverSettings{}.comesApartAt);
}

TEST_CASE("Cloth that goes through nothing is not taken apart",
          "[crossed]") {
    Sheets pile({{.height = 1.0_cm}, {.height = 1.2_cm}, {.height = 1.4_cm, .lies = Lies::Folded}});
    pile.begin();
    for (int step = 0; step < 20; ++step) {
        const Diagnostics now = pile.step(1);
        CHECK(now.crossingLines == 0);
        CHECK(now.placesToPass == 0);
    }
}
