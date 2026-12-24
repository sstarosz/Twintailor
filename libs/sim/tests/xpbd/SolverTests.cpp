// Unit tests of Solver.cpp's SelfContact: how far cloth may go beside other cloth.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "xpbd/Solver.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

namespace {

constexpr uint32_t across = 6;     // particles along a side of each sheet, 1 cm apart
constexpr double touching = 0.1;
constexpr double between = 0.15;

// Two sheets, each a panel, the second `between` above the first.
struct TwoSheets {
    Particles cloth;
    SelfContact contact;

    TwoSheets() {
        std::vector<std::array<uint32_t, 3>> faces;
        for (uint32_t sheet = 0; sheet < 2; ++sheet)
            for (uint32_t row = 0; row < across; ++row)
                for (uint32_t column = 0; column < across; ++column) {
                    const uint32_t here = sheet * across * across + row * across + column;
                    cloth.flat.push_back({static_cast<double>(column), static_cast<double>(row)});
                    cloth.at.push_back({column + 0.3 * sheet, between * sheet, row + 0.2 * sheet});
                    cloth.panelOf.push_back(sheet);
                    if (row + 1 == across || column + 1 == across) continue;
                    faces.push_back({here, here + 1, here + across});
                    faces.push_back({here + 1, here + across + 1, here + across});
                }
        const std::size_t count = cloth.at.size();
        cloth.speed.resize(count);
        cloth.before = cloth.from = cloth.at;
        cloth.lightness.assign(count, 1.0);
        cloth.own.assign(count, 1.0);
        cloth.friction.assign(count, 0.3);
        cloth.thickness.assign(count, touching);
        cloth.draped.assign(count, 0);
        cloth.beingSewn = {0, 0};
        cloth.pushedApart.resize(count);
        cloth.pushedOut.resize(count);
        cloth.pressed.resize(count);
        contact.know(cloth, faces);
        contact.lookAmong(cloth, {}, std::vector<char>(count, 0));
    }

    // Moves the upper sheet by `by` and the lower by `lower`, as far as there is room.
    void move(Vec3 by, Vec3 lower) {
        if (contact.isOld(cloth, touching)) {
            contact.enclose(cloth);
            contact.find(cloth, 1.0);
            contact.list(cloth, 1.0);
        }
        contact.findCrossings(cloth);
        contact.measureRoom(cloth, touching);
        for (std::size_t i = 0; i < cloth.at.size(); ++i) cloth.at[i] = cloth.at[i] + (cloth.panelOf[i] == 1 ? by : lower);
        contact.keepInRoom(cloth);
    }

    double lowestAbove() const {
        double lowest = 1e9, highest = -1e9;
        for (std::size_t i = 0; i < cloth.at.size(); ++i) {
            if (cloth.panelOf[i] == 1) lowest = std::min(lowest, cloth.at[i].y);
            else highest = std::max(highest, cloth.at[i].y);
        }
        return lowest - highest;
    }
};

}  // namespace

TEST_CASE("cloth thrown at cloth stops before it, while seams are drawn shut too")
{
    // Neither being sewn, one or the other, or both.
    for (const std::vector<uint8_t>& beingSewn : {std::vector<uint8_t>{0, 0}, {0, 1}, {1, 0}, {1, 1}}) {
        TwoSheets one, both;
        one.cloth.beingSewn = both.cloth.beingSewn = beingSewn;
        one.move({0, -5, 0}, {});
        EXPECT((one.lowestAbove() > 0.0), "one sheet thrown at the other stays on its side");
        both.move({0, -5, 0}, {0, 3, 0});
        EXPECT((both.lowestAbove() > 0.0), "and so do two thrown at each other");
    }
}

TEST_CASE("cloth slides along cloth further than it may go towards it")
{
    TwoSheets sheets;
    const std::size_t middle = across * across + (across / 2) * across + across / 2;
    const Vec3 from = sheets.cloth.at[middle];
    sheets.move({1, 0, 0}, {});
    EXPECT((sheets.cloth.at[middle].x - from.x > 0.8 * between), "a sheet close above another slides along it");
}

