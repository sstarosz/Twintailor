#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/ClothHistory.h"
#include "twintailor/session/Editor.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// One more undo step.
void step(Editor& editor) {
    const Edit edit = editor.begin();
    editor.addStep(edit);
    editor.commit(edit);
}

std::shared_ptr<const ClothSnapshot> clothAt(double time) { return std::make_shared<const ClothSnapshot>(ClothSnapshot{.time = time}); }

bool has(const ClothHistory& history,
         std::uint64_t undoStep,
         double time) {
    const std::shared_ptr<const ClothSnapshot> kept = history.at(undoStep);
    return kept && kept->time == time;
}

}  // namespace

TEST_CASE("an undo step keeps its cloth, or that it has none; one that nothing was kept for has neither") {
    Editor editor;
    ClothHistory history;
    const std::uint64_t first = editor.step();
    history.keep(editor, first, clothAt(1.0));
    step(editor);
    history.keep(editor, editor.step(), noCloth);
    EXPECT((has(history, first, 1.0)), "the first step's cloth");
    EXPECT((history.at(editor.step()) == noCloth), "the second has no cloth");
    step(editor);
    EXPECT((!history.at(editor.step())), "nothing is kept for the third");
    history.clear();
    EXPECT((!history.at(first)), "forgotten");
}

TEST_CASE("only steps that undo and redo can come to keep their cloth, and of those the newest") {
    Editor editor;
    ClothHistory history;
    const std::uint64_t first = editor.step();
    history.keep(editor, first, clothAt(0.0));
    step(editor);
    const std::uint64_t undone = editor.step();
    history.keep(editor, undone, clothAt(1.0));
    REQUIRE(editor.undo());
    history.keep(editor, first, clothAt(0.0));
    EXPECT((has(history, undone, 1.0)), "redo can come to it");
    step(editor);
    history.keep(editor, editor.step(), clothAt(2.0));
    EXPECT((!history.at(undone)), "nothing can come to it now");

    for (std::size_t i = 2; i < ClothHistory::kept; ++i) {
        step(editor);
        history.keep(editor, editor.step(), clothAt(2.0));
    }
    EXPECT((has(history, first, 0.0)), "as many as are kept");
    step(editor);
    history.keep(editor, editor.step(), clothAt(3.0));
    EXPECT((!history.at(first) && has(history, editor.step(), 3.0)), "one more, and the oldest goes");
}
