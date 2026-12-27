// Unit tests of Solver.cpp's SelfContact: how far cloth may go beside other cloth.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "xpbd/Solver.h"
#include "Expect.h"
#include "Limb.h"
#include "twintailor/sim/Body.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

constexpr uint32_t across = 6;  // particles along a side of each sheet, 1 cm apart
constexpr double touching = 0.1;
constexpr double between = 0.15;

// Two sheets, each a panel, the second `between` above the first.
struct TwoSheets {
    Particles cloth;
    SelfContact contact;

    TwoSheets() {
        std::vector<std::array<uint32_t, 3>> faces;
        for (uint32_t sheet = 0; sheet < 2; ++sheet) {
            for (uint32_t row = 0; row < across; ++row) {
                for (uint32_t column = 0; column < across; ++column) {
                    const uint32_t here = sheet * across * across + row * across + column;
                    cloth.flat.push_back({static_cast<double>(column), static_cast<double>(row)});
                    cloth.at.push_back({column + 0.3 * sheet, between * sheet, row + 0.2 * sheet});
                    cloth.panelOf.push_back(sheet);
                    if (row + 1 == across || column + 1 == across) {
                        continue;
                    }
                    faces.push_back({here, here + 1, here + across});
                    faces.push_back({here + 1, here + across + 1, here + across});
                }
            }
        }
        const std::size_t count = cloth.at.size();
        cloth.speed.resize(count);
        cloth.before = cloth.from = cloth.at;
        cloth.lightness.assign(count, 1.0);
        cloth.own.assign(count, 1.0);
        cloth.friction.assign(count, 0.3);
        cloth.thickness.assign(count, touching);
        cloth.draped.assign(count, 0);
        cloth.heldUp.assign(2, 0);
        cloth.free.resize(count);
        cloth.beingSewn = {0, 0};
        cloth.pushedApart.resize(count);
        cloth.pushedOut.resize(count);
        cloth.pressed.resize(count);
        contact.know(cloth, faces, {});
        contact.lookAmong(cloth, {}, std::vector<char>(count, 0));
    }

    // Moves the upper sheet by `by` and the lower by `lower`, as far as there is room.
    void move(Vec3 by,
              Vec3 lower) {
        if (contact.isOld(cloth, touching, 0.0)) {
            contact.enclose(cloth);
            contact.find(cloth, 1.0);
            contact.list(cloth, 1.0);
        }
        contact.findCrossings(cloth);
        contact.measureRoom(cloth, touching);
        for (std::size_t i = 0; i < cloth.at.size(); ++i) {
            cloth.at[i] = cloth.at[i] + (cloth.panelOf[i] == 1 ? by : lower);
        }
        contact.keepInRoom(cloth);
    }

    double lowestAbove() const {
        double lowest = 1e9;
        double highest = -1e9;
        for (std::size_t i = 0; i < cloth.at.size(); ++i) {
            if (cloth.panelOf[i] == 1) {
                lowest = std::min(lowest, cloth.at[i].y);
            } else {
                highest = std::max(highest, cloth.at[i].y);
            }
        }
        return lowest - highest;
    }
};

}  // namespace

TEST_CASE("cloth thrown at cloth stops before it, while seams are drawn shut too") {
    // Neither being sewn, one or the other, or both.
    for (const std::vector<uint8_t>& beingSewn : {std::vector<uint8_t>{0, 0}, {0, 1}, {1, 0}, {1, 1}}) {
        TwoSheets one;
        TwoSheets both;
        one.cloth.beingSewn = both.cloth.beingSewn = beingSewn;
        one.move({0, -5, 0}, {});
        EXPECT((one.lowestAbove() > 0.0), "one sheet thrown at the other stays on its side");
        both.move({0, -5, 0}, {0, 3, 0});
        EXPECT((both.lowestAbove() > 0.0), "and so do two thrown at each other");
    }
}

