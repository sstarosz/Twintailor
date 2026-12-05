// Unit tests of Drafting.cpp: the edit a drag or a typed length is made in.

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Drafting.h"
#include "DraftingHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

TEST_CASE("a drag whose edit something else ended is over until the mouse is pressed again")
{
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

TEST_CASE("the spot of the cloth pressed last goes with its panel, and stays while another panel goes")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.clothSpot = ClothSpot{row.a, {5.0, 5.0}};
    REQUIRE(session.run(DeletePanels{{row.b}}));
    drafting.forget(session.document());
    EXPECT((drafting.clothSpot == ClothSpot{row.a, {5.0, 5.0}}), "another panel gone leaves the spot where it is");
    REQUIRE(session.run(DeletePanels{{row.a}}));
    drafting.forget(session.document());
    EXPECT((!drafting.clothSpot), "its own panel gone, the spot goes too");
    REQUIRE(session.undo());
    drafting.forget(session.document());
    EXPECT((!drafting.clothSpot), "and does not come back with the panel: it is no part of the history");
}

TEST_CASE("a drag taken back leaves nothing to undo or redo, and the rest of it does nothing")
{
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

TEST_CASE("a length is typed in one edit: all of it is kept or taken back, and what is done meanwhile stays")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "plain"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto layers = [&] { return session.document().operations(panel).size(); };
    const auto type = [&](const Outcome::LengthField& field, double length) {
        REQUIRE(session.run(drafting.typingIn(session), SetField{.field = OperationField{field.operation, field.field}, .value = Expr(length)}));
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
