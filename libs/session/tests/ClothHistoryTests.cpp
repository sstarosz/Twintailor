#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/ClothHistory.h"
#include "twintailor/session/Editor.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// One more undo step, that the history goes to as well.
void step(Editor& editor,
          ClothHistory& history) {
    const Edit edit = editor.begin();
    editor.addStep(edit);
    editor.commit(edit);
    history.goToStepOf(editor);
}

std::shared_ptr<const ClothSnapshot> clothAt(double time) { return std::make_shared<const ClothSnapshot>(ClothSnapshot{.time = time}); }

bool has(const ClothHistory& history,
         double time) {
    return history.cloth() && history.cloth()->time == time;
}

}  // namespace

TEST_CASE("an undo step keeps its cloth, or that it has none; one that nothing was kept for has neither") {
    Editor editor;
    ClothHistory history;
    history.goToStepOf(editor);
    history.keep(editor, clothAt(1.0));
    step(editor, history);
    history.keep(editor, noCloth);
    EXPECT((history.cloth() == noCloth), "the second has no cloth");
    step(editor, history);
    EXPECT((!history.cloth()), "nothing is kept for the third");
    REQUIRE((editor.undo() && editor.undo()));
    EXPECT((history.isBehind(editor) && !history.cloth()), "undone, the cloth is still that of the third");
    history.goToStepOf(editor);
    EXPECT((!history.isBehind(editor) && has(history, 1.0)), "the first step's cloth");
    history.clear();
    EXPECT((!history.cloth()), "forgotten");
}

TEST_CASE("only steps that undo and redo can come to keep their cloth, and of those the newest") {
    Editor editor;
    ClothHistory history;
    history.goToStepOf(editor);
    history.keep(editor, clothAt(0.0));
    step(editor, history);
    history.keep(editor, clothAt(1.0));
    REQUIRE(editor.undo());
    history.goToStepOf(editor);
    history.keep(editor, clothAt(0.0));
    REQUIRE(editor.redo());
    history.goToStepOf(editor);
    EXPECT((has(history, 1.0)), "redo can come to it");
    REQUIRE(editor.undo());
    step(editor, history);  // nothing can come to it now: it does not count below
    history.keep(editor, clothAt(2.0));

    for (std::size_t i = 2; i < ClothHistory::kept; ++i) {
        step(editor, history);
        history.keep(editor, clothAt(2.0));
    }
    const auto first = [&](ClothHistory seen) {
        Editor back = editor;
        while (back.undo()) {
        }
        seen.goToStepOf(back);
        return seen.cloth();
    };
    EXPECT((first(history) && first(history)->time == 0.0), "as many as are kept");
    step(editor, history);
    history.keep(editor, clothAt(3.0));
    EXPECT((!first(history) && has(history, 3.0)), "one more, and the oldest goes");
}