TEST_CASE("cloth slides along cloth further than it may go towards it") {
    TwoSheets sheets;
    const std::size_t middle = across * across + (across / 2) * across + across / 2;
    const Vec3 from = sheets.cloth.at[middle];
    sheets.move({1, 0, 0}, {});
    EXPECT((sheets.cloth.at[middle].x - from.x > 0.8 * between), "a sheet close above another slides along it");
}

TEST_CASE("cloth that has room is left where it is, to the last digit") {
    TwoSheets sheets;
    const Vec3 by{0.0123, 0.0101, 0.0071};
    std::vector<Vec3> meant = sheets.cloth.at;
    for (std::size_t i = 0; i < meant.size(); ++i) {
        if (sheets.cloth.panelOf[i] == 1) {
            meant[i] = meant[i] + by;
        }
    }
    sheets.move(by, {});
    EXPECT(std::ranges::equal(sheets.cloth.at, meant, [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }),
           "nothing is rounded on the way");
}

TEST_CASE("cloth goes the same way, to the last digit, whether all that is near is listed or only what is close") {
    // Two sheets come together from further off than what is close, so that at first nothing is listed; some of it moves far.
    std::mt19937 random(5);
    const auto part = [&] { return static_cast<double>(random() % 10000) / 10000.0; };
    std::size_t emptyThenHeldBack = 0;
    for (int start = 0; start < 12; ++start) {
        TwoSheets all;
        TwoSheets close;
        constexpr double reach = 1.7;
        const double lift = 0.9 + 0.05 * start;
        for (TwoSheets* sheets : {&all, &close}) {
            for (std::size_t i = 0; i < sheets->cloth.at.size(); ++i) {
                if (sheets->cloth.panelOf[i] == 1) {
                    sheets->cloth.at[i].y += lift;
                }
            }
        }
        for (int round = 0; round < 60; ++round) {
            std::vector<Vec3> by(all.cloth.at.size());
            for (std::size_t i = 0; i < by.size(); ++i) {
                const double far = random() % 40 == 0 ? 0.4 : 0.03;
                by[i] = Vec3{part() - 0.5, part() - 0.5, part() - 0.5} * far + Vec3{0.0, all.cloth.panelOf[i] == 1 ? -0.04 : 0.02, 0.0};
            }
            for (TwoSheets* sheets : {&all, &close}) {
                Particles& cloth = sheets->cloth;
                SelfContact& contact = sheets->contact;
                constexpr double seconds = 0.003;
                for (std::size_t i = 0; i < by.size(); ++i) {
                    cloth.speed[i] = by[i] * (0.8 / seconds);
                }
                if (contact.isOld(cloth, touching, seconds)) {
                    contact.enclose(cloth);
                    if (sheets == &all) {
                        contact.find(cloth, reach);
                    } else {
                        contact.find(cloth, reach, touching);
                    }
                    contact.list(cloth, reach);
                }
                contact.findCrossings(cloth);
                contact.moveOut(cloth);
                contact.measureRoom(cloth, touching);
                for (std::size_t i = 0; i < by.size(); ++i) {
                    cloth.at[i] = cloth.at[i] + by[i];
                }
                const std::vector<Vec3> meant = cloth.at;
                contact.keepInRoom(cloth, {}, {});
                contact.pushApart(cloth);
                const bool heldBack =
                    !std::ranges::equal(cloth.at, meant, [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; });
                if (sheets == &close && contact.pairs().empty() && heldBack) {
                    ++emptyThenHeldBack;
                }
            }
            REQUIRE((all.contact.pairs().size() >= close.contact.pairs().size()));
            REQUIRE(
                std::ranges::equal(all.cloth.at, close.cloth.at, [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }));
        }
    }
    EXPECT((emptyThenHeldBack > 0), "cloth is held back also where nothing was close enough to be listed");
}

