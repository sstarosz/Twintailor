// Unit tests of TableGuides.cpp: the guides where the table has them, and the one a click takes.

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/TableGuides.h"

using namespace twintailor;
using namespace twintailor::session;

// #99
TEST_CASE("a guide lies on the table as its panel does: turned and moved, with its name and how far it is")
{
    Document doc;
    const Param down = doc.add(Parameter{.name = "down", .value = 25});
    const PanelId plain = doc.add(Panel{.name = "plain", .at = {100, 0}});
    doc.add(plain, Rect{.width = 40_cm, .height = 60_cm});
    const PanelId turned90 = doc.add(Panel{.name = "turned", .at = {0, 200}, .angle = 90.0});
    doc.add(turned90, Rect{.width = 40_cm, .height = 60_cm});
    const GuideId knee = doc.add(Guide{.name = "knee", .distance = down, .panels = {plain, turned90}});
    const std::vector<TableGuide> guides = tableGuides(doc, evaluate(doc));
    REQUIRE(guides.size() == 2);
    EXPECT((guides[0].guide == knee && guides[0].panel == plain && guides[0].label == "knee  25 cm"), "the name and the distance, which a formula may give");
    EXPECT((guides[0].start.y == 35.0 && guides[0].end.y == 35.0 && guides[0].start.x < 100.0 && guides[0].end.x > 140.0), "level, across the panel where the table has it");
    EXPECT((std::abs(guides[1].start.x - guides[1].end.x) < 1e-9), "on a panel turned a quarter it is upright on the table");
}

// #99
TEST_CASE("a click takes the nearest guide within reach, along its length; a guide that cannot be placed is not on the table")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "leg"});
    doc.add(panel, Rect{.width = 40_cm, .height = 60_cm});
    const GuideId high = doc.add(Guide{.name = "high", .distance = 10_cm, .panels = {panel}});
    const GuideId low = doc.add(Guide{.name = "low", .distance = 30_cm, .panels = {panel}});
    const GuideId broken = doc.add(Guide{.name = "broken", .from = PanelSide::Left, .distance = 5_cm, .panels = {panel}});
    const std::vector<TableGuide> guides = tableGuides(doc, evaluate(doc));
    EXPECT(guides.size() == 2, "the broken one is not drawn");
    EXPECT((guideAt(guides, {20, 49}, 1.5) && guideAt(guides, {20, 49}, 1.5)->guide == high), "a click near the high line takes it");
    EXPECT((guideAt(guides, {20, 31}, 1.5) && guideAt(guides, {20, 31}, 1.5)->guide == low), "and the low line");
    EXPECT(!guideAt(guides, {20, 40}, 1.5), "between them, out of reach, none");
    EXPECT(!guideAt(guides, {60, 50}, 1.5), "beyond the end of a line, none");
    (void)broken;
}
