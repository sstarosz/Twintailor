#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

#include "Sheets.h"
#include "twintailor/cloth/SimulationWorld.h"

using namespace twintailor;
using namespace twintailor::cloth;
using namespace twintailor::cloth::tests;

namespace {

constexpr double weightOfASheet = 200.0 * 1e-4 * 20.0_cm * 20.0_cm * 981.0;  // dyn

// So many sheets of 1 mm in a pile on the floor.
Sheets pileOf(int sheets,
              Laid laid = Laid::Aside) {
    std::vector<Sheet> pile;
    const cloth::Ground ground;
    for (int i = 0; i < sheets; ++i) {
        pile.push_back({.height = ground.height + ground.clearance + 0.1_cm * i});
    }
    Sheets made(pile, laid);
    made.begin();
    return made;
}

}  // namespace

TEST_CASE("Sheets in a pile keep their thickness between them and come to rest",
          "[contact]") {
    for (const int sheets : {2, 5}) {
        Sheets pile = pileOf(sheets);
        const Diagnostics last = pile.step(120);
        CAPTURE(sheets, last.contactsPressing, last.partsWithPressureUnsettled, last.largestMove);
        for (int i = 1; i < sheets; ++i) {
            CAPTURE(i);
            CHECK(std::abs(pile.heightOf(i) - pile.heightOf(i - 1) - 0.1_cm) < 0.005_cm);
        }
    }
}

TEST_CASE("A pile comes to rest",
          "[contact]") {
    for (const int sheets : {2, 5}) {
        Sheets pile = pileOf(sheets);
        const Diagnostics last = pile.step(180);
        CAPTURE(sheets, last.contactsPressing, last.partsWithPressureUnsettled);
        CHECK(last.largestMove < 1e-4_cm);
    }
}

TEST_CASE("Two fabrics of different thickness keep half of each between them, whichever is on top",
          "[contact]") {
    const cloth::Ground ground;
    for (const bool thickIsOnTop : {false, true}) {
        const double lower = thickIsOnTop ? 0.02_cm : 0.3_cm, upper = thickIsOnTop ? 0.3_cm : 0.02_cm;
        Sheets two({{.height = ground.clearance, .thickness = lower}, {.height = ground.clearance + 0.16_cm, .thickness = upper}});
        two.begin();
        two.step(120);
        CAPTURE(thickIsOnTop);
        CHECK(std::abs(two.heightOf(1) - two.heightOf(0) - 0.16_cm) < 0.005_cm);
    }
}

TEST_CASE("Each sheet of a pile carries all the sheets above it",
          "[contact]") {
    // Between the sheets of a pile of n: (n - 1) + (n - 2) + ... + 1 times what a sheet weighs.
    for (const int sheets : {2, 3, 5}) {
        Sheets pile = pileOf(sheets);
        const Diagnostics last = pile.step(120);
        const double carried = sheets * (sheets - 1) / 2.0 * weightOfASheet;
        CAPTURE(sheets, last.clothPressesOnCloth, carried);
        CHECK(std::abs(last.clothPressesOnCloth - carried) < 0.02 * carried);
    }
}

TEST_CASE("Two sheets that meet in empty space keep what they had of speed together",
          "[contact]") {
    Sheets two({{.height = 100.0_cm, .velocity = {0, 30.0, 0}}, {.height = 100.3_cm, .velocity = {0, -10.0, 0}}});
    two.environment.ground.enabled = false;
    two.environment.gravity = {};
    two.environment.air.density = 0.0;
    two.begin();
    const Vec3 before = two.momentum();
    two.step(60);
    const Vec3 after = two.momentum();
    CHECK(length(after - before) < 1e-4 * length(before));        // as near as the solve of the lengths goes
    CHECK(two.heightOf(1) - two.heightOf(0) > 0.1_cm - 0.01_cm);  // the lower one did not go through the upper
}

TEST_CASE("Two sheets that lie on each other and fly on together keep their speed and their distance",
          "[contact]") {
    Sheets two({{.height = 100.0_cm, .velocity = {0, 100.0, 0}}, {.height = 100.1_cm, .velocity = {0, 100.0, 0}}});
    two.environment.ground.enabled = false;
    two.environment.gravity = {};
    two.environment.air.density = 0.0;
    two.begin();
    const Diagnostics last = two.step(60);
    CHECK(std::abs(two.heightOf(1) - two.heightOf(0) - 0.1_cm) < 1e-6_cm);
    CHECK(std::abs(two.heightOf(0) - 200.0_cm) < 1e-6_cm);
    CHECK(last.clothPressesOnCloth < 1e-6 * weightOfASheet);  // they touch, and press on each other with nothing
}