TEST_CASE("a corner that has next to no share of a contact is not thrown by it") {
    // Everything stands still but one corner of the upper sheet. It lies nearer to the lower than they may touch, and a
    // particle of the lower lies almost under the corner beside the free one.
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    const std::size_t free = across * across + (across / 2) * across + across / 2;
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        cloth.lightness[i] = i == free ? 1.0 : 0.0;
        if (cloth.panelOf[i] == 1) {
            cloth.at[i] = {cloth.flat[i].x - 0.002, 0.8 * touching, cloth.flat[i].y - 0.001};
        }
    }
    cloth.before = cloth.from = cloth.at;
    const Vec3 from = cloth.at[free];
    sheets.move({}, {});
    sheets.contact.pushApart(cloth);
    const double went = length(cloth.at[free] - from);
    std::printf("      a corner beside a contact went %.3f cm, the two %.3f cm too near\n", went, 0.2 * touching);
    EXPECT((went > 0.0), "it is pushed off the cloth it is too near to");
    EXPECT((went < touching), "and no further than the two were too near, or about");
}

TEST_CASE("cloth that goes through cloth falls on, and gets no speed from what pushes it about") {
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
        cloth.at[i].y = i % 2 == 0 ? 0.2 : -0.2;
    }
    sheets.contact.isOld(cloth, touching, 0.0);
    sheets.contact.enclose(cloth);
    sheets.contact.find(cloth, 1.0);
    sheets.contact.list(cloth, 1.0);
    sheets.contact.findCrossings(cloth);
    sheets.contact.moveOut(cloth);
    const std::size_t middle = across * across + (across / 2) * across + across / 2;
    REQUIRE(sheets.contact.tangled(middle));
    REQUIRE(!sheets.contact.tangled(0));
    cloth.lightness[0] = 0.0;  // the lower sheet is pinned at a corner
    const auto speedAfter = [&](Vec3 free, Vec3 pushedTo) {
        std::ranges::fill(cloth.free, free);
        std::ranges::fill(cloth.speed, pushedTo);
        sheets.contact.moveTanglesAsOne(cloth);
        return cloth.speed[middle];
    };
    EXPECT(length(speedAfter({0, -50, 0}, {0, -50, 0}) - Vec3{0, -50, 0}) < 1e-9, "what nothing holds goes on falling");
    EXPECT(length(speedAfter({0, -1, 0}, {0, 0, 0})) < 1e-9, "what is held stays where it is");
    EXPECT(length(speedAfter({0, 0, 0}, {30, 0, 0})) < 1e-9, "a push sets nothing going that was at rest");
    EXPECT(length(speedAfter({0, -10, 0}, {0, 40, 0})) < 1e-9, "nor does it throw back what fell");
    std::ranges::fill(cloth.free, Vec3{});
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        cloth.speed[i] = {10.0 * cloth.at[i].z, 0, -10.0 * cloth.at[i].x};
    }
    sheets.contact.moveTanglesAsOne(cloth);
    EXPECT(length(cloth.speed[across * across]) < 1e-9, "and no push makes it turn");
}

TEST_CASE("what a seam draws through the cloth it is sewn to counts as through, while its threads are drawn in and afterwards") {
    // A corner of the upper sheet is sewn to a particle of the lower, 2 cm beside it, and has passed the lower sheet on its way.
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    const uint32_t caught = across * across;
    sheets.contact.lookAmong(cloth, {{2, caught}}, std::vector<char>(cloth.at.size(), 0));
    for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
        cloth.at[i].y = i == caught ? -0.2 : 0.3;
    }
    cloth.beingSewn = {1, 1};
    const auto isThrough = [&](uint8_t heldUp) {
        cloth.heldUp = {heldUp, heldUp};
        sheets.contact.isOld(cloth, touching, 0.0);
        sheets.contact.enclose(cloth);
        sheets.contact.find(cloth, 1.0);
        sheets.contact.list(cloth, 1.0);
        sheets.contact.findCrossings(cloth);
        const std::vector<Vec3> from = cloth.at;
        sheets.contact.moveOut(cloth);
        cloth.at = from;
        return sheets.contact.tangled(caught);
    };
    EXPECT(isThrough(1), "its threads are still drawn in: left alone there, it was pushed off the cloth it is through, and stayed");
    EXPECT(isThrough(0), "and once they are in");
}

