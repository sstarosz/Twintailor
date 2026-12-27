#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Drags.h"
#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/session/TableGizmo.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::session::testing {

namespace {

template <class T>
std::size_t count(const Document& doc,
                  PanelId panel) {
    std::size_t n = 0;
    for (const OpId op : doc.operations(panel)) {
        n += std::holds_alternative<T>(doc.get(op));
    }
    return n;
}

template <class T>
const T& last(const Document& doc,
              PanelId panel) {
    const T* found = nullptr;
    for (const OpId op : doc.operations(panel)) {
        if (const T* t = std::get_if<T>(&doc.get(op))) {
            found = t;
        }
    }
    REQUIRE(found != nullptr);
    return *found;
}

// A drag as a window reports it: begun, moved once, ended.
inline void drag(Drafting& drafting,
                 Session& session,
                 auto gesture,
                 double dx,
                 double dy) {
    gesture.by = {}, gesture.phase = DragPhase::Begin;
    drafting.handle(session, gesture);
    gesture.by = {dx, dy}, gesture.phase = DragPhase::Continue;
    drafting.handle(session, gesture);
    gesture.phase = DragPhase::End;
    drafting.handle(session, gesture);
}

// Half of a symmetric panel: a rectangle 10 by 20 cm, mirrored across its left edge.
struct Half {
    Document doc;
    PanelId panel;
    OpRef<Rect> rect;
    OpRef<Mirror> fold;
    Half() {
        panel = doc.add(Panel{.name = "half"});
        rect = doc.add(panel, Rect{.width = 10_cm, .height = 20_cm});
        fold = doc.add(panel, Mirror{.across = rect.left()});
    }
};

// Three panels in a row: 20 by 10 cm each, at x = 0, 40 and 80.
struct Row {
    Document doc;
    PanelId a, b, c;
    Row() {
        a = doc.add(Panel{.name = "a", .at = {0, 0}});
        b = doc.add(Panel{.name = "b", .at = {40, 0}});
        c = doc.add(Panel{.name = "c", .at = {80, 0}});
        for (const PanelId panel : {a, b, c}) {
            doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
        }
    }
};

}  // namespace

}  // namespace twintailor::session::testing

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

TEST_CASE("a drag whose edit something else ended is over until the mouse is pressed again") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto at = [&] { return session.document().get(row.a).at; };
    const auto inSpace = [&] { return session.document().get(row.a).arrangement.at.x; };

    drafting.handle(session, MovePanel{row.a, {0.0, 0.0}, DragPhase::Begin});
    drafting.handle(session, MovePanel{row.a, {5.0, 0.0}, DragPhase::Continue});
    drafting.handle(session, AddBeside{row.c, Follow::Copy});  // something else, while the panel is dragged
    drafting.handle(session, MovePanel{row.a, {6.0, 0.0}, DragPhase::Continue});
    drafting.handle(session, MovePanel{row.a, {7.0, 0.0}, DragPhase::End});
    EXPECT((at().x == 5.0), "on the table: what was dragged stays, and the rest of the drag moves nothing");

    const double before = inSpace();
    drafting.handle(session, MoveInSpace{row.a, {5, 0, 0}, DragPhase::Begin});
    drafting.handle(session, AddBeside{row.c, Follow::Copy});
    drafting.handle(session, MoveInSpace{row.a, {6, 0, 0}, DragPhase::Continue});
    drafting.handle(session, MoveInSpace{row.a, {6, 0, 0}, DragPhase::End});
    EXPECT((inSpace() == before + 5.0), "in space: the way dragged so far is not gone a second time");

    drafting.handle(session, MovePanel{row.a, {5.0, 0.0}, DragPhase::Begin});
    drafting.handle(session, MovePanel{row.a, {9.0, 0.0}, DragPhase::Continue});
    REQUIRE(session.undo());
    drafting.forget(session.document());
    drafting.handle(session, MovePanel{row.a, {12.0, 0.0}, DragPhase::Continue});
    drafting.handle(session, MovePanel{row.a, {12.0, 0.0}, DragPhase::End});
    EXPECT((at().x == 5.0), "an undo ends it too");

    drafting.handle(session, MovePanel{row.a, {5.0, 0.0}, DragPhase::Begin});
    drafting.handle(session, MovePanel{row.a, {8.0, 0.0}, DragPhase::End});
    EXPECT((at().x == 8.0), "pressed again, it drags");
}

TEST_CASE("the spot of the cloth pressed last goes with its panel, and stays while another panel goes") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.setClothSpot(ClothSpot{row.a, {5.0, 5.0}});
    REQUIRE(session.run(DeletePanels{{row.b}}));
    drafting.forget(session.document());
    EXPECT((drafting.clothSpot() == ClothSpot{row.a, {5.0, 5.0}}), "another panel gone leaves the spot where it is");
    REQUIRE(session.run(DeletePanels{{row.a}}));
    drafting.forget(session.document());
    EXPECT((!drafting.clothSpot()), "its own panel gone, the spot goes too");
    REQUIRE(session.undo());
    drafting.forget(session.document());
    EXPECT((!drafting.clothSpot()), "and does not come back with the panel: it is no part of the history");
}

TEST_CASE("a drag taken back leaves nothing to undo or redo, and the rest of it does nothing") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto at = [&] { return session.document().get(row.a).at; };

    drafting.handle(session, MovePanel{row.a, {0.0, 0.0}, DragPhase::Begin});
    drafting.handle(session, MovePanel{row.a, {5.0, 0.0}, DragPhase::Continue});
    drafting.handle(session, CancelDrag{});
    EXPECT((at().x == 0.0 && !session.editor().canUndo() && !session.editor().canRedo()), "the panel is back, and there is no step");
    drafting.handle(session, MovePanel{row.a, {6.0, 0.0}, DragPhase::Continue});
    drafting.handle(session, MovePanel{row.a, {7.0, 0.0}, DragPhase::End});
    EXPECT((at().x == 0.0 && !session.editor().canUndo()), "the rest of the drag does nothing");

    drafting.handle(session, MoveInSpace{row.a, {1, 0, 0}, DragPhase::Begin});
    drafting.handle(session, MoveInSpace{row.a, {2, 0, 0}, DragPhase::End});
    const double moved = session.document().get(row.a).arrangement.at.x;
    drafting.handle(session, CancelDrag{});
    EXPECT((session.document().get(row.a).arrangement.at.x == moved && session.editor().canUndo()), "a drag that has ended stays");

    drafting.handle(session, MovePanel{row.a, {5.0, 0.0}, DragPhase::Begin});
    drafting.handle(session, MovePanel{row.a, {8.0, 0.0}, DragPhase::End});
    EXPECT((at().x == 8.0), "pressed again, it drags");
}

TEST_CASE("a length is typed in one edit: all of it is kept or taken back, and what is done meanwhile stays") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "plain"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto layers = [&] { return session.document().operations(panel).size(); };
    const auto type = [&](const Outcome::LengthField& field, double length) {
        REQUIRE(session.run(drafting.typingIn(session),
                            SetField{.field = OperationField{field.operation, field.field}, .value = Expr(length)}));
    };

    const Outcome made = drafting.handle(session, EditLength{panel, rect.top(), true});
    REQUIRE(made.typeLength.has_value());
    type(*made.typeLength, 20.0);
    drafting.cancelTyping(session);
    EXPECT((layers() == 1 && !session.editor().canUndo() && !session.editor().canRedo()), "taken back, with the length that was made");

    const Outcome again = drafting.handle(session, EditLength{panel, rect.top(), true});
    type(*again.typeLength, 20.0);
    drafting.commitTyping(session);
    EXPECT((layers() == 2 && session.undo() && layers() == 1 && !session.editor().canUndo()), "kept, it is one undo step");

    const Outcome third = drafting.handle(session, EditLength{panel, rect.top(), true});
    drafting.handle(session, AddBeside{panel, Follow::Copy});  // something else, while the length is typed
    type(*third.typeLength, 25.0);
    drafting.cancelTyping(session);
    EXPECT((layers() == 2 && session.document().panels().size() == 2), "the length made before it and the copy stay");
    EXPECT((session.editor().shapes()[panel].length(rect.top()) == 30.0), "what was typed after it is taken back");
}

//----------------------------------------------------------------------------
// What is selected.

TEST_CASE("corners are picked to replace, to add or to toggle what is selected") {
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const CornerRef a = rect.topRight();
    const CornerRef b = rect.bottomRight();
    const CornerRef c = rect.topLeft();
    drafting.handle(session, SelectCorners{{{box, a}}, Pick::Replace});
    drafting.handle(session, SelectCorners{{{box, b}, {box, c}}, Pick::Replace});
    EXPECT((drafting.selection().corners == std::vector<PanelCorner>{{box, b}, {box, c}}), "Replace leaves only what was picked");
    drafting.handle(session, SelectCorners{{{box, b}}, Pick::Add});
    EXPECT((drafting.selection().corners.size() == 2),
           "Add of a corner already selected keeps it: a box over one corner does not take it out");
    drafting.handle(session, SelectCorners{{{box, a}, {box, b}}, Pick::Add});
    EXPECT((drafting.selection().corners == std::vector<PanelCorner>{{box, b}, {box, c}, {box, a}}), "Add joins the new ones");
    drafting.handle(session, SelectCorners{{{box, b}, {box, rect.bottomLeft()}}, Pick::Toggle});
    EXPECT((drafting.selection().corners == std::vector<PanelCorner>{{box, c}, {box, a}, {box, rect.bottomLeft()}}),
           "Toggle takes out the one selected and puts in the other");
}

TEST_CASE("several panels are selected by Add and Toggle; the last one added is the one shown") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanel{row.a});
    drafting.handle(session, SelectCorners{{{row.a, OpRef<Rect>(session.document().operations(row.a)[0]).topRight()}}, Pick::Replace});
    drafting.handle(session, SelectPanel{row.b, Pick::Add});
    EXPECT((drafting.selection().panel == row.b && drafting.selection().others == std::vector<PanelId>{row.a}),
           "Add makes the clicked panel the shown one and keeps the other");
    EXPECT((drafting.selection().corners.empty()), "the corners belonged to the panel that is no longer shown");
    EXPECT((drafting.selection().panels() == std::vector<PanelId>{row.b, row.a} && drafting.selection().has(row.a) &&
            !drafting.selection().has(row.c)),
           "panels() lists the shown one first");

    drafting.handle(session, SelectPanel{row.b, Pick::Add});
    EXPECT((drafting.selection().panels().size() == 2), "Add of a panel already shown changes nothing");
    drafting.handle(session, SelectPanel{row.a, Pick::Toggle});
    EXPECT((drafting.selection().panel == row.b && drafting.selection().others.empty()), "Toggle takes a selected panel out");
    drafting.handle(session, SelectPanel{row.b, Pick::Toggle});
    EXPECT((!drafting.selection().panel && drafting.selection().others.empty()), "and the last one leaves nothing selected");

    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    EXPECT((drafting.selection().panels().size() == 2 && drafting.selection().has(row.a) && drafting.selection().has(row.b)),
           "a box over two panels selects both");
    drafting.handle(session, SelectPanels{{row.c}, Pick::Add});
    EXPECT((drafting.selection().panels().size() == 3), "a box with Add joins what is selected");
    drafting.handle(session, SelectPanels{{row.a}, Pick::Replace});
    EXPECT((drafting.selection().panels() == std::vector<PanelId>{row.a}), "a plain box replaces it");
    drafting.handle(session, SelectPanels{{}, Pick::Replace});
    EXPECT((!drafting.selection().panel && drafting.selection().others.empty()), "a box over nothing chooses nothing");
    drafting.handle(session, SelectPanels{{row.a, PanelId{999}}, Pick::Replace});
    EXPECT((drafting.selection().panels() == std::vector<PanelId>{row.a}), "a panel that does not exist is not selected");

    drafting.handle(session, SelectPanel{row.b});
    EXPECT((drafting.selection().panels() == std::vector<PanelId>{row.b}), "a plain click on a panel replaces the whole selection");
    EXPECT((!session.editor().canUndo()), "selecting changes no document");
}

TEST_CASE("a selected panel that no longer exists is dropped, and another selected one is shown") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b, row.c}, Pick::Replace});
    const PanelId shown = *drafting.selection().panel;
    drafting.handle(session, DeletePanel{shown});
    EXPECT((drafting.selection().panels().size() == 2 && !drafting.selection().has(shown) && drafting.selection().panel.has_value()),
           "a deleted panel leaves the others selected, one of them shown");
    session.undo();
    REQUIRE(tests::change(session, [&](Document& d) { d.remove(row.c); }, {.ifItBreaks = IfItBreaks::Allow}).has_value());
    drafting.forget(session.document());
    EXPECT((!drafting.selection().has(row.c)), "forget drops a panel that is gone from the document");
}

TEST_CASE("a seam is selected instead of panels, and let go of when a panel is selected or it is gone") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const OpRef<Rect> first = doc.add(a, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId b = doc.add(Panel{.name = "b", .at = {40, 0}});
    const OpRef<Rect> second = doc.add(b, Rect{.width = 20_cm, .height = 30_cm});
    const SeamId seam = doc.add(Seam::between({a, first.right()}, {b, second.left()}));
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, SelectPanel{a});
    drafting.handle(session, SelectPanel{b, Pick::Add});
    drafting.handle(session, SelectSeams{{seam}});
    EXPECT((drafting.selection().seams == std::vector<SeamId>{seam} && drafting.selection().panels().empty()), "the seam, and no panel");
    EXPECT(!session.editor().canUndo(), "selecting changes no document");

    drafting.handle(session, SelectPanel{a});
    EXPECT((drafting.selection().seams.empty() && drafting.selection().panel == a), "a panel selected lets the seam go");
    drafting.handle(session, SelectSeams{{seam}});
    drafting.handle(session, SelectPanel{b, Pick::Toggle});
    EXPECT((drafting.selection().seams.empty() && drafting.selection().panel == b), "also one added with Ctrl");
    drafting.handle(session, SelectSeams{{seam}});
    drafting.handle(session, SelectPanel{std::nullopt});
    EXPECT(drafting.selection().seams.empty(), "a click on nothing lets it go");
    drafting.handle(session, SelectSeams{{seam}});
    drafting.handle(session, SelectPanels{{}, Pick::Replace});
    EXPECT(drafting.selection().seams.empty(), "so does a box over nothing");

    drafting.handle(session, SelectSeams{{seam}});
    REQUIRE(tests::change(session, [&](Document& d) { d.remove(seam); }, {.ifItBreaks = IfItBreaks::Allow}));
    drafting.forget(session.document());
    EXPECT(drafting.selection().seams.empty(), "a seam that is gone is not selected");
    drafting.handle(session, SelectSeams{{seam}});
    EXPECT(drafting.selection().seams.empty(), "and cannot be");
}

TEST_CASE("selected corners stay with their panel: work on another panel lets go of them") {
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 10_cm, .height = 10_cm});
    const PanelId right = doc.add(Panel{.name = "right", .at = {30, 0}});
    const OpRef<Rect> rect = doc.add(right, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<Line> line = doc.add(right, Line{.from = rect.bottomLeft(), .angle = 45_deg});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto withCorners = [&] { drafting.handle(session, SelectCorners{{{left, leftRect.topRight()}}, Pick::Replace}); };
    const OutlinePoint bottom{.edge = rect.bottom(), .along = 0.5, .position = {}};
    const OutlinePoint top{.edge = rect.top(), .along = 0.5, .position = {}};
    const std::vector<Gesture> work{BendEdge{right, rect.top()},   AddPointOn{right, bottom},
                                    DrawLine{right, bottom, top},  CutAway{right, line.line(), Cut::Side::Left},
                                    SplitAt{right, line.line()},   MirrorAcross{right, rect.left()},
                                    EditLength{right, rect.top()}, UseShapeLength{right, rect.top()}};
    for (const Gesture& gesture : work) {
        withCorners();
        drafting.handle(session, gesture);
        INFO("gesture " << gesture.index());
        EXPECT((drafting.selection().panel == right && drafting.selection().corners.empty()),
               "the panel worked on is shown, with no corners of another");
        EXPECT((drafting.selection().panels() == std::vector<PanelId>{right}), "and it is the one selected, so Delete is about it");
        drafting.cancelTyping(session);
        while (session.undo()) {
        }
    }

    // On a panel that is selected too, the others stay selected.
    drafting.handle(session, SelectPanel{right});
    drafting.handle(session, SelectPanel{left, Pick::Add});
    withCorners();
    drafting.handle(session, AddPointOn{right, bottom});
    EXPECT((drafting.selection().panel == right && drafting.selection().others == std::vector<PanelId>{left} &&
            drafting.selection().corners.empty()),
           "shown in place of the one that was");

    // A corner dragged is a corner of the panel that is shown.
    withCorners();
    drag(drafting, session, MoveCorner{right, rect.bottomRight(), {}, DragPhase::Begin}, 1.0, 0.0);
    EXPECT((drafting.selection().panel == right && drafting.selection().corners == std::vector<PanelCorner>{{right, rect.bottomRight()}}),
           "dragged, it is selected on its panel");
}

// #134
// #204
TEST_CASE(
    "a double-click on a shape's corner asks where it is to be on the table; typed, it is there in one undo step; one a formula places says why") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 20_cm});
    const PanelId front = doc.add(Panel{.name = "front", .at = {100, 50}});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId driven = doc.add(Panel{.name = "driven"});
    const OpRef<Rect> drivenRect = doc.add(driven, Rect{.width = width, .height = 10_cm});
    doc.add(driven, AdjustPoint{.corner = drivenRect.topRight(), .dx = width / 10, .dy = 0_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome asked = drafting.handle(session, EditPoint{front, rect.topRight()});
    REQUIRE(asked.setCorner.has_value());
    const Vec2 was = session.editor().shapes()[front].position(rect.topRight()) + Vec2{100, 50};
    EXPECT((asked.setCorner->panel == front && asked.setCorner->corner == rect.topRight() && length(asked.setCorner->at - was) < 1e-9 &&
            !asked.notice.empty()),
           "it asks for the corner, saying where it is on the table now");
    const Edit typing = drafting.typingIn(session);
    REQUIRE(session.preview(typing, MoveCorners{{PanelCorner{front, rect.topRight()}}, Vec2{125, 64} - asked.setCorner->at}));
    REQUIRE(session.preview(typing, MoveCorners{{PanelCorner{front, rect.topRight()}}, Vec2{123.5, 62} - asked.setCorner->at}));
    drafting.commitTyping(session);
    const Vec2 now = session.editor().shapes()[front].position(rect.topRight()) + Vec2{100, 50};
    EXPECT((std::abs(now.x - 123.5) < 1e-9 && std::abs(now.y - 62.0) < 1e-9), "typed again, it is where it was typed last");
    EXPECT((session.undo() && length(session.editor().shapes()[front].position(rect.topRight()) + Vec2{100, 50} - was) < 1e-9),
           "one undo puts it back");

    const Outcome locked = drafting.handle(session, EditPoint{driven, drivenRect.topRight()});
    EXPECT((locked.refused && !locked.setCorner && locked.notice.contains("width")),
           "a corner a formula places is refused, naming the formula");
}

TEST_CASE(
    "the Point tool adds one Point layer in cm from the nearer corner; a double-click asks for its place; set, then dragged, it is still one layer") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 21_cm, .height = 44.8_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Point);
    // The top runs from the right corner to the left: 0.7 along it is nearer its end.
    const Outcome added = drafting.handle(session, AddPointOn{front, OutlinePoint{.edge = rect.top(), .along = 0.7, .position = {}}});
    EXPECT((!added.refused && !added.setPoint && session.document().operations(front).size() == 2),
           "a click adds the point and asks for nothing");
    const OpRef<AddPoint> point(session.document().operations(front).back());
    const Outcome clicked = drafting.handle(session, EditPoint{front, point.corner()});
    REQUIRE(clicked.setPoint.has_value());
    EXPECT((OpId(clicked.setPoint->layer) == OpId(point) && clicked.setPoint->panel == front),
           "a double-click on the point asks for its place");
    EXPECT((session.document().get(point).measured == AddPoint::Measured::FromEnd), "it is measured from the corner it is nearer to");
    EXPECT_NEAR((*asNumber(session.document().get(point).at.along)), (21.0 * 0.3), "in cm: 6.3 cm from it");
    const std::vector<Field> numbers = fields(session.document().get(point));
    EXPECT((numbers[clicked.setPoint->place.index].label == "From the end" && numbers[clicked.setPoint->moveX.index].label == "Move x" &&
            numbers[clicked.setPoint->moveY.index].label == "Move y"),
           "with the fields of its place and of how far it is moved");

    const Edit typing = drafting.typingIn(session);
    REQUIRE(session.run(typing, SetField{OperationField{point, clicked.setPoint->place}, Expr(8.3_cm)}));
    drafting.commitTyping(session);
    EXPECT_NEAR((session.editor().shapes()[front].position(point.corner()).x), (8.3),
                "typed, the neck point is 8.3 cm from the centre front");

    drag(drafting, session, MoveCorner{front, point.corner(), {}, DragPhase::Begin}, 0.0, -1.0);
    EXPECT((session.document().operations(front).size() == 2), "dragged, the panel still has the rectangle and the one Point layer");
    EXPECT((asNumber(session.document().get(point).offset.y) == -1.0), "whose offset is 1 cm down");

    EXPECT((!drafting.handle(session, EditPoint{front, rect.topLeft()}).setPoint),
           "a shape's own corner has no place on an edge to ask for");

    EXPECT((session.undo() && asNumber(session.document().get(point).offset.y) == 0.0), "undo takes the drag back");
    EXPECT((session.undo() && asNumber(session.document().get(point).at.along) != 8.3 && session.document().operations(front).size() == 2),
           "once more what was typed for it");
    EXPECT((session.undo() && session.document().operations(front).size() == 1), "and a third time the point");
}

