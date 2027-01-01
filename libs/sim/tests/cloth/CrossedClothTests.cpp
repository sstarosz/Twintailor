#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <span>
#include <vector>

#include "Limb.h"
#include "Sheets.h"
#include "twintailor/sim/Body.h"
#include "twintailor/cloth/CrossedCloth.h"
#include "twintailor/cloth/NearCloth.h"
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

// How many particles of a sheet are behind the place of another sheet that is beside them, looking along z.
int behindOf(const std::vector<Vec3>& sheet,
             const std::vector<Vec3>& other) {
    return static_cast<int>(std::ranges::count_if(sheet, [&](Vec3 each) {
        return each.z < std::ranges::min_element(other, {}, [&](Vec3 at) { return std::hypot(at.x - each.x, at.y - each.y); })->z;
    }));
}

// Two sheets as CrossedCloth is given them, without a world.
struct Looked {
    std::vector<std::vector<Vec3>> at, before;
    std::vector<std::vector<std::array<uint32_t, 3>>> triangles;
    std::vector<std::vector<std::array<Vec2, 3>>> inPattern;
    double thickness = 0.1_cm;
    NearCloth near;
    CrossedCloth crossed;

    explicit Looked(const Sheets& sheets) {
        for (std::size_t i = 0; i < sheets.restShape.panels.size(); ++i) {
            const PanelMesh& mesh = *sheets.restShape.panels[i].mesh;
            at.push_back(sheets.start.panels[i].positions);
            triangles.push_back(mesh.triangles);
            inPattern.emplace_back();
            for (const auto& [a, b, c] : mesh.triangles) {
                inPattern.back().push_back({mesh.points[a], mesh.points[b], mesh.points[c]});
            }
        }
    }
    void look() {
        std::vector<ClothSurface> surfaces;
        for (std::size_t i = 0; i < at.size(); ++i) {
            surfaces.push_back({.positions = at[i],
                                .triangles = triangles[i],
                                .pieceOfTriangle = {},
                                .thicknessOfPiece = {&thickness, 1},
                                .cornersOfTriangleInPattern = inPattern[i],
                                .positionsBefore = before.empty() ? std::span<const Vec3>{} : before[i]});
        }
        near.find(surfaces, 0.1_cm);
        crossed.find(surfaces, near);
    }
    // cm: along z, how the line that has to pass the most takes the second sheet past the first.
    double secondGoes() const {
        const CrossingLine& line = *std::ranges::max_element(crossed.lines(), {}, &CrossingLine::takes);
        const PlacesToPass& place =
            *std::ranges::find(crossed.places(), static_cast<uint32_t>(&line - crossed.lines().data()), &PlacesToPass::line);
        return place.pair.surfaceA == 1 ? place.pair.fromBToA.z : -place.pair.fromBToA.z;
    }
};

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