TEST_CASE("cloth that is moved out of other cloth is not moved into the body it lies on") {
    // One particle of the upper sheet is through the lower one, which lies on a round of the body.
    const Body body = bodyFrom(tests::limb({-60, -40.15, 2.5}, {60, -40.15, 2.5}, 40.0, 40.0, 96));
    constexpr double offBody = 0.15;
    const auto deepest = [&](const DistanceField* field) {
        TwoSheets sheets;
        Particles& cloth = sheets.cloth;
        for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
            cloth.at[i].y = i == across * across + across + 1 ? -0.1 : 0.2;
        }
        sheets.contact.isOld(cloth, touching, 0.0);
        sheets.contact.enclose(cloth);
        sheets.contact.find(cloth, 1.0);
        sheets.contact.list(cloth, 1.0);
        sheets.contact.findCrossings(cloth);
        const std::vector<Vec3> from = cloth.at;
        sheets.contact.moveOut(cloth, field, offBody);
        double most = 0.0;  // how much further into the room the body asks for than it was
        for (std::size_t i = 0; i < from.size(); ++i) {
            most = std::max(most, std::min(offBody, body.field->contact(from[i]).distance) - body.field->contact(cloth.at[i]).distance);
        }
        return most;
    };
    const double without = deepest(nullptr);
    const double with = deepest(body.field.get());
    std::printf("      moved out of other cloth, it comes %.4f cm nearer to the body than it may, and %.4f where the body is told of\n",
                without, with);
    REQUIRE(without > 0.005);
    EXPECT(with < 0.0005, "the body would push it out again, and through the cloth it was moved out of");
}

TEST_CASE("cloth that is pressed through cloth again each time it is out is left alone in the end") {
    // One particle of the upper sheet is through the lower one every second time, and else all of it lies clear.
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    const std::size_t pressed = across * across + across + 1;
    const std::vector<Vec3> start = cloth.at;
    const auto movedOut = [&](std::size_t through) {
        cloth.at = start;
        for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
            cloth.at[i].y = i == through ? -0.1 : 0.2;
        }
        if (sheets.contact.isOld(cloth, touching, 0.0)) {
            sheets.contact.enclose(cloth);
            sheets.contact.find(cloth, 1.0);
            sheets.contact.list(cloth, 1.0);
        }
        sheets.contact.findCrossings(cloth);
        const std::vector<Vec3> from = cloth.at;
        sheets.contact.moveOut(cloth);
        return through < from.size() ? length(cloth.at[through] - from[through]) : 0.0;
    };
    const std::size_t none = cloth.at.size();
    const double first = movedOut(pressed);
    for (int time = 0; time < 1500; ++time) {
        movedOut(none), movedOut(pressed);
    }
    const double last = movedOut(pressed);
    std::printf("      through the first time it is moved out by %.4f cm, after 1500 times by %.4f\n", first, last);
    EXPECT(first > 0.0, "cloth through cloth is moved out");
    EXPECT(last < 0.2 * first, "and less and less as it is pressed through again, so that it can rest");
}

TEST_CASE("cloth that lies through other cloth is still moved out after two seconds, though no crossing is gone yet") {
    // One particle of the upper sheet stays through the lower one, whatever it is moved. For half a second it is moved as the part
    // that goes back, three times as far as cloth of which that is not known, and then as such cloth.
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    const std::size_t pressed = across * across + across + 1;
    for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
        cloth.at[i].y = i == pressed ? -0.1 : 0.2;
    }
    const std::vector<Vec3> start = cloth.at;
    const auto movedOut = [&] {
        cloth.at = start;
        if (sheets.contact.isOld(cloth, touching, 0.0)) {
            sheets.contact.enclose(cloth);
            sheets.contact.find(cloth, 1.0);
            sheets.contact.list(cloth, 1.0);
        }
        sheets.contact.findCrossings(cloth);
        sheets.contact.moveOut(cloth);
        return length(cloth.at[pressed] - start[pressed]);
    };
    constexpr int inASecond = 346;  // the program measures room as often
    const double first = movedOut();
    for (int time = 0; time < 2 * inASecond; ++time) {
        movedOut();
    }
    const double later = movedOut();
    std::printf("      through other cloth it is moved out by %.4f cm at first, by %.4f after two seconds\n", first, later);
    EXPECT(first > 0.0, "cloth through cloth is moved out");
    EXPECT(later > 0.33 * first, "and after two seconds as far as cloth of which no part is known to go back");
}