TEST_CASE("Cloth that falls on frozen cloth does not move it, and lies on it",
          "[contact]") {
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen}, {.height = 50.3_cm}});
    two.environment.ground.enabled = false;
    two.begin();
    const std::vector<Vec3> frozen = two.at(0);
    const Diagnostics last = two.step(120);
    CHECK(two.at(0) == frozen);
    CHECK(std::abs(two.heightOf(1) - 50.1_cm) < 0.005_cm);
    CHECK(std::abs(last.clothPressesOnCloth - weightOfASheet) < 0.02 * weightOfASheet);
}

TEST_CASE("The same pile comes out the same, every time",
          "[contact]") {
    Sheets one = pileOf(3), other = pileOf(3);
    one.step(60);
    other.step(60);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(one.at(i) == other.at(i));
    }
}

TEST_CASE("A sheet that falls on a sheet stops on it, however fast it comes",
          "[contact]") {
    // From 30 cm it comes at 150 cm/s, which is 2.5 cm in a step: 25 times what the two fabrics need between them.
    for (const double falls : {1.5_cm, 3.0_cm, 30.0_cm}) {
        Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen}, {.height = 50.1_cm + falls}});
        two.environment.ground.enabled = false;
        two.begin();
        const Diagnostics last = two.step(60);
        CAPTURE(falls, last.pairsTooNear);
        CHECK(std::abs(two.heightOf(1) - 50.1_cm) < 0.005_cm);
        CHECK(std::abs(last.clothPressesOnCloth - weightOfASheet) < 0.02 * weightOfASheet);
    }
}

TEST_CASE("Sheets that fall one after the other make a pile",
          "[contact]") {
    // Each lands on one that landed a step or two before it, and is still taken to fall.
    constexpr int sheets = 6;
    std::vector<Sheet> falling{{.height = 50.0_cm, .mobility = Mobility::Frozen}};
    for (int i = 1; i < sheets; ++i) {
        falling.push_back({.height = 50.0_cm + 1.6_cm * i});
    }
    Sheets pile(falling);
    pile.environment.ground.enabled = false;
    pile.begin();
    const Diagnostics last = pile.step(120);
    for (int i = 1; i < sheets; ++i) {
        CAPTURE(i);
        CHECK(std::abs(pile.heightOf(i) - pile.heightOf(i - 1) - 0.1_cm) < 0.005_cm);
    }
    const double carried = sheets * (sheets - 1) / 2.0 * weightOfASheet;
    CHECK(std::abs(last.clothPressesOnCloth - carried) < 0.02 * carried);
}

TEST_CASE("A pile at rest needs one solve in a small step, with the pressure it had",
          "[contact]") {
    const SolverSettings settings;
    Sheets pile = pileOf(5);
    pile.step(30);
    const Diagnostics last = pile.step(1);
    CHECK(last.contactsKnownAgain * 10 >= last.contactsPressing * 9);  // a few come and go at the border
    CHECK(last.lengthSolves == settings.smallSteps);
    CHECK(last.solvesForPressure == 0);
}

TEST_CASE("A pile of ten sheets does not begin to move by itself",
          "[contact]") {
    // With a contact for every triangle that a particle is as near to, it rested for a second and then slid.
    Sheets pile = pileOf(10);
    const Diagnostics last = pile.step(80);
    CAPTURE(last.solvesForPressure, last.contactsPressing);
    CHECK(last.partsWithPressureUnsettled == 0);
    CHECK(last.largestMove < 2e-3_cm);
}

namespace {

// Five sheets in the air over each other, each turned and moved aside otherwise.
Sheets sheetsThatFall() {
    std::vector<Sheet> falling;
    for (int i = 0; i < 5; ++i) {
        falling.push_back({.height = 0.5_cm + 1.0_cm * i,
                           .weight = 150.0,
                           .stiffness = 3.0,
                           .side = 12.0_cm,
                           .moved = {2.0_cm * (i % 3), 2.5_cm * (i % 2)},
                           .particleDistance = 1.0_cm,
                           .turned = 17.0 * i});
    }
    Sheets pile(falling);
    pile.begin();
    return pile;
}

}  // namespace

