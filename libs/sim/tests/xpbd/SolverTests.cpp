// Unit tests of Solver.cpp's SelfContact: how far cloth may go beside other cloth.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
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
        cloth.draped.assign(count, 0);
        cloth.pushedApart.resize(count);
        cloth.pushedOut.resize(count);
        cloth.pressed.resize(count);
        contact.know(cloth, faces);
        contact.lookAmong(cloth, {}, std::vector<char>(count, 0), false);
    }

    // Moves the upper sheet by `by` and the lower by `lower`, as far as there is room.
    void move(Vec3 by, Vec3 lower, bool sewing) {
        if (contact.isOld(cloth, touching)) {
            contact.enclose(cloth);
            contact.find(cloth, 1.0);
            contact.list(cloth, 1.0);
        }
        contact.findCrossings(cloth, sewing);
        contact.measureRoom(cloth, touching, sewing);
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
    for (const bool sewing : {false, true}) {
        TwoSheets one, both;
        one.move({0, -5, 0}, {}, sewing);
        EXPECT((one.lowestAbove() > 0.0), "one sheet thrown at the other stays on its side");
        both.move({0, -5, 0}, {0, 3, 0}, sewing);
        EXPECT((both.lowestAbove() > 0.0), "and so do two thrown at each other");
    }
}

TEST_CASE("cloth pushed past other cloth since room was found is pushed back to the side it was on")
{
    TwoSheets sheets;
    sheets.move({}, {}, false);
    for (std::size_t i = 0; i < sheets.cloth.at.size(); ++i)
        if (sheets.cloth.panelOf[i] == 1) sheets.cloth.at[i].y -= between + 0.02;
    sheets.contact.pushApart(sheets.cloth);
    EXPECT((sheets.lowestAbove() > -0.02), "it is nearer its own side again, and not pushed further through");
}

TEST_CASE("cloth slides along cloth further than it may go towards it")
{
    TwoSheets sheets;
    const std::size_t middle = across * across + (across / 2) * across + across / 2;
    const Vec3 from = sheets.cloth.at[middle];
    sheets.move({1, 0, 0}, {}, false);
    EXPECT((sheets.cloth.at[middle].x - from.x > 0.8 * between), "a sheet close above another slides along it");
}

TEST_CASE("cloth that has room is left where it is, to the last digit")
{
    TwoSheets sheets;
    const Vec3 by{0.0123, 0.0101, 0.0071};
    std::vector<Vec3> meant = sheets.cloth.at;
    for (std::size_t i = 0; i < meant.size(); ++i)
        if (sheets.cloth.panelOf[i] == 1) meant[i] = meant[i] + by;
    sheets.move(by, {}, false);
    EXPECT(std::ranges::equal(sheets.cloth.at, meant, [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }), "nothing is rounded on the way");
}