TEST_CASE("one particle that is thrown to and fro does not have all cloth searched each time") {
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    const std::size_t thrown = across * across + across + 1;
    const Vec3 from = cloth.at[thrown];
    int searches = 0;
    constexpr int times = 40;
    for (int time = 0; time < times; ++time) {
        cloth.at[thrown] = from + Vec3{0.0, time % 2 == 0 ? 0.0 : 0.6, 0.0};  // it has no speed that tells how far it goes
        if (sheets.contact.isOld(cloth, touching, 1.0 / 360.0)) {
            ++searches;
            sheets.contact.enclose(cloth);
            sheets.contact.find(cloth, touching + 0.55);
            sheets.contact.list(cloth, touching + 0.55);
        }
        sheets.contact.findCrossings(cloth);
        sheets.contact.measureRoom(cloth, touching);
    }
    std::printf("      a particle thrown to and fro %d times: all cloth searched %d times\n", times, searches);
    EXPECT(searches <= times / 4, "the search looks further round it from then on");
}

TEST_CASE("a tangle gets no speed from what pushes it, and the cloth beside it keeps its own, so that it can give way") {
    // Only one particle of the upper sheet, in the middle, is through the lower one.
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    const std::size_t middle = across * across + (across / 2) * across + across / 2;
    for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
        cloth.at[i].y = i == middle ? -0.1 : 0.2;
    }
    sheets.contact.isOld(cloth, touching, 0.0);
    sheets.contact.enclose(cloth);
    sheets.contact.find(cloth, 1.0);
    sheets.contact.list(cloth, 1.0);
    sheets.contact.findCrossings(cloth);
    sheets.contact.moveOut(cloth);
    REQUIRE(sheets.contact.tangled(middle));
    REQUIRE(!sheets.contact.tangled(middle + 2));
    const auto pushed = [&](std::size_t which) {
        std::ranges::fill(cloth.free, Vec3{});
        for (std::size_t i = 0; i < cloth.at.size(); ++i) {
            cloth.speed[i] = i == which ? Vec3{0, 40, 0} : Vec3{};
        }
        sheets.contact.moveTanglesAsOne(cloth);
    };
    const auto goingUp = [&] {
        return std::accumulate(cloth.speed.begin(), cloth.speed.end(), 0.0, [](double sum, Vec3 speed) { return sum + speed.y; });
    };
    pushed(middle);
    EXPECT(length(cloth.speed[middle]) < 40.0 / 10, "the tangle is not thrown by its push");
    EXPECT(std::abs(goingUp() - 40.0) < 1e-9, "two loose sheets get back as a whole what they lost");
    cloth.pressed[across * across] = 0.1;
    pushed(middle);
    EXPECT(length(cloth.speed[middle]) < 1e-9, "nor where the sheets lie on something");
    EXPECT(std::abs(goingUp() - 0.0) < 1e-9, "which has taken it: the sheets do not get it back");
    pushed(middle + 2);
    EXPECT(length(cloth.speed[middle + 2] - Vec3{0, 40, 0}) < 1e-9, "cloth two sides from the tangle goes on as fast as it did");
}