// #100
TEST_CASE(
    "the Dart tool puts a dart where an edge is clicked, sewn shut, and asks for its numbers; a double-click on its tip asks again; it is one undo step with them") {
    // A skirt's back: 40 cm at the waist, with a dart 2.5 cm wide and 12 cm long, 9 cm from the side.
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(back, Rect{.width = 40_cm, .height = 30_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Dart);
    const Outcome clicked = drafting.handle(session, AddDartOn{back, OutlinePoint{rect.top(), 9.0 / 40.0}});
    REQUIRE(clicked.setDart.has_value());
    const OpRef<Dart> dart = clicked.setDart->layer;
    EXPECT((OpId(dart) == session.document().operations(back).back() && clicked.setDart->panel == back),
           "the dart added is the one to set");
    EXPECT((drafting.tool() == Tool::Select && !clicked.notice.empty()),
           "the tool has done its work, and the help line says what to do next");
    const std::vector<Field> numbers = fields(session.document().get(dart));
    EXPECT((numbers[clicked.setDart->width.index].label == "Width" && numbers[clicked.setDart->height.index].label == "Height" &&
            numbers[clicked.setDart->depth.index].label == "Depth" && numbers[clicked.setDart->bow.index].label == "Bow"),
           "with the fields of its width, its height, its tip's own depth and its bow");
    EXPECT((session.document().seams().size() == 1), "its legs are sewn to each other");

    const Edit typing = drafting.typingIn(session);
    REQUIRE(session.run(typing, SetField{OperationField{dart, clicked.setDart->width}, Expr(2.5_cm)}));
    REQUIRE(session.run(typing, SetField{OperationField{dart, clicked.setDart->height}, Expr(12_cm)}));
    REQUIRE(session.run(typing, SetDartLegs{dart, Dart::Legs::Concave}));
    drafting.commitTyping(session);
    const Pattern& shape = session.editor().shapes()[back];
    EXPECT_NEAR((shape.position(dart.tip()).y), (18.0), "typed 12 cm deep, its tip is 12 cm under the waist");
    EXPECT_NEAR((length(shape.position(dart.end()) - shape.position(dart.start()))), (2.5), "and it is 2.5 cm wide");
    EXPECT((shape.edge(dart.firstLeg()).arc.has_value()), "with concave legs");

    const Outcome again = drafting.handle(session, EditPoint{back, dart.tip()});
    EXPECT((again.setDart && OpId(again.setDart->layer) == OpId(dart) && !again.setPoint),
           "a double-click on its tip asks for the dart's numbers again");
    EXPECT((drafting.handle(session, EditPoint{back, dart.start()}).setDart.has_value()), "and so does one on an end of its opening");

    EXPECT((session.undo() && count<Dart>(session.document(), back) == 0 && session.document().seams().empty()),
           "one undo takes the dart, its numbers and its seam back");
    drafting.use(Tool::Dart);
    REQUIRE(drafting.handle(session, AddDartOn{back, OutlinePoint{rect.top(), 0.5}}).setDart.has_value());
    drafting.cancelTyping(session);
    EXPECT((count<Dart>(session.document(), back) == 0 && session.document().seams().empty() && !session.editor().canRedo()),
           "Esc takes it back, with nothing left to redo");
}

TEST_CASE(
    "a dart's tip dragged makes it deeper and takes it along its edge; an end of its opening dragged makes it wider; it stays a dart with legs of one length") {
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(back, Rect{.width = 40_cm, .height = 30_cm});
    // The top runs from (40, 30) to (0, 30): 9 cm along it is x = 31.
    const OpRef<Dart> dart = doc.add(back, Dart{.at = {rect.top(), 9_cm}, .width = 2_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto at = [&](const CornerRef& corner) { return session.editor().shapes()[back].position(corner); };
    const auto made = [&]() -> const Dart& { return session.document().get(dart); };
    // How far the tip is from the edge: the height, and the tip's own depth beyond it.
    const auto deep = [&] { return Dart::toTip(*asNumber(made().height), *asNumber(made().depth), false); };

    drag(drafting, session, MoveCorner{back, dart.tip(), {}, DragPhase::Begin}, -3.0, -2.0);
    EXPECT((session.document().operations(back).size() == 2), "the tip dragged 3 cm left and 2 cm down: no layer is added");
    EXPECT_NEAR(deep(), 12.0, "the dart is 2 cm deeper");
    EXPECT((asNumber(made().height) == 10.0 && asNumber(made().depth) == 2.0), "its height stays; the tip's own depth takes the 2 cm");
    EXPECT_NEAR(*asNumber(made().at.along), 12.0, "and 3 cm further along its edge");
    EXPECT_NEAR(at(dart.tip()).x, 28.0, "the tip is where it was dragged to");
    EXPECT_NEAR(at(dart.tip()).y, 18.0, "12 cm under the waist");
    EXPECT_NEAR(session.editor().shapes()[back].length(dart.firstLeg()), session.editor().shapes()[back].length(dart.secondLeg()),
                "its legs are still the same length");

    drag(drafting, session, MoveCorner{back, dart.end(), {}, DragPhase::Begin}, -0.5, 4.0);
    EXPECT_NEAR(*asNumber(made().width), 3.0, "an end of the opening dragged 0.5 cm outwards: the dart is 1 cm wider, about its middle");
    EXPECT_NEAR(at(dart.end()).y, 30.0, "and the end stays on the waist, wherever the mouse went");
    EXPECT_NEAR(at(dart.tip()).x, 28.0, "the tip stays where it is");

    drag(drafting, session, MoveCorner{back, dart.tip(), {}, DragPhase::Begin}, 50.0, 50.0);
    EXPECT((session.editor().shapes().ok()), "dragged far past the corner and out of the panel, the dart is no problem");
    EXPECT_NEAR(*asNumber(made().at.along), 1.6, "it stops where it has room: half its width and a millimetre from the corner");
    EXPECT_NEAR(deep(), 0.1, "and is a millimetre deep at the least");
    EXPECT((session.undo() && deep() == 12.0), "one undo takes a drag back");
}

TEST_CASE(
    "the Dart tool puts a diamond where the inside of a panel is clicked and asks for its numbers; its tip, its tail, an end of its widest place and its foot dragged change the one layer") {
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Dart);
    {
        // Drawn by hand in a session of its own, from 14 cm to 26 cm over the hem.
        Session other(doc, Threading::OneStepPerAdvance);
        Drafting drawing;
        drawing.use(Tool::Dart);
        const Outcome drawn =
            drawing.handle(other, AddDartOn{.panel = back, .at = {}, .inside = Vec2{10.0, 14.0}, .toward = Vec2{10.0, 26.0}});
        REQUIRE(drawn.setDart.has_value());
        const Dart& made = other.document().get(drawn.setDart->layer);
        EXPECT(
            (asNumber(made.fromEdge) == 20.0 && asNumber(made.height) == 12.0 && asNumber(made.depth) == 0.0 && asNumber(made.tail) == 0.0),
            "a dart drawn from one place to another has its tips there: 20 cm in, 12 cm high, half each way, with nothing more of the tip's or the tail's own");
        EXPECT((asNumber(made.width) == 2.0 && asNumber(made.lean) == 0.0 && other.editor().shapes().ok()),
               "2 cm wide, square to the hem, and its card opens");
        other.undo();
        const Outcome leaning =
            drawing.handle(other, AddDartOn{.panel = back, .at = {}, .inside = Vec2{10.0, 10.0}, .toward = Vec2{18.0, 22.0}});
        REQUIRE(leaning.setDart.has_value());
        const Dart& turned = other.document().get(leaning.setDart->layer);
        EXPECT(
            (asNumber(turned.lean) == 33.7 && asNumber(turned.fromEdge) == 16.0 && asNumber(turned.height) == 14.4 &&
             other.editor().shapes().ok()),
            "drawn 8 cm across and 12 cm up it leans 33.7 degrees from square to the hem, towards the hem's end, 16 cm in and 14.4 cm high");
        other.undo();
        const Outcome held = drawing.handle(
            other, AddDartOn{.panel = back, .at = {}, .inside = Vec2{10.0, 10.0}, .toward = Vec2{18.0, 22.0}, .snapping = true});
        REQUIRE(held.setDart.has_value());
        EXPECT((asNumber(other.document().get(held.setDart->layer).lean) == 45.0), "snapping, it leans 45 degrees");
        other.undo();
        const Outcome again =
            drawing.handle(other, AddDartOn{.panel = back, .at = {}, .inside = Vec2{10.0, 10.0}, .toward = Vec2{18.0, 22.0}});
        REQUIRE(again.setDart.has_value());
        EXPECT((length(other.editor().shapes()[back].position(again.setDart->layer.tail()) - Vec2{10.0, 10.0}) < 0.1),
               "its tail is where it was pressed, to a millimetre");
        const Vec2 tip = other.editor().shapes()[back].position(leaning.setDart->layer.tip());
        EXPECT((length(tip - Vec2{18.0, 22.0}) < 0.1), "its tip is where it was let go, to a millimetre");
    }
    const Outcome clicked = drafting.handle(session, AddDartOn{.panel = back, .at = {}, .inside = Vec2{10.0, 20.0}});
    REQUIRE(clicked.setDart.has_value());
    const OpRef<Dart> dart = clicked.setDart->layer;
    const std::vector<Field> numbers = fields(session.document().get(dart));
    EXPECT((numbers[clicked.setDart->fromEdge.index].label == "From edge" && numbers[clicked.setDart->tail.index].label == "Tail"),
           "it asks for how far in from the edge it is and for its tail too");
    drafting.commitTyping(session);
    const auto at = [&](const CornerRef& corner) { return session.editor().shapes()[back].position(corner); };
    const auto made = [&]() -> const Dart& { return session.document().get(dart); };
    // How far the tip and the tail are from the widest place: half the height, and each one's own beyond it.
    const auto deep = [&] { return Dart::toTip(*asNumber(made().height), *asNumber(made().depth), true); };
    const auto tail = [&] { return Dart::toTail(*asNumber(made().height), *asNumber(made().tail)); };
    REQUIRE((session.editor().shapes().ok() && session.document().seams().size() == 1));
    EXPECT((length(at(dart.tip()) - Vec2{10.0, 30.0}) < 1e-9 && length(at(dart.tail()) - Vec2{10.0, 12.0}) < 1e-9),
           "its widest place is where the click was: the tip 10 cm over it, the tail 8 cm under");

    drag(drafting, session, MoveCorner{back, dart.tip(), {}, DragPhase::Begin}, 0.0, 2.0);
    EXPECT((session.document().operations(back).size() == 2), "the tip dragged 2 cm up: no layer is added");
    EXPECT_NEAR(deep(), 12.0, "the dart is 2 cm deeper");
    EXPECT((asNumber(made().lean) == 0.0 && asNumber(made().at.along) == 10.0), "square to the hem as it was, where it was along the hem");

    drag(drafting, session, MoveCorner{back, dart.tail(), {}, DragPhase::Begin}, 5.0, -3.0);
    EXPECT_NEAR(tail(), 11.0, "the tail dragged 3 cm down is 3 cm longer");
    EXPECT_NEAR(at(dart.tail()).x, 10.0, "and stays under the tip, wherever the mouse went");
    drag(drafting, session, MoveCorner{back, dart.tail(), {}, DragPhase::Begin}, 0.0, -30.0);
    EXPECT_NEAR(tail(), 19.9, "dragged past the hem it stops a millimetre from it");
    EXPECT((session.editor().shapes().ok()), "with no problem");

    drag(drafting, session, MoveCorner{back, dart.end(), {}, DragPhase::Begin}, 0.5, 4.0);
    EXPECT_NEAR(*asNumber(made().width), 3.0,
                "an end of the widest place dragged 0.5 cm outwards: the dart is 1 cm wider, about its middle");
    EXPECT_NEAR(*asNumber(made().fromEdge), 24.0, "and dragged 4 cm up, the widest place is 4 cm further from the hem");
    EXPECT_NEAR(at(dart.tip()).y, 36.0, "the tip and the tail go with it");

    drag(drafting, session, MoveCorner{back, dart.foot(), {}, DragPhase::Begin}, -6.0, 9.0);
    EXPECT_NEAR(*asNumber(made().at.along), 4.0, "the foot dragged 6 cm left takes the dart 6 cm along the hem");
    EXPECT_NEAR(at(dart.foot()).y, 0.0, "and stays on the hem");
    EXPECT((session.editor().shapes().ok() && session.editor().shapes()[session.document().seams()[0]].sewn()),
           "it is still a dart, sewn shut");
    EXPECT((session.undo() && asNumber(made().at.along) == 10.0), "one undo takes a drag back");

    // Its widest place is at (10, 24) and its tip 12 cm over that.
    drag(drafting, session, MoveCorner{back, dart.tip(), {}, DragPhase::Begin}, 3.0, -1.0);
    EXPECT((asNumber(made().lean) == 15.3),
           "the tip dragged 3 cm right and 1 cm down leans the dart 15.3 degrees, towards the end of the hem");
    EXPECT_NEAR(deep(), 11.4, "and it is as deep as the tip is far from its widest place, to a millimetre");
    drag(drafting, session, MoveCorner{back, dart.tip(), {}, DragPhase::Begin}, 1.2, 2.0);
    EXPECT((asNumber(made().lean) == 15.3),
           "the tip pulled out along the dart, under 1 cm to the side of its middle line, leaves the lean as it is");
    EXPECT_NEAR(deep(), 13.6, "and only makes it deeper");
    EXPECT((session.undo()), "taken back");
    EXPECT((length(at(dart.tip()) - Vec2{13.0, 35.0}) < 0.1 && asNumber(made().at.along) == 10.0),
           "the tip is where it was dragged to, to a millimetre, and the foot stays");
    EXPECT_NEAR(cross(at(dart.tail()) - Vec2{10.0, 24.0}, at(dart.tip()) - Vec2{10.0, 24.0}), 0.0,
                "the tail is on the same line, the other way");
    drag(drafting, session, MoveCorner{back, dart.tip(), {}, DragPhase::Begin}, -3.0, 1.0);
    EXPECT((asNumber(made().lean) == 0.0), "the tip taken back over the middle of its widest place: the dart is square to the hem");
    EXPECT((session.editor().shapes().ok() && session.editor().shapes()[session.document().seams()[0]].sewn()),
           "it is still a dart, sewn shut");
}

// #346
TEST_CASE(
    "the neck corner on the centre front of a mirrored bodice, dragged sideways and down, moves only down; a move across the line typed for it is refused") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 21_cm, .height = 44.8_cm});
    doc.add(front, Mirror{.across = rect.left()});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drag(drafting, session, MoveCorner{front, rect.topLeft(), {}, DragPhase::Begin}, 3.0, -7.0);
    const Vec2 neck = session.editor().shapes()[front].position(rect.topLeft());
    EXPECT_NEAR(neck.x, 0.0, "dragged 3 cm sideways and 7 cm down, the corner is still on the centre front");
    EXPECT_NEAR(neck.y, 44.8 - 7.0, "7 cm down it");
    EXPECT((session.editor().shapes().ok()), "with no problem");

    const OpRef<AdjustPoint> moved(session.document().operations(front).back());
    const auto typed = session.run(SetField{OperationField{moved, FieldId{0}}, Expr(2_cm)});
    EXPECT((!typed && typed.error().contains("moves only along it")),
           "2 cm across the line typed for it is refused, and says it moves only along the line");
    EXPECT((asNumber(session.document().get(moved).dx) == 0.0), "and it stays on the line");
}

