// Unit tests of DraftingGuides.cpp: guides placed with a click and moved by dragging.

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Drafting.h"
#include "DraftingHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

// Two legs side by side on the table: the front at x 0, the back at x 100, each 40 by 60 cm.
struct Legs {
    Document doc;
    PanelId front, back;
    Legs() {
        front = doc.add(Panel{.name = "front", .at = {0, 0}});
        doc.add(front, Rect{.width = 40_cm, .height = 60_cm});
        back = doc.add(Panel{.name = "back", .at = {100, 0}});
        doc.add(back, Rect{.width = 40_cm, .height = 60_cm});
    }
};

} // namespace

// #99
TEST_CASE("a click with the Guide tool makes a level guide at that height on the selected panels, an upright one if asked; the tool stays")
{
    Legs legs;
    Session session(legs.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Guide);
    drafting.handle(session, SelectPanels{{legs.front, legs.back}, Pick::Replace});

    const Outcome made = drafting.handle(session, PlaceGuide{legs.back, {120, 35}, GuideDirection::Level});
    REQUIRE((!made.refused && made.guide.has_value()));
    const Guide& guide = session.document().get(*made.guide);
    EXPECT((guide.panels.size() == 2 && std::ranges::contains(guide.panels, legs.front) && std::ranges::contains(guide.panels, legs.back)), "on both selected panels");
    EXPECT((asNumber(guide.distance) == 25.0 && std::get<PanelSide>(guide.from) == PanelSide::Top && guide.direction == GuideDirection::Level), "25 cm below the top of the panel clicked: 60 - 35");
    EXPECT_NEAR((session.editor().shapes().guidesOn(legs.front).front().at), (35.0), "and so on the other panel too");
    EXPECT((drafting.tool == Tool::Guide && made.notice.find("25 cm") != std::string::npos), "the tool stays for the next line, and the help line says how far");

    const Outcome upright = drafting.handle(session, PlaceGuide{legs.back, {112.57, 35}, GuideDirection::Upright});
    REQUIRE(upright.guide.has_value());
    EXPECT((asNumber(session.document().get(*upright.guide).distance) == 12.6 && std::get<PanelSide>(session.document().get(*upright.guide).from) == PanelSide::Left),
           "12.57 cm in from the left is kept to a tenth: 12.6");
    EXPECT((session.undo() && !session.document().contains(*upright.guide) && session.document().contains(*made.guide)), "each is one undo step");

    drafting.handle(session, SelectPanels{{legs.front}, Pick::Replace});
    const Outcome alone = drafting.handle(session, PlaceGuide{legs.back, {110, 30}, GuideDirection::Level});
    REQUIRE(alone.guide.has_value());
    EXPECT(session.document().get(*alone.guide).panels == std::vector<PanelId>{legs.back}, "a click on a panel that is not selected is for that panel only");
}

// #99
TEST_CASE("dragging a guide moves it in one undo step; a distance a formula gives is refused, with why")
{
    Legs legs;
    Document& doc = legs.doc;
    const Param hipDepth = doc.add(Parameter{.name = "hip_depth", .value = 20});
    const GuideId hip = doc.add(Guide{.name = "hip", .distance = 20_cm, .panels = {legs.front, legs.back}});
    const GuideId knee = doc.add(Guide{.name = "knee", .from = hip, .distance = 25_cm, .panels = {legs.front, legs.back}});
    const GuideId driven = doc.add(Guide{.name = "driven", .distance = hipDepth, .panels = {legs.front}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    // The hip line is at 40 cm up; the pointer takes it to 30.
    drafting.handle(session, DragGuide{hip, legs.front, {20, 40}, DragPhase::Begin});
    drafting.handle(session, DragGuide{hip, legs.front, {20, 34}, DragPhase::Continue});
    const Outcome last = drafting.handle(session, DragGuide{hip, legs.front, {20, 30.04}, DragPhase::Continue});
    EXPECT(!last.refused, "dragged");
    drafting.handle(session, DragGuide{hip, legs.front, {20, 30.04}, DragPhase::End});
    EXPECT((asNumber(session.document().get(hip).distance) == 30.0), "30 cm below the top now, kept to a tenth");
    EXPECT_NEAR((session.editor().shapes().guidesOn(legs.back).front().at), (30.0), "on the back too: it is one guide");
    EXPECT((session.undo() && asNumber(session.document().get(hip).distance) == 20.0), "the whole drag is one undo step");
    EXPECT((session.redo() && asNumber(session.document().get(hip).distance) == 30.0), "and redo does it again");

    // One that hangs on another moves its own distance only.
    drafting.handle(session, DragGuide{knee, legs.front, {20, 5}, DragPhase::Begin});
    drafting.handle(session, DragGuide{knee, legs.front, {20, 10}, DragPhase::Continue});
    drafting.handle(session, DragGuide{knee, legs.front, {20, 10}, DragPhase::End});
    EXPECT((asNumber(session.document().get(knee).distance) == 20.0 && asNumber(session.document().get(hip).distance) == 30.0), "the knee line is 20 below the hip line: 30 - 10");

    const Outcome refused = drafting.handle(session, DragGuide{driven, legs.front, {20, 10}, DragPhase::Begin});
    EXPECT((refused.refused && refused.notice.find("formula") != std::string::npos), "a distance a formula gives is not dragged: the help line says where to change it");
    drafting.handle(session, DragGuide{driven, legs.front, {20, 10}, DragPhase::End});
    EXPECT(!asNumber(session.document().get(driven).distance).has_value(), "and it is as it was");
}
