// Unit tests of Drags.cpp: what a drag of corners and handles comes to.

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Drags.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/CornerCommands.h"

using namespace twintailor;
using namespace twintailor::session;

TEST_CASE("a dragged corner moves in its panel's own coordinates, and counts once")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "turned", .angle = 90.0});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const auto moving = movableCorners(doc, evaluate(doc), {{panel, rect.topRight()}, {panel, rect.topRight()}}, {0.0, 1.0});
    REQUIRE(moving);
    REQUIRE(moving->size() == 1);
    EXPECT_NEAR(moving->front().by.x, 1.0, "up the table is along x of a panel turned a quarter");
    EXPECT_NEAR(moving->front().by.y, 0.0, "and not along y");
}

TEST_CASE("an instance's corner that its source moves is left out")
{
    Document doc;
    const PanelId source = doc.add(Panel{.name = "source"});
    const OpRef<Rect> rect = doc.add(source, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId follower = doc.add(Panel{.name = "follower"});
    doc.add(follower, Instance{.source = source});
    const auto moving = movableCorners(doc, evaluate(doc), {{follower, rect.topRight()}, {source, rect.topRight()}}, {1.0, 0.0});
    REQUIRE(moving);
    REQUIRE(moving->size() == 1);
    EXPECT(moving->front().panel == source, "the source moves, and the instance follows it");
}

TEST_CASE("with every corner placed by a formula there is why, and with no such corner nothing to say")
{
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "band"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = waist / 2, .height = 4_cm});
    const auto locked = movableCorners(doc, evaluate(doc), {{panel, rect.topRight()}}, {1.0, 0.0});
    REQUIRE(!locked);
    EXPECT(locked.error().find("formula") != std::string::npos, "it says a formula is why");

    const auto none = movableCorners(doc, evaluate(doc), {}, {1.0, 0.0});
    REQUIRE(!none);
    EXPECT(none.error().empty(), "there was no corner to speak of");
}

TEST_CASE("the free curve that shapes an edge is the last one that is switched on")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "curved"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    EXPECT(!curveOf(doc, panel, rect.top()), "a straight edge has none");
    const OpRef<Bezier> first = doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {0_cm, 1_cm}, .endHandle = {0_cm, 1_cm}});
    const OpRef<Bezier> second = doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {0_cm, 2_cm}, .endHandle = {0_cm, 2_cm}});
    EXPECT(curveOf(doc, panel, rect.top()).value().id == second.id, "the last one wins");
    doc.setEnabled(second, false);
    EXPECT(curveOf(doc, panel, rect.top()).value().id == first.id, "one that is switched off is passed over");
}
