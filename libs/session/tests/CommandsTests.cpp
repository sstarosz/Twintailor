#include <array>
#include <string>
#include <variant>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Commands.h"
#include "twintailor/session/Editor.h"
#include "CommandsHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

// The names of the commands, for the log.
template <class... C>
constexpr bool eachNamedApart(std::variant<C...>*) {
    constexpr std::array names{C::logName..., PullCloth::logName, ResetCloth::logName};
    for (std::size_t i = 0; i < names.size(); ++i) {
        for (std::size_t j = i + 1; j < names.size(); ++j) {
            if (names[i].empty() || names[i] == names[j]) {
                return false;
            }
        }
    }
    return true;
}

static_assert(eachNamedApart(static_cast<DocumentCommand*>(nullptr)),
              "no two commands are noted alike");
static_assert(SetField::logName == "SetField" && ResetCloth::logName == "ResetCloth",
              "a command is noted by its name");

}  // namespace

TEST_CASE("a command that cannot be done says why and changes nothing") {
    Front start;
    Editor editor(start.doc);
    const std::uint64_t version = editor.version();
    const auto narrow = editor.run(SetField{start.width, Expr(-1)});
    EXPECT((!narrow && !narrow.error().empty()), "a width below nothing is refused, in words");
    const auto gone = editor.run(DeletePanels{{start.panel, PanelId{999}}});
    EXPECT((!gone && editor.document().contains(start.panel)), "a panel that is not there refuses the whole command: the others stay");
    EXPECT((editor.version() == version && !editor.canUndo() && !editor.unsaved()), "nothing changed, and there is nothing to undo");
}

TEST_CASE("a preview of a drag takes the place of the one before: it says how far in all, and the edit is one undo step") {
    Plain start;
    Editor editor(start.doc);
    MoveCorners move{.corners = {{start.panel, start.rect.topRight()}}, .by = {0, 2}};
    const Edit first = editor.begin();
    REQUIRE(editor.preview(first, move));
    move.by = {0, 5};
    REQUIRE(editor.preview(first, move));
    EXPECT((heightOf(editor, start.panel, start.rect.topRight()) == 45.0), "5 cm in all, not 2 and then 5");
    EXPECT((editor.document().operations(start.panel).size() == 2), "with one adjustment");
    editor.commit(first);

    // The next drag keeps moving the same adjustment.
    move.by = {0, 2};
    const Edit second = editor.begin();
    REQUIRE(editor.preview(second, move));
    editor.commit(second);
    EXPECT((heightOf(editor, start.panel, start.rect.topRight()) == 47.0 && editor.document().operations(start.panel).size() == 2),
           "and so does the next");
    EXPECT((editor.undo() && heightOf(editor, start.panel, start.rect.topRight()) == 45.0), "one undo for the second drag");
    EXPECT((editor.undo() && editor.document().operations(start.panel).size() == 1 && !editor.canUndo()), "and one for the first");
}

TEST_CASE("an edit that is cancelled leaves nothing: neither a change nor something to redo") {
    Plain start;
    Editor editor(start.doc);
    const Edit drag = editor.begin();
    REQUIRE(editor.preview(drag, MoveCorners{.corners = {{start.panel, start.rect.topRight()}}, .by = {3, 0}}));
    REQUIRE(editor.preview(drag, MoveCorners{.corners = {{start.panel, start.rect.topRight()}}, .by = {6, 0}}));
    EXPECT((editor.cancel(drag)), "it is taken back");
    EXPECT((editor.document().operations(start.panel).size() == 1 && !editor.canUndo() && !editor.canRedo() && !editor.unsaved()),
           "as if it never was");
    EXPECT((!editor.cancel(drag) && !editor.editing(drag)), "the edit is over");
}

TEST_CASE("a preview that cannot be done leaves the one before") {
    Front start;
    Editor editor(start.doc);
    const Edit drag = editor.begin();
    REQUIRE(editor.preview(drag, SetField{start.width, 30_cm}));
    const auto refused = editor.preview(drag, SetField{start.width, Expr(-5)});
    EXPECT((!refused && editor.shapes()[start.panel].length(start.rect.bottom()) == 30.0), "the width stays as the preview before had it");
    editor.commit(drag);
    EXPECT((editor.undo() && editor.shapes()[start.panel].length(start.rect.bottom()) == 20.0 && !editor.canUndo()), "one undo step");
}

TEST_CASE("several commands run in one edit are one undo step, and one that cannot be done leaves the others") {
    Front start;
    Editor editor(start.doc);
    const Edit edit = editor.begin();
    EXPECT((!editor.canUndo()), "an edit that has changed nothing is not in the history");
    REQUIRE(editor.run(edit, DuplicatePanels{.panels = {start.panel}}));
    REQUIRE(editor.run(edit, SetField{start.width, 30_cm}));
    EXPECT((!editor.run(edit, SetField{start.width, Expr(-5)}) && editor.editing(edit)), "refused, and the edit goes on");
    editor.commit(edit);
    EXPECT((editor.document().panels().size() == 2 && editor.shapes()[start.panel].length(start.rect.bottom()) == 30.0), "both are done");
    EXPECT((editor.undo() && editor.document().panels().size() == 1 && editor.shapes()[start.panel].length(start.rect.bottom()) == 20.0 &&
            !editor.canUndo()),
           "and one undo takes both back");
}

TEST_CASE("a preview takes the place of the preview before it and keeps what was run in the edit") {
    Plain start;
    Editor editor(start.doc);
    const MoveCorners up{.corners = {{start.panel, start.rect.topRight()}}, .by = {0, 2}};
    const Edit edit = editor.begin();
    REQUIRE(editor.preview(edit, up));
    REQUIRE(editor.run(edit, DuplicatePanels{.panels = {start.panel}}));
    REQUIRE(editor.preview(edit, up));
    REQUIRE(editor.preview(edit, up));
    EXPECT((heightOf(editor, start.panel, start.rect.topRight()) == 44.0),
           "the preview before the command stays; the two after it are one");
    EXPECT((editor.document().panels().size() == 2), "and so does what was run");
    EXPECT((editor.cancel(edit) && editor.document().panels().size() == 1 && heightOf(editor, start.panel, start.rect.topRight()) == 40.0),
           "all of it is taken back");
}

TEST_CASE("an edit is over once something else is done; what it made stays, and it changes nothing more") {
    Front start;
    Editor editor(start.doc);
    const auto width = [&] { return editor.shapes()[start.panel].length(start.rect.bottom()); };

    const Edit first = editor.begin();
    REQUIRE(editor.run(first, SetField{start.width, 30_cm}));
    REQUIRE(editor.run(DuplicatePanels{.panels = {start.panel}}));  // a command by itself
    EXPECT((!editor.editing(first) && !editor.cancel(first) && width() == 30.0), "the edit's work stays");
    const auto late = editor.run(first, SetField{start.width, 40_cm});
    EXPECT((!late && !late.error().empty() && width() == 30.0), "and a call with it changes nothing, and says why");
    EXPECT((!editor.preview(first, SetField{start.width, 40_cm}) && width() == 30.0), "nor does a preview");
    EXPECT((editor.undo() && editor.document().panels().size() == 1 && width() == 30.0), "the command by itself has its own undo step");

    const Edit second = editor.begin();
    REQUIRE(editor.run(second, SetField{start.width, 40_cm}));
    const Edit third = editor.begin();  // another edit
    EXPECT((!editor.editing(second) && editor.editing(third)), "one edit is open at a time");
    EXPECT((editor.undo() && !editor.editing(third) && width() == 30.0), "undo ends an edit too");
}