TEST_CASE("Sheets that fall on each other somewhat aside come to rest, and take one solve in a small step then",
          "[contact]") {
    // A few of their thousands of places end a step a hair apart. Those lost all their pressure: the sheets sank by that
    // and were pushed up again, step after step, and every solve ended at its limit.
    Sheets pile = sheetsThatFall();
    pile.step(50);
    for (int step = 0; step < 5; ++step) {
        const Diagnostics now = pile.step(1);
        CAPTURE(step, now.contactsPressing);
        CHECK(now.partsWithPressureUnsettled == 0);
        CHECK(now.lengthSolves <= 2 * now.smallSteps);
        CHECK(now.largestMove < 1e-3_cm);
    }
}

namespace {

// Those sheets fall and land, solved in two ways: how many iterations each takes, and how far apart any particle of the
// highest sheet ends.
struct TwoWays {
    int one = 0, other = 0;
    double apart = 0.0_cm;
};
TwoWays landed(const SolverSettings& oneWay,
               const SolverSettings& otherWay) {
    TwoWays both;
    Sheets one = sheetsThatFall(), other = sheetsThatFall();
    for (int step = 0; step < 30; ++step) {
        both.one += one.step(1, oneWay).lengthIterations;
        both.other += other.step(1, otherWay).lengthIterations;
    }
    const std::vector<Vec3> ends = one.at(4), endsOther = other.at(4);
    for (std::size_t k = 0; k < ends.size(); ++k) {
        both.apart = std::max(both.apart, length(ends[k] - endsOther[k]));
    }
    return both;
}

}  // namespace

TEST_CASE("While what presses on cloth still changes its solves are short",
          "[contact]") {
    const TwoWays both = landed({}, {.mostIterationsWhileHeldOtherwise = 50, .mostIterationsInAPart = std::numeric_limits<int>::max()});
    CAPTURE(both.one, both.other, both.apart);
    CHECK(both.one < 0.8 * both.other);
    CHECK(both.apart < 0.01_cm);
}

TEST_CASE("Sheets that lie on each other stay where they lie",
          "[contact]") {
    // Level sheets carry each other straight up, however they lie over each other and however they are meshed. A push
    // that leans grows with the way it drove: no particle of any sheet goes sideways, in the second second or in the fifth.
    struct Lying {
        const char* how;
        int sheets;
        Sheet top;
    };
    const cloth::Ground ground;
    const double on = ground.height + ground.clearance;
    for (const Lying& lying :
         {Lying{"exactly over each other", 2, {}}, Lying{"five exactly over each other", 5, {}},
          Lying{"a thousandth of a mm aside", 2, {.moved = {0.0001, 0}}}, Lying{"half a particle distance aside", 2, {.moved = {1.0, 0}}},
          Lying{"a particle distance aside, edge over a row of sides", 2, {.moved = {2.0, 0}}},
          Lying{"edge near edge, along it", 2, {.moved = {0.05, 0.7}}},
          Lying{"turned by 45 degrees, its corners over the edges", 2, {.turned = 45.0}},
          Lying{"meshed finer", 2, {.particleDistance = 1.0}}, Lying{"meshed coarser", 2, {.particleDistance = 3.3}}}) {
        std::vector<Sheet> sheets(lying.sheets);
        sheets.back() = lying.top;
        for (int i = 0; i < lying.sheets; ++i) {
            sheets[i].height = on + 0.1_cm * i;
            sheets[i].side = 10.0_cm;
        }
        Sheets pile(sheets, Laid::Exactly);
        pile.begin();
        const auto all = [&] {
            std::vector<std::vector<Vec3>> at;
            for (std::size_t i = 0; i < sheets.size(); ++i) {
                at.push_back(pile.at(i));
            }
            return at;
        };
        pile.step(60);
        const std::vector<std::vector<Vec3>> afterOne = all();
        pile.step(60);
        const std::vector<std::vector<Vec3>> afterTwo = all();
        pile.step(120);
        const std::vector<std::vector<Vec3>> afterFour = all();
        pile.step(60);
        for (std::size_t i = 0; i < sheets.size(); ++i) {
            CAPTURE(lying.how, i);
            const double inTheLast = pile.farthestSideways(i, afterFour[i]);
            double inTheFirst = 0.0;
            for (std::size_t k = 0; k < afterOne[i].size(); ++k) {
                inTheFirst = std::max(inTheFirst, std::hypot(afterTwo[i][k].x - afterOne[i][k].x, afterTwo[i][k].z - afterOne[i][k].z));
            }
            CHECK(inTheFirst < 0.005_cm);
            CHECK(inTheLast < 0.005_cm);
        }
    }
}