TEST_CASE("seams are selected to replace, to add or to toggle, and Delete removes them all as one undo step") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    const OpRef<Rect> b(row.doc.operations(row.b)[0]);
    const OpRef<Rect> c(row.doc.operations(row.c)[0]);
    const SeamId first = row.doc.add(Seam::between({row.a, a.right()}, {row.b, b.left()}));
    const SeamId second = row.doc.add(Seam::between({row.b, b.right()}, {row.c, c.left()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, SelectSeams{{first}});
    drafting.handle(session, SelectSeams{{first, second}, Pick::Add});
    EXPECT((drafting.selection().seams == std::vector<SeamId>{first, second}), "Add joins the new one and keeps the other");
    drafting.handle(session, SelectSeams{{first}, Pick::Toggle});
    EXPECT((drafting.selection().seams == std::vector<SeamId>{second}), "Toggle takes out the one selected");
    drafting.handle(session, SelectSeams{{first}, Pick::Toggle});
    EXPECT((drafting.selection().seams == std::vector<SeamId>{second, first}), "and puts it back");
    drafting.handle(session, SelectSeams{{}, Pick::Add});
    EXPECT((drafting.selection().seams.size() == 2), "a box with Add over no seam changes nothing");
    drafting.handle(session, SelectSeams{{second, SeamId{999}}});
    EXPECT((drafting.selection().seams == std::vector<SeamId>{second}), "Replace leaves only what was picked and is there");

    drafting.handle(session, SelectSeams{{first}, Pick::Add});
    const Outcome done = drafting.handle(session, DeleteSelection{});
    EXPECT((!done.refused && session.document().seams().empty()), "Delete removes the selected seams");
    EXPECT((drafting.selection().seams.empty() && session.document().panels().size() == 3),
           "nothing is left selected, and the panels stay");
    session.undo();
    EXPECT((session.document().seams().size() == 2 && !session.editor().canUndo()), "one undo step brings both back");

    drafting.handle(session, SelectSeams{{first}});
    drafting.handle(session, DeleteSelection{.wholePanels = true});  // as from the 3D view
    EXPECT((!session.document().contains(first) && session.document().contains(second)), "also when asked to delete whole panels");
}

TEST_CASE("the seam mode lets go of the panels and takes the Select tool; a tool with a gizmo goes back to the panel mode") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    const OpRef<Rect> b(row.doc.operations(row.b)[0]);
    const SeamId seam = row.doc.add(Seam::between({row.a, a.right()}, {row.b, b.left()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    EXPECT(drafting.mode() == SelectionMode::Panel, "a new drafting is in the panel mode");

    drafting.use(Tool::Move);
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, ChooseMode{SelectionMode::Seam});
    EXPECT((drafting.mode() == SelectionMode::Seam && drafting.tool() == Tool::Select), "the seam mode, with the Select tool");
    EXPECT(drafting.selection().panels().empty(), "the panels are let go");

    drafting.handle(session, SelectSeams{{seam}});
    drafting.use(Tool::Sew);
    drafting.use(Tool::Select);
    EXPECT((drafting.mode() == SelectionMode::Seam && drafting.selection().seams.size() == 1),
           "a drawing tool and Select leave the mode and the seam");
    drafting.use(Tool::Rotate);
    EXPECT((drafting.mode() == SelectionMode::Panel && drafting.selection().seams.empty() && drafting.tool() == Tool::Rotate),
           "Rotate works on panels: the panel mode, and the seam is let go");

    drafting.handle(session, SelectSeams{{seam}});  // its row in the Outliner
    drafting.use(Tool::Scale);
    EXPECT(drafting.selection().seams.size() == 1, "in the panel mode already, a seam stays selected");
    drafting.handle(session, ChooseMode{SelectionMode::Panel});
    EXPECT((drafting.selection().seams.empty() && drafting.tool() == Tool::Scale),
           "choosing the panel mode lets the seam go and keeps the tool");
    EXPECT(!session.editor().canUndo(), "no mode changes the document");
}

// #201
TEST_CASE("edges are picked to replace, to add or to toggle what is selected; edges, panels and seams are not selected together") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    const OpRef<Rect> b(row.doc.operations(row.b)[0]);
    const SeamId seam = row.doc.add(Seam::between({row.a, a.right()}, {row.b, b.left()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const PanelEdge top{row.a, a.top()};
    const PanelEdge bottom{row.a, a.bottom()};
    const PanelEdge other{row.b, b.top()};

    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.handle(session, SelectEdges{{top}});
    drafting.handle(session, SelectEdges{{bottom, other}});
    EXPECT((drafting.selection().edges == std::vector<PanelEdge>{bottom, other}), "Replace leaves only what was picked, on any panels");
    drafting.handle(session, SelectEdges{{other, top}, Pick::Add});
    EXPECT((drafting.selection().edges == std::vector<PanelEdge>{bottom, other, top}), "Add joins the new one and keeps the one selected");
    drafting.handle(session, SelectEdges{{other}, Pick::Toggle});
    EXPECT((drafting.selection().edges == std::vector<PanelEdge>{bottom, top}), "Toggle takes out the one selected");
    drafting.handle(session, SelectEdges{{other}, Pick::Toggle});
    EXPECT((drafting.selection().edges == std::vector<PanelEdge>{bottom, top, other}), "and puts it back");
    drafting.handle(session, SelectEdges{{}, Pick::Add});
    EXPECT(drafting.selection().edges.size() == 3, "a box with Add over no edge changes nothing");
    drafting.handle(session, SelectEdges{{top, {PanelId{999}, a.top()}, {row.b, a.top()}}});
    EXPECT((drafting.selection().edges == std::vector<PanelEdge>{top}), "only an edge that is there is picked");

    drafting.handle(session, SelectPanel{row.a});
    EXPECT((drafting.selection().edges.empty() && drafting.selection().panel == row.a), "a panel selected lets the edges go");
    drafting.handle(session, SelectEdges{{top}, Pick::Add});
    EXPECT((!drafting.selection().panel && drafting.selection().edges.size() == 1), "and edges let the panel go");
    drafting.handle(session, SelectSeams{{seam}});
    EXPECT((drafting.selection().edges.empty() && drafting.selection().seams.size() == 1), "as seams do");
    drafting.handle(session, SelectEdges{{top}});
    EXPECT(drafting.selection().seams.empty(), "and the other way round");
    drafting.handle(session, SelectEdges{{}});
    EXPECT(drafting.selection().edges.empty(), "Replace with none chooses nothing");
    EXPECT(!session.editor().canUndo(), "selecting changes nothing");
}

TEST_CASE(
    "the edge mode takes the Select tool and keeps its edges until a gizmo tool or another mode is chosen; Delete does not remove an edge") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Move);
    drafting.handle(session, SelectPanel{row.a});
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    EXPECT((drafting.mode() == SelectionMode::Edge && drafting.tool() == Tool::Select), "the edge mode, with the Select tool");
    EXPECT(drafting.selection().panels().empty(), "the panels are let go");

    drafting.handle(session, SelectEdges{{{row.a, a.top()}}});
    for (const bool wholePanels : {false, true}) {  // from the table and from the 3D view
        const Outcome refused = drafting.handle(session, DeleteSelection{.wholePanels = wholePanels});
        EXPECT((refused.refused && refused.notice.contains("Delete does not remove an edge")), "it says so");
    }
    EXPECT((!session.editor().canUndo() && drafting.selection().edges.size() == 1), "nothing changes, and the edge stays selected");

    drafting.use(Tool::Point);
    EXPECT((drafting.mode() == SelectionMode::Edge && drafting.selection().edges.size() == 1),
           "a drawing tool keeps the mode and the edge");
    drafting.handle(session, ChooseMode{SelectionMode::Seam});
    EXPECT(drafting.selection().edges.empty(), "another mode lets the edge go");
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.handle(session, SelectEdges{{{row.a, a.top()}}});
    drafting.use(Tool::Rotate);
    EXPECT((drafting.mode() == SelectionMode::Panel && drafting.selection().edges.empty()), "Rotate works on panels");
}

TEST_CASE("two selected edges are sewn when the Sew tool is chosen; one is curved, given a length or mirrored across by its tool") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    const OpRef<Rect> b(row.doc.operations(row.b)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const PanelEdge right{row.a, a.right()};
    const PanelEdge left{row.b, b.left()};
    const auto choose = [&](std::vector<PanelEdge> edges, Tool tool) {
        drafting.handle(session, ChooseMode{SelectionMode::Edge});
        drafting.handle(session, SelectEdges{std::move(edges)});
        drafting.use(tool);
        return drafting.onSelectedEdges(session.editor().shapes());
    };

    EXPECT((!choose({right, left}, Tool::Select) && !choose({right, left}, Tool::Curve) && !choose({right, left}, Tool::Point)),
           "Select and Point do nothing, nor Curve to two");
    EXPECT((!choose({right}, Tool::Sew) && !choose({}, Tool::Curve) && !choose({right}, Tool::Point)),
           "Sew needs two edges, and Curve one");

    std::optional<Gesture> act = choose({right, left}, Tool::Sew);
    REQUIRE((act && std::holds_alternative<SewEdges>(*act)));
    Outcome done = drafting.handle(session, *act);
    REQUIRE(session.document().seams().size() == 1);
    const Seam sewn = session.document().get(session.document().seams()[0]);
    EXPECT((sewn == Seam::between(right, left)), "as pieces lying side by side meet");
    EXPECT((!done.refused && done.notice.contains("twist button") && drafting.selection().edges.empty()),
           "it says how to turn it round, and lets the edges go");
    done = drafting.handle(session, *choose({right, left}, Tool::Sew));
    EXPECT((done.refused && drafting.selection().edges.size() == 2), "refused, they stay selected");
    session.undo();

    act = choose({right}, Tool::FreeCurve);
    REQUIRE(act.has_value());
    done = drafting.handle(session, *act);
    EXPECT(count<Bezier>(session.document(), row.a) == 1, "Free curve makes it a free curve");
    EXPECT((drafting.mode() == SelectionMode::Panel && drafting.tool() == Tool::Select && drafting.selection().panel == row.a),
           "in the panel mode, where its handles are dragged");
    EXPECT(done.notice.contains("handles"), "and it says so");
    done = drafting.handle(session, *choose({right}, Tool::FreeCurve));
    EXPECT((count<Bezier>(session.document(), row.a) == 1 && drafting.mode() == SelectionMode::Panel),
           "a free curve already is only shown with its handles");
    session.undo();

    done = drafting.handle(session, *choose({right}, Tool::Curve));
    EXPECT((count<Curve>(session.document(), row.a) == 1 && count<Bezier>(session.document(), row.a) == 0), "Curve bends it into an arc");
    EXPECT((drafting.mode() == SelectionMode::Panel && done.notice.contains("circle")),
           "in the panel mode, where the circle in its middle is dragged, and it says so");
    session.undo();

    act = choose({{row.a, a.top()}}, Tool::Length);
    REQUIRE(act.has_value());
    done = drafting.handle(session, *act);
    EXPECT((done.typeLength && done.typeLength->ownLength && drafting.tool() == Tool::Select), "a length of its own is there to type");
    drafting.commitTyping(session);
    session.undo();

    act = choose({right}, Tool::Mirror);
    REQUIRE(act.has_value());
    done = drafting.handle(session, *act);
    EXPECT((count<Mirror>(session.document(), row.a) == 1 && drafting.selection().panel == row.a && done.notice.contains("Mirrored")),
           "mirrored across it");
}

TEST_CASE("a selected edge that is gone counts for nothing, and a mirror refuses a curved one") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    const OpRef<Rect> b(row.doc.operations(row.b)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.handle(session, SelectEdges{{{row.a, a.right()}, {row.b, b.left()}}});
    drafting.use(Tool::Sew);
    REQUIRE(session.run(DeletePanels{{row.b}}).has_value());
    EXPECT(!drafting.onSelectedEdges(session.editor().shapes()), "one of the two is left: nothing to sew");
    drafting.forget(session.document());
    EXPECT(drafting.selection().edges.size() == 1, "the edge of the panel that is gone is let go");

    REQUIRE(session.run(CurveEdge{row.a, a.right()}).has_value());
    const std::uint64_t before = session.editor().version();
    const Outcome refused = drafting.handle(session, MirrorAcross{row.a, a.right()});
    EXPECT((refused.refused && refused.notice.contains("straight") && session.editor().version() == before),
           "a mirror needs a straight edge");
}

// #271
TEST_CASE("the corner mode selects corners of any panels, and keeps no panel without a corner") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    const OpRef<Rect> b(row.doc.operations(row.b)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Move);
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    EXPECT((drafting.mode() == SelectionMode::Corner && drafting.tool() == Tool::Select), "the corner mode, with the Select tool");
    EXPECT(drafting.selection().panels().empty(), "panels with no corner selected are let go");

    drafting.handle(session, SelectCorners{{{row.a, a.topRight()}}, Pick::Toggle});
    EXPECT((drafting.selection().panel == row.a && drafting.selection().corners == std::vector<PanelCorner>{{row.a, a.topRight()}}),
           "a corner, with its panel");
    drafting.handle(session, SelectCorners{{{row.a, a.topLeft()}}, Pick::Toggle});
    EXPECT(drafting.selection().corners.size() == 2, "another of the same panel joins");
    drafting.handle(session, SelectCorners{{{row.b, b.topLeft()}}, Pick::Toggle});
    EXPECT((drafting.selection().panel == row.b && drafting.selection().corners.size() == 3),
           "one of another panel joins them, and its panel is shown");
    drag(drafting, session, MoveCorner{row.a, a.topLeft(), {}, DragPhase::Begin}, 0.0, 1.0);
    EXPECT((drafting.selection().corners.size() == 3 && drafting.selection().panel == row.a),
           "dragging one of them keeps them all selected");
    EXPECT((count<AdjustPoint>(session.document(), row.a) == 2 && count<AdjustPoint>(session.document(), row.b) == 1),
           "and moves them all");
    EXPECT((session.undo() && count<AdjustPoint>(session.document(), row.b) == 0), "as one undo step");
    drafting.handle(session, ChooseMode{SelectionMode::Panel});
    EXPECT((drafting.selection().panel == row.a && drafting.selection().corners.size() == 2),
           "the panel mode keeps the shown panel's corners only");
    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    drafting.handle(session, SelectCorners{{{row.b, b.topLeft()}}, Pick::Toggle});
    drafting.handle(session, SelectCorners{{{row.b, b.topLeft()}}, Pick::Toggle});
    EXPECT((drafting.selection().panel == row.a && drafting.selection().corners.size() == 2),
           "taken out again, the panel of one still selected is shown");
    drafting.handle(session, SelectCorners{{{row.a, a.topRight()}, {row.a, a.topLeft()}}, Pick::Toggle});
    EXPECT((!drafting.selection().panel && drafting.selection().corners.empty()), "with the last one taken out, nothing is selected");
    const Outcome nothing = drafting.handle(session, DeleteSelection{});
    EXPECT((nothing.refused && session.document().panels().size() == 3), "so Delete removes no panel");

    drafting.handle(session, SelectCorners{{{row.a, a.topRight()}}, Pick::Replace});
    drafting.handle(session, ChooseMode{SelectionMode::Panel});
    EXPECT((drafting.selection().panel == row.a && drafting.selection().corners.size() == 1),
           "the panel mode shows corners, and keeps them");
    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    EXPECT(drafting.selection().corners.size() == 1, "and so does the way back");
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    EXPECT((!drafting.selection().panel && drafting.selection().corners.empty()), "the edge mode does not");
    EXPECT(!session.editor().canUndo(), "selecting changes nothing");

    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    drag(drafting, session, MoveCorner{row.a, a.topRight(), {}, {}}, 1.0, 0.0);
    session.undo();
    drafting.forget(session.document());
    EXPECT((!drafting.selection().panel && drafting.selection().corners.empty()), "undo lets the corners go, and their panel with them");
}

TEST_CASE("in the corner mode a point added is selected, and Delete takes it out and leaves nothing selected") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    drafting.use(Tool::Point);
    drafting.handle(session, AddPointOn{row.a, OutlinePoint{a.top(), 0.5, {10, 10}}});
    REQUIRE(count<AddPoint>(session.document(), row.a) == 1);
    EXPECT((drafting.mode() == SelectionMode::Corner && drafting.tool() == Tool::Select), "the mode has corners, and stays");
    EXPECT((drafting.selection().panel == row.a && drafting.selection().corners.size() == 1), "the new corner is selected");

    drafting.handle(session, DeleteSelection{});
    EXPECT((count<AddPoint>(session.document(), row.a) == 0 && !drafting.selection().panel),
           "Delete takes it out, and nothing is left selected");
    drafting.handle(session, DeleteSelection{});
    EXPECT(session.document().panels().size() == 3, "pressed again, it removes no panel");

    drafting.handle(session, SelectCorners{{{row.a, a.topRight()}}, Pick::Replace});
    const Outcome refused = drafting.handle(session, DeleteSelection{});
    EXPECT((refused.refused && drafting.selection().corners.size() == 1), "a shape's own corner is not removed, and stays selected");
}

TEST_CASE("Measure with one edge selected names its length; an edge named already keeps its name") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    const OpRef<Rect> b(row.doc.operations(row.b)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.use(Tool::Measure);
    EXPECT(!drafting.onSelectedEdges(session.editor().shapes()), "with no edge selected the tool waits for the body");
    drafting.handle(session, SelectEdges{{{row.a, a.top()}, {row.b, b.top()}}});
    EXPECT(!drafting.onSelectedEdges(session.editor().shapes()), "two edges have no one length to name");

    drafting.handle(session, SelectEdges{{{row.a, a.top()}}});
    const std::optional<Gesture> act = drafting.onSelectedEdges(session.editor().shapes());
    REQUIRE((act && std::holds_alternative<NameLength>(*act)));
    const Outcome done = drafting.handle(session, *act);
    REQUIRE(session.document().parameters().size() == 1);
    const Param named = session.document().parameters()[0];
    EXPECT((!done.refused && done.notice.contains("length1") && drafting.tool() == Tool::Select),
           "it says the name, and is back to Select");
    EXPECT_NEAR(session.editor().shapes()[named], 20.0, "as long as the top was");
    REQUIRE(done.nameLength.has_value());
    EXPECT(
        (done.nameLength->parameter == named && done.nameLength->name == "length1" && done.nameLength->edge == PanelEdge{row.a, a.top()}),
        "it asks for a name, for this edge's label");

    // A name asked for is made in the same edit, so that the naming and the name are one undo step.
    const auto renamed = session.run(drafting.typingIn(session), RenameParameter{named, "hem"});
    REQUIRE(renamed.has_value());
    drafting.commitTyping(session);
    EXPECT(session.document().get(named).name == "hem", "the parameter has the name that was asked for");
    EXPECT((drafting.handle(session, NameLength{row.a, a.top()}).notice.contains("hem already")),
           "and an edge named already says its new name");
    drafting.commitTyping(session);

    const Outcome typed = drafting.handle(session, EditLength{row.a, a.top()});
    EXPECT((typed.typeLength && typed.typeLength->parameter == named && typed.typeLength->parameterName == "hem"),
           "a length typed on the table is the parameter's");

    const Outcome again = drafting.handle(session, NameLength{row.a, a.top()});
    EXPECT((again.refused && again.notice.contains("hem already") && session.document().parameters().size() == 1),
           "an edge named already keeps its name, and no second is made");
    drafting.commitTyping(session);
    session.undo();
    EXPECT(session.document().parameters().empty(), "undo takes the length's naming and its name away in one step");
}

//----------------------------------------------------------------------------
// What the tools of the table draw, cut and sew.

TEST_CASE("bending a mirrored edge bends its original; a line may not cross the mirror") {
    const Half half;
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::FreeCurve);
    drafting.handle(session, BendEdge{half.panel, half.fold.image(half.rect.right()), true});
    EXPECT((drafting.tool() == Tool::Select && count<Bezier>(session.document(), half.panel) == 1 &&
            last<Bezier>(session.document(), half.panel).edge == half.rect.right()),
           "the original edge is made a curve");
    EXPECT((session.editor().shapes()[half.panel].edge(half.fold.image(half.rect.right())).cubic.has_value()), "so both sides are curves");

    const Outcome across = drafting.handle(session, DrawLine{half.panel, OutlinePoint{half.rect.bottom(), 0.5, {}},
                                                             OutlinePoint{half.fold.image(half.rect.bottom()), 0.5, {}}});
    EXPECT((across.refused && !across.notice.empty() && count<LineBetween>(session.document(), half.panel) == 0),
           "a line from one half to the other is refused, with why");
}

TEST_CASE(
    "Curve bends an edge into an arc, outwards; the circle in its middle drags it through the pointer, one undo step; on a mirrored edge the original bends") {
    const Half half;
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Curve);
    const EdgeRef image = half.fold.image(half.rect.right());
    drafting.handle(session, BendEdge{half.panel, image});
    REQUIRE(count<Curve>(session.document(), half.panel) == 1);
    const OpRef<Curve> arc(session.document().operations(half.panel).back());
    const Pattern& bent = session.editor().shapes()[half.panel];
    EXPECT((session.document().get(arc).edge == half.rect.right() && bent.edge(image).arc && bent.edge(half.rect.right()).arc),
           "the original edge is bent, and its image follows");
    EXPECT((*asNumber(session.document().get(arc).bulge) > 0.0 && !encloses(bent, midpoint(bent, bent.edge(half.rect.right())))),
           "outwards, by a gentle bulge");

    // The circle in the middle of the image dragged 2 cm further out: the image's own outward is away from the fold.
    const Pattern& now = session.editor().shapes()[half.panel];
    const Vec2 middle = midpoint(now, now.edge(image));
    const Vec2 start = now.vertices[now.edge(image).start].position;
    const Vec2 end = now.vertices[now.edge(image).end].position;
    const Vec2 out = normalized(Vec2{(end - start).y, -(end - start).x});  // right of the edge: out of the panel
    const double was = *asNumber(session.document().get(arc).bulge);
    const std::uint64_t steps = session.editor().step();
    drafting.handle(session, MoveEdgeBend{half.panel, image, middle, DragPhase::Begin});
    drafting.handle(session, MoveEdgeBend{half.panel, image, middle + out * 2.0, DragPhase::End});
    EXPECT_NEAR((*asNumber(session.document().get(arc).bulge)), (was + 2.0), "2 cm further out bulges 2 cm more");
    EXPECT((session.editor().step() == steps + 1), "one undo step");

    // A bulge a formula gives is locked.
    REQUIRE(tests::change(session, [&](Document& d) {
                d.set(arc, &Curve::bulge, Expr(d.add(Parameter{.name = "rise", .value = 3_cm})));
            }).has_value());
    const Outcome locked = drafting.handle(session, MoveEdgeBend{half.panel, image, middle, DragPhase::Begin});
    drafting.handle(session, MoveEdgeBend{half.panel, image, middle + out * 2.0, DragPhase::End});
    EXPECT((locked.notice.contains("formula") && !asNumber(session.document().get(arc).bulge)),
           "a bulge a formula gives stays, and says why");
}

TEST_CASE("bending an arc follows it; a whole circle has no ends to bend between") {
    Document doc;
    const PanelId slice = doc.add(Panel{.name = "slice"});
    const OpRef<Circle> quarter = doc.add(slice, Circle{.radius = 20_cm, .sweep = 90_deg});
    const PanelId whole = doc.add(Panel{.name = "whole"});
    const OpRef<Circle> circle = doc.add(whole, Circle{.radius = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const double arcBefore = session.editor().shapes()[slice].length(quarter.arc());
    const Outcome round = drafting.handle(session, BendEdge{slice, quarter.arc()});
    EXPECT((round.refused && round.notice.contains("round already") && count<Curve>(session.document(), slice) == 0),
           "Curve leaves an arc as it is, and says why");
    drafting.handle(session, BendEdge{slice, quarter.arc(), true});
    const Pattern& bent = session.editor().shapes()[slice];
    EXPECT((count<Bezier>(session.document(), slice) == 1 && bent.edge(quarter.arc()).cubic.has_value()), "an arc becomes a free curve");
    EXPECT((std::abs(bent.length(quarter.arc()) - arcBefore) < 0.02 * arcBefore), "that follows the arc it replaced");

    const Outcome refused = drafting.handle(session, BendEdge{whole, circle.arc(), true});
    EXPECT((!refused.notice.empty() && count<Bezier>(session.document(), whole) == 0), "a whole circle is left as it is, and says why");
    drag(drafting, session, MoveCorner{whole, circle.start(), {}, DragPhase::Begin}, 3.0, 0.0);
    EXPECT((count<AdjustPoint>(session.document(), whole) == 0 && session.editor().shapes().ok()), "its only point stays put");
}

TEST_CASE("two edges are sewn once; a locked corner says why, and a length that follows its corners is given a setting") {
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
    EXPECT((count<AdjustPoint>(session.document(), front) == 0 && locked.notice.contains("width")),
           "a corner a formula places is locked, and says which parameter");
    EXPECT(locked.refused, "a refusal, which the window shows where the corner is (#347)");
    EXPECT((locked.refusedAt && std::get<PanelCorner>(*locked.refusedAt) == PanelCorner{front, frontRect.bottomRight()}),
           "it says which corner it is about");
    drafting.handle(session, BendEdge{front, frontRect.top()});
    const Outcome bent = drafting.handle(session, MirrorAcross{front, frontRect.top()});
    EXPECT((bent.refused && bent.refusedAt && std::get<PanelEdge>(*bent.refusedAt) == PanelEdge{front, frontRect.top()}),
           "a mirror across a curved edge is refused, and it says which edge it is about");
    session.undo();

    const Outcome typed = drafting.handle(session, EditLength{back, backRect.bottom()});
    EXPECT((typed.typeLength && typed.typeLength->operation == OpId(backRect)), "a rectangle's width is a setting to type");
    drag(drafting, session, MoveCorner{back, backRect.bottomRight(), {}, DragPhase::Begin}, 2.0, 0.0);
    const Outcome moved = drafting.handle(session, EditLength{back, backRect.bottom()});
    EXPECT((moved.typeLength && !(moved.typeLength->operation == OpId(backRect)) && count<SetLength>(session.document(), back) == 1),
           "once a corner was dragged the length follows the corners: the edge is given a length of its own to type");
}

TEST_CASE("a Sew tool's stretches are sewn as given; a seam opened again takes the changed ones in one undo step and stays selected") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId back = doc.add(Panel{.name = "back", .at = {30, 0}});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const Sew both{.a = {SeamStretch::whole({front, frontRect.right()})}, .b = {SeamStretch::whole({back, backRect.left()})}};
    drafting.handle(session, both);
    REQUIRE(session.document().seams().size() == 1);
    const SeamId seam = session.document().seams().front();
    EXPECT((session.document().get(seam) == Seam{.a = both.a, .b = both.b}), "as given: here the start of each to the start of the other");

    Sew turned = both;
    turned.b = {SeamStretch::whole({back, backRect.left()}, false)};
    turned.replacing = seam;
    drafting.handle(session, turned);
    EXPECT((session.document().seams().size() == 1 && session.document().get(seam).b == turned.b),
           "the seam opened again takes the change");
    EXPECT((drafting.selection().seams == std::vector<SeamId>{seam} && !drafting.selection().panel), "and stays selected");
    EXPECT((session.undo() && session.document().get(seam) == Seam{.a = both.a, .b = both.b}), "and one undo brings it back");
    const Outcome twice = drafting.handle(session, Sew{.a = both.a, .b = both.b});
    EXPECT((twice.refused && session.document().seams().size() == 1), "the same stretches are not sewn twice");
}

TEST_CASE("Drafting keeps the tool in use; a drawing tool that has done its work goes back to Select") {
    const Document doc;
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    EXPECT((drafting.tool() == Tool::Select), "it starts with Select");
    EXPECT((!gizmoOf(Tool::Select) && gizmoOf(Tool::Move) == GizmoMode::Move && gizmoOf(Tool::Rotate) == GizmoMode::Rotate &&
            gizmoOf(Tool::Scale) == GizmoMode::Scale && !gizmoOf(Tool::Rectangle)),
           "W, E and R show their gizmo; Select and the drawing tools none");
    drafting.use(Tool::Rectangle);
    drafting.handle(session, DrawRect{{0, 0}, 20, 10});
    EXPECT((drafting.tool() == Tool::Select && drafting.selection().panel.has_value()),
           "a rectangle drawn, the new panel is selected with Select");
    drafting.use(Tool::Rotate);
    drafting.handle(session, SelectPanel{std::nullopt});
    EXPECT((drafting.tool() == Tool::Rotate), "selecting keeps the tool");
}

// #240
TEST_CASE(
    "a shape drawn with the Rectangle, Circle or Ring tool asks for its numbers on its card; what is set there is one undo step with it, and Esc takes it back") {
    const Document doc;
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto set = [&](OpId layer, FieldId field, const Expr& value) {
        return session.run(drafting.typingIn(session), SetField{OperationField{layer, field}, value}).has_value();
    };

    const Outcome rect = drafting.handle(session, DrawRect{{0, 0}, 12, 7});
    REQUIRE(rect.setShape.has_value());
    REQUIRE(std::holds_alternative<Rect>(session.document().get(rect.setShape->layer)));
    EXPECT((rect.setShape->panel == *drafting.selection().panel), "the rectangle's card is for the panel just drawn");
    EXPECT((set(rect.setShape->layer, FieldId{0}, 30.0) && set(rect.setShape->layer, FieldId{1}, 20.0)),
           "its width and height are its first two numbers");
    const Rect& made = session.document().get(OpRef<Rect>(rect.setShape->layer));
    EXPECT((asNumber(made.width) == 30.0 && asNumber(made.height) == 20.0), "a rectangle 30 by 20 cm");
    drafting.commitTyping(session);
    EXPECT((session.undo() && session.document().panels().empty()), "one undo takes the rectangle and its numbers back");

    const Outcome circle = drafting.handle(session, DrawCircle{{0, 0}, 8});
    REQUIRE(circle.setShape.has_value());
    EXPECT((set(circle.setShape->layer, FieldId{0}, radiusFrom(Expr(30.0), RoundSize::Diameter)) &&
            set(circle.setShape->layer, FieldId{1}, 180.0)),
           "its radius and sweep are its numbers");
    const Circle& round = session.document().get(OpRef<Circle>(circle.setShape->layer));
    EXPECT((asNumber(round.radius) == 15.0 && asNumber(round.sweep) == 180.0), "a diameter of 30 cm gives a radius of 15 cm");
    EXPECT((asNumber(sizeOf(round.radius, RoundSize::Diameter)) == 30.0), "and the radius is shown as the diameter it was typed as");
    drafting.cancelTyping(session);
    EXPECT((session.document().panels().empty() && !session.editor().canRedo()), "Esc takes the circle back, with nothing left to redo");

    const Outcome ring = drafting.handle(session, DrawRing{{0, 0}, 80});
    REQUIRE(ring.setShape.has_value());
    EXPECT((set(ring.setShape->layer, FieldId{0}, 68.0) && set(ring.setShape->layer, FieldId{1}, 270.0) &&
            set(ring.setShape->layer, FieldId{2}, 55.0)),
           "a ring's inner length, sweep and depth are its numbers");
    const RingSector& sector = session.document().get(OpRef<RingSector>(ring.setShape->layer));
    EXPECT((asNumber(sector.innerLength) == 68.0 && asNumber(sector.sweep) == 270.0 && asNumber(sector.depth) == 55.0),
           "each sets the ring's own field");
    EXPECT((!set(ring.setShape->layer, FieldId{2}, -5.0) &&
            asNumber(session.document().get(OpRef<RingSector>(ring.setShape->layer)).depth) == 55.0),
           "a depth below 0 is refused, and the ring stays as it was");
}

TEST_CASE("a diameter typed as a formula is halved for the radius, and doubled again to be shown") {
    Document doc;
    const Param hip = doc.add(Parameter{.name = "hip", .value = 90.0, .unit = Unit::Length});
    const Result shapes = evaluate(doc);
    EXPECT_NEAR((*valueOf(radiusFrom(Expr(hip) / 3, RoundSize::Diameter), shapes)), (15.0),
                "a third of the hip across is 15 cm from the centre");
    EXPECT_NEAR((*valueOf(sizeOf(Expr(hip) / 6, RoundSize::Diameter), shapes)), (30.0),
                "and a sixth of it from the centre is 30 cm across");
}

TEST_CASE("a circumference typed is the length once round: the radius is it divided by two pi, a formula as well") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70.0, .unit = Unit::Length});
    const Result shapes = evaluate(doc);
    EXPECT_NEAR((*asNumber(radiusFrom(Expr(100.0), RoundSize::Circumference))), (100.0 / (2.0 * pi)),
                "100 cm round is 15.92 cm from the centre");
    EXPECT_NEAR((*asNumber(sizeOf(radiusFrom(Expr(100.0), RoundSize::Circumference), RoundSize::Circumference))), (100.0),
                "and is shown as the 100 cm it was typed as");
    EXPECT_NEAR((*valueOf(radiusFrom(Expr(waist), RoundSize::Circumference), shapes)), (70.0 / (2.0 * pi)),
                "a circle as long round as the waist");
    EXPECT_NEAR((*valueOf(sizeOf(Expr(waist), RoundSize::Circumference), shapes)), (140.0 * pi),
                "and the waist as a radius is 2 pi waists round");
    EXPECT((asNumber(radiusFrom(Expr(12.0), RoundSize::Radius)) == 12.0), "a radius is kept as typed");
}

