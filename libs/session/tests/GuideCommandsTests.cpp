// Unit tests of GuideCommands.cpp: construction lines made, moved, renamed and removed.

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/Commands.h"
#include "twintailor/session/Editor.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

struct Legs {
    Document doc;
    PanelId front, back;
    Legs() {
        front = doc.add(Panel{.name = "front"});
        doc.add(front, Rect{.width = 40_cm, .height = 100_cm});
        back = doc.add(Panel{.name = "back"});
        doc.add(back, Rect{.width = 44_cm, .height = 100_cm});
    }
};

} // namespace

// #99
TEST_CASE("a guide is made on panels, named in turn, drawn where its distance says, and one undo step takes it away")
{
    Legs legs;
    Editor editor(legs.doc);
    const std::uint64_t steps = editor.version();
    const auto first = editor.run(AddGuide{.panels = {legs.front, legs.back}, .distance = Expr(20_cm)});
    const auto second = editor.run(AddGuide{.panels = {legs.front}, .distance = Expr(5_cm), .direction = GuideDirection::Upright, .from = PanelSide::Left});
    REQUIRE((first && second));
    EXPECT((editor.document().get(first->guide).name == "guide1" && editor.document().get(second->guide).name == "guide2"), "named in turn");
    EXPECT((editor.document().get(first->guide).panels == std::vector<PanelId>{legs.front, legs.back}), "on both panels");
    EXPECT_NEAR((editor.shapes().guidesOn(legs.back).front().at), (80.0), "20 cm below the top of each");
    EXPECT_NEAR((editor.shapes().guidesOn(legs.front).back().at), (5.0), "an upright one, 5 cm in from the left");
    EXPECT((editor.version() == steps + 2), "one step each");
    EXPECT((editor.undo() && !editor.document().contains(second->guide) && editor.document().contains(first->guide)), "undo takes the last away");
    EXPECT((editor.redo() && editor.document().contains(second->guide)), "and redo brings it back");

    const auto taken = editor.run(AddGuide{.panels = {legs.front}, .distance = Expr(1_cm), .name = "guide1"});
    EXPECT((!taken && taken.error().find("already a guide named 'guide1'") != std::string::npos), "a name another guide has is refused, with what to do");
    const auto gone = editor.run(AddGuide{.panels = {PanelId{999}}, .distance = Expr(1_cm)});
    EXPECT((!gone && !gone.error().empty()), "a panel that is not there");
}

// #99
TEST_CASE("a guide is moved, renamed, hung on another, and put on other panels, as one change each; one removed leaves what hung on it with a problem")
{
    Legs legs;
    Editor editor(legs.doc);
    const auto hip = editor.run(AddGuide{.panels = {legs.front, legs.back}, .distance = Expr(20_cm)});
    const auto knee = editor.run(AddGuide{.panels = {legs.front, legs.back}, .distance = Expr(25_cm), .from = hip->guide});
    REQUIRE((hip && knee));
    EXPECT_NEAR((editor.shapes().guidesOn(legs.front).back().at), (55.0), "the knee line is 25 cm below the hip line");

    Guide moved = editor.document().get(hip->guide);
    moved.distance = Expr(30_cm);
    REQUIRE(editor.run(SetGuide{hip->guide, moved}));
    EXPECT_NEAR((editor.shapes().guidesOn(legs.front).back().at), (45.0), "moved, and what hangs on it with it");
    moved.name = "waist";
    moved.panels = {legs.front};
    REQUIRE(editor.run(SetGuide{hip->guide, moved}));
    EXPECT((editor.document().get(hip->guide).name == "waist" && editor.shapes().guidesOn(legs.back).empty()), "renamed and taken off the back, where the knee line then has nothing to hang on");
    EXPECT(!editor.shapes().problem(knee->guide).empty(), "and says so");

    moved.name = "guide2";
    const auto same = editor.run(SetGuide{hip->guide, moved});
    EXPECT((!same && same.error().find("already a guide named 'guide2'") != std::string::npos), "a name another guide has");
    moved.name = "  ";
    EXPECT(!editor.run(SetGuide{hip->guide, moved}), "no name");

    REQUIRE(editor.run(RemoveGuide{hip->guide}));
    EXPECT((editor.shapes().problem(knee->guide).find("removed") != std::string::npos && editor.shapes().ok()), "removed: what hung on it says so, and nothing else is wrong");
    EXPECT((editor.undo() && editor.document().contains(hip->guide)), "undo has it back");
    EXPECT(!editor.run(RemoveGuide{GuideId{999}}), "a guide that is not there");
}