TEST_CASE("A sheet that slides over a larger one keeps its speed",
          "[contact]") {
    // Without friction nothing holds it back or turns it, whichever way it goes over the triangles and however fine
    // either is meshed; and what it lies on carries it as before, each place with the pressure it had.
    struct Sliding {
        Vec3 velocity;
        double particleDistance = 2.0_cm, ofLower = 2.0_cm, side = 10.0_cm;
    };
    for (const Sliding& sliding :
         {Sliding{{5.0, 0, 0}}, Sliding{{-5.0, 0, 0}}, Sliding{{0, 0, 5.0}}, Sliding{{3.5, 0, 3.5}}, Sliding{{3.5, 0, -3.5}},
          Sliding{{5.0, 0, 0}, 1.0_cm, 2.0_cm}, Sliding{{5.0, 0, 0}, 2.0_cm, 1.0_cm}, Sliding{{5.0, 0, 0}, 3.3_cm, 2.0_cm},
          // The smallest: a few triangles, with the lower sheet's points coming under its open edge.
          Sliding{{5.0, 0, 0}, 2.0_cm, 2.0_cm, 2.0_cm}}) {
        Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 30.0, .particleDistance = sliding.ofLower},
                    {.height = 50.1_cm,
                     .velocity = sliding.velocity,
                     .side = sliding.side,
                     .moved = {10.3, 10.7},
                     .particleDistance = sliding.particleDistance,
                     .friction = 0.0}});
        two.environment.ground.enabled = false;
        two.environment.air.density = 0.0;
        two.begin();
        const double weight = 200.0 * 1e-4 * sliding.side * sliding.side * 981.0;
        double mostOff = 0.0, leastKnown = 1.0, pressOff = 0.0;
        Diagnostics before = two.step(5);
        for (int i = 5; i < 60; ++i) {
            const Diagnostics now = two.step(1);
            mostOff = std::max(mostOff, two.farthestFromVelocity(1, sliding.velocity));
            leastKnown = std::min(leastKnown, static_cast<double>(now.contactsKnownAgain) / static_cast<double>(before.contactsPressing));
            pressOff = std::max(pressOff, std::abs(now.clothPressesOnCloth / weight - 1.0));
            before = now;
        }
        CAPTURE(sliding.velocity.x, sliding.velocity.z, sliding.particleDistance, sliding.ofLower, sliding.side);
        CHECK(mostOff < 0.05_cm_per_s);
        if (sliding.side >= 10.0_cm) {
            CHECK(leastKnown > 0.9);  // of the two triangles' few contacts, more come and go
        }
        CHECK(pressOff < 0.02);
        CHECK(std::abs(two.heightOf(1) - 50.1_cm) < 0.005_cm);
    }
}

TEST_CASE("A sheet on a slope of cloth slides down it as fast as its weight draws it",
          "[contact]") {
    // Without friction: 981 cm/s² times the sine of the slope, along it, and nothing across it.
    constexpr double slope = 20.0;
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 40.0, .slope = slope},
                {.height = 50.1_cm, .side = 10.0_cm, .moved = {25.3, 14.7}, .slope = slope, .friction = 0.0}});
    two.environment.ground.enabled = false;
    two.environment.air.density = 0.0;
    two.begin();
    two.step(15);
    const double radians = slope * std::numbers::pi / 180.0;
    const double along = -981.0 * std::sin(radians) * 0.25;
    const Vec3 right{along * std::cos(radians), along * std::sin(radians), 0};
    const Vec3 across{-std::sin(radians), std::cos(radians), 0};
    CHECK(two.farthestFromVelocity(1, right, across) < 0.01 * std::abs(along));
}

