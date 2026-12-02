// Unit tests of DraftingLengths.cpp: an edge's length typed on the table.

#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "Lines.h"
#include "twintailor/session/Drafting.h"
#include "DraftingHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

TEST_CASE("double-clicking an edge that nothing sets gives it a length of its own, as long as it is now, one undo step")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "shirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = -3_cm, .dy = -4_cm});  // the shoulder slopes: its length is nobody's setting
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const double before = session.editor().shapes()[panel].length(rect.top());

    const Outcome typed = drafting.handle(session, EditLength{panel, rect.top()});
    REQUIRE(typed.typeLength.has_value());
    EXPECT((count<SetLength>(session.document(), panel) == 1 && std::holds_alternative<SetLength>(session.document().get(typed.typeLength->operation))), "a length is added, and it is the one to type");
    EXPECT((typed.typeLength->field == FieldId{0} && typed.typeLength->label.find("Length of") == 0), "its one field, named for the edge");
    EXPECT((last<SetLength>(session.document(), panel).edge == rect.top() && last<SetLength>(session.document(), panel).keeping == SetLength::Keeping::Middle), "of the edge, moving both ends");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (before), "the shape has not changed");
    EXPECT((session.editor().shapes().ok()), "and it is no problem");

    const Outcome again = drafting.handle(session, EditLength{panel, rect.top()});
    EXPECT((again.typeLength && again.typeLength->operation == typed.typeLength->operation && count<SetLength>(session.document(), panel) == 1), "the second double-click types into the same length, it adds none");

    REQUIRE(tests::change(session, [&](Document& d) { d.set(typed.typeLength->operation, typed.typeLength->field, Expr(12_cm)); }));
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (12.0), "typing the number gives the edge that length");

    EXPECT((session.undo() && session.undo() && count<SetLength>(session.document(), panel) == 0), "undo takes the typed length back, and one more the added layer");

    // A rectangle's top is its width's business, as it was.
    Document plain;
    const PanelId box = plain.add(Panel{.name = "box"});
    const OpRef<Rect> square = plain.add(box, Rect{.width = 20_cm, .height = 30_cm});
    Session boxSession(plain, Threading::OneStepPerAdvance);
    const Outcome width = drafting.handle(boxSession, EditLength{box, square.top()});
    EXPECT((width.typeLength && width.typeLength->operation == OpId(square) && count<SetLength>(boxSession.document(), box) == 0), "an edge with a setting of its own still types that, and adds nothing");
}

