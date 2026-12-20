#include <catch2/catch_test_macros.hpp>

#include "../../src/xpbd/FlatCloth.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

TEST_CASE("things of each panel lie one panel after another, and a panel with none has an empty list")
{
    ByPanel<int> numbers;
    numbers.add(0, 1);
    numbers.add(0, 2);
    numbers.add(2, 3);
    EXPECT((numbers.of(0).size() == 2 && numbers.of(0)[1] == 2), "the first panel has two");
    EXPECT(numbers.of(1).empty(), "the one passed over has none");
    EXPECT((numbers.of(2).size() == 1 && numbers.of(2)[0] == 3), "the third has its own");
    EXPECT(numbers.of(3).empty(), "nor has one after the last");
    EXPECT((numbers.all().size() == 3), "together they are three");
}

TEST_CASE("a panel has particles when it has triangles and a place for each of them")
{
    PanelMesh sheet;
    sheet.points = {{0, 0}, {1, 0}, {0, 1}};
    sheet.triangles = {{0, 1, 2}};
    PanelMesh empty;
    empty.points = sheet.points;
    const std::vector<Vec3> places(3);
    ClothMesh mesh;
    mesh.panels = {empty, sheet, sheet, sheet};
    const FlatCloth cut(mesh, {places, places, std::vector<Vec3>(2), places});
    EXPECT(!cut.has(0), "one without triangles has none");
    EXPECT(!cut.has(2), "nor has one with too few places");
    EXPECT(!cut.has(9), "nor one that is not there");
    EXPECT((cut.panels == std::vector<uint32_t>{1, 3}), "the others have");
    EXPECT((cut.of(3).first == 3 && cut.of(3).last == 6), "the second of them comes after the first");
    EXPECT((cut.size() == 6 && cut.panelOf[4] == 3), "and each particle knows its panel");
}

TEST_CASE("the sides of two triangles are five: one they share and four on the outline")
{
    const std::vector<std::array<uint32_t, 3>> triangles{{0, 1, 2}, {0, 2, 3}};
    const Sides sides = sidesOf(triangles);
    EXPECT((sides.all.size() == 5 && sides.outline.size() == 4), "five sides, four outside");
    REQUIRE(sides.shared.size() == 1);
    EXPECT((sides.shared[0].one == Side{2, 0, 1} && sides.shared[0].other == Side{0, 2, 3}), "each triangle has the shared one its own way, with its own far corner");
}