TEST_CASE("Cloth that slides over round cloth presses on with what it pressed with",
          "[contact]") {
    // Over the top of a barrel of cloth: every triangle it comes to stands another way than the last.
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 40.0, .lies = Lies::Arched},
                {.height = 50.1_cm, .velocity = {5.0, 0, 0}, .side = 10.0_cm, .moved = {13.3, 14.7}, .lies = Lies::Arched}});
    two.environment.ground.enabled = false;
    two.environment.air.density = 0.0;
    two.begin();
    Diagnostics before = two.step(5);
    for (int i = 5; i < 45; ++i) {
        const Diagnostics now = two.step(1);
        CAPTURE(i);
        CHECK(now.contactsKnownAgain * 10 >= before.contactsPressing * 9);
        before = now;
    }
}

TEST_CASE("A sheet on a barrel of cloth is not pushed along the barrel",
          "[contact]") {
    // The barrel is meshed in rows, so that each of its faces runs straight along it: nothing of it leans along its axis,
    // and nothing may push that way. (Meshed evenly, the faces of a barrel lean along it by a few thousandths each.)
    for (const Meshed meshed : {Meshed::InRows, Meshed::InRowsCutAcross}) {
        for (const double along : {14.7_cm, 14.0_cm}) {
            Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 40.0, .lies = Lies::Arched, .meshed = meshed},
                        {.height = 50.1_cm, .side = 10.0_cm, .moved = {15.0, along}, .lies = Lies::Arched}});
            two.environment.ground.enabled = false;
            two.environment.air.density = 0.0;
            two.begin();
            two.step(30);
            CAPTURE(static_cast<int>(meshed), along, two.velocityOf(1).z);
            CHECK(std::abs(two.velocityOf(1).z) < 0.01_cm_per_s);
        }
    }
}

TEST_CASE("What pressed goes on in one contact, on the cloth it pressed on",
          "[contact]") {
    // Inner point 7 of one cloth on triangles of another, by their particles.
    const auto onTriangle = [](std::array<uint32_t, 3> triangle, double pushes, Vec3 fromBToA = {0, 1, 0}) {
        return ClothContact{.particles = {1, 2, 3, triangle[0], triangle[1], triangle[2]},
                            .fromBToA = fromBToA,
                            .pushes = pushes,
                            .places = {0, 1, 7, 0},
                            .kind = NearPair::Kind::PointAndTriangle};
    };
    SECTION("over a border to the next triangle, and not to one that is no neighbour") {
        const std::vector<ClothContact> before{onTriangle({10, 11, 12}, 5.0)};
        std::vector<ClothContact> next{onTriangle({11, 12, 13}, 0.0)}, far{onTriangle({40, 41, 42}, 0.0)};
        CHECK(PressureFromBefore{}.pressOn(before, next) == 1);
        CHECK(next[0].pushes == 5.0);
        CHECK(PressureFromBefore{}.pressOn(before, far) == 0);
        CHECK(far[0].pushes == 0.0);
    }
    SECTION("to one contact: the one on the same triangle, whichever comes first") {
        const std::vector<ClothContact> before{onTriangle({10, 11, 12}, 5.0)};
        for (const bool sameFirst : {true, false}) {
            std::vector<ClothContact> now{onTriangle({11, 12, 13}, 0.0), onTriangle({10, 11, 12}, 0.0)};
            if (sameFirst) {
                std::swap(now[0], now[1]);
            }
            CHECK(PressureFromBefore{}.pressOn(before, now) == 1);
            CHECK(now[sameFirst ? 0 : 1].pushes == 5.0);
            CHECK(now[sameFirst ? 1 : 0].pushes == 0.0);
        }
    }
    SECTION("on two layers that are near each other, each layer keeps its own") {
        const std::vector<ClothContact> before{onTriangle({10, 11, 12}, 5.0), onTriangle({30, 31, 32}, 9.0)};
        for (const bool upperFirst : {true, false}) {
            std::vector<ClothContact> now{onTriangle({11, 12, 13}, 0.0), onTriangle({31, 32, 33}, 0.0)};
            if (!upperFirst) {
                std::swap(now[0], now[1]);
            }
            CHECK(PressureFromBefore{}.pressOn(before, now) == 2);
            CHECK(now[upperFirst ? 0 : 1].pushes == 5.0);
            CHECK(now[upperFirst ? 1 : 0].pushes == 9.0);
        }
    }
    SECTION("not to the other side of the cloth") {
        const std::vector<ClothContact> before{onTriangle({10, 11, 12}, 5.0)};
        std::vector<ClothContact> now{onTriangle({10, 11, 12}, 0.0, {0, -1, 0})};
        CHECK(PressureFromBefore{}.pressOn(before, now) == 0);
        CHECK(now[0].pushes == 0.0);
    }
    SECTION("two sides go on only as the same two sides") {
        const auto sides = [](uint32_t ofB, double pushes) {
            return ClothContact{.fromBToA = {0, 1, 0}, .pushes = pushes, .places = {0, 1, 21, ofB}, .kind = NearPair::Kind::SideAndSide};
        };
        const std::vector<ClothContact> before{sides(33, 4.0)};
        std::vector<ClothContact> now{sides(34, 0.0), sides(33, 0.0)};
        CHECK(PressureFromBefore{}.pressOn(before, now) == 1);
        CHECK(now[0].pushes == 0.0);
        CHECK(now[1].pushes == 4.0);
    }
}