TEST_CASE("an edge that cannot be given a length is refused with why, and no layer is left behind")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {-2_cm, 3_cm}, .endHandle = {2_cm, 3_cm}});
    const PanelId disc = doc.add(Panel{.name = "disc"});
    const OpRef<Circle> circle = doc.add(disc, Circle{.radius = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome curve = drafting.handle(session, EditLength{panel, rect.top()});
    EXPECT((!curve.typeLength && curve.refused && !curve.notice.empty() && count<SetLength>(session.document(), panel) == 0), "a free curve says why");
    const Outcome round = drafting.handle(session, EditLength{disc, circle.arc()});
    EXPECT((!round.typeLength && round.refused && !round.notice.empty() && count<SetLength>(session.document(), disc) == 0), "so does a whole circle");
    EXPECT((session.editor().shapes().ok() && !session.editor().canUndo()), "nothing changed, nothing to undo");
}

TEST_CASE("on a symmetric panel the length is given to the drawn side and keeps the fold where it is")
{
    Half half;
    half.doc.add(half.panel, AdjustPoint{.corner = half.rect.topRight(), .dx = -2_cm, .dy = 0_cm});
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome typed = drafting.handle(session, EditLength{half.panel, half.fold.image(half.rect.top())});
    REQUIRE(typed.typeLength.has_value());
    EXPECT((last<SetLength>(session.document(), half.panel).edge == half.rect.top()), "a double-click on the mirrored top makes the length of the drawn top");
    EXPECT((last<SetLength>(session.document(), half.panel).keeping == SetLength::Keeping::End), "which keeps its end, the corner on the fold");
    REQUIRE(tests::change(session, [&](Document& d) { d.set(typed.typeLength->operation, typed.typeLength->field, Expr(12_cm)); }));
    EXPECT_NEAR((session.editor().shapes()[half.panel].length(half.fold.image(half.rect.top()))), (12.0), "both halves of the top follow");
    EXPECT_NEAR((session.editor().shapes()[half.panel].position(half.rect.topLeft()).x), (0.0), "and the fold stays on the axis");

    const Outcome side = drafting.handle(session, EditLength{half.panel, half.rect.right()});
    REQUIRE(side.typeLength.has_value());
    EXPECT((last<SetLength>(session.document(), half.panel).edge == half.rect.right() && last<SetLength>(session.document(), half.panel).keeping == SetLength::Keeping::Middle),
           "an edge away from the fold moves both its ends");
}

TEST_CASE("the Length tool gives an edge a length of its own even where its shape sets it, and is then done")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 80_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.tool = Tool::Length;

    const Outcome made = drafting.handle(session, EditLength{panel, rect.top(), true});
    REQUIRE(made.typeLength.has_value());
    EXPECT((count<SetLength>(session.document(), panel) == 1 && last<SetLength>(session.document(), panel).edge == rect.top()), "the top is given a length, though the rectangle's width sets it");
    EXPECT((drafting.tool == Tool::Select), "the tool has done its work");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (40.0), "the shape has not changed yet");

    REQUIRE(tests::change(session, [&](Document& d) { d.set(made.typeLength->operation, made.typeLength->field, Expr(50_cm)); }));
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (50.0), "typing the waist widens the top");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.bottom())), (40.0), "and the bottom keeps the rectangle's width");

    drafting.tool = Tool::Length;
    const Outcome again = drafting.handle(session, EditLength{panel, rect.top(), true});
    EXPECT((again.typeLength && again.typeLength->operation == made.typeLength->operation && count<SetLength>(session.document(), panel) == 1), "a second click types into the same length");

    const Outcome ankle = drafting.handle(session, EditLength{panel, rect.bottom(), true});
    EXPECT((ankle.typeLength && count<SetLength>(session.document(), panel) == 2), "and the bottom can be given its own");

    Document curved;
    const PanelId bent = curved.add(Panel{.name = "bent"});
    const OpRef<Rect> bentRect = curved.add(bent, Rect{.width = 20_cm, .height = 30_cm});
    curved.add(bent, Bezier{.edge = bentRect.top(), .startHandle = {-2_cm, 3_cm}, .endHandle = {2_cm, 3_cm}});
    Session bentSession(curved, Threading::OneStepPerAdvance);
    drafting.tool = Tool::Length;
    const Outcome refused = drafting.handle(bentSession, EditLength{bent, bentRect.top(), true});
    EXPECT((refused.refused && drafting.tool == Tool::Length), "an edge that cannot have a length is refused, and the tool stays for another");
}

TEST_CASE("a length is the shape's setting or the edge's own, and either can be chosen again")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 80_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome shape = drafting.handle(session, EditLength{panel, rect.top()});
    REQUIRE(shape.typeLength.has_value());
    EXPECT((!shape.typeLength->ownLength && shape.typeLength->canSwitch && shape.typeLength->operation == OpId(rect)), "a rectangle's top is its width, and the window may offer an edge of its own");

    const Outcome own = drafting.handle(session, EditLength{panel, rect.top(), true});
    REQUIRE(own.typeLength.has_value());
    EXPECT((own.typeLength->ownLength && own.typeLength->canSwitch && own.typeLength->keeping == SetLength::Keeping::Middle && own.typeLength->edge == rect.top()),
           "an own length says so, which end it keeps, and that the shape's setting can be chosen again");
    REQUIRE(tests::change(session, [&](Document& d) { d.set(own.typeLength->operation, own.typeLength->field, Expr(55_cm)); }));
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (55.0), "the top has its own length");

    const Outcome back = drafting.handle(session, UseShapeLength{panel, rect.top()});
    EXPECT((back.typeLength && back.typeLength->operation == OpId(rect) && !back.typeLength->ownLength && count<SetLength>(session.document(), panel) == 0), "choosing the shape's setting removes the own length");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (40.0), "and the top is the rectangle's width again");
    EXPECT((session.undo() && count<SetLength>(session.document(), panel) == 1), "in one undo step");

    // An edge whose corners were moved is nobody's setting; there is nothing to go back to.
    REQUIRE(tests::change(session, [&](Document& d) { d.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 3_cm, .dy = 0_cm}); }));
    const Outcome lost = drafting.handle(session, UseShapeLength{panel, rect.top()});
    EXPECT((lost.refused && !lost.notice.empty() && count<SetLength>(session.document(), panel) == 1), "when the shape's setting would not give the length, it says so and takes nothing away");

    Document shirt;
    const PanelId front = shirt.add(Panel{.name = "front"});
    const OpRef<Rect> body = shirt.add(front, Rect{.width = 20_cm, .height = 30_cm});
    shirt.add(front, AdjustPoint{.corner = body.topRight(), .dx = -3_cm, .dy = -4_cm});
    Session shirtSession(shirt, Threading::OneStepPerAdvance);
    const Outcome shoulder = drafting.handle(shirtSession, EditLength{front, body.top()});
    EXPECT((shoulder.typeLength && shoulder.typeLength->ownLength && shoulder.typeLength->canSwitch), "an edge whose shape has a setting for it can switch, even after a corner was moved");
}

