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

    const Outcome across = drafting.handle(session, DrawLine{half.panel, OutlinePoint{half.rect.bottom(), 0.5, {}}, OutlinePoint{half.fold.image(half.rect.bottom()), 0.5, {}}});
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

// #250
TEST_CASE("with the Measure along tool two clicks measure the way along the skin; Ctrl goes on through more spots; Escape starts again")
{
    Document doc;
    doc.setAvatar(std::make_shared<const Avatar>(Avatar{.name = "flat.obj", .surface = {.points = {{0, 50, 0}, {10, 50, 0}, {0, 50, 10}, {0, 70, 0}},
                                                                                  .triangles = {{0, 1, 2}, {0, 3, 1}, {0, 2, 3}, {1, 3, 2}}}}));
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::MeasureAlong);
    const SurfaceSpot first{0, 0.3, 0.3}, second{1, 0.3, 0.3}, third{2, 0.3, 0.3};
    const auto click = [&](const SurfaceSpot& at, bool more = false) { return drafting.handle(session, MeasureAt{at, TapeLie::Along, more}); };
    EXPECT(click(first).notice.find("1 spot so far") != std::string::npos, "the first click waits for the last");
    EXPECT((session.document().measurements().empty() && drafting.spotsSoFar().size() == 1), "it makes nothing yet");
    EXPECT(click(second, true).notice.find("2 spots so far") != std::string::npos, "Ctrl-click goes on through another");
    EXPECT((session.document().measurements().empty() && drafting.spotsSoFar().size() == 2), "still nothing");
    drafting.handle(session, CancelDrag{});
    EXPECT((drafting.spotsSoFar().empty() && session.document().measurements().empty()), "Escape gives the spots up");

    click(first);
    const Outcome done = click(second);
    REQUIRE(session.document().measurements().size() == 1);
    const MeasurementId id = session.document().measurements().front();
    const Measurement& made = session.document().get(id);
    EXPECT((made.lie == TapeLie::Along && made.spots == std::vector<SurfaceSpot>{first, second} && made.length > 0.0), "the second click makes it");
    EXPECT((done.notice.find("measure1") != std::string::npos && done.notice.find("along the skin through 2 spots") != std::string::npos), "and says how far it is");
    EXPECT((drafting.spotsSoFar().empty() && drafting.tool == Tool::MeasureAlong), "the tool goes on measuring, from the first spot");

    click(first);
    click(second, true);
    click(third);
    REQUIRE(session.document().measurements().size() == 2);
    EXPECT(session.document().get(session.document().measurements().back()).spots.size() == 3, "through three spots with a Ctrl-click between");

    drafting.use(Tool::Select);
    drafting.handle(session, PlaceAgain{id});
    EXPECT(drafting.tool == Tool::MeasureAlong, "placing an along measurement again chooses the tool that lays it");
    click(third);
    click(first);
    EXPECT((session.document().measurements().size() == 2 && session.document().get(id).spots == std::vector<SurfaceSpot>{third, first}), "two clicks place that one");

    click(first);
    drafting.use(Tool::Measure);
    EXPECT(drafting.spotsSoFar().empty(), "another tool drops the spots clicked");
    static_assert(measuring(Tool::Measure) && measuring(Tool::MeasureAlong) && !measuring(Tool::Pull));
    static_assert(clothDrag(Tool::MeasureAlong, true, true, true) == ClothDrag::Nothing);
}

TEST_CASE("a click inside a panel on the table starts or ends a line there, as an offset from a corner, in the panel's own axes")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "turned", .at = {40, 10}, .angle = 90.0});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Line);
    // The panel is turned a quarter: its own (12, 5) lies at (40 - 5, 10 + 12) on the table.
    const Outcome line = drafting.handle(session, DrawLine{panel, Vec2{35.0, 22.0}, rect.topRight()});
    REQUIRE((!line.refused && count<LineBetween>(session.document(), panel) == 1));
    const InternalLine& drawn = session.editor().shapes()[panel].lines.front();
    EXPECT_NEAR((drawn.start.x), (12.0), "in the panel's own coordinates, across");
    EXPECT_NEAR((drawn.start.y), (5.0), "and up");
    EXPECT((count<AddPoint>(session.document(), panel) == 0), "one layer, no corner added");

    const Outcome onward = drafting.handle(session, DrawLine{panel, session.editor().shapes()[panel].lines.front().startCorner.value(), OutlinePoint{rect.top(), 0.5, {}}});
    EXPECT((!onward.refused && session.editor().shapes()[panel].lines.size() == 2 && session.editor().shapes()[panel].vertices.size() == 5),
           "a line from the end of the first to a place on an edge, which gets a corner");
}