TEST_CASE("cloth crumpled through the triangles beside its own is seen to go through itself") {
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
        cloth.at[i].y += 50.0;  // the second one is out of the way
    }
    // One particle is pushed through the triangle that is next to its own: they have a corner in common, but no side.
    const std::size_t pushed = (across / 2) * across + across / 2 - 1;
    const std::size_t over = pushed + 1;
    cloth.at[over].y += 0.5;
    for (const std::size_t beside : {pushed - 1, pushed - across, pushed - across + 1, pushed + across - 1}) {
        cloth.at[beside].y += 1.0;  // these sides pass above it
    }
    cloth.at[pushed] = {cloth.at[over].x + 0.5, 0.3, cloth.at[over].z + 0.25};
    cloth.before = cloth.from = cloth.at;
    EXPECT(sheets.contact.isOld(cloth, touching, 0.0), "nothing was searched for yet");
    sheets.contact.enclose(cloth);
    sheets.contact.find(cloth, 1.0);
    sheets.contact.list(cloth, 1.0);
    sheets.contact.findCrossings(cloth);
    sheets.contact.moveOut(cloth);
    EXPECT(sheets.contact.tangled(pushed), "the particle that was pushed through is tangled");
    EXPECT(!sheets.contact.tangled(0), "and a corner far from it is not");
    EXPECT(!sheets.contact.tangled(across * across), "nor the other sheet");
}

TEST_CASE("cloth sewn together at a point does not go through itself there") {
    // The upper sheet is sewn to the lower at one point, and rises from it to every side, turned a little.
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    const uint32_t lower = (across / 2) * across + across / 2;
    const uint32_t upper = across * across + lower;
    const Vec3 at = cloth.at[lower];
    for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
        const double x = cloth.flat[i].x - cloth.flat[upper].x;
        const double z = cloth.flat[i].y - cloth.flat[upper].y;
        cloth.at[i] = at + Vec3{0.95 * x - 0.3 * z, 0.2 * std::hypot(x, z), 0.3 * x + 0.95 * z};
    }
    cloth.at[upper].y -= 1e-15;  // the last digit says it is under the other
    sheets.contact.lookAmong(cloth, {{lower, upper}}, std::vector<char>(cloth.at.size(), 0));
    sheets.contact.isOld(cloth, touching, 0.0);
    sheets.contact.enclose(cloth);
    sheets.contact.find(cloth, 1.0);
    sheets.contact.list(cloth, 1.0);
    sheets.contact.findCrossings(cloth);
    std::size_t tangled = 0;
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        tangled += sheets.contact.tangled(i) ? 1 : 0;
    }
    EXPECT(tangled == 0, "where the two begin at one point they meet, and do not go through each other");
}

TEST_CASE("particles sewn into one point go as far as the one that is stopped first") {
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    const uint32_t middle = across * across + (across / 2) * across + across / 2;
    const std::vector<uint32_t> joined{0, middle};
    const std::vector<uint32_t> ends{2};
    const Vec3 from = cloth.at[0];
    const Vec3 over = cloth.at[middle];
    sheets.contact.isOld(cloth, touching, 0.0);
    sheets.contact.enclose(cloth);
    sheets.contact.find(cloth, 1.0);
    sheets.contact.list(cloth, 1.0);
    sheets.contact.findCrossings(cloth);
    sheets.contact.measureRoom(cloth, touching);
    // The upper sheet is thrown at the lower, and that one corner of the lower away from it.
    for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
        cloth.at[i].y -= 5.0;
    }
    cloth.at[0].y -= 5.0;
    sheets.contact.keepInRoom(cloth, joined, ends);
    EXPECT(length(cloth.at[middle] - over) < between, "the one in the middle is stopped");
    EXPECT(length((cloth.at[0] - from) - (cloth.at[middle] - over)) < 1e-12, "and so is the other, as far on");
}