TEST_CASE("giving up an edge's own length is refused where the shape's setting would give it none, and the length stays")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "Back of shirt"});
    const OpRef<Rect> body = doc.add(front, Rect{.width = 40_cm, .height = 30_cm});
    doc.add(front, AdjustPoint{.corner = body.topRight(), .dx = -3_cm, .dy = 0_cm});  // the shoulder: the shape no longer sets its length
    doc.add(front, SetLength{.edge = body.top(), .length = 30_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const double before = session.editor().shapes()[front].length(body.top());

    const Outcome refused = drafting.handle(session, UseShapeLength{front, body.top()});
    EXPECT((refused.refused && !refused.notice.empty() && count<SetLength>(session.document(), front) == 1), "nothing is taken away, and it says why");
    EXPECT_NEAR((session.editor().shapes()[front].length(body.top())), (before), "the edge is as it was");
    EXPECT((refused.typeLength && refused.typeLength->ownLength && refused.typeLength->canSwitch), "and what is typed is still the edge's own length, for the window to show again");
    EXPECT((refused.typeLength->caption == "Length of top edge"), "the caption names the edge, not the panel, which may be called anything");
    EXPECT((!session.editor().canUndo()), "with nothing to undo");
}

TEST_CASE("giving up an edge's own length keeps one that is switched off")
{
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
    EXPECT((count<SetLength>(session.document(), panel) == 1 && session.document().contains(alternative.id) && !session.document().contains(inForce.id)),
           "the length in force is gone, and the one that was switched off is kept, as the user left it");
    EXPECT((!session.document().enabled(alternative.id)), "still off");
}

TEST_CASE("typing the distance between the ends of a line gives it a layer, as long as it is now, and moves the corners")
{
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
    EXPECT((typed.typeLength->line == across.line.line() && std::holds_alternative<SetLineLength>(session.document().get(typed.typeLength->operation))), "a layer is made, and it is the one to type");
    EXPECT((count<SetLineLength>(session.document(), panel) == 1 && drafting.tool == Tool::Select), "one layer, and the Length tool has done its work");
    EXPECT_NEAR(width(), 20.0, "it is as long as the line was: nothing moves");
    EXPECT((session.editor().shapes().ok()), "and it is no problem");

    const Outcome again = drafting.handle(session, EditLineLength{panel, across.line.line()});
    EXPECT((again.typeLength && again.typeLength->operation == typed.typeLength->operation && count<SetLineLength>(session.document(), panel) == 1), "a second click types into the same layer");

    REQUIRE(tests::change(session, [&](Document& d) { d.set(typed.typeLength->operation, typed.typeLength->field, Expr(30_cm)); }));
    EXPECT_NEAR(width(), 30.0, "typing the number gives the line that length");
    REQUIRE(session.run(SetKeeping{typed.typeLength->operation, SetLength::Keeping::Start}));
    EXPECT((last<SetLineLength>(session.document(), panel).keeping == SetLength::Keeping::Start), "which end stays is the layer's too");
    EXPECT((session.undo() && session.undo() && session.undo() && count<SetLineLength>(session.document(), panel) == 0), "undo takes it all back");

    // A line with an end inside the panel has nothing to move.
    Document inside;
    const PanelId box = inside.add(Panel{.name = "box"});
    const OpRef<Rect> square = inside.add(box, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<LineBetween> loose = inside.add(box, LineBetween{.from = square.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = square.bottomLeft(), .toOffset = {10_cm, 5_cm}});
    Session boxSession(inside, Threading::OneStepPerAdvance);
    const Outcome refused = drafting.handle(boxSession, EditLineLength{box, loose.line()});
    EXPECT((!refused.typeLength && refused.refused && count<SetLineLength>(boxSession.document(), box) == 0), "refused, and no layer is left behind");
}