TEST_CASE("a ring dragged from its centre is as wide as the drag; a double-click inside a drawn shape opens its card again") {
    Session session;
    Drafting drafting;
    const Outcome ring = drafting.handle(session, DrawRing{{10, 50}, 80});
    REQUIRE(ring.setShape.has_value());
    drafting.commitTyping(session);
    const Pattern& shape = session.editor().shapes()[ring.setShape->panel];
    double farthest = 0.0;
    for (const Vertex& corner : shape.vertices) {
        farthest = std::max(farthest, length(corner.position));
    }
    EXPECT((std::abs(farthest - 80.0) < 0.1),
           "its outer edge is as far from the centre as the drag went, to the half centimetre its inner length is rounded to");
    const RingSector& sector = session.document().get(OpRef<RingSector>(ring.setShape->layer));
    EXPECT((asNumber(sector.sweep) == 180.0 && asNumber(sector.depth) == 60.0), "half a turn, three quarters of it cloth");

    const Outcome again = drafting.handle(session, EditShape{ring.setShape->panel});
    REQUIRE(again.setShape.has_value());
    EXPECT((again.setShape->layer == ring.setShape->layer && again.setShape->panel == ring.setShape->panel),
           "the ring's card opens on its starting layer");
    EXPECT((session.run(drafting.typingIn(session), SetField{OperationField{again.setShape->layer, FieldId{2}}, Expr(40.0)}).has_value()),
           "a number set there");
    drafting.cancelTyping(session);
    EXPECT((asNumber(session.document().get(OpRef<RingSector>(ring.setShape->layer)).depth) == 60.0),
           "Esc gives back the ring as it was before the card opened");
    EXPECT((session.undo() && session.document().panels().empty()),
           "and one undo takes the ring away: opening its card was no step of its own");

    const Outcome rect = drafting.handle(session, DrawRect{{0, 0}, 12, 7});
    drafting.commitTyping(session);
    const PanelId copy = session.run(DuplicatePanels{{rect.setShape->panel}, Follow::Instance}).value().panels.front();
    EXPECT((!drafting.handle(session, EditShape{copy}).setShape), "an instance has no shape's card: its shape is its source's");
}

// #250
TEST_CASE("with the Measure tool a click on the body measures it; a measurement placed again keeps its name") {
    Document doc;
    // One flat piece of surface is enough to be laid a tape round.
    doc.setAvatar(std::make_shared<const Avatar>(Avatar{.name = "flat.obj",
                                                        .surface = {.points = {{0, 50, 0}, {10, 50, 0}, {0, 50, 10}, {0, 70, 0}},
                                                                    .triangles = {{0, 1, 2}, {0, 3, 1}, {0, 2, 3}, {1, 3, 2}}}}));
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Measure);
    const Outcome beside = drafting.handle(session, MeasureAt{std::nullopt});
    EXPECT((beside.notice.contains("Click the body") && session.document().measurements().empty()),
           "beside the body, it says what to click");

    const SurfaceSpot side{1, 0.3, 0.3};
    const Outcome done = drafting.handle(session, MeasureAt{side});
    REQUIRE(session.document().measurements().size() == 1);
    const MeasurementId id = session.document().measurements().front();
    EXPECT((done.notice.contains("measure1") && done.notice.contains("round, level")), "it says how far round");
    EXPECT(drafting.tool() == Tool::Measure, "and goes on measuring");

    drafting.use(Tool::Select);
    drafting.handle(session, PlaceAgain{id});
    EXPECT(drafting.tool() == Tool::Measure, "placing again chooses the tool");
    drafting.handle(session, MeasureAt{side, TapeLie::Across});
    EXPECT((session.document().measurements().size() == 1 && session.document().get(id).lie == TapeLie::Across),
           "the next click places that one");
    drafting.handle(session, MeasureAt{side});
    EXPECT(session.document().measurements().size() == 2, "and the click after it makes a new one");

    drafting.handle(session, PlaceAgain{id});
    drafting.use(Tool::Measure);
    drafting.handle(session, MeasureAt{side});
    EXPECT(session.document().measurements().size() == 3, "the tool chosen anew drops what was to be placed");
}

TEST_CASE("with the Measure tool a drag in 3D neither pulls nor carries") {
    static_assert(clothDrag(Tool::Measure, true, true, true) == ClothDrag::Nothing);
    static_assert(clothDrag(Tool::Select, true, true, false) == ClothDrag::Pull);
}

TEST_CASE("a drag in 3D pulls the cloth only while it plays; paused, Select only selects and Move carries the selected panel") {
    for (const Tool tool : {Tool::Select, Tool::Move}) {
        EXPECT(clothDrag(tool, true, true, true) == ClothDrag::Pull, "playing, a drag pulls");
    }
    EXPECT(clothDrag(Tool::Select, true, false, true) == ClothDrag::Nothing, "paused, Select does not pull");
    EXPECT(clothDrag(Tool::Move, true, false, true) == ClothDrag::Carry, "paused, Move carries the selected panel");
    EXPECT(clothDrag(Tool::Move, true, false, false) == ClothDrag::Nothing, "and no other");
}

// #250
TEST_CASE("with the Measure along tool two clicks measure the way along the skin; Ctrl goes on through more spots; Escape starts again") {
    Document doc;
    doc.setAvatar(std::make_shared<const Avatar>(Avatar{.name = "flat.obj",
                                                        .surface = {.points = {{0, 50, 0}, {10, 50, 0}, {0, 50, 10}, {0, 70, 0}},
                                                                    .triangles = {{0, 1, 2}, {0, 3, 1}, {0, 2, 3}, {1, 3, 2}}}}));
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::MeasureAlong);
    const SurfaceSpot first{0, 0.3, 0.3};
    const SurfaceSpot second{1, 0.3, 0.3};
    const SurfaceSpot third{2, 0.3, 0.3};
    const auto click = [&](const SurfaceSpot& at, bool more = false) {
        return drafting.handle(session, MeasureAt{at, TapeLie::Along, more});
    };
    EXPECT(click(first).notice.contains("1 spot so far"), "the first click waits for the last");
    EXPECT((session.document().measurements().empty() && drafting.spotsSoFar().size() == 1), "it makes nothing yet");
    EXPECT(click(second, true).notice.contains("2 spots so far"), "Ctrl-click goes on through another");
    EXPECT((session.document().measurements().empty() && drafting.spotsSoFar().size() == 2), "still nothing");
    drafting.handle(session, CancelDrag{});
    EXPECT((drafting.spotsSoFar().empty() && session.document().measurements().empty()), "Escape gives the spots up");

    click(first);
    const Outcome done = click(second);
    REQUIRE(session.document().measurements().size() == 1);
    const MeasurementId id = session.document().measurements().front();
    const Measurement& made = session.document().get(id);
    EXPECT((made.lie == TapeLie::Along && made.spots == std::vector<SurfaceSpot>{first, second} && made.length > 0.0),
           "the second click makes it");
    EXPECT((done.notice.contains("measure1") && done.notice.contains("along the skin through 2 spots")), "and says how far it is");
    EXPECT((drafting.spotsSoFar().empty() && drafting.tool() == Tool::MeasureAlong), "the tool goes on measuring, from the first spot");

    click(first);
    click(second, true);
    click(third);
    REQUIRE(session.document().measurements().size() == 2);
    EXPECT(session.document().get(session.document().measurements().back()).spots.size() == 3,
           "through three spots with a Ctrl-click between");

    drafting.use(Tool::Select);
    drafting.handle(session, PlaceAgain{id});
    EXPECT(drafting.tool() == Tool::MeasureAlong, "placing an along measurement again chooses the tool that lays it");
    click(third);
    click(first);
    EXPECT((session.document().measurements().size() == 2 && session.document().get(id).spots == std::vector<SurfaceSpot>{third, first}),
           "two clicks place that one");

    click(first);
    drafting.use(Tool::Measure);
    EXPECT(drafting.spotsSoFar().empty(), "another tool drops the spots clicked");
    static_assert(measuring(Tool::Measure) && measuring(Tool::MeasureAlong) && !measuring(Tool::Select));
    static_assert(clothDrag(Tool::MeasureAlong, true, true, true) == ClothDrag::Nothing);
}

TEST_CASE("a click inside a panel on the table starts or ends a line there, as an offset from a corner, in the panel's own axes") {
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

    const Outcome onward = drafting.handle(
        session, DrawLine{panel, session.editor().shapes()[panel].lines.front().startCorner.value(), OutlinePoint{rect.top(), 0.5, {}}});
    EXPECT((!onward.refused && session.editor().shapes()[panel].lines.size() == 2 && session.editor().shapes()[panel].vertices.size() == 5),
           "a line from the end of the first to a place on an edge, which gets a corner");
}

TEST_CASE("the Curve tool bends a line a little, a drag of its handle shapes it as one undo step, and a formula's bulge is not dragged") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "box", .at = {10, 0}});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const OpRef<LineBetween> line = doc.add(
        panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = rect.bottomLeft(), .toOffset = {16_cm, 5_cm}});
    const Param amount = doc.add(Parameter{.name = "amount", .value = 1_cm});
    const OpRef<LineBetween> driven = doc.add(
        panel,
        LineBetween{
            .from = rect.bottomLeft(), .fromOffset = {4_cm, 8_cm}, .to = rect.bottomLeft(), .toOffset = {16_cm, 8_cm}, .bulge = amount});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto bulge = [&](OpRef<LineBetween> of) { return session.editor().shapes()[panel].line(of.line()).bulge; };

    drafting.use(Tool::Curve);
    const Outcome first = drafting.handle(session, BendLineAt{panel, line.line()});
    EXPECT((!first.refused && drafting.tool() == Tool::Select && std::abs(bulge(line) - 2.0) < 1e-9),
           "a click bends it a gentle sixth of its length, and Select is back for the handle");
    const Outcome again = drafting.handle(session, BendLineAt{panel, line.line()});
    EXPECT((!again.notice.empty() && std::abs(bulge(line) - 2.0) < 1e-9), "a second click says to drag the handle and bends it no more");

    // The line's middle is at (10 + 10, 5) on the table; the pointer goes 3 cm below it.
    const auto pull = [&](DragPhase phase, double down, LineRef which) {
        return drafting.handle(session, MoveLineBend{panel, which, Vec2{20.0, 5.0 - down}, phase});
    };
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

TEST_CASE("the Curve tool bends a line near an edge less than usual, so that it stays inside the panel") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const OpRef<LineBetween> low = doc.add(
        panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {4_cm, 1_cm}, .to = rect.bottomLeft(), .toOffset = {16_cm, 1_cm}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Curve);
    const Outcome bent = drafting.handle(session, BendLineAt{panel, low.line()});
    const double bulge = session.editor().shapes()[panel].line(low.line()).bulge;
    EXPECT((!bent.refused && bulge > 0.4 && bulge < 1.01), "the usual 2 cm would go through the bottom edge, so it is bent 1 cm");
}

TEST_CASE("the Pleats tool spreads pleats along the edge clicked, asks for their numbers, and is one undo step with them") {
    // The skirt's front: 33 cm at the waist, 12 knife pleats each hiding 2 x 3 cm, 105 cm of cloth.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 33_cm, .height = 45_cm});
    const PanelId disc = doc.add(Panel{.name = "disc"});
    const OpRef<Circle> circle = doc.add(disc, Circle{.radius = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Pleats);
    const Outcome clicked = drafting.handle(session, PleatEdge{panel, rect.top()});
    REQUIRE(clicked.setPleats.has_value());
    EXPECT((OpId(clicked.setPleats->layer) == session.document().operations(panel).back() &&
            clicked.setPleats->edge == PanelEdge{panel, rect.top()}),
           "the pleats added are the ones to set");
    EXPECT((drafting.tool() == Tool::Select && !clicked.notice.empty()),
           "the tool has done its work, and the help line says what to do next");
    const std::vector<Field> numbers = fields(session.document().get(clicked.setPleats->layer));
    EXPECT((numbers[clicked.setPleats->count.index].label == "Count" && numbers[clicked.setPleats->depth.index].label == "Depth"),
           "with the fields of their count and depth");

    const Edit typing = drafting.typingIn(session);
    REQUIRE(session.run(typing, SetField{OperationField{clicked.setPleats->layer, clicked.setPleats->count}, Expr(12.0)}));
    REQUIRE(session.run(typing, SetField{OperationField{clicked.setPleats->layer, clicked.setPleats->depth}, Expr(3_cm)}));
    REQUIRE(session.run(typing, SetPleatKind{clicked.setPleats->layer, Pleats::Kind::TowardsStart}));
    drafting.commitTyping(session);
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (105.0), "33 cm with 12 pleats hiding 6 cm each is 105 cm of cloth");
    EXPECT((session.undo() && count<Pleats>(session.document(), panel) == 0), "one undo takes the pleats and their numbers back");

    const Outcome again = drafting.handle(session, PleatEdge{panel, rect.top()});
    REQUIRE(again.setPleats.has_value());
    drafting.cancelTyping(session);
    EXPECT((count<Pleats>(session.document(), panel) == 0 && !session.editor().canRedo()),
           "Esc takes them back, with nothing left to redo");

    const Outcome curved = drafting.handle(session, PleatEdge{disc, circle.arc()});
    EXPECT((curved.refused && curved.notice.contains("straight") && !curved.setPleats && count<Pleats>(session.document(), disc) == 0),
           "a curved edge is refused, with why");
}

namespace {

// A skirt's front, 33 by 45 cm with four pleats 2 cm deep along its top, and a lining 20 cm square with a line across
// its middle from side to side.
struct PleatsAndLine {
    Document doc;
    PanelId front;
    OpRef<Rect> rect;
    OpRef<Pleats> pleats;
    PanelId lining;
    OpRef<LineBetween> across;
    PleatsAndLine() {
        front = doc.add(Panel{.name = "front"});
        rect = doc.add(front, Rect{.width = 33_cm, .height = 45_cm});
        pleats = doc.add(front, Pleats{.edge = rect.top(), .count = 4, .depth = 2_cm});
        lining = doc.add(Panel{.name = "lining", .at = {50, 0}});
        const OpRef<Rect> square = doc.add(lining, Rect{.width = 20_cm, .height = 20_cm});
        across = doc.add(
            lining,
            LineBetween{.from = square.bottomLeft(), .fromOffset = {0_cm, 10_cm}, .to = square.bottomLeft(), .toOffset = {20_cm, 10_cm}});
    }
};

}  // namespace