TEST_CASE("cloth stopped in its room goes on with the cloth beside it, and stays where that only trembles") {
    // One particle is pulled along its sheet, further than its room lets it, and has no speed of its own.
    const auto goes = [](Vec3 beside) {
        TwoSheets sheets;
        Particles& cloth = sheets.cloth;
        const std::size_t pulled = across * across + (across / 2) * across + across / 2;
        double went = 0.0;
        for (int time = 0; time < 2; ++time) {
            constexpr double seconds = 0.01;
            for (std::size_t i = 0; i < cloth.at.size(); ++i) {
                cloth.speed[i] = time == 1 && cloth.panelOf[i] == 1 && i != pulled ? beside : Vec3{};
            }
            if (sheets.contact.isOld(cloth, touching, seconds)) {
                sheets.contact.enclose(cloth);
                sheets.contact.find(cloth, 1.0);
                sheets.contact.list(cloth, 1.0);
            }
            sheets.contact.findCrossings(cloth);
            sheets.contact.measureRoom(cloth, touching);
            const double from = cloth.at[pulled].x;
            cloth.at[pulled].x += 3.0;
            sheets.contact.keepInRoom(cloth);
            went = cloth.at[pulled].x - from;
        }
        return went;
    };
    const double still = goes({});
    const double aside = goes({0, 0, 40});
    const double back = goes({-40, 0, 0});
    const double along = goes({40, 0, 0});
    std::printf("      pulled along its sheet it goes %.2f cm; where the cloth beside it goes aside %.2f, back %.2f, the same way %.2f\n",
                still, aside, back, along);
    EXPECT((still > 0.0 && along > still + 0.2), "drawn on, the cloth takes it along");
    EXPECT((std::abs(aside - still) < 0.05 && std::abs(back - still) < 0.05), "what moves another way does not let it go further");
}

TEST_CASE("near cloth is not searched for each time room is measured, also while cloth held up is drawn to its seams") {
    // One of two sheets moves aside, and is looked at every so often.
    const auto searches = [](bool heldUp) {
        TwoSheets sheets;
        Particles& cloth = sheets.cloth;
        constexpr double seconds = 3.0 / 60.0 / 60.0;
        const Vec3 speed{200, 0, 0};
        cloth.heldUp[1] = heldUp ? 1 : 0;
        for (std::size_t i = 0; i < cloth.at.size(); ++i) {
            cloth.speed[i] = cloth.panelOf[i] == 1 ? speed : Vec3{};
        }
        int count = 0;
        for (int time = 0; time < 12; ++time) {
            if (sheets.contact.isOld(cloth, touching, seconds)) {
                ++count;
                sheets.contact.enclose(cloth);
                sheets.contact.find(cloth, touching + 0.55);
                sheets.contact.list(cloth, touching + 0.55);
            }
            for (std::size_t i = 0; i < cloth.at.size(); ++i) {
                cloth.at[i] = cloth.at[i] + cloth.speed[i] * seconds;
            }
        }
        return count;
    };
    const int loose = searches(false);
    const int held = searches(true);
    std::printf("      in 12 times, near cloth was searched for %d times, and %d while it is held up\n", loose, held);
    EXPECT((loose <= 4), "for loose cloth one search is good for three times");
    EXPECT((held <= 4), "and for cloth that is drawn to its seams");
}

TEST_CASE("cloth that leaves its room by a hair to the side keeps its way") {
    // A sheet falls fast beside another that hangs, along it and not towards it.
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    constexpr double seconds = 3.0 / 60.0 / 30.0;
    const Vec3 way{300.0 * seconds, 0, 0};
    for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
        cloth.speed[i] = way * (1.0 / seconds);
    }
    sheets.contact.isOld(cloth, touching, seconds);
    sheets.contact.enclose(cloth);
    sheets.contact.find(cloth, 1.0);
    sheets.contact.list(cloth, 1.0);
    sheets.contact.findCrossings(cloth);
    sheets.contact.measureRoom(cloth, touching);
    const std::size_t corner = cloth.at.size() - 1;
    const Vec3 from = cloth.at[corner];
    const auto goesTo = [&](Vec3 aside) {
        for (std::size_t i = across * across; i < cloth.at.size(); ++i) {
            cloth.at[i] = cloth.before[i] + way + aside;
        }
        sheets.contact.keepInRoom(cloth);
        return cloth.at[corner] - from;
    };
    double room = 0.0;  // to the side, away from the other sheet
    while (room < 10.0 && length(goesTo({0, room, 0}) - way - Vec3{0, room, 0}) < 1e-9) {
        room += 0.01;
    }
    REQUIRE(room < 10.0);
    const Vec3 gone = goesTo({0, room + 0.001, 0});
    std::printf("      room to the side %.2f cm: of %.2f cm on its way it went %.2f\n", room, way.x, gone.x);
    EXPECT(gone.x > 0.99 * way.x, "it is not stopped in the air");
    EXPECT(gone.y <= room, "and goes no further to the side than its room");
}

