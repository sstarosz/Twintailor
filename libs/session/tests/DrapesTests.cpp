// Unit tests of Drapes.cpp: which states of the history keep their drape.

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Drapes.h"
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

Drape at(double time) { return {.mesh = nullptr, .positions = {}, .time = time, .sewing = false, .inactive = {}}; }

bool has(const Drapes& drapes, std::uint64_t state, double time) {
    const std::optional<Drape>* kept = drapes.of(state);
    return kept && *kept && (*kept)->time == time;
}

} // namespace

TEST_CASE("a state keeps its drape, or that it has no cloth; a state nothing was kept for has neither")
{
    Editor editor;
    Drapes drapes;
    const std::uint64_t first = editor.step();
    drapes.keep(editor, first, at(1.0));
    step(editor);
    drapes.keep(editor, editor.step(), std::nullopt);
    EXPECT((has(drapes, first, 1.0)), "the first state's drape");
    EXPECT((drapes.of(editor.step()) && !drapes.of(editor.step())->has_value()), "the second has no cloth");
    step(editor);
    EXPECT((!drapes.of(editor.step())), "nothing is kept for the third");
    drapes.clear();
    EXPECT((!drapes.of(first)), "forgotten");
}

TEST_CASE("only states that undo and redo can come to keep their drape, and of those the newest")
{
    Editor editor;
    Drapes drapes;
    const std::uint64_t first = editor.step();
    drapes.keep(editor, first, at(0.0));
    step(editor);
    const std::uint64_t undone = editor.step();
    drapes.keep(editor, undone, at(1.0));
    REQUIRE(editor.undo());
    drapes.keep(editor, first, at(0.0));
    EXPECT((has(drapes, undone, 1.0)), "redo can come to it");
    step(editor);
    drapes.keep(editor, editor.step(), at(2.0));
    EXPECT((!drapes.of(undone)), "nothing can come to it now");

    for (std::size_t i = 2; i < Drapes::kept; ++i) {
        step(editor);
        drapes.keep(editor, editor.step(), at(2.0));
    }
    EXPECT((has(drapes, first, 0.0)), "as many as are kept");
    step(editor);
    drapes.keep(editor, editor.step(), at(3.0));
    EXPECT((!drapes.of(first) && has(drapes, editor.step(), 3.0)), "one more, and the oldest goes");
}
