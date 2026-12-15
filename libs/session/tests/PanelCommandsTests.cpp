// Unit tests of PanelCommands.cpp: panels added like others, and deleted.

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Editor.h"
#include "CommandsHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

static_assert(DeletePanels::rules().ifItBreaks == IfItBreaks::Allow, "what used a deleted panel shows a problem");

} // namespace

TEST_CASE("a mirrored instance is a command that hands back the new panels and how they were sewn")
{
    Front start;
    const PanelId back = start.doc.add(Panel{.name = "back", .at = {40, 0}});
    const OpRef<Rect> backRect = start.doc.add(back, Rect{.width = start.width, .height = 40_cm});
    start.doc.add(Seam::between({start.panel, start.rect.right()}, {back, backRect.left()}));
    Editor editor(start.doc);
    const auto made = editor.run(DuplicatePanels{.panels = {start.panel, back}, .how = Follow::MirroredInstance});
    REQUIRE((made.has_value() && made->panels.size() == 2));
    const Document& doc = editor.document();
    EXPECT((doc.get(made->panels[0]).name == "front mirrored" && doc.instanceOf(made->panels[0])->mirrored), "named after its source, mirrored");
    EXPECT((made->seams == 1 && doc.seams().size() == 2), "sewn as the sources are");
    EXPECT((editor.undo() && editor.document().panels().size() == 2 && editor.document().seams().size() == 1 && !editor.canUndo()), "all in one undo step");
}

TEST_CASE("an instance, a mirrored one and a copy are worn as their source is")
{
    Front start;
    start.doc.setWearOrder(start.panel, 2);
    Editor editor(start.doc);
    for (const Follow how : {Follow::Instance, Follow::MirroredInstance, Follow::Copy}) {
        const auto made = editor.run(DuplicatePanels{.panels = {start.panel}, .how = how});
        REQUIRE((made.has_value() && made->panels.size() == 1));
        EXPECT((editor.document().get(made->panels[0]).wearOrder == 2), "over the same cloth as its source");
    }
}

TEST_CASE("panels are deleted by one command; what used them shows a problem, and undo brings all back")
{
    Front start;
    const PanelId copy = start.doc.add(Panel{.name = "copy"});
    start.doc.add(copy, Instance{.source = start.panel});
    Editor editor(start.doc);
    REQUIRE(editor.run(DeletePanels{{start.panel}}));
    EXPECT((!editor.document().contains(start.panel) && !editor.shapes().errors.empty()), "allowed, though the instance has lost its source");
    EXPECT((editor.undo() && editor.document().contains(start.panel) && editor.shapes().errors.empty()), "undo brings it back");
}