TEST_CASE("what loose cloth is stopped by is itself: it falls and turns on as a whole") {
    // The upper sheet goes into the lower at one end, faster than there is room for, while both fall fast.
    constexpr double h = 1.0 / 60.0 / 30.0;
    const Vec3 falling{0, 0, -900};
    const auto thrown = [&](TwoSheets& sheets) {
        Particles& cloth = sheets.cloth;
        std::ranges::fill(cloth.speed, falling);
        sheets.contact.isOld(cloth, touching, 3.0 * h);
        sheets.contact.enclose(cloth);
        sheets.contact.find(cloth, 1.0);
        sheets.contact.list(cloth, 1.0);
        sheets.contact.findCrossings(cloth);
        sheets.contact.measureRoom(cloth, touching);
        // How the cloth that is free moves as a whole, and how it turns about its middle: by its speeds.
        const auto asAWhole = [&] {
            Vec3 middle{};
            Vec3 moving{};
            Vec3 turning{};
            for (std::size_t i = 0; i < cloth.at.size(); ++i) {
                middle = middle + cloth.at[i], moving = moving + cloth.speed[i];
            }
            const double part = 1.0 / static_cast<double>(cloth.at.size());
            for (std::size_t i = 0; i < cloth.at.size(); ++i) {
                turning = turning + cross(cloth.at[i] - middle * part, cloth.speed[i]);
            }
            return std::array{moving * part, turning * part};
        };
        const auto takeSpeed = [&] {
            for (std::size_t i = 0; i < cloth.at.size(); ++i) {
                cloth.speed[i] = (cloth.at[i] - cloth.before[i]) * (1.0 / h);
            }
        };
        for (std::size_t i = 0; i < cloth.at.size(); ++i) {
            cloth.at[i] = cloth.at[i] + falling * h - (i < across * across ? Vec3{} : Vec3{0.02, 0.1 * cloth.flat[i].x, 0});
        }
        takeSpeed();
        const auto [moving, turning] = asAWhole();
        cloth.free = cloth.speed;
        sheets.contact.keepInRoom(cloth);
        sheets.contact.pushApart(cloth);
        takeSpeed();
        const auto [movingStopped, turningStopped] = asAWhole();
        sheets.contact.keepGoing(cloth, 1.0);
        const auto [movingOn, turningOn] = asAWhole();
        return std::array{length(movingStopped - moving), length(turningStopped - turning), length(movingOn - moving),
                          length(turningOn - turning)};
    };
    TwoSheets loose;
    TwoSheets lying;
    TwoSheets pinned;
    const auto [stopped, stoppedTurning, still, stillTurning] = thrown(loose);
    std::printf("      two loose sheets: %.1f cm a second and %.1f of turn stopped, of which %.3f and %.3f stay lost\n", stopped,
                stoppedTurning, still, stillTurning);
    REQUIRE(stopped > 1.0);
    REQUIRE(stoppedTurning > 1.0);
    EXPECT(still < 1e-6 * stopped, "together the two sheets go on as fast");
    EXPECT(stillTurning < 0.02 * stoppedTurning, "and turn as fast");  // by speeds given back after the cloth was moved
    lying.cloth.pressed[0] = 0.1;
    EXPECT(thrown(lying)[2] > 1.0, "cloth that lies on something has lost it to that");
    pinned.cloth.lightness[0] = 0.0;
    EXPECT(thrown(pinned)[2] > 1.0, "and so has cloth that is pinned");
}