TEST_CASE(
    "lines inside panels and the folds of pleats are picked as edges are, together with them, and let go as they are; Delete does not remove a line") {
    PleatsAndLine skirt;
    Session session(skirt.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const PanelLine fold{skirt.front, skirt.pleats.fold(2)};
    const PanelLine inner{skirt.front, skirt.pleats.innerFold(2)};
    const PanelLine line{skirt.lining, skirt.across.line()};
    const PanelEdge top{skirt.front, skirt.rect.top()};
    const auto lines = [&] { return drafting.selection().lines; };

    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.handle(session, SelectEdges{.edges = {top}, .lines = {fold}});
    EXPECT((drafting.selection().edges == std::vector<PanelEdge>{top} && lines() == std::vector<PanelLine>{fold}),
           "an edge and a fold of a pleat are selected together");
    drafting.handle(session, SelectEdges{.edges = {}, .how = Pick::Toggle, .lines = {line, fold}});
    EXPECT((lines() == std::vector<PanelLine>{line} && drafting.selection().edges.size() == 1),
           "Toggle adds a line a layer drew and takes the fold out; the edge stays");
    drafting.handle(session, SelectEdges{.lines = {inner, {skirt.lining, skirt.pleats.fold(2)}, {skirt.front, LineRef{OpId{999}}}}});
    EXPECT((lines() == std::vector<PanelLine>{inner} && drafting.selection().edges.empty()),
           "Replace leaves only a line that is there: the inner fold, not a fold on a panel without it, nor a line of no layer");
    for (const bool wholePanels : {false, true}) {
        const Outcome refused = drafting.handle(session, DeleteSelection{.wholePanels = wholePanels});
        EXPECT((refused.refused && refused.notice.contains("Delete does not remove a line")), "Delete says it does not remove a line");
    }
    EXPECT((!session.editor().canUndo() && lines().size() == 1), "nothing changes, and the line stays selected");

    drafting.handle(session, SelectPanel{skirt.front});
    EXPECT(lines().empty(), "a panel selected lets the lines go");
    drafting.handle(session, SelectEdges{.lines = {inner}});
    EXPECT((lines().size() == 1 && !drafting.selection().panel), "and a line lets the panel go");
    drafting.handle(session, ChooseMode{SelectionMode::Seam});
    EXPECT(lines().empty(), "another mode lets the lines go");
    EXPECT(!session.editor().canUndo(), "selecting changes nothing");
}

TEST_CASE(
    "one selected line is creased, curved, given a length or split by its tool as soon as the tool is chosen; with an edge selected too, the tool waits") {
    PleatsAndLine skirt;
    Session session(skirt.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const PanelLine line{skirt.lining, skirt.across.line()};
    const auto choose = [&](std::vector<PanelEdge> edges, Tool tool) {
        drafting.handle(session, ChooseMode{SelectionMode::Edge});
        drafting.handle(session, SelectEdges{.edges = std::move(edges), .lines = {line}});
        drafting.use(tool);
        return drafting.onSelectedEdges(session.editor().shapes());
    };
    const auto on = [&](const std::optional<Gesture>& act, auto kind) {
        using Kind = decltype(kind);
        const Kind* gesture = act ? std::get_if<Kind>(&*act) : nullptr;
        return gesture && gesture->panel == line.panel && gesture->line == line.line;
    };
    EXPECT((!choose({}, Tool::Select) && !choose({}, Tool::Mirror) && !choose({}, Tool::Point)),
           "Select, Mirror and Point do nothing to a line");
    EXPECT(on(choose({}, Tool::Crease), FoldAt{}), "Crease folds the cloth along it");
    EXPECT(on(choose({}, Tool::Curve), BendLineAt{}), "Curve bends it");
    EXPECT(on(choose({}, Tool::Length), EditLineLength{}), "Length asks for its length");
    EXPECT(on(choose({}, Tool::Split), SplitAt{}), "Split splits the panel along it");
    EXPECT(!choose({{skirt.front, skirt.rect.top()}}, Tool::Crease), "with an edge selected too, Crease waits for its click");
}

TEST_CASE(
    "a fold of a pleat clicked with the Crease tool or double-clicked gets a crease of its own, whose numbers are asked for in the same undo step; Esc leaves the fold to its Pleats layer") {
    PleatsAndLine skirt;
    Session session(skirt.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto creases = [&](PanelId panel) { return count<Crease>(session.document(), panel); };
    const auto second = [&] {
        for (const Pleat& pleat : session.editor().shapes()[skirt.front].pleats) {
            if (pleat.folds[0] == skirt.pleats.fold(2)) {
                return pleat;
            }
        }
        throw std::runtime_error("the second pleat is there");
    };

    Outcome opened = drafting.handle(session, EditCrease{skirt.front, skirt.pleats.fold(2)});
    REQUIRE(opened.setCrease.has_value());
    const OpRef<Crease> crease = opened.setCrease->layer;
    EXPECT(
        (creases(skirt.front) == 1 && opened.setCrease->line == PanelLine{skirt.front, skirt.pleats.fold(2)} && opened.setCrease->ofPleat),
        "a double-click gives the fold a crease of its own");
    EXPECT((asNumber(session.document().get(crease).angle) == 180.0 && asNumber(session.document().get(crease).hold) == 1.0),
           "with the numbers its Pleats layer gives it");
    const std::vector<Field> numbers = fields(session.document().get(crease));
    EXPECT((numbers[opened.setCrease->angle.index].label == "Angle" && numbers[opened.setCrease->hold.index].label == "Hold" &&
            numbers[opened.setCrease->opens.index].label == "Opens"),
           "and asks for its angle, hold and opening");
    REQUIRE(session.run(drafting.typingIn(session), SetField{OperationField{crease, opened.setCrease->angle}, Expr(90_deg)}));
    drafting.commitTyping(session);
    EXPECT((second().creased[0] && std::abs(second().pressed[0].angle) == 90.0 && !second().creased[1]),
           "90 degrees typed presses that fold alone at a right angle");
    EXPECT((session.undo() && creases(skirt.front) == 0), "one undo takes the crease and its numbers back");

    opened = drafting.handle(session, EditCrease{skirt.front, skirt.pleats.fold(2)});
    REQUIRE(opened.setCrease.has_value());
    drafting.cancelTyping(session);
    EXPECT((creases(skirt.front) == 0 && !session.editor().canRedo()), "Esc leaves the fold to its Pleats layer, with nothing to redo");

    opened = drafting.handle(session, FoldAt{skirt.front, skirt.pleats.fold(2)});
    REQUIRE(opened.setCrease.has_value());
    drafting.commitTyping(session);
    const Outcome again = drafting.handle(session, FoldAt{skirt.front, skirt.pleats.fold(2)});
    EXPECT(
        (!again.refused && again.setCrease && OpId(again.setCrease->layer) == OpId(opened.setCrease->layer) && creases(skirt.front) == 1),
        "the Crease tool gives a fold a crease of its own, and a second click opens that one");
    drafting.commitTyping(session);

    const Outcome none = drafting.handle(session, EditCrease{skirt.lining, skirt.across.line()});
    EXPECT((none.refused && none.notice.contains("Crease tool") && !none.setCrease && creases(skirt.lining) == 0),
           "a line with no crease is refused: the Crease tool folds it");
    const Outcome folded = drafting.handle(session, FoldAt{skirt.lining, skirt.across.line()});
    REQUIRE(folded.setCrease.has_value());
    drafting.commitTyping(session);
    EXPECT((!folded.setCrease->ofPleat && asNumber(session.document().get(folded.setCrease->layer).angle) == 180.0),
           "the Crease tool folds a line flat, and asks for its numbers");
    const Outcome turned = drafting.handle(session, FoldAt{skirt.lining, skirt.across.line()});
    drafting.commitTyping(session);
    EXPECT((turned.setCrease && asNumber(session.document().get(folded.setCrease->layer).angle) == -180.0 && creases(skirt.lining) == 1),
           "a second click turns it the other way");
    const Outcome edited = drafting.handle(session, EditCrease{skirt.lining, skirt.across.line()});
    EXPECT((edited.setCrease && OpId(edited.setCrease->layer) == OpId(folded.setCrease->layer) && !edited.refused),
           "and a double-click on a line with a crease asks for its numbers");
    drafting.commitTyping(session);
}

//----------------------------------------------------------------------------
// What is dragged on the table and in space.

TEST_CASE("on a symmetric panel a mirrored corner moves its original, the mirrored way") {
    const Half half;
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drag(drafting, session, MoveCorner{half.panel, half.fold.image(half.rect.bottomRight()), {}, DragPhase::Begin}, -4.0, 0.0);
    const Document& doc = session.document();
    EXPECT((count<AdjustPoint>(doc, half.panel) == 1 && last<AdjustPoint>(doc, half.panel).corner == half.rect.bottomRight()),
           "the drawn corner is adjusted");
    const Pattern& shape = session.editor().shapes()[half.panel];
    const double drawn = shape.position(half.rect.bottomRight()).x;
    const double image = shape.position(half.fold.image(half.rect.bottomRight())).x;
    EXPECT((std::abs(drawn - 14.0) < 1e-9 && std::abs(drawn + image) < 1e-9),
           "dragged 4 cm out on the mirrored side, both sides grow 4 cm: it stays symmetric");
    EXPECT((session.undo() && count<AdjustPoint>(session.document(), half.panel) == 0), "the drag is one undo step");
}

TEST_CASE("a corner on the mirror's axis only slides along it") {
    const Half half;
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drag(drafting, session, MoveCorner{half.panel, half.rect.topLeft(), {}, DragPhase::Begin}, 5.0, 3.0);
    const Vec2 top = session.editor().shapes()[half.panel].position(half.rect.topLeft());
    EXPECT((session.editor().shapes().ok() && std::abs(top.x) < 1e-9 && std::abs(top.y - 23.0) < 1e-9),
           "it goes up with the mouse, and not off the axis");
    EXPECT((session.editor().shapes()[half.panel].axes.size() == 1), "the mirror still holds");
}

TEST_CASE("a corner beside the mirror's line, dragged over it, stops 0.1 cm before the line; the line goes on past its edge") {
    Half half;  // 10 by 20 cm, mirrored across its left edge at x = 0
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto at = [&](const CornerRef& corner) { return session.editor().shapes()[half.panel].position(corner); };

    drag(drafting, session, MoveCorner{half.panel, half.rect.bottomRight(), {}, DragPhase::Begin}, -15.0, -3.0);
    EXPECT((session.editor().shapes().ok()), "dragged 15 cm towards the line from 10 cm away, there is no problem");
    EXPECT_NEAR(at(half.rect.bottomRight()).x, 0.1, "the corner stops 0.1 cm before the line");
    EXPECT_NEAR(at(half.rect.bottomRight()).y, -3.0, "and goes the whole way along it");
    drag(drafting, session, MoveCorner{half.panel, half.rect.bottomRight(), {}, DragPhase::Begin}, -2.0, 0.0);
    EXPECT_NEAR(at(half.rect.bottomRight()).x, 0.1, "dragged on, it stays there");
    drag(drafting, session, MoveCorner{half.panel, half.rect.bottomRight(), {}, DragPhase::Begin}, 4.0, 0.0);
    EXPECT_NEAR(at(half.rect.bottomRight()).x, 4.1, "and away from the line it follows the mouse");

    // Above the end of the mirrored edge the line is still there.
    drag(drafting, session, MoveCorner{half.panel, half.rect.topRight(), {}, DragPhase::Begin}, 0.0, 10.0);
    drag(drafting, session, MoveCorner{half.panel, half.rect.topRight(), {}, DragPhase::Begin}, -15.0, 0.0);
    EXPECT_NEAR(at(half.rect.topRight()).x, 0.1, "a corner 10 cm above the edge's end stops before the line too");
    EXPECT_NEAR(at(half.rect.topRight()).y, 30.0, "where it was put");

    // The image of a corner is the corner: dragged over the line from the other side, it stops the same.
    const CornerRef image = half.fold.image(half.rect.bottomRight());
    drag(drafting, session, MoveCorner{half.panel, image, {}, DragPhase::Begin}, 9.0, 0.0);
    EXPECT_NEAR(at(image).x, -0.1, "the image, dragged 9 cm towards the line from 4.1 cm away, stops 0.1 cm before it");
    EXPECT((session.editor().shapes().ok()), "with no problem");

    const OpRef<AdjustPoint> moved = [&] {
        for (const OpId op : session.document().operations(half.panel)) {
            if (const AdjustPoint* adjust = std::get_if<AdjustPoint>(&session.document().get(op));
                adjust && adjust->corner == half.rect.bottomRight()) {
                return OpRef<AdjustPoint>(op);
            }
        }
        return OpRef<AdjustPoint>(OpId{});
    }();
    const auto typed = session.run(SetField{OperationField{moved, FieldId{0}}, Expr(-12_cm)});
    EXPECT((!typed && typed.error().contains("would cross the line")),
           "12 cm towards the line typed for it is refused, and says it would cross the line");
}

TEST_CASE("a panel turns about the middle of its box; a corner of a turned panel follows the mouse") {
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box", .at = {10, 10}});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, RotatePanel{box, 0.0, DragPhase::Begin});
    drafting.handle(session, RotatePanel{box, -90.0, DragPhase::End});
    const Panel& turned = session.document().get(box);
    const Vec2 middle = twintailor::turned(Vec2{10.0, 5.0}, turned.angle);
    EXPECT((std::abs(turned.angle + 90.0) < 1e-9), "it turns by the angle given");
    EXPECT((std::abs(turned.at.x + middle.x - 20.0) < 1e-9 && std::abs(turned.at.y + middle.y - 15.0) < 1e-9),
           "about the middle of its box, which stays put");
    EXPECT((session.document().operations(box).size() == 1), "turning only places it");

    // Turned a quarter clockwise, the panel's own +x points down the table.
    const Vec2 before = session.editor().shapes()[box].position(rect.topRight());
    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin}, 0.0, -3.0);
    const Vec2 after = session.editor().shapes()[box].position(rect.topRight());
    EXPECT((std::abs(after.x - before.x - 3.0) < 1e-9 && std::abs(after.y - before.y) < 1e-9),
           "dragged down the table, the corner moves along the panel's own x");
}

TEST_CASE("a corner held to one axis does not move along the other, even on a turned panel") {
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box", .at = {3, 4}, .angle = 30.0});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    // Where a corner is on the table.
    const auto onTable = [&](CornerRef corner) {
        const Vec2 own = turned(session.editor().shapes()[box].position(corner), session.document().get(box).angle);
        return own + session.document().get(box).at;
    };
    const Vec2 before = onTable(rect.topRight());

    // The pointer wanders in y as well, but only x counts.
    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin, Along::X}, 5.0, 2.7);
    Vec2 after = onTable(rect.topRight());
    EXPECT((std::abs(after.x - before.x - 5.0) < 1e-9), "it follows the pointer along x");
    EXPECT((std::abs(after.y - before.y) < 1e-9), "and its y on the table does not change by even 1e-9 cm");
    EXPECT((count<AdjustPoint>(session.document(), box) == 1), "as one layer, in one undo step");
    EXPECT((session.undo() && count<AdjustPoint>(session.document(), box) == 0), "which one undo takes back");

    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin, Along::Y}, 1.9, -4.0);
    after = onTable(rect.topRight());
    EXPECT((std::abs(after.x - before.x) < 1e-9 && std::abs(after.y - before.y + 4.0) < 1e-9), "held to y, only y changes");
    EXPECT((session.undo()), "and one undo takes it back");

    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin}, 1.9, -4.0);
    after = onTable(rect.topRight());
    EXPECT((std::abs(after.x - before.x - 1.9) < 1e-9 && std::abs(after.y - before.y + 4.0) < 1e-9), "not held, it goes both ways");
}

TEST_CASE("selected corners held to one axis all keep their other coordinate") {
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectCorners{{{box, rect.topRight()}, {box, rect.bottomRight()}}, Pick::Replace});
    const Vec2 top = session.editor().shapes()[box].position(rect.topRight());
    const Vec2 bottom = session.editor().shapes()[box].position(rect.bottomRight());
    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin, Along::Y}, 3.3, 2.0);
    const Vec2 top2 = session.editor().shapes()[box].position(rect.topRight());
    const Vec2 bottom2 = session.editor().shapes()[box].position(rect.bottomRight());
    EXPECT((top2.x == top.x && bottom2.x == bottom.x), "neither corner moves sideways");
    EXPECT((std::abs(top2.y - top.y - 2.0) < 1e-9 && std::abs(bottom2.y - bottom.y - 2.0) < 1e-9), "both move up together");
}

TEST_CASE("the axis a drag went furthest along") {
    EXPECT((axisOf({5.0, 1.0}) == Along::X && axisOf({-5.0, 1.0}) == Along::X), "sideways, either way, is x");
    EXPECT((axisOf({1.0, -5.0}) == Along::Y && axisOf({0.0, 2.0}) == Along::Y), "up or down is y");
    EXPECT((axisOf({3.0, 3.0}) == Along::X), "a tie is x");
}

TEST_CASE("selected corners move together, as one undo step") {
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectCorners{{{box, rect.topRight()}}, Pick::Replace});
    drafting.handle(session, SelectCorners{{{box, rect.bottomRight()}}, Pick::Add});
    EXPECT((drafting.selection().corners.size() == 2 && drafting.selection().panel == box), "a second corner is added");
    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin}, 5.0, 0.0);
    EXPECT(
        (count<AdjustPoint>(session.document(), box) == 2 && std::abs(session.editor().shapes()[box].length(rect.bottom()) - 25.0) < 1e-9),
        "dragging one moves both");
    EXPECT((session.undo() && count<AdjustPoint>(session.document(), box) == 0), "and one undo takes them both back");
    drafting.handle(session, SelectCorners{{{box, rect.topRight()}}, Pick::Toggle});
    EXPECT((drafting.selection().corners.size() == 1), "clicking a selected corner with Shift takes it out");
}

TEST_CASE("the scale gizmo scales a Rect, a Circle or a RingSector itself and adds no layer, one undo step a drag") {
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box", .at = {10, 10}});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto scaleBy = [&](PanelId panel, double x, double y) {
        drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
        drafting.handle(session, ScalePanel{panel, x, y, DragPhase::Continue});
        return drafting.handle(session, ScalePanel{panel, x, y, DragPhase::End});
    };
    scaleBy(box, 1.5, 1.0);
    EXPECT((count<Scale>(session.document(), box) == 0), "no Scale layer is added: the rectangle itself changes");
    EXPECT((asNumber(session.document().get(rect).width) == 30.0 && asNumber(session.document().get(rect).height) == 10.0),
           "half as wide again, as tall");
    const auto middleOf = [&]() {
        const Bounds own = *bounds(session.editor().shapes()[box]);
        return session.document().get(box).at + own.middle();
    };
    EXPECT_NEAR((middleOf().x), (20.0), "the middle of the panel's box stays where it was on the table (10 + 10)");
    EXPECT_NEAR((middleOf().y), (15.0), "in y as well");
    scaleBy(box, 1.0, 2.0);
    EXPECT((asNumber(session.document().get(rect).width) == 30.0 && asNumber(session.document().get(rect).height) == 20.0),
           "a second drag goes on from what it had");
    EXPECT((session.undo() && asNumber(session.document().get(rect).height) == 10.0), "one undo takes back the second drag");
    EXPECT((session.undo() && asNumber(session.document().get(rect).width) == 20.0), "and one more the first");
    EXPECT((session.document().get(box).at.x == 10.0 && session.document().get(box).at.y == 10.0),
           "and one undo gave the place back with the shape");

    // A circle's radius, and a ring's two lengths, grow evenly; stretching one way is refused and changes nothing.
    Document round;
    const PanelId circle = round.add(Panel{.name = "circle"});
    const OpRef<Circle> disc = round.add(circle, Circle{.radius = 10_cm});
    const PanelId skirt = round.add(Panel{.name = "skirt"});
    const OpRef<RingSector> ring = round.add(skirt, RingSector{.innerLength = 60_cm, .sweep = 180_deg, .depth = 30_cm});
    Session roundSession(round, Threading::OneStepPerAdvance);
    drafting.handle(roundSession, ScalePanel{circle, 1.0, 1.0, DragPhase::Begin});
    const Outcome oval = drafting.handle(roundSession, ScalePanel{circle, 1.5, 1.0, DragPhase::Continue});
    EXPECT((oval.refused && oval.notice.contains("evenly")), "a circle is not stretched one way only");
    EXPECT((count<Scale>(roundSession.document(), circle) == 0 && asNumber(roundSession.document().get(disc).radius) == 10.0),
           "and nothing was changed or added");
    drafting.handle(roundSession, ScalePanel{circle, 1.5, 1.5, DragPhase::End});
    EXPECT((asNumber(roundSession.document().get(disc).radius) == 15.0 && count<Scale>(roundSession.document(), circle) == 0),
           "but it is scaled evenly, by its radius");
    drafting.handle(roundSession, ScalePanel{skirt, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(roundSession, ScalePanel{skirt, 2.0, 2.0, DragPhase::End});
    EXPECT((asNumber(roundSession.document().get(ring).innerLength) == 120.0 && asNumber(roundSession.document().get(ring).depth) == 60.0 &&
            asNumber(roundSession.document().get(ring).sweep) == 180.0),
           "a ring's waist and depth double, its sweep stays");
}

TEST_CASE("a shape that a formula sets, or an instance, is scaled by a Scale layer, which the next drag keeps changing") {
    Document doc;
    const Param wide = doc.add(Parameter{.name = "wide", .value = 20.0, .unit = Unit::Length});
    const PanelId box = doc.add(Panel{.name = "box", .at = {10, 10}});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = wide, .height = 10_cm});
    const PanelId twin = doc.add(Panel{.name = "twin"});
    doc.add(twin, Instance{.source = box});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto scaleBy = [&](PanelId panel, double x, double y) {
        drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
        drafting.handle(session, ScalePanel{panel, x, y, DragPhase::Continue});
        return drafting.handle(session, ScalePanel{panel, x, y, DragPhase::End});
    };
    scaleBy(box, 1.5, 1.0);
    EXPECT((count<Scale>(session.document(), box) == 1), "the first drag adds a Scale at the end");
    EXPECT((!asNumber(session.document().get(rect).width).has_value()), "the formula is still what sets the width");
    EXPECT_NEAR((session.editor().shapes()[box].length(rect.bottom())), (30.0), "half as wide again");
    EXPECT_NEAR((session.editor().shapes()[box].position(rect.bottomLeft()).x), (-5.0), "about the middle of its box");
    EXPECT((session.document().get(box).at.x == 10.0), "the layer keeps the middle where it was, so the place stays");
    scaleBy(box, 1.0, 2.0);
    EXPECT((count<Scale>(session.document(), box) == 1), "a second drag changes the same Scale");
    EXPECT((asNumber(last<Scale>(session.document(), box).x) == 1.5 && asNumber(last<Scale>(session.document(), box).y) == 2.0),
           "on top of what it had");
    EXPECT((session.undo() && asNumber(last<Scale>(session.document(), box).y) == 1.0), "one undo takes back the second drag");
    EXPECT((session.undo() && count<Scale>(session.document(), box) == 0), "and one more the first, with its layer");
    scaleBy(twin, 2.0, 2.0);
    EXPECT((count<Scale>(session.document(), twin) == 1), "an instance has no lengths of its own: it is scaled by a layer too");

    // A Scale that a formula drives is not dragged.
    Document driven = doc;
    driven.add(box, Scale{.x = wide, .y = 1.0});
    Session locked(driven, Threading::OneStepPerAdvance);
    const Outcome refused = drafting.handle(locked, ScalePanel{box, 2.0, 2.0, DragPhase::Begin});
    EXPECT((refused.refused && refused.notice.contains("formula")), "it says a formula sets it");

    // A change that would break the outline is refused, and says why.
    Document round;
    const Param radius = round.add(Parameter{.name = "radius", .value = 10.0, .unit = Unit::Length});
    const PanelId circle = round.add(Panel{.name = "circle"});
    round.add(circle, Circle{.radius = radius});
    Session circleSession(round, Threading::OneStepPerAdvance);
    drafting.handle(circleSession, ScalePanel{circle, 1.0, 1.0, DragPhase::Begin});
    const Outcome oval = drafting.handle(circleSession, ScalePanel{circle, 1.5, 1.0, DragPhase::Continue});
    EXPECT((oval.refused && oval.notice.contains("evenly")), "a whole circle is not stretched one way only");
    EXPECT((count<Scale>(circleSession.document(), circle) == 0), "a refused first change leaves no empty Scale layer behind");
    drafting.handle(circleSession, ScalePanel{circle, 1.5, 1.5, DragPhase::End});
    EXPECT((asNumber(last<Scale>(circleSession.document(), circle).x) == 1.5), "but it is scaled evenly");
}

