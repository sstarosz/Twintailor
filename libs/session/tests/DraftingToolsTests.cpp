// Unit tests of DraftingTools.cpp: what the tools of the table draw, cut and sew.

#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Drafting.h"
#include "DraftingHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

TEST_CASE("bending a mirrored edge bends its original; a line may not cross the mirror")
{
    Half half;
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.tool = Tool::Curve;
    drafting.handle(session, BendEdge{half.panel, half.fold.image(half.rect.right())});
    EXPECT((drafting.tool == Tool::Select && count<Bezier>(session.document(), half.panel) == 1 && last<Bezier>(session.document(), half.panel).edge == half.rect.right()), "the original edge is made a curve");
    EXPECT((session.editor().shapes()[half.panel].edge(half.fold.image(half.rect.right())).cubic.has_value()), "so both sides are curves");

    const Outcome across = drafting.handle(session, DrawLine{half.panel, {half.rect.bottom(), 0.5, {}}, {half.fold.image(half.rect.bottom()), 0.5, {}}});
    EXPECT((across.refused && !across.notice.empty() && count<LineBetween>(session.document(), half.panel) == 0), "a line from one half to the other is refused, with why");
}

TEST_CASE("bending an arc follows it; a whole circle has no ends to bend between")
{
    Document doc;
    const PanelId slice = doc.add(Panel{.name = "slice"});
    const OpRef<Circle> quarter = doc.add(slice, Circle{.radius = 20_cm, .sweep = 90_deg});
    const PanelId whole = doc.add(Panel{.name = "whole"});
    const OpRef<Circle> circle = doc.add(whole, Circle{.radius = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const double arcBefore = session.editor().shapes()[slice].length(quarter.arc());
    drafting.handle(session, BendEdge{slice, quarter.arc()});
    const Pattern& bent = session.editor().shapes()[slice];
    EXPECT((count<Bezier>(session.document(), slice) == 1 && bent.edge(quarter.arc()).cubic.has_value()), "an arc becomes a free curve");
    EXPECT((std::abs(bent.length(quarter.arc()) - arcBefore) < 0.02 * arcBefore), "that follows the arc it replaced");

    const Outcome refused = drafting.handle(session, BendEdge{whole, circle.arc()});
    EXPECT((!refused.notice.empty() && count<Bezier>(session.document(), whole) == 0), "a whole circle is left as it is, and says why");
    drag(drafting, session, MoveCorner{whole, circle.start(), {}, DragPhase::Begin}, 3.0, 0.0);
    EXPECT((count<AdjustPoint>(session.document(), whole) == 0 && session.editor().shapes().ok()), "its only point stays put");
}

TEST_CASE("two edges are sewn once; a locked corner says why, and a length that follows its corners is given a setting")
{
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 20_cm});
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = width, .height = 10_cm});
    const PanelId back = doc.add(Panel{.name = "back", .at = {30, 0}});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SewEdges{{front, frontRect.right()}, {back, backRect.left()}});
    EXPECT((session.document().seams().size() == 1 && session.editor().shapes().seams.front().sewn()), "two edges are sewn");
    const Outcome again = drafting.handle(session, SewEdges{{back, backRect.left()}, {front, frontRect.right()}});
    EXPECT((session.document().seams().size() == 1 && !again.notice.empty()), "the same two, either way round, are not sewn twice");
    EXPECT((again.refused), "and it is marked as refused");

    const Outcome locked = drafting.handle(session, MoveCorner{front, frontRect.bottomRight(), {}, DragPhase::Begin});
    EXPECT((count<AdjustPoint>(session.document(), front) == 0 && locked.notice.find("formula") != std::string::npos), "a corner a formula places is locked, and says so");

    const Outcome typed = drafting.handle(session, EditLength{back, backRect.bottom()});
    EXPECT((typed.typeLength && typed.typeLength->operation == OpId(backRect)), "a rectangle's width is a setting to type");
    drag(drafting, session, MoveCorner{back, backRect.bottomRight(), {}, DragPhase::Begin}, 2.0, 0.0);
    const Outcome moved = drafting.handle(session, EditLength{back, backRect.bottom()});
    EXPECT((moved.typeLength && !(moved.typeLength->operation == OpId(backRect)) && count<SetLength>(session.document(), back) == 1),
           "once a corner was dragged the length follows the corners: the edge is given a length of its own to type");
}