// With a round body beside the lower part of those sheets that leaves what is behind no room to come to the front.
Environment withBodyInFront(const Sheets& sheets) {
    constexpr double round = 20.0_cm;
    const sim::Body body = sim::bodyFrom(twintailor::tests::limb({-20, 92, round}, {20, 92, round}, round, round, 180));
    Environment with = sheets.environment;
    with.colliders = {Collider{.geometry = body.field, .clearance = body.leastClothDistance}};
    return with;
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
    CHECK(behindOf(two.at(1), two.at(0)) == 0);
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

TEST_CASE("Cloth that could not come apart is not thrown when it is let go",
          "[crossed]") {
    const auto level = [](Vec2 at) { return Vec3{at.x, 100.0, at.y}; };
    const auto leaning = [](Vec2 at) { return Vec3{at.x * 0.8, 100.0 + at.x * 0.6, at.y + 0.3}; };
    const auto throws = [&](double letBeStretchesAtMost) {
        Sheets two = laidOut({level, leaning}, {{}, {.side = 12.0_cm}});
        two.environment.ground.enabled = false;
        two.begin();
        pinWhere(two, 0, [](Vec3 at) { return std::abs(at.x) > 9.99; });
        pinWhere(two, 1, [](Vec3 at) { return std::abs(at.y - 100.0) > 3.59; });
        two.step(120, {.letBeStretchesAtMost = letBeStretchesAtMost});
        REQUIRE(std::ranges::all_of(two.world.crossedCloth().lines(), &CrossingLine::isLetBe));
        two.start = two.world.snapshot()->motion;
        two.begin();
        pinWhere(two, 0, [](Vec3 at) { return std::abs(at.x) > 9.99; });
        return two.step(1).largestMove;
    };
    // What is held stretched as hard as it was pulled flies as fast as that stretch makes it.
    const double stretched = throws(SolverSettings{}.comesApartStretchesAtMost), letBe = throws(SolverSettings{}.letBeStretchesAtMost);
    CAPTURE(stretched, letBe);
    CHECK(letBe < stretched / 2.0);
}

TEST_CASE("Cloth that went through other cloth goes back to the side it was on, however much of it is through",
          "[crossed]") {
    for (const double side : {1.0, -1.0}) {
        Looked two(throughUnder(104.0, 0.3 * side, 0.3 * side));
        CAPTURE(side);
        two.look();
        REQUIRE(two.crossed.any());
        // Nobody knows where it was: it goes to where less of it is through.
        CHECK(two.secondGoes() * side < -0.9);
        two.crossed.forget();
        two.before = two.at;
        for (Vec3& at : two.before[1]) {
            at.z = 0.3 * side;
        }
        two.look();
        CHECK(two.secondGoes() * side > 0.9);
        // And it goes on to, when only the crossing itself is left to tell.
        two.before = two.at;
        two.look();
        CHECK(two.secondGoes() * side > 0.9);
        // The particles have other numbers, as where stitches shut.
        const auto last = static_cast<uint32_t>(two.at[1].size() - 1);
        std::vector<uint32_t> newNumber;
        for (uint32_t k = 0; k <= last; ++k) {
            newNumber.push_back(last - k);
        }
        std::ranges::reverse(two.at[1]);
        std::ranges::reverse(two.before[1]);
        for (auto& [a, b, c] : two.triangles[1]) {
            a = last - a, b = last - b, c = last - c;
        }
        two.crossed.rename(1, newNumber);
        two.look();
        CHECK(two.secondGoes() * side > 0.9);
    }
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

TEST_CASE("Of two crossings each comes apart when it can, and one that cannot lies still",
          "[crossed]") {
    // The one is held all over. The other is kept from coming apart by a body, and then that is gone.
    const auto level = [](Vec2 at) { return Vec3{at.x + 60.0, 100.0, at.y}; };
    const auto leaning = [](Vec2 at) { return Vec3{at.x * 0.8 + 60.0, 100.0 + at.x * 0.6, at.y + 0.3}; };
    const auto behind = [](Vec2 at) { return Vec3{at.x, 100.0 + at.y, 0.0}; };
    const auto inFront = [](Vec2 at) { return Vec3{at.x + 0.3, 100.0 + at.y, at.y < -2.0 ? -0.3 : 0.3}; };
    Sheets four = laidOut({behind, inFront, level, leaning}, {{}, {}, {}, {.side = 12.0_cm}});
    four.environment.ground.enabled = false;
    four.environment.gravity = {0.0, -950.0, -240.0};  // what is behind does not come to the front by its weight
    const Environment alone = four.environment;
    four.environment = withBodyInFront(four);
    four.begin();
    pinWhere(four, 0, [](Vec3) { return true; });
    pinWhere(four, 1, [](Vec3 at) { return at.y > 109.99; });
    pinWhere(four, 2, [](Vec3 at) { return std::abs(at.x - 60.0) > 9.99; });
    pinWhere(four, 3, [](Vec3 at) { return std::abs(at.y - 100.0) > 3.59; });
    Diagnostics last = four.step(300);
    CAPTURE(last.largestMove, last.crossingLines);
    REQUIRE(behindOf(four.at(1), four.at(0)) > 0);
    REQUIRE(std::ranges::all_of(four.world.crossedCloth().lines(), &CrossingLine::isLetBe));
    CHECK(last.largestMove < 1e-3_cm);
    four.world.apply({four.world.scene().restShape, alone});
    last = four.step(240);
    CHECK(behindOf(four.at(1), four.at(0)) == 0);
    CHECK(last.crossingLines == 1);
    const std::vector<Vec3> lies = four.at(3);
    four.step(1);
    CHECK(four.farthestSideways(3, lies) < 1e-3_cm);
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