TEST_CASE("a rectangle of plain numbers is scaled about the middle of its box in space, as one with a Scale layer is") {
    // The same rectangle twice: of plain numbers, and with a formula (so that it is scaled by a layer).
    // With the anchor in the middle, away from it (as a seam may leave it), and with none said.
    for (const std::optional<Vec2> anchor : {std::optional<Vec2>(Vec2{10, 5}), std::optional<Vec2>(Vec2{4, 9}), std::optional<Vec2>()}) {
        Document doc;
        const Param wide = doc.add(Parameter{.name = "wide", .value = 20.0, .unit = Unit::Length});
        const PanelId plain = doc.add(Panel{.name = "plain"});
        doc.add(plain, Rect{.width = 20_cm, .height = 10_cm});
        const PanelId driven = doc.add(Panel{.name = "driven", .at = {40, 0}});
        doc.add(driven, Rect{.width = wide, .height = 10_cm});
        for (const PanelId panel : {plain, driven}) {
            doc.arrange(panel, Arrangement{.placed = true, .at = {5, 100, 20}, .turn = 30, .tilt = 10, .roll = 20, .anchor = anchor});
        }
        Session session(doc, Threading::OneStepPerAdvance);
        Drafting drafting;
        // The middle of a flat panel's particles in space.
        const auto middleInSpace = [&](PanelId panel) {
            const sim::ClothMesh mesh = sim::meshOf(session.document(), session.editor().shapes());
            const sim::Placement placed = sim::arranged(session.document(), mesh);
            for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
                if (!(mesh.panels[p].panel == panel)) {
                    continue;
                }
                Vec3 low{1e9, 1e9, 1e9};
                Vec3 high{-1e9, -1e9, -1e9};
                for (const Vec3& at : placed[p]) {
                    low = {std::min(low.x, at.x), std::min(low.y, at.y), std::min(low.z, at.z)};
                    high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)};
                }
                return (low + high) * 0.5;
            }
            return Vec3{1e9, 0, 0};
        };
        for (const PanelId panel : {plain, driven}) {
            const Vec3 before = middleInSpace(panel);
            const Arrangement was = session.document().get(panel).arrangement;
            drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
            drafting.handle(session, ScalePanel{panel, 1.5, 1.2, DragPhase::Continue});
            drafting.handle(session, ScalePanel{panel, 2.0, 2.0, DragPhase::End});
            EXPECT((length(middleInSpace(panel) - before) < 1e-6), "the middle of the panel stays at the same point in space");
            const Arrangement now = session.document().get(panel).arrangement;
            EXPECT((now.at.x == was.at.x && now.at.y == was.at.y && now.at.z == was.at.z && now.turn == was.turn),
                   "its place in space is not what moved");
            EXPECT((session.undo() && session.document().get(panel).arrangement == was), "one undo gives the anchor back with the shape");
            // Out and back again within one drag: exactly as it was.
            drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
            drafting.handle(session, ScalePanel{panel, 1.7, 1.7, DragPhase::Continue});
            drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::End});
            EXPECT((session.document().get(panel).arrangement == was),
                   "a drag back to where it began leaves the arrangement exactly as it was");
        }
        EXPECT((count<Scale>(session.document(), plain) == 0), "no layer was added to the plain one");
    }
}

TEST_CASE("a switched-off Scale is not the one the gizmo changes") {
    Document doc;
    const Param wide = doc.add(Parameter{.name = "wide", .value = 20.0, .unit = Unit::Length});
    const PanelId box = doc.add(Panel{.name = "box"});
    doc.add(box, Rect{.width = wide, .height = 10_cm});
    const OpRef<Scale> off = doc.add(box, Scale{.x = 1.5, .y = 1.5});
    doc.setEnabled(off.id, false);
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ScalePanel{box, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{box, 2.0, 2.0, DragPhase::End});
    EXPECT((count<Scale>(session.document(), box) == 2), "a new Scale is added instead");
    EXPECT((asNumber(session.document().get(off).x) == 1.5), "the switched-off one is left as it was");
}

TEST_CASE("a refused scale change does not take the next accepted one into an earlier undo step") {
    Document doc;
    const PanelId circle = doc.add(Panel{.name = "circle"});
    doc.add(circle, Circle{.radius = 10_cm});
    const OpRef<Scale> layer = doc.add(circle, Scale{.x = 1.2, .y = 1.2});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, DrawRect{{50.0, 50.0}, 5.0, 5.0});  // an earlier step, which must stay
    drafting.handle(session, ScalePanel{circle, 1.0, 1.0, DragPhase::Begin});
    EXPECT((drafting.handle(session, ScalePanel{circle, 1.5, 1.0, DragPhase::Continue}).refused), "stretching one way is refused");
    drafting.handle(session, ScalePanel{circle, 1.5, 1.5, DragPhase::End});
    EXPECT_NEAR((*asNumber(session.document().get(layer).x)), (1.8), "then the even change is accepted");
    EXPECT((session.undo() && session.document().panels().size() == 2 && asNumber(session.document().get(layer).x) == 1.2),
           "one undo takes back only the drag");
}

TEST_CASE("a handle dragged under a later Scale follows the pointer") {
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, BendEdge{box, rect.bottom(), true});
    const OpRef<Bezier> curve = *curveOf(session.document(), box, rect.bottom());
    const double before = *asNumber(session.document().get(curve).startHandle.x);
    EXPECT((tests::change(session, [&](Document& d) { d.add(box, Scale{.x = 2.0, .y = 1.0}); }).has_value()), "a Scale after the curve");
    drag(drafting, session, MoveHandle{box, rect.bottom(), false, {}, DragPhase::Begin}, 4.0, 0.0);
    EXPECT_NEAR((*asNumber(session.document().get(curve).startHandle.x) - before), (2.0),
                "4 cm of drag moves a handle that is drawn twice as wide by 2 cm of offset");
}

TEST_CASE("a symmetric panel is scaled before its mirror, and stays symmetric") {
    const Half half;
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ScalePanel{half.panel, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{half.panel, 2.0, 1.0, DragPhase::End});
    const Pattern& shape = session.editor().shapes()[half.panel];
    EXPECT((session.editor().shapes().ok()), "nothing breaks");
    EXPECT_NEAR((shape.length(half.rect.bottom()) + shape.length(half.fold.image(half.rect.bottom()))), (40.0),
                "both halves are twice as wide");
    EXPECT_NEAR((shape.length(half.rect.bottom())), (shape.length(half.fold.image(half.rect.bottom()))), "and the same width");
    const double height = *asNumber(session.document().get(half.rect).height);
    drafting.handle(session, ScalePanel{half.panel, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{half.panel, 1.0, 0.5, DragPhase::End});
    EXPECT((count<Scale>(session.document(), half.panel) == 0 && asNumber(session.document().get(half.rect).height) == height * 0.5),
           "the mirror applied last is looked past: the Rect under it is what changes");
}

TEST_CASE("a panel carried and turned in space is placed, not reshaped, one undo step a drag") {
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    doc.arrange(box, Arrangement{.placed = true, .at = {5, 100, 20}, .turn = 30});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const Arrangement was = session.document().get(box).arrangement;
    const std::uint64_t shapes = session.editor().shapesVersion();

    drafting.handle(session, MoveInSpace{box, {0, 0, 0}, DragPhase::Begin});
    drafting.handle(session, MoveInSpace{box, {3, -2, 1}, DragPhase::Continue});
    drafting.handle(session, MoveInSpace{box, {4, -2, 1}, DragPhase::End});
    const Arrangement moved = session.document().get(box).arrangement;
    EXPECT((moved.at.x == 9.0 && moved.at.y == 98.0 && moved.at.z == 21.0 && moved.turn == 30.0),
           "carried by how far it was dragged since the drag began");
    EXPECT((session.editor().shapesVersion() == shapes && std::abs(session.editor().shapes()[box].length(rect.bottom()) - 20.0) < 1e-9),
           "placing is not shape");
    EXPECT((session.undo() && session.document().get(box).arrangement == was), "the whole drag is one undo step");

    drafting.handle(session, TurnInSpace{box, {0, 1, 0}, 0.0, DragPhase::Begin});
    drafting.handle(session, TurnInSpace{box, {0, 1, 0}, 20.0, DragPhase::Continue});
    drafting.handle(session, TurnInSpace{box, {0, 1, 0}, 15.0, DragPhase::End});
    const Arrangement turned = session.document().get(box).arrangement;
    EXPECT((std::abs(turned.turn - 45.0) < 1e-9 && turned.at.x == was.at.x && turned.at.z == was.at.z),
           "turned about y by the angle since the drag began, about its anchor");
    EXPECT((session.undo() && session.document().get(box).arrangement == was), "one undo step too");
    EXPECT((!session.editor().canUndo()), "and nothing else was changed");
}

TEST_CASE("a turn in space about a point, as a gizmo on fallen cloth asks for, carries the anchor round it") {
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    doc.arrange(box, Arrangement{.placed = true, .at = {10, 100, 20}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const Vec3 about{10, 60, 20};  // 40 cm below the anchor
    drafting.handle(session, TurnInSpace{box, {0, 0, 1}, 30.0, DragPhase::Begin, about});
    drafting.handle(session, TurnInSpace{box, {0, 0, 1}, 90.0, DragPhase::End, about});
    const Arrangement now = session.document().get(box).arrangement;
    EXPECT((std::abs(now.at.x + 30.0) < 1e-9 && std::abs(now.at.y - 60.0) < 1e-9 && std::abs(now.at.z - 20.0) < 1e-9),
           "the anchor went a quarter of the way round the point");
    EXPECT((std::abs(now.roll - 90.0) < 1e-9), "and the panel turned with it, by the angle since the drag began");
    EXPECT((session.undo() && session.document().get(box).arrangement.at.y == 100.0 && !session.editor().canUndo()), "one undo step");
}

TEST_CASE("several selected panels move together by as much as the one taken hold of, as one undo step") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, MovePanel{row.b, {40.0, 0.0}, DragPhase::Begin});
    drafting.handle(session, MovePanel{row.b, {52.0, -3.0}, DragPhase::Continue});
    drafting.handle(session, MovePanel{row.b, {52.0, -3.0}, DragPhase::End});
    const Document& doc = session.document();
    EXPECT((doc.get(row.b).at.x == 52.0 && doc.get(row.b).at.y == -3.0), "the panel taken hold of is where it was dragged");
    EXPECT((doc.get(row.a).at.x == 12.0 && doc.get(row.a).at.y == -3.0), "the other selected panel moved by the same");
    EXPECT((doc.get(row.c).at.x == 80.0 && doc.get(row.c).at.y == 0.0), "a panel not selected stays");
    EXPECT((session.undo() && session.document().get(row.a).at.x == 0.0 && session.document().get(row.b).at.x == 40.0),
           "one undo puts both back");

    // A panel that is not selected is moved alone, even if others are selected.
    drafting.handle(session, MovePanel{row.c, {80.0, 0.0}, DragPhase::Begin});
    drafting.handle(session, MovePanel{row.c, {90.0, 0.0}, DragPhase::End});
    EXPECT((session.document().get(row.c).at.x == 90.0 && session.document().get(row.a).at.x == 0.0 &&
            session.document().get(row.b).at.x == 40.0),
           "a panel outside the selection moves alone");
}

TEST_CASE("several selected panels turn about the middle of the group; the shapes do not change") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    const std::optional<Vec2> middle = middleOfPanels(session.document(), session.editor().shapes(), {row.a, row.b});
    REQUIRE(middle.has_value());
    EXPECT((std::abs(middle->x - 30.0) < 1e-9 && std::abs(middle->y - 5.0) < 1e-9),
           "the middle of the box that holds a (0 to 20) and b (40 to 60)");
    EXPECT((!middleOfPanels(session.document(), session.editor().shapes(), {}).has_value()), "no panels have no middle");

    drafting.handle(session, RotatePanel{row.a, 0.0, DragPhase::Begin});
    drafting.handle(session, RotatePanel{row.a, 90.0, DragPhase::End});
    const Document& doc = session.document();
    EXPECT((std::abs(doc.get(row.a).angle - 90.0) < 1e-9 && std::abs(doc.get(row.b).angle - 90.0) < 1e-9), "both turn by the angle given");
    // The middle is (30, 5): a's origin is 30 left and 5 below it, and a quarter turn counter-clockwise puts it 5 right and 30 below.
    EXPECT((std::abs(doc.get(row.a).at.x - 35.0) < 1e-9 && std::abs(doc.get(row.a).at.y + 25.0) < 1e-9),
           "a's origin turned about the middle of the group");
    EXPECT((std::abs(doc.get(row.b).at.x - 35.0) < 1e-9 && std::abs(doc.get(row.b).at.y - 15.0) < 1e-9), "and so is b's");
    EXPECT((std::abs(session.editor().shapes()[row.a].length(OpRef<Rect>(doc.operations(row.a)[0]).bottom()) - 20.0) < 1e-9),
           "turning is not shape");
    EXPECT((session.undo() && session.document().get(row.a).angle == 0.0 && session.document().get(row.b).at.x == 40.0),
           "one undo turns them back");
}

TEST_CASE("several selected panels are scaled together about the middle of the group, evenly, one undo step") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    const auto widthOf = [&](PanelId panel) {
        return *asNumber(std::get<Rect>(session.document().get(session.document().operations(panel).front())).width);
    };

    drafting.handle(session, ScalePanel{row.a, 1.0, 1.0, DragPhase::Begin});
    const Outcome uneven = drafting.handle(session, ScalePanel{row.a, 1.5, 1.0, DragPhase::Continue});
    EXPECT((uneven.refused && !uneven.notice.empty() && !session.editor().canUndo()),
           "stretched one way, they are refused with a sentence and nothing changes");
    drafting.handle(session, ScalePanel{row.a, 1.5, 1.5, DragPhase::Continue});
    drafting.handle(session, ScalePanel{row.a, 1.5, 1.5, DragPhase::End});
    const Document& doc = session.document();
    EXPECT((widthOf(row.a) == 30.0 && widthOf(row.b) == 30.0 && widthOf(row.c) == 20.0),
           "both selected panels are half as big again; the third is left");
    EXPECT((count<Scale>(doc, row.a) == 0 && count<Scale>(doc, row.b) == 0), "no layer is added to either");
    // The middle of the group is (30, 5): a's origin was 30 left of it and 5 below, and is now 1.5 times as far.
    EXPECT((std::abs(doc.get(row.a).at.x + 15.0) < 1e-9 && std::abs(doc.get(row.a).at.y + 2.5) < 1e-9),
           "a's place moved away from the middle of the group");
    EXPECT((std::abs(doc.get(row.b).at.x - 45.0) < 1e-9 && std::abs(doc.get(row.b).at.y + 2.5) < 1e-9), "and so did b's");
    const std::optional<Vec2> middle = middleOfPanels(doc, session.editor().shapes(), {row.a, row.b});
    EXPECT((middle && std::abs(middle->x - 30.0) < 1e-9 && std::abs(middle->y - 5.0) < 1e-9), "the middle of the group stays where it was");
    EXPECT((session.undo() && widthOf(row.a) == 20.0 && widthOf(row.b) == 20.0 && session.document().get(row.b).at.x == 40.0),
           "one undo puts both back");
}

TEST_CASE("a group scales a panel that a formula sets by a layer, and keeps the middle of the group where it was") {
    Document doc;
    const Param wide = doc.add(Parameter{.name = "wide", .value = 20.0, .unit = Unit::Length});
    const PanelId a = doc.add(Panel{.name = "a", .at = {0, 0}});
    doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId b = doc.add(Panel{.name = "b", .at = {40, 0}});
    doc.add(b, Rect{.width = wide, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{a, b}, Pick::Replace});
    const auto box = [&](PanelId panel) {
        const Bounds own = *bounds(session.editor().shapes()[panel]);
        const Panel& placed = session.document().get(panel);
        return Bounds{own.min + placed.at, own.max + placed.at};
    };
    const Vec2 before = *middleOfPanels(session.document(), session.editor().shapes(), {a, b});
    drafting.handle(session, ScalePanel{a, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{a, 2.0, 2.0, DragPhase::End});
    EXPECT((count<Scale>(session.document(), a) == 0 && count<Scale>(session.document(), b) == 1), "a is scaled itself, b by a layer");
    const Vec2 after = *middleOfPanels(session.document(), session.editor().shapes(), {a, b});
    EXPECT((std::abs(after.x - before.x) < 1e-9 && std::abs(after.y - before.y) < 1e-9), "the middle of the group does not move");
    EXPECT((std::abs(box(a).min.x + 30.0) < 1e-9 && std::abs(box(b).max.x - 90.0) < 1e-9),
           "the whole arrangement is twice as big about it: 0 to 60 becomes -30 to 90");
    EXPECT((std::abs(box(b).max.x - box(b).min.x - 40.0) < 1e-9), "b is twice as wide");
}

TEST_CASE("the scale gizmo does not scale a rectangle's numbers past a length given to one of its edges") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(panel, SetLength{.edge = rect.top(), .length = 30_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{panel, 2.0, 2.0, DragPhase::Continue});
    drafting.handle(session, ScalePanel{panel, 2.0, 2.0, DragPhase::End});
    EXPECT((count<Scale>(session.document(), panel) == 1 && asNumber(session.document().get(rect).width) == 20.0),
           "a Scale layer is added and the rectangle's own width is left alone");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (60.0), "so the top is scaled with the rest");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.bottom())), (40.0), "and so is the bottom");
}

//----------------------------------------------------------------------------
// An edge's length typed on the table.

TEST_CASE("double-clicking an edge that nothing sets gives it a length of its own, as long as it is now, one undo step") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "shirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(panel,
            AdjustPoint{.corner = rect.topRight(), .dx = -3_cm, .dy = -4_cm});  // the shoulder slopes: its length is nobody's setting
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const double before = session.editor().shapes()[panel].length(rect.top());

    const Outcome typed = drafting.handle(session, EditLength{panel, rect.top()});
    REQUIRE(typed.typeLength.has_value());
    EXPECT((count<SetLength>(session.document(), panel) == 1 &&
            std::holds_alternative<SetLength>(session.document().get(typed.typeLength->operation))),
           "a length is added, and it is the one to type");
    EXPECT((typed.typeLength->field == FieldId{0} && typed.typeLength->label.find("Length of") == 0), "its one field, named for the edge");
    EXPECT((last<SetLength>(session.document(), panel).edge == rect.top() &&
            last<SetLength>(session.document(), panel).keeping == SetLength::Keeping::Middle),
           "of the edge, moving both ends");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (before), "the shape has not changed");
    EXPECT((session.editor().shapes().ok()), "and it is no problem");

    const Outcome again = drafting.handle(session, EditLength{panel, rect.top()});
    EXPECT((again.typeLength && again.typeLength->operation == typed.typeLength->operation &&
            count<SetLength>(session.document(), panel) == 1),
           "the second double-click types into the same length, it adds none");

    REQUIRE(tests::change(session, [&](Document& d) { d.set(typed.typeLength->operation, typed.typeLength->field, Expr(12_cm)); }));
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (12.0), "typing the number gives the edge that length");

    EXPECT((session.undo() && session.undo() && count<SetLength>(session.document(), panel) == 0),
           "undo takes the typed length back, and one more the added layer");

    // A rectangle's top is its width's business, as it was.
    Document plain;
    const PanelId box = plain.add(Panel{.name = "box"});
    const OpRef<Rect> square = plain.add(box, Rect{.width = 20_cm, .height = 30_cm});
    Session boxSession(plain, Threading::OneStepPerAdvance);
    const Outcome width = drafting.handle(boxSession, EditLength{box, square.top()});
    EXPECT((width.typeLength && width.typeLength->operation == OpId(square) && count<SetLength>(boxSession.document(), box) == 0),
           "an edge with a setting of its own still types that, and adds nothing");
}

TEST_CASE("an edge that cannot be given a length is refused with why, and no layer is left behind; a free curve can be given one") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {-2_cm, 3_cm}, .endHandle = {2_cm, 3_cm}});
    const PanelId disc = doc.add(Panel{.name = "disc"});
    const OpRef<Circle> circle = doc.add(disc, Circle{.radius = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome round = drafting.handle(session, EditLength{disc, circle.arc()});
    EXPECT((!round.typeLength && round.refused && !round.notice.empty() && count<SetLength>(session.document(), disc) == 0),
           "a whole circle says why");
    EXPECT((session.editor().shapes().ok() && !session.editor().canUndo()), "nothing changed, nothing to undo");
    const Outcome curve = drafting.handle(session, EditLength{panel, rect.top()});
    EXPECT((curve.typeLength && !curve.refused && session.editor().shapes().ok()), "a free curve is given a length to type (#200)");
}

TEST_CASE("on a symmetric panel the length is given to the drawn side and keeps the fold where it is") {
    Half half;
    half.doc.add(half.panel, AdjustPoint{.corner = half.rect.topRight(), .dx = -2_cm, .dy = 0_cm});
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome typed = drafting.handle(session, EditLength{half.panel, half.fold.image(half.rect.top())});
    REQUIRE(typed.typeLength.has_value());
    EXPECT((last<SetLength>(session.document(), half.panel).edge == half.rect.top()),
           "a double-click on the mirrored top makes the length of the drawn top");
    EXPECT((last<SetLength>(session.document(), half.panel).keeping == SetLength::Keeping::End),
           "which keeps its end, the corner on the fold");
    REQUIRE(tests::change(session, [&](Document& d) { d.set(typed.typeLength->operation, typed.typeLength->field, Expr(12_cm)); }));
    EXPECT_NEAR((session.editor().shapes()[half.panel].length(half.fold.image(half.rect.top()))), (12.0), "both halves of the top follow");
    EXPECT_NEAR((session.editor().shapes()[half.panel].position(half.rect.topLeft()).x), (0.0), "and the fold stays on the axis");

    const Outcome side = drafting.handle(session, EditLength{half.panel, half.rect.right()});
    REQUIRE(side.typeLength.has_value());
    EXPECT((last<SetLength>(session.document(), half.panel).edge == half.rect.right() &&
            last<SetLength>(session.document(), half.panel).keeping == SetLength::Keeping::Middle),
           "an edge away from the fold moves both its ends");
}

TEST_CASE("the Length tool gives an edge a length of its own even where its shape sets it, and is then done") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 80_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Length);

    const Outcome made = drafting.handle(session, EditLength{panel, rect.top(), true});
    REQUIRE(made.typeLength.has_value());
    EXPECT((count<SetLength>(session.document(), panel) == 1 && last<SetLength>(session.document(), panel).edge == rect.top()),
           "the top is given a length, though the rectangle's width sets it");
    EXPECT((drafting.tool() == Tool::Select), "the tool has done its work");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (40.0), "the shape has not changed yet");

    REQUIRE(tests::change(session, [&](Document& d) { d.set(made.typeLength->operation, made.typeLength->field, Expr(50_cm)); }));
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (50.0), "typing the waist widens the top");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.bottom())), (40.0), "and the bottom keeps the rectangle's width");

    drafting.use(Tool::Length);
    const Outcome again = drafting.handle(session, EditLength{panel, rect.top(), true});
    EXPECT(
        (again.typeLength && again.typeLength->operation == made.typeLength->operation && count<SetLength>(session.document(), panel) == 1),
        "a second click types into the same length");

    const Outcome ankle = drafting.handle(session, EditLength{panel, rect.bottom(), true});
    EXPECT((ankle.typeLength && count<SetLength>(session.document(), panel) == 2), "and the bottom can be given its own");

    Document round;
    const PanelId disc = round.add(Panel{.name = "disc"});
    const OpRef<Circle> circle = round.add(disc, Circle{.radius = 10_cm});
    Session roundSession(round, Threading::OneStepPerAdvance);
    drafting.use(Tool::Length);
    const Outcome refused = drafting.handle(roundSession, EditLength{disc, circle.arc(), true});
    EXPECT((refused.refused && drafting.tool() == Tool::Length),
           "an edge that cannot have a length is refused, and the tool stays for another");
}