TEST_CASE("cloth that has room is left where it is, to the last digit")
{
    TwoSheets sheets;
    const Vec3 by{0.0123, 0.0101, 0.0071};
    std::vector<Vec3> meant = sheets.cloth.at;
    for (std::size_t i = 0; i < meant.size(); ++i)
        if (sheets.cloth.panelOf[i] == 1) meant[i] = meant[i] + by;
    sheets.move(by, {});
    EXPECT(std::ranges::equal(sheets.cloth.at, meant, [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }), "nothing is rounded on the way");
}

TEST_CASE("cloth goes the same way, to the last digit, whether all that is near is listed or only what is close")
{
    // Two sheets come together from further off than what is close, so that at first nothing is listed; some of it moves far.
    std::mt19937 random(5);
    const auto part = [&] { return static_cast<double>(random() % 10000) / 10000.0; };
    std::size_t emptyThenHeldBack = 0;
    for (int start = 0; start < 12; ++start) {
        TwoSheets all, close;
        constexpr double reach = 1.7;
        const double lift = 0.9 + 0.05 * start;
        for (TwoSheets* sheets : {&all, &close})
            for (std::size_t i = 0; i < sheets->cloth.at.size(); ++i)
                if (sheets->cloth.panelOf[i] == 1) sheets->cloth.at[i].y += lift;
        for (int round = 0; round < 60; ++round) {
            std::vector<Vec3> by(all.cloth.at.size());
            for (std::size_t i = 0; i < by.size(); ++i) {
                const double far = random() % 40 == 0 ? 0.4 : 0.03;
                by[i] = Vec3{part() - 0.5, part() - 0.5, part() - 0.5} * far + Vec3{0.0, all.cloth.panelOf[i] == 1 ? -0.04 : 0.02, 0.0};
            }
            for (TwoSheets* sheets : {&all, &close}) {
                Particles& cloth = sheets->cloth;
                SelfContact& contact = sheets->contact;
                if (contact.isOld(cloth, touching)) {
                    contact.enclose(cloth);
                    if (sheets == &all) contact.find(cloth, reach);
                    else contact.find(cloth, reach, touching);
                    contact.list(cloth, reach);
                }
                contact.findCrossings(cloth);
                contact.moveOut(cloth);
                contact.measureRoom(cloth, touching);
                for (std::size_t i = 0; i < by.size(); ++i) cloth.at[i] = cloth.at[i] + by[i];
                const std::vector<Vec3> meant = cloth.at;
                contact.keepInRoom(cloth);
                contact.pushApart(cloth);
                const bool heldBack = !std::ranges::equal(cloth.at, meant, [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; });
                if (sheets == &close && contact.pairs().empty() && heldBack) ++emptyThenHeldBack;
            }
            REQUIRE((all.contact.pairs().size() >= close.contact.pairs().size()));
            REQUIRE(std::ranges::equal(all.cloth.at, close.cloth.at, [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }));
        }
    }
    EXPECT((emptyThenHeldBack > 0), "cloth is held back also where nothing was close enough to be listed");
}

TEST_CASE("a corner that has next to no share of a contact is not thrown by it")
{
    // Everything stands still but one corner of the upper sheet. It lies nearer to the lower than they may touch, and a
    // particle of the lower lies almost under the corner beside the free one.
    TwoSheets sheets;
    Particles& cloth = sheets.cloth;
    const std::size_t free = across * across + (across / 2) * across + across / 2;
    for (std::size_t i = 0; i < cloth.at.size(); ++i) {
        cloth.lightness[i] = i == free ? 1.0 : 0.0;
        if (cloth.panelOf[i] == 1) cloth.at[i] = {cloth.flat[i].x - 0.002, 0.8 * touching, cloth.flat[i].y - 0.001};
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