TEST_CASE("the Extend tool carries the end of a line on to an edge, keeps its tool, and says when the edge was sewn or never met")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = rect.bottomLeft(), .toOffset = {10_cm, 5_cm}});
    const PanelId other = doc.add(Panel{.name = "other"});
    const OpRef<Rect> second = doc.add(other, Rect{.width = 20_cm, .height = 10_cm});
    doc.add(Seam{.a = {panel, rect.right()}, .b = {other, second.right()}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Extend);

    const Outcome never = drafting.handle(session, ExtendLineTo{panel, line.line(), true, rect.top()});
    EXPECT((never.refused && never.notice.find("never meets") != std::string::npos), "an edge it never meets is refused, with why");
    const Outcome done = drafting.handle(session, ExtendLineTo{panel, line.line(), true, rect.right()});
    EXPECT((!done.refused && std::abs(session.editor().shapes()[panel].line(line.line()).end.x - 20.0) < 1e-9), "the end goes on to the edge");
    EXPECT((done.notice.find("sewn") != std::string::npos), "and a sewn edge is told that its seam now sews only the part before the new corner");
    EXPECT((drafting.tool == Tool::Extend), "the tool stays for the next line");
}

TEST_CASE("the Curve tool bends a line a little, a drag of its handle shapes it as one undo step, and a formula's bulge is not dragged")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "box", .at = {10, 0}});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = rect.bottomLeft(), .toOffset = {16_cm, 5_cm}});
    const Param amount = doc.add(Parameter{.name = "amount", .value = 1_cm});
    const OpRef<LineBetween> driven = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {4_cm, 8_cm}, .to = rect.bottomLeft(), .toOffset = {16_cm, 8_cm}, .bulge = amount});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto bulge = [&](OpRef<LineBetween> of) { return session.editor().shapes()[panel].line(of.line()).bulge; };

    drafting.use(Tool::Curve);
    const Outcome first = drafting.handle(session, BendLineAt{panel, line.line()});
    EXPECT((!first.refused && drafting.tool == Tool::Select && std::abs(bulge(line) - 2.0) < 1e-9), "a click bends it a gentle sixth of its length, and Select is back for the handle");
    const Outcome again = drafting.handle(session, BendLineAt{panel, line.line()});
    EXPECT((!again.notice.empty() && std::abs(bulge(line) - 2.0) < 1e-9), "a second click says to drag the handle and bends it no more");

    // The line's middle is at (10 + 10, 5) on the table; the pointer goes 3 cm below it.
    const auto pull = [&](DragPhase phase, double down, LineRef which) { return drafting.handle(session, MoveLineBend{panel, which, Vec2{20.0, 5.0 - down}, phase}); };
    pull(DragPhase::Begin, 0.0, line.line());
    pull(DragPhase::Continue, 3.0, line.line());
    pull(DragPhase::End, 3.0, line.line());
    EXPECT_NEAR((bulge(line)), (3.0), "the drag bends the line through the pointer");
    EXPECT((session.undo() && std::abs(bulge(line) - 2.0) < 1e-9), "and is one undo step");

    const Outcome locked = pull(DragPhase::Begin, 0.0, driven.line());
    pull(DragPhase::Continue, 3.0, driven.line());
    pull(DragPhase::End, 3.0, driven.line());
    EXPECT((!locked.notice.empty() && std::abs(bulge(driven) - 1.0) < 1e-9), "a bulge a formula gives stays, and says why");
}

TEST_CASE("the Curve tool bends a line near an edge less than usual, so that it stays inside the panel")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const OpRef<LineBetween> low = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {4_cm, 1_cm}, .to = rect.bottomLeft(), .toOffset = {16_cm, 1_cm}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Curve);
    const Outcome bent = drafting.handle(session, BendLineAt{panel, low.line()});
    const double bulge = session.editor().shapes()[panel].line(low.line()).bulge;
    EXPECT((!bent.refused && bulge > 0.4 && bulge < 1.01), "the usual 2 cm would go through the bottom edge, so it is bent 1 cm");
}