TEST_CASE("a length is the shape's setting or the edge's own, and either can be chosen again") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 80_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome shape = drafting.handle(session, EditLength{panel, rect.top()});
    REQUIRE(shape.typeLength.has_value());
    EXPECT((!shape.typeLength->ownLength && shape.typeLength->canSwitch && shape.typeLength->operation == OpId(rect)),
           "a rectangle's top is its width, and the window may offer an edge of its own");

    const Outcome own = drafting.handle(session, EditLength{panel, rect.top(), true});
    REQUIRE(own.typeLength.has_value());
    EXPECT((own.typeLength->ownLength && own.typeLength->canSwitch && own.typeLength->keeping == SetLength::Keeping::Middle &&
            own.typeLength->edge == rect.top()),
           "an own length says so, which end it keeps, and that the shape's setting can be chosen again");
    REQUIRE(tests::change(session, [&](Document& d) { d.set(own.typeLength->operation, own.typeLength->field, Expr(55_cm)); }));
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (55.0), "the top has its own length");

    const Outcome back = drafting.handle(session, UseShapeLength{panel, rect.top()});
    EXPECT((back.typeLength && back.typeLength->operation == OpId(rect) && !back.typeLength->ownLength &&
            count<SetLength>(session.document(), panel) == 0),
           "choosing the shape's setting removes the own length");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (40.0), "and the top is the rectangle's width again");
    EXPECT((session.undo() && count<SetLength>(session.document(), panel) == 1), "in one undo step");

    // An edge whose corners were moved is nobody's setting; there is nothing to go back to.
    REQUIRE(tests::change(session, [&](Document& d) { d.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 3_cm, .dy = 0_cm}); }));
    const Outcome lost = drafting.handle(session, UseShapeLength{panel, rect.top()});
    EXPECT((lost.refused && !lost.notice.empty() && count<SetLength>(session.document(), panel) == 1),
           "when the shape's setting would not give the length, it says so and takes nothing away");

    Document shirt;
    const PanelId front = shirt.add(Panel{.name = "front"});
    const OpRef<Rect> body = shirt.add(front, Rect{.width = 20_cm, .height = 30_cm});
    shirt.add(front, AdjustPoint{.corner = body.topRight(), .dx = -3_cm, .dy = -4_cm});
    Session shirtSession(shirt, Threading::OneStepPerAdvance);
    const Outcome shoulder = drafting.handle(shirtSession, EditLength{front, body.top()});
    EXPECT((shoulder.typeLength && shoulder.typeLength->ownLength && shoulder.typeLength->canSwitch),
           "an edge whose shape has a setting for it can switch, even after a corner was moved");
}

TEST_CASE("giving up an edge's own length is refused where the shape's setting would give it none, and the length stays") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "Back of shirt"});
    const OpRef<Rect> body = doc.add(front, Rect{.width = 40_cm, .height = 30_cm});
    doc.add(front, AdjustPoint{.corner = body.topRight(), .dx = -3_cm, .dy = 0_cm});  // the shoulder: the shape no longer sets its length
    doc.add(front, SetLength{.edge = body.top(), .length = 30_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const double before = session.editor().shapes()[front].length(body.top());

    const Outcome refused = drafting.handle(session, UseShapeLength{front, body.top()});
    EXPECT((refused.refused && !refused.notice.empty() && count<SetLength>(session.document(), front) == 1),
           "nothing is taken away, and it says why");
    EXPECT_NEAR((session.editor().shapes()[front].length(body.top())), (before), "the edge is as it was");
    EXPECT((refused.typeLength && refused.typeLength->ownLength && refused.typeLength->canSwitch),
           "and what is typed is still the edge's own length, for the window to show again");
    EXPECT((refused.typeLength->caption == "Length of top edge"),
           "the caption names the edge, not the panel, which may be called anything");
    EXPECT((!session.editor().canUndo()), "with nothing to undo");
}

TEST_CASE("giving up an edge's own length keeps one that is switched off") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 80_cm});
    const OpRef<SetLength> alternative = doc.add(panel, SetLength{.edge = rect.top(), .length = 35_cm});
    doc.setEnabled(alternative, false);
    const OpRef<SetLength> inForce = doc.add(panel, SetLength{.edge = rect.top(), .length = 50_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome back = drafting.handle(session, UseShapeLength{panel, rect.top()});
    EXPECT((back.typeLength && !back.typeLength->ownLength), "the shape's setting gives the top its length again");
    EXPECT((count<SetLength>(session.document(), panel) == 1 && session.document().contains(alternative.id) &&
            !session.document().contains(inForce.id)),
           "the length in force is gone, and the one that was switched off is kept, as the user left it");
    EXPECT((!session.document().enabled(alternative.id)), "still off");
}

TEST_CASE("typing the distance between the ends of a line gives it a layer, as long as it is now, and moves the corners") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "leg"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 60_cm});
    const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Length);
    const auto width = [&] {
        const InternalLine& line = session.editor().shapes()[panel].line(across.line.line());
        return length(line.end - line.start);
    };

    const Outcome typed = drafting.handle(session, EditLineLength{panel, across.line.line()});
    REQUIRE(typed.typeLength.has_value());
    EXPECT((typed.typeLength->line == across.line.line() &&
            std::holds_alternative<SetLineLength>(session.document().get(typed.typeLength->operation))),
           "a layer is made, and it is the one to type");
    EXPECT((count<SetLineLength>(session.document(), panel) == 1 && drafting.tool() == Tool::Select),
           "one layer, and the Length tool has done its work");
    EXPECT_NEAR(width(), 20.0, "it is as long as the line was: nothing moves");
    EXPECT((session.editor().shapes().ok()), "and it is no problem");

    const Outcome again = drafting.handle(session, EditLineLength{panel, across.line.line()});
    EXPECT((again.typeLength && again.typeLength->operation == typed.typeLength->operation &&
            count<SetLineLength>(session.document(), panel) == 1),
           "a second click types into the same layer");

    REQUIRE(tests::change(session, [&](Document& d) { d.set(typed.typeLength->operation, typed.typeLength->field, Expr(30_cm)); }));
    EXPECT_NEAR(width(), 30.0, "typing the number gives the line that length");
    REQUIRE(session.run(SetKeeping{typed.typeLength->operation, SetLength::Keeping::Start}));
    EXPECT((last<SetLineLength>(session.document(), panel).keeping == SetLength::Keeping::Start), "which end stays is the layer's too");
    EXPECT((session.undo() && session.undo() && session.undo() && count<SetLineLength>(session.document(), panel) == 0),
           "undo takes it all back");

    // A line with an end inside the panel has nothing to move.
    Document inside;
    const PanelId box = inside.add(Panel{.name = "box"});
    const OpRef<Rect> square = inside.add(box, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<LineBetween> loose = inside.add(
        box, LineBetween{.from = square.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = square.bottomLeft(), .toOffset = {10_cm, 5_cm}});
    Session boxSession(inside, Threading::OneStepPerAdvance);
    const Outcome refused = drafting.handle(boxSession, EditLineLength{box, loose.line()});
    EXPECT((!refused.typeLength && refused.refused && count<SetLineLength>(boxSession.document(), box) == 0),
           "refused, and no layer is left behind");
}

//----------------------------------------------------------------------------
// Panels deleted, copied, pasted, added beside and sewn as others.

TEST_CASE("a panel is deleted with its layers, one undo step; what used it shows a problem") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId twin = doc.add(Panel{.name = "twin"});
    doc.add(twin, Instance{.source = front});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanel{front});

    const Outcome done = drafting.handle(session, DeletePanel{front});
    EXPECT((done.notice.empty() && !session.document().contains(front)), "the panel is gone");
    EXPECT((!drafting.selection().panel.has_value()), "and nothing is selected any more");
    EXPECT((!session.editor().shapes().ok()), "the instance that followed it shows a problem; the delete was not refused");
    EXPECT((session.undo() && session.document().contains(front) && session.editor().shapes().ok()),
           "one undo brings it back, and the instance is well again");
    EXPECT((!session.editor().canUndo()), "that was one step");

    drafting.handle(session, DeletePanel{PanelId{999}});
    EXPECT((!session.editor().canUndo()), "a panel that does not exist is nothing to delete");
}

TEST_CASE("Delete with no corner selected deletes the selected panel; with nothing selected it says so") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome nothing = drafting.handle(session, DeleteSelection{});
    EXPECT((nothing.refused && !nothing.notice.empty() && session.document().contains(front)),
           "nothing selected: a sentence and no change");

    drafting.handle(session, SelectPanel{front});
    drafting.handle(session, DeleteSelection{});
    EXPECT((!session.document().contains(front) && !drafting.selection().panel), "the selected panel goes");
    EXPECT((session.undo() && session.document().contains(front) && !session.editor().canUndo()), "as one undo step");
}

TEST_CASE("Delete removes corners added with the Point tool and refuses the corners of a shape") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, AddPointOn{front, OutlinePoint{.edge = rect.bottom(), .along = 0.25, .position = {}}});
    drafting.handle(session, AddPointOn{front, OutlinePoint{.edge = rect.top(), .along = 0.5, .position = {}}});
    REQUIRE(session.document().operations(front).size() == 3);
    const std::vector<OpId> layers = session.document().operations(front);
    const CornerRef first = OpRef<AddPoint>(layers[1]).corner();
    const CornerRef second = OpRef<AddPoint>(layers[2]).corner();

    drafting.handle(session, SelectCorners{{{front, first}}, Pick::Replace});
    const Outcome done = drafting.handle(session, DeleteSelection{});
    EXPECT((!done.refused && session.document().operations(front).size() == 2 && session.document().operations(front)[1] == layers[2]),
           "that point's layer is dropped");
    EXPECT((drafting.selection().corners.empty() && drafting.selection().panel == front), "no corner is selected now, the panel still is");
    EXPECT((session.undo() && session.document().operations(front).size() == 3), "undo brings the point back");

    drafting.handle(session, SelectCorners{{{front, first}, {front, second}}, Pick::Replace});
    drafting.handle(session, DeleteSelection{});
    EXPECT((session.document().operations(front).size() == 1), "two points go together");
    EXPECT((session.undo() && session.document().operations(front).size() == 3), "in one undo step");

    drafting.handle(session, SelectCorners{{{front, rect.topLeft()}}, Pick::Replace});
    const std::size_t steps = session.editor().version();
    const Outcome refused = drafting.handle(session, DeleteSelection{});
    EXPECT((refused.refused && refused.notice.contains("1. Rectangle") && refused.notice.contains("Remove or change that layer")),
           "a corner of the rectangle says which layer it belongs to");
    EXPECT((refused.openLayer == layers[0]), "and that layer is the one to open");
    EXPECT((session.editor().version() == steps && drafting.selection().corners.size() == 1), "and nothing changes");

    drafting.handle(session, SelectCorners{{{front, first}, {front, rect.topLeft()}}, Pick::Replace});
    const Outcome mixed = drafting.handle(session, DeleteSelection{});
    EXPECT((mixed.refused && session.document().operations(front).size() == 3),
           "one corner of a shape among the points refuses all of them");
}

TEST_CASE("a copied panel is pasted with its middle at the pointer and follows the same parameter") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 20_cm});
    const PanelId front = doc.add(Panel{.name = "front", .at = {5, 5}});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = width, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    EXPECT((drafting.copied().empty()), "nothing is copied at first");

    const Outcome nothing = drafting.handle(session, PastePanel{Vec2{0, 0}});
    EXPECT((nothing.refused && !nothing.notice.empty() && !session.editor().canUndo()), "pasting before copying says so");

    const Outcome noneChosen = drafting.handle(session, CopySelection{});
    EXPECT((noneChosen.refused && !noneChosen.notice.empty() && drafting.copied().empty()),
           "with nothing selected there is nothing to copy");
    drafting.handle(session, SelectPanel{front});
    const Outcome copied = drafting.handle(session, CopySelection{});
    EXPECT((!copied.refused && !copied.notice.empty() && drafting.copied() == std::vector<PanelId>{front} && !session.editor().canUndo()),
           "copying remembers the panel and changes no document");

    drafting.handle(session, PastePanel{Vec2{100, 40}});
    const std::vector<PanelId> panels = session.document().panels();
    REQUIRE(panels.size() == 2);
    const PanelId pasted = panels[1];
    EXPECT((drafting.selection().panel == pasted && session.document().get(pasted).name == "front copy"),
           "the copy is selected and named for its source");
    const Panel& placed = session.document().get(pasted);
    EXPECT_NEAR(placed.at.x + 10.0, 100.0, "the middle of its 20 cm width is under the pointer in x");
    EXPECT_NEAR(placed.at.y + 5.0, 40.0, "and its 10 cm height in y");
    EXPECT((session.undo() && session.document().panels().size() == 1 && !session.editor().canUndo()), "a paste is one undo step");
    session.redo();

    drafting.handle(session, PastePanel{Vec2{100, 80}});
    EXPECT((session.document().panels().size() == 3 && session.document().get(session.document().panels()[2]).name == "front copy 2"),
           "pasting again copies the same panel, with a free name");

    EXPECT(tests::change(session, [&](Document& d) { d.set(width, Expr(30_cm)); }).has_value(), "the parameter is changed");
    EXPECT_NEAR(session.editor().shapes()[front].length(rect.bottom()), 30.0, "the source follows the parameter");
    EXPECT_NEAR(session.editor().shapes()[pasted].length(OpRef<Rect>(session.document().operations(pasted)[0]).bottom()), 30.0,
                "and so does the copy");
}

// #138
TEST_CASE("pasted copies follow the pointer until they are put down, as one undo step, and a cancel takes them back unmade") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanel{front});
    drafting.handle(session, CopySelection{});
    const auto middle = [&](PanelId panel) { return session.document().get(panel).at + Vec2{10.0, 5.0}; };

    drafting.handle(session, PastePanel{Vec2{100, 40}, DragPhase::Begin});
    REQUIRE(session.document().panels().size() == 2);
    const PanelId pasted = session.document().panels()[1];
    drafting.handle(session, PastePanel{Vec2{130, 60}, DragPhase::Continue});
    EXPECT_NEAR(middle(pasted).x, 130.0, "the copy follows the pointer in x");
    EXPECT_NEAR(middle(pasted).y, 60.0, "and in y");
    drafting.handle(session, PastePanel{Vec2{140, 70}, DragPhase::End});
    EXPECT_NEAR(middle(pasted).x, 140.0, "and is put down where it is let go");
    EXPECT((session.undo() && session.document().panels().size() == 1 && !session.editor().canUndo()),
           "pasting and carrying it is one undo step");

    drafting.handle(session, PastePanel{Vec2{100, 40}, DragPhase::Begin});
    drafting.handle(session, PastePanel{Vec2{130, 60}, DragPhase::Continue});
    drafting.handle(session, CancelDrag{});
    EXPECT((session.document().panels().size() == 1 && !session.editor().canUndo()),
           "a cancel takes the copy back, and leaves no undo step");
}

TEST_CASE("pasting without a place goes beside the original; a copied panel that is gone is refused") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanel{front});
    drafting.handle(session, CopySelection{});
    drafting.handle(session, PastePanel{std::nullopt});
    const PanelId pasted = session.document().panels()[1];
    EXPECT((session.document().get(pasted).at.x > 20.0 && session.document().get(pasted).at.y == 0.0),
           "just right of the original, as Duplicate does");

    drafting.handle(session, DeletePanel{front});
    const std::uint64_t version = session.editor().version();
    const Outcome gone = drafting.handle(session, PastePanel{Vec2{0, 0}});
    EXPECT((gone.refused && !gone.notice.empty() && session.editor().version() == version), "the panel is gone: a sentence, and no change");
    EXPECT((drafting.copied().empty()), "and nothing stays copied");
}

TEST_CASE("a copy keeps its source's turn on the table: pasted under the pointer, duplicated clear of it") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front", .at = {5, 5}, .angle = 30.0});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    // The box a panel takes up on the table, turned as it is.
    const auto onTable = [&](PanelId panel) {
        const Panel& placed = session.document().get(panel);
        const Bounds own = *bounds(turned(session.editor().shapes()[panel], placed.angle));
        return Bounds{own.min + placed.at, own.max + placed.at};
    };
    drafting.handle(session, SelectPanel{front});
    drafting.handle(session, CopySelection{});
    drafting.handle(session, PastePanel{Vec2{100, 40}});
    REQUIRE(session.document().panels().size() == 2);
    const PanelId pasted = session.document().panels()[1];
    EXPECT(session.document().get(pasted).angle == 30.0, "the paste is turned as its source is");
    const Bounds under = onTable(pasted);
    EXPECT_NEAR((under.min.x + under.max.x) / 2.0, 100.0, "and its middle, as it stands, is under the pointer in x");
    EXPECT_NEAR((under.min.y + under.max.y) / 2.0, 40.0, "and in y");

    drafting.handle(session, SelectPanel{front});
    drafting.handle(session, DuplicateSelection{});
    REQUIRE(session.document().panels().size() == 3);
    const PanelId duplicated = session.document().panels()[2];
    EXPECT(session.document().get(duplicated).angle == 30.0, "so is a duplicate");
    EXPECT_NEAR(onTable(duplicated).min.x, onTable(front).max.x + 12.0, "12 cm clear of the source, as they stand");
    EXPECT_NEAR(onTable(duplicated).min.y, onTable(front).min.y, "beside it");
}

TEST_CASE("a group of turned panels is copied with their turns, its middle under the pointer or clear of the originals") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a", .angle = 90.0});
    doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId b = doc.add(Panel{.name = "b", .construction = true, .at = {40, 0}, .angle = -45.0});
    doc.add(b, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto box = [&](PanelId first, PanelId second) {
        Bounds all{{1e300, 1e300}, {-1e300, -1e300}};
        for (const PanelId panel : {first, second}) {
            const Panel& placed = session.document().get(panel);
            const Bounds own = *bounds(turned(session.editor().shapes()[panel], placed.angle));
            all.min = {std::min(all.min.x, own.min.x + placed.at.x), std::min(all.min.y, own.min.y + placed.at.y)};
            all.max = {std::max(all.max.x, own.max.x + placed.at.x), std::max(all.max.y, own.max.y + placed.at.y)};
        }
        return all;
    };
    drafting.handle(session, SelectPanels{{a, b}, Pick::Replace});
    drafting.handle(session, CopySelection{});
    drafting.handle(session, PastePanel{Vec2{200, 50}});
    std::vector<PanelId> panels = session.document().panels();
    REQUIRE(panels.size() == 4);
    const Panel& first = session.document().get(panels[2]);
    const Panel& second = session.document().get(panels[3]);
    EXPECT((first.angle == 90.0 && second.angle == -45.0), "each keeps its turn");
    EXPECT((!first.construction && second.construction), "and a base stays a base, not a piece to cut");
    const Bounds under = box(panels[2], panels[3]);
    EXPECT_NEAR((under.min.x + under.max.x) / 2.0, 200.0, "the middle of the group as it stands is under the pointer in x");
    EXPECT_NEAR((under.min.y + under.max.y) / 2.0, 50.0, "and in y");

    drafting.handle(session, SelectPanels{{a, b}, Pick::Replace});
    drafting.handle(session, DuplicateSelection{});
    panels = session.document().panels();
    REQUIRE(panels.size() == 6);
    EXPECT_NEAR(box(panels[4], panels[5]).min.x, box(a, b).max.x + 12.0, "a duplicated group is 12 cm clear of the originals");
}

TEST_CASE("Delete takes all the selected panels in one undo step; with corners selected it still takes only corners") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.c}, Pick::Replace});
    const Outcome done = drafting.handle(session, DeleteSelection{});
    EXPECT((!done.refused && session.document().panels() == std::vector<PanelId>{row.b}), "both selected panels go; the other stays");
    EXPECT((!drafting.selection().panel && drafting.selection().others.empty()), "and nothing is selected any more");
    EXPECT((session.undo() && session.document().panels().size() == 3 && !session.editor().canUndo()), "one undo brings both back");

    // The 3D view shows no corners: Delete there takes the panels, whatever corners the table has selected.
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, SelectCorners{{{*drafting.selection().panel,
                                             OpRef<Rect>(session.document().operations(*drafting.selection().panel)[0]).topRight()}},
                                           Pick::Replace});
    const std::vector<PanelId> before = session.document().panels();
    const Outcome corners = drafting.handle(session, DeleteSelection{});
    EXPECT((corners.refused && session.document().panels() == before),
           "with a corner of a shape selected, Delete refuses it and takes no panel");
    drafting.handle(session, DeleteSelection{.wholePanels = true});
    EXPECT((session.document().panels() == std::vector<PanelId>{row.c}), "wholePanels takes the panels instead");
}