TEST_CASE("What presses on one layer of a fold is not taken to press on the other",
          "[contact]") {
    // A sheet on a sheet that is folded in half: each of its points is near both layers, and presses on the upper.
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 20.0, .lies = Lies::Folded},
                {.height = 50.2_cm, .side = 6.0_cm, .moved = {2.3, 6.7}}});
    two.environment.ground.enabled = false;
    two.begin();
    Diagnostics before = two.step(10);
    for (int i = 0; i < 5; ++i) {
        const Diagnostics now = two.step(1);
        CHECK(now.contactsKnownAgain <= before.contactsPressing);
        CHECK(now.contactsKnownAgain * 10 >= before.contactsPressing * 9);
        before = now;
    }
    CHECK(std::abs(two.heightOf(1) - 50.2_cm) < 0.005_cm);
}

TEST_CASE("A sheet that lies on another for less than half of it falls off where nothing grips it",
          "[contact]") {
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen}, {.height = 50.1_cm, .moved = {12.0, 0}, .friction = 0.0}});
    two.environment.ground.enabled = false;
    two.begin();
    two.step(60);
    CHECK(two.heightOf(1) < 0.0_cm);
}

TEST_CASE("The edge of a sheet that stands on a sheet is held by it",
          "[contact]") {
    // Between the particles of the one below, where only its corners and its sides can hold it.
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen, .side = 30.0},
                {.height = 50.6_cm, .moved = {4.7, 14.3}, .lies = Lies::Upright}});
    two.environment.ground.enabled = false;
    two.begin();
    for (int i = 0; i < 30; ++i) {
        two.step(1);
        const std::vector<Vec3> positions = two.at(1);
        CAPTURE(i);
        CHECK(std::ranges::min(positions, {}, &Vec3::y).y > 50.08_cm);
    }
}

TEST_CASE("Cloth that is taken off cloth leaves no pressure behind",
          "[contact]") {
    Sheets two({{.height = 50.0_cm, .mobility = Mobility::Frozen}, {.height = 50.1_cm}});
    two.environment.ground.enabled = false;
    two.begin();
    CHECK(two.step(30).contactsPressing > 0);
    // Lifted so hard that it is off the other within a small step, and still near it after the step.
    two.world.setWeightAndAir({0, 3.0 * 981.0, 0}, two.environment.air);
    const Diagnostics lifted = two.step(1);
    CHECK(lifted.pairsNear > 0);
    CHECK(lifted.contactsPressing == 0);
    CHECK(lifted.clothPressesOnCloth == 0.0);
}

TEST_CASE("Sheets that hang from their pins with no more between them than their thickness hang still",
          "[pile]") {
    std::vector<Sheet> sheets;
    for (const double z : {-0.1_cm, 0.0_cm, 0.1_cm}) {
        sheets.push_back({.height = 90.0_cm, .side = 30.0_cm, .moved = {3.0 * z, z}, .lies = Lies::Upright});
    }
    Sheets three(sheets, Laid::Exactly);
    three.environment.ground.enabled = false;
    three.begin();
    for (std::size_t sheet = 0; sheet < 3; ++sheet) {
        const std::vector<Vec3> at = three.at(sheet);
        for (uint32_t k = 0; k < at.size(); ++k) {
            if (at[k].y > 119.99_cm) {
                three.world.pin({three.restShape.panels[sheet].id, k});
            }
        }
    }
    for (int i = 0; i < 20; ++i) {
        REQUIRE(three.world.step({}).largestMove < 0.01_cm);
    }
}