TEST_CASE("two edges are sewn so that the ends nearest the two clicks meet")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId back = doc.add(Panel{.name = "back", .at = {30, 0}});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    // The front's right edge runs up, the back's left edge down: their starts are at opposite heights.
    const auto sewn = [&](double frontAt, double backAt) {
        Session session(doc, Threading::OneStepPerAdvance);
        Drafting drafting;
        drafting.handle(session, SewEdges{{front, frontRect.right()}, {back, backRect.left()}, frontAt, backAt});
        REQUIRE(session.document().seams().size() == 1);
        return session.document().get(session.document().seams().front()).reversed;
    };
    EXPECT(!sewn(0.1, 0.9), "both clicked near the bottom: the start of one to the end of the other");
    EXPECT(!sewn(0.9, 0.1), "both near the top: the same seam");
    EXPECT(sewn(0.1, 0.1), "one near the bottom, the other near the top: start to start, which twists these two");
    EXPECT(sewn(0.9, 0.9), "and the other way round");
    EXPECT((!sewn(0.49, 0.51) && sewn(0.49, 0.49)), "each click counts for the half it is in");
    EXPECT((sewsReversed(0.2, 0.3) && !sewsReversed(0.2, 0.7)), "which is what a view shows before the second click");
}

TEST_CASE("Drafting keeps the tool in use; a drawing tool that has done its work goes back to Select")
{
    Document doc;
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    EXPECT((drafting.tool == Tool::Select), "it starts with Select");
    EXPECT((!gizmoOf(Tool::Select) && gizmoOf(Tool::Move) == GizmoMode::Move && gizmoOf(Tool::Rotate) == GizmoMode::Rotate &&
            gizmoOf(Tool::Scale) == GizmoMode::Scale && !gizmoOf(Tool::Rectangle)),
           "W, E and R show their gizmo; Select and the drawing tools none");
    drafting.tool = Tool::Rectangle;
    drafting.handle(session, DrawRect{{0, 0}, 20, 10});
    EXPECT((drafting.tool == Tool::Select && drafting.selection.panel.has_value()), "a rectangle drawn, the new panel is selected with Select");
    drafting.tool = Tool::Rotate;
    drafting.handle(session, SelectPanel{std::nullopt});
    EXPECT((drafting.tool == Tool::Rotate), "selecting keeps the tool");
}

// #250
TEST_CASE("with the Measure tool a click on the body measures it; a measurement placed again keeps its name")
{
    Document doc;
    // One flat piece of surface is enough to be laid a tape round.
    doc.setAvatar(std::make_shared<const Avatar>(Avatar{.name = "flat.obj", .surface = {.points = {{0, 50, 0}, {10, 50, 0}, {0, 50, 10}, {0, 70, 0}},
                                                                                  .triangles = {{0, 1, 2}, {0, 3, 1}, {0, 2, 3}, {1, 3, 2}}}}));
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Measure);
    const Outcome beside = drafting.handle(session, MeasureAt{std::nullopt});
    EXPECT((beside.notice.find("Click the body") != std::string::npos && session.document().measurements().empty()), "beside the body, it says what to click");

    const SurfaceSpot side{1, 0.3, 0.3};
    const Outcome done = drafting.handle(session, MeasureAt{side});
    REQUIRE(session.document().measurements().size() == 1);
    const MeasurementId id = session.document().measurements().front();
    EXPECT((done.notice.find("measure1") != std::string::npos && done.notice.find("round, level") != std::string::npos), "it says how far round");
    EXPECT(drafting.tool == Tool::Measure, "and goes on measuring");

    drafting.use(Tool::Select);
    drafting.handle(session, PlaceAgain{id});
    EXPECT(drafting.tool == Tool::Measure, "placing again chooses the tool");
    drafting.handle(session, MeasureAt{side, TapeLie::Across});
    EXPECT((session.document().measurements().size() == 1 && session.document().get(id).lie == TapeLie::Across), "the next click places that one");
    drafting.handle(session, MeasureAt{side});
    EXPECT(session.document().measurements().size() == 2, "and the click after it makes a new one");

    drafting.handle(session, PlaceAgain{id});
    drafting.use(Tool::Measure);
    drafting.handle(session, MeasureAt{side});
    EXPECT(session.document().measurements().size() == 3, "the tool chosen anew drops what was to be placed");
}

TEST_CASE("with the Measure tool a drag in 3D neither pulls nor carries")
{
    static_assert(clothDrag(Tool::Measure, true, true, true) == ClothDrag::Nothing);
    static_assert(clothDrag(Tool::Select, true, true, false) == ClothDrag::Pull);
}