TEST_CASE("copied panels are pasted as a group with their places in it kept, selected, in one undo step") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.c}, Pick::Replace});
    const Outcome copied = drafting.handle(session, CopySelection{});
    EXPECT((!copied.refused && drafting.copied() == std::vector<PanelId>{row.a, row.c} && !session.editor().canUndo()),
           "both are remembered, in the document's order, and nothing changes");

    drafting.handle(session, PastePanel{Vec2{200, 50}});
    const std::vector<PanelId> panels = session.document().panels();
    REQUIRE(panels.size() == 5);
    const Panel& first = session.document().get(panels[3]);
    const Panel& second = session.document().get(panels[4]);
    EXPECT((first.name == "a copy" && second.name == "c copy"), "each is named for its source");
    EXPECT_NEAR(second.at.x - first.at.x, 80.0, "they are as far apart as the originals were");
    EXPECT_NEAR(first.at.x + (80.0 + 20.0) / 2.0, 200.0, "the middle of the group's box is under the pointer in x");
    EXPECT_NEAR(first.at.y + 5.0, 50.0, "and in y");
    EXPECT((drafting.selection().panels() == std::vector<PanelId>{panels[3], panels[4]}), "the copies are selected");
    EXPECT((session.undo() && session.document().panels().size() == 3 && !session.editor().canUndo()), "a paste is one undo step");
    session.redo();

    drafting.handle(session, PastePanel{std::nullopt});
    const std::vector<PanelId> again = session.document().panels();
    REQUIRE(again.size() == 7);
    EXPECT((session.document().get(again[5]).at.x >= 0.0 + 100.0 && session.document().get(again[5]).at.y == 0.0),
           "without a place the group goes just right of the originals");
    EXPECT((session.document().get(again[5]).name == "a copy 2"), "with a free name");

    REQUIRE(tests::change(session, [&](Document& d) { d.remove(row.a); }, {.ifItBreaks = IfItBreaks::Allow}).has_value());
    const std::size_t count = session.document().panels().size();
    drafting.handle(session, PastePanel{std::nullopt});
    EXPECT((session.document().panels().size() == count + 1 && drafting.copied() == std::vector<PanelId>{row.c}),
           "a panel deleted since is left out; the rest are pasted");
}

TEST_CASE("Duplicate copies the selected panels just right of the group, keeping their layout, as one undo step") {
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const Outcome nothing = drafting.handle(session, DuplicateSelection{});
    EXPECT((nothing.refused && !nothing.notice.empty() && session.document().panels().size() == 3),
           "with nothing selected it says what to do and changes nothing");

    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, DuplicateSelection{});
    const Document& doc = session.document();
    REQUIRE(doc.panels().size() == 5);
    const std::vector<PanelId> copies = drafting.selection().panels();
    REQUIRE(copies.size() == 2);
    EXPECT((!drafting.selection().has(row.a) && !drafting.selection().has(row.b)), "the copies are the selection now, not the originals");
    // The originals' box is 0 to 60; the copies go 12 cm beyond it, as far apart as the originals are.
    const PanelId first = doc.panels()[3];
    const PanelId second = doc.panels()[4];
    EXPECT((std::abs(doc.get(first).at.x - 72.0) < 1e-9 && std::abs(doc.get(second).at.x - 112.0) < 1e-9 && doc.get(first).at.y == 0.0),
           "just right of the group, at the same distance from each other");
    EXPECT((doc.get(first).name == "a copy" && doc.get(second).name == "b copy"), "each named after its source");
    EXPECT((session.undo() && session.document().panels().size() == 3), "one undo takes both copies away");

    drafting.handle(session, SelectPanel{row.c});
    drafting.handle(session, DuplicateSelection{});
    EXPECT((session.document().panels().size() == 4 && drafting.selection().panel && *drafting.selection().panel != row.c &&
            drafting.selection().others.empty()),
           "one selected panel is duplicated as Add beside does");
}

TEST_CASE("Add beside makes a copy, an instance or a mirrored instance just right of the source, selected") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front", .at = {10, 3}});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, AddBeside{front, Follow::Copy});
    const PanelId copy = session.document().panels()[1];
    EXPECT((session.document().get(copy).name == "front copy" && drafting.selection().panel == copy),
           "a copy, named for its source and selected");
    EXPECT((session.document().get(copy).at.x >= 10.0 + 20.0 && session.document().get(copy).at.y == 3.0),
           "clear of the source's right edge, on its row");
    EXPECT((count<Rect>(session.document(), copy) == 1), "with the source's layers");

    drafting.handle(session, AddBeside{front, Follow::Instance});
    const PanelId instance = session.document().panels()[2];
    EXPECT((count<Instance>(session.document(), instance) == 1 && !last<Instance>(session.document(), instance).mirrored),
           "an instance follows the source");
    drafting.handle(session, AddBeside{front, Follow::MirroredInstance});
    const PanelId mirrored = session.document().panels()[3];
    EXPECT((last<Instance>(session.document(), mirrored).mirrored), "a mirrored instance is its mirror image");
    EXPECT((session.editor().shapes().ok()), "all of them evaluate");
    EXPECT((session.undo() && session.undo() && session.undo() && session.document().panels().size() == 1), "each is one undo step");
}

TEST_CASE("a mirrored instance of a panel at one side stands in space as its mirror image, in the same undo step") {
    Document doc;
    const PanelId leg = doc.add(Panel{.name = "leg", .at = {40, 3}});
    doc.add(leg, Rect{.width = 30_cm, .height = 50_cm});
    // Off its middle, and turned every way it can be, so that a wrong sign shows.
    doc.arrange(leg,
                Arrangement{.placed = true, .at = {11.5, 60, 20}, .turn = 20, .tilt = 10, .roll = 5, .wrap = 180, .anchor = Vec2{9, 31}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, AddBeside{leg, Follow::MirroredInstance});
    const PanelId other = session.document().panels()[1];
    const Arrangement there = session.document().get(other).arrangement;
    EXPECT((there.placed && there.at.x == -11.5 && there.at.y == 60.0 && there.at.z == 20.0),
           "across the body's middle, as high and as far forward");
    EXPECT((there.turn == -20.0 && there.tilt == 10.0 && there.roll == -5.0 && there.wrap == 180.0),
           "turned and rolled the other way, tilted and wrapped the same");
    EXPECT((there.anchor == Vec2{-9, 31}), "about the mirror image of the same spot");

    // Every corner of the source has its mirror image in the instance, in space too.
    const sim::ClothMesh mesh = sim::meshOf(session.document(), session.editor().shapes(), {.particleDistance = 3_cm});
    const sim::Placement placed = sim::arranged(session.document(), mesh);
    REQUIRE(mesh.panels.size() == 2);
    const auto at = [&](std::size_t panel, Vec2 own) {
        const std::vector<Vec2>& points = mesh.panels[panel].points;
        const auto found = std::ranges::find_if(points, [&](Vec2 point) { return length(point - own) < 1e-6; });
        REQUIRE(found != points.end());  // a particle is at that corner
        return placed[panel][static_cast<std::size_t>(found - points.begin())];
    };
    for (const Vec2 corner : {Vec2{0, 0}, Vec2{30, 0}, Vec2{30, 50}, Vec2{0, 50}}) {
        const Vec3 source = at(0, corner);
        const Vec3 image = at(1, {-corner.x, corner.y});
        EXPECT((length(image - Vec3{-source.x, source.y, source.z}) < 1e-9), "its mirror image in space");
    }

    REQUIRE(tests::change(session, [&](Document& d) { d.arrange(leg, Arrangement{.placed = true, .at = {30, 80, 5}}); }));
    EXPECT((session.document().get(other).arrangement == there),
           "a first place only: moving the source later leaves the instance where it is");
    EXPECT((session.undo() && session.undo() && session.document().panels().size() == 1), "the instance and its place are one undo step");
}

TEST_CASE("a source with no anchor of its own is mirrored about the middle of its outline") {
    Document doc;
    const PanelId leg = doc.add(Panel{.name = "leg"});
    doc.add(leg, Rect{.width = 30_cm, .height = 50_cm});
    doc.arrange(leg, Arrangement{.placed = true, .at = {-12, 60, -20}, .turn = 180});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, AddBeside{leg, Follow::MirroredInstance});
    const Arrangement there = session.document().get(session.document().panels()[1]).arrangement;
    EXPECT((there.at.x == 12.0 && there.at.z == -20.0 && there.turn == -180.0), "the mirror image");
    EXPECT((there.anchor == Vec2{-15, 25}), "the middle of the instance's outline");
}

TEST_CASE("a trouser leg bent far round, nearer the body's middle than a quarter of its flat width, is mirrored round the other leg") {
    Document doc;
    const PanelId leg = doc.add(Panel{.name = "leg"});
    doc.add(leg, Rect{.width = 37_cm, .height = 92_cm});
    doc.arrange(leg, Arrangement{.placed = true, .at = {-8, 57, -23}, .turn = 180, .wrap = 300});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, AddBeside{leg, Follow::MirroredInstance});
    const Arrangement there = session.document().get(session.document().panels()[1]).arrangement;
    EXPECT((there.at == Vec3{8, 57, -23} && there.wrap == 300), "the mirror image, bent as the leg is");
}

TEST_CASE("instances of a panel on the body's middle, plain instances and copies stand where the table has them") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front", .at = {10, 60}});
    doc.add(front, Rect{.width = 40_cm, .height = 20_cm});
    // Bent, it is 27.5 cm wide. Less than a quarter of that to a side, its mirror image would start inside it.
    doc.arrange(front, Arrangement{.placed = true, .at = {6.8, 104, 14}, .wrap = 165, .anchor = Vec2{20, 10}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto standsFromTheTable = [&](PanelId panel) {
        const Arrangement in = session.document().get(panel).arrangement;
        return in == sim::firstPlace(session.document().get(panel), session.editor().shapes()[panel]);
    };

    drafting.handle(session, AddBeside{front, Follow::MirroredInstance});
    EXPECT(standsFromTheTable(session.document().panels()[1]), "on the middle: from the table, as any new panel");

    REQUIRE(tests::change(
        session, [&](Document& d) { d.arrange(front, Arrangement{.placed = true, .at = {10, 104, 14}, .anchor = Vec2{20, 10}}); }));
    drafting.handle(session, AddBeside{front, Follow::MirroredInstance});
    EXPECT((session.document().get(session.document().panels()[2]).arrangement.at.x == -10.0),
           "a quarter of its width to a side: mirrored");

    drafting.handle(session, AddBeside{front, Follow::Instance});
    EXPECT(standsFromTheTable(session.document().panels()[3]), "a plain instance: from the table");
    drafting.handle(session, AddBeside{front, Follow::Copy});
    EXPECT(standsFromTheTable(session.document().panels()[4]), "a copy: from the table");
}

TEST_CASE("an instance is sewn as its source as it is made, in the same undo step, and says so") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a).front());
    const OpRef<Rect> b(row.doc.operations(row.b).front());
    row.doc.add(Seam::between({row.a, a.right()}, {row.b, b.left()}));
    row.doc.add(Seam::between({row.a, a.left()}, {row.b, b.right()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome alone = drafting.handle(session, AddBeside{row.a, Follow::MirroredInstance});
    EXPECT((session.document().seams().size() == 2 && alone.notice.empty()),
           "the back has no instance yet: nothing is sewn, and nothing to say");
    const Outcome second = drafting.handle(session, AddBeside{row.b, Follow::MirroredInstance});
    EXPECT((session.document().seams().size() == 4 && session.editor().shapes().seams.back().sewn()),
           "both seams come with the other instance");
    EXPECT((second.notice == "2 seams sewn as on b." && !second.refused), "and the help line says so");
    EXPECT((session.undo() && session.document().seams().size() == 2 && session.document().panels().size() == 4),
           "one undo takes the instance and its seams");

    const Outcome copied = drafting.handle(session, AddBeside{row.b, Follow::Copy});
    EXPECT((session.document().seams().size() == 2 && copied.notice.empty()), "a copy brings no seams");
}

TEST_CASE("instances of several selected panels are sewn to each other, in one undo step") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a).front());
    const OpRef<Rect> b(row.doc.operations(row.b).front());
    row.doc.add(Seam::between({row.a, a.right()}, {row.b, b.left()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});

    const Outcome made = drafting.handle(session, DuplicateSelection{Follow::Instance});
    const Document& doc = session.document();
    REQUIRE((doc.panels().size() == 5 && doc.seams().size() == 2));
    const PanelId first = doc.panels()[3];
    const PanelId second = doc.panels()[4];
    EXPECT((doc.instanceOf(first) && doc.instanceOf(first)->source == row.a && !doc.instanceOf(first)->mirrored &&
            doc.instanceOf(second)->source == row.b),
           "an instance of each");
    EXPECT((doc.get(first).name == "a instance" && doc.get(second).name == "b instance"), "named after its source");
    const Seam& sewn = doc.get(doc.seams().back());
    EXPECT((sewn.a.front().panel == first && sewn.b.front().panel == second), "sewn to each other");
    EXPECT((made.notice == "1 seam sewn as on the panels they follow."), "and the help line says so");
    EXPECT((std::abs(doc.get(first).at.x - 72.0) < 1e-9 && std::abs(doc.get(second).at.x - 112.0) < 1e-9), "laid out as their sources are");
    EXPECT((drafting.selection().panels() == std::vector<PanelId>{first, second}), "and selected");
    EXPECT((session.undo() && session.document().panels().size() == 3 && session.document().seams().size() == 1), "one undo step");
}

// #72
TEST_CASE("copies of two sewn panels come sewn to each other in the same undo step; a seam to a panel not copied is not copied") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a).front());
    const OpRef<Rect> b(row.doc.operations(row.b).front());
    const OpRef<Rect> c(row.doc.operations(row.c).front());
    row.doc.add(Seam::between({row.a, a.right()}, {row.b, b.left()}));
    row.doc.add(Seam::between({row.b, b.right()}, {row.c, c.left()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});

    const Outcome made = drafting.handle(session, DuplicateSelection{});
    const Document& doc = session.document();
    REQUIRE((doc.panels().size() == 5 && doc.seams().size() == 3));
    const PanelId first = doc.panels()[3];
    const PanelId second = doc.panels()[4];
    const Seam& sewn = doc.get(doc.seams().back());
    const OpRef<Rect> firstRect(doc.operations(first).front());
    const OpRef<Rect> secondRect(doc.operations(second).front());
    EXPECT((sewn == Seam::between({first, firstRect.right()}, {second, secondRect.left()})),
           "the copies are sewn to each other, edge to edge as the originals");
    EXPECT((made.notice == "1 seam sewn as on the panels they copy."), "and the help line says so");
    EXPECT((session.editor().shapes().seams.back().sewn()), "the seam can be sewn");
    EXPECT((session.undo() && session.document().panels().size() == 3 && session.document().seams().size() == 2),
           "one undo takes the copies and their seam");
}

// #70
TEST_CASE("Sew as source says how many seams it left because the instance's edge is sewn to something else") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a).front());
    const OpRef<Rect> c(row.doc.operations(row.c).front());
    row.doc.add(Seam::between({row.a, a.left()}, {row.a, a.right()}));
    const PanelId tube = row.doc.add(Panel{.name = "tube"});
    row.doc.add(tube, Instance{.source = row.a});
    row.doc.add(Seam::between({tube, a.right()}, {row.c, c.left()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanel{tube});
    const Outcome done = drafting.handle(session, SewAsSource{});
    EXPECT((done.notice.contains("One seam is left out: the instance's edge is sewn to something else already.") &&
            session.document().seams().size() == 2),
           "the edge sewn by hand is not sewn twice, and the help line says so");
}

// #127
TEST_CASE("instances of turned panels are turned as their sources, a mirrored one the mirrored way, and laid clear of them") {
    for (const Follow how : {Follow::Instance, Follow::MirroredInstance}) {
        Document start;
        const PanelId wide = start.add(Panel{.name = "wide", .at = {0, 0}, .angle = 30.0});
        start.add(wide, Rect{.width = 30_cm, .height = 10_cm});
        const PanelId tall = start.add(Panel{.name = "tall", .at = {40, 0}, .angle = -20.0});
        start.add(tall, Rect{.width = 8_cm, .height = 25_cm});
        Session session(start, Threading::OneStepPerAdvance);
        Drafting drafting;
        drafting.handle(session, SelectPanels{{wide, tall}, Pick::Replace});
        drafting.handle(session, DuplicateSelection{how});
        const Document& doc = session.document();
        REQUIRE(doc.panels().size() == 4);
        const PanelId first = doc.panels()[2];
        const PanelId second = doc.panels()[3];
        const double sign = how == Follow::MirroredInstance ? -1.0 : 1.0;
        INFO((how == Follow::MirroredInstance ? "mirrored" : "plain"));
        EXPECT((doc.get(first).angle == 30.0 * sign && doc.get(second).angle == -20.0 * sign),
               "each is turned as its source, a mirrored one the other way");
        const auto box = [&](PanelId panel) {
            const Panel& placed = doc.get(panel);
            const Bounds own = *bounds(turned(session.editor().shapes()[panel], placed.angle));
            return Bounds{own.min + placed.at, own.max + placed.at};
        };
        Bounds sources = box(wide);
        sources.include(box(tall).min);
        sources.include(box(tall).max);
        EXPECT((box(first).min.x > sources.max.x && box(second).min.x > sources.max.x), "both lie right of the sources, clear of them");
        EXPECT((std::abs(box(first).max.x - box(first).min.x - (box(wide).max.x - box(wide).min.x)) < 1e-9),
               "each as wide as its source as it lies");
    }
}

// #117
TEST_CASE("an instance of a panel scaled with the gizmo grows with it and keeps the middle of its box, on the table and in space") {
    Document start;
    const PanelId source = start.add(Panel{.name = "source"});
    start.add(source, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId follower = start.add(Panel{.name = "follower", .at = {50, 5}, .angle = 90.0});
    start.add(follower, Instance{.source = source});
    start.arrange(follower, Arrangement{.placed = true, .at = {10, 100, 0}, .anchor = Vec2{4, 2}});
    Session session(start, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto middle = [&] {
        const Panel& placed = session.document().get(follower);
        return placed.at + turned(bounds(session.editor().shapes()[follower])->middle(), placed.angle);
    };
    const Vec2 before = middle();
    drafting.handle(session, ScalePanel{source, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{source, 1.5, 1.5, DragPhase::End});
    REQUIRE(std::abs(bounds(session.editor().shapes()[follower])->max.x - 30.0) < 1e-9);
    EXPECT((length(middle() - before) < 1e-9), "the middle of the instance's box is where it was on the table");
    const std::optional<Vec2> anchor = session.document().get(follower).arrangement.anchor;
    EXPECT((anchor && length(*anchor - Vec2{4 + 5, 2 + 2.5}) < 1e-9),
           "its anchor moves with the middle of its box, so that in space it stays");
}

TEST_CASE("mirrored instances of a group are laid out as its mirror image") {
    Document start;
    const PanelId wide = start.add(Panel{.name = "wide", .at = {0, 0}});
    start.add(wide, Rect{.width = 30_cm, .height = 10_cm});
    const PanelId narrow = start.add(Panel{.name = "narrow", .at = {35, 4}});
    start.add(narrow, Rect{.width = 10_cm, .height = 10_cm});
    Session session(start, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{wide, narrow}, Pick::Replace});

    drafting.handle(session, DuplicateSelection{Follow::MirroredInstance});
    const Document& doc = session.document();
    REQUIRE(doc.panels().size() == 4);
    const auto box = [&](PanelId panel) {
        const Bounds own = *bounds(session.editor().shapes()[panel]);
        const Panel& placed = doc.get(panel);
        return Bounds{own.min + placed.at, own.max + placed.at};
    };
    // The originals: 0 to 30 and 35 to 45. Mirrored, 12 cm beyond: the narrow one 57 to 67, the wide one 72 to 102.
    const Bounds w = box(doc.panels()[2]);
    const Bounds n = box(doc.panels()[3]);
    EXPECT((std::abs(n.min.x - 57.0) < 1e-9 && std::abs(n.max.x - 67.0) < 1e-9), "the right one is on the left");
    EXPECT((std::abs(w.min.x - 72.0) < 1e-9 && std::abs(w.max.x - 102.0) < 1e-9), "and the left one on the right, as far apart");
    EXPECT((std::abs(w.min.y) < 1e-9 && std::abs(n.min.y - 4.0) < 1e-9), "each on its row");
}

TEST_CASE("Sew as source sews the selected instances for seams made after them, as one undo step") {
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a).front());
    const OpRef<Rect> b(row.doc.operations(row.b).front());
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    const Outcome noInstance = drafting.handle(session, SewAsSource{});
    EXPECT((noInstance.refused && noInstance.notice.find("Select an instance") == 0 && !session.editor().canUndo()),
           "with no instance selected it says what to do");

    drafting.handle(session, DuplicateSelection{Follow::Instance});
    const std::vector<PanelId> instances = drafting.selection().panels();
    REQUIRE(instances.size() == 2);
    const std::uint64_t made = session.editor().step();
    const Outcome unsewn = drafting.handle(session, SewAsSource{});
    EXPECT((unsewn.refused && unsewn.notice.contains("without seams") && session.editor().step() == made),
           "sources without seams: it says so, and adds no undo step");

    drafting.handle(session, SewEdges{{row.a, a.right()}, {row.b, b.left()}});
    drafting.handle(session, SelectPanel{instances.front()});
    const Outcome done = drafting.handle(session, SewAsSource{});
    EXPECT((!done.refused && done.notice == "1 seam sewn as on a." && session.document().seams().size() == 2),
           "one selected instance brings its seam");
    EXPECT((session.undo() && session.document().seams().size() == 1), "one undo step");
    REQUIRE(session.redo());

    const std::uint64_t sewn = session.editor().step();
    drafting.handle(session, SelectPanels{instances, Pick::Replace});
    const Outcome again = drafting.handle(session, SewAsSource{});
    EXPECT((again.refused && again.notice.find("Nothing to add") == 0 && session.editor().step() == sewn &&
            session.document().seams().size() == 2),
           "with all there it adds none and says so");
}
