// Unit tests of ClothMesher.cpp: when the mesh is made again and arranged again.

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "ClothMesher.h"
#include "twintailor/session/ChangeRules.h"
#include "twintailor/session/Editor.h"

using namespace twintailor;
using namespace twintailor::session;

TEST_CASE("the mesh follows the outlines and its arrangement the panels' places, each only when it has to")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "a"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
    const PanelId other = doc.add(Panel{.name = "b", .at = {40, 0}});
    doc.add(other, Rect{.width = 20_cm, .height = 20_cm});
    Editor editor(doc);
    ClothMesher mesher(Threading::OneStepPerAdvance);

    const bool made = mesher.remesh(editor, false);
    EXPECT((made && mesher.arrange(editor.document(), made) && mesher.mesh()->panels.size() == 2 && mesher.made() == 1), "made and arranged");
    EXPECT((!mesher.remesh(editor, false) && !mesher.arrange(editor.document(), false)), "nothing has changed");

    Arrangement higher = editor.document().get(panel).arrangement;
    higher.at.y += 10.0;
    REQUIRE(editor.change([&](Document& d) { d.arrange(panel, higher); }, {.touches = Touches::PlacementOnly}));
    EXPECT((!mesher.remesh(editor, false) && mesher.arrange(editor.document(), false) && mesher.made() == 1), "a panel moved is arranged, not meshed");

    REQUIRE(editor.change([&](Document& d) { d.set(rect, &Rect::width, Expr(30_cm)); }));
    EXPECT((mesher.remesh(editor, false) && mesher.made() == 2), "another outline is another mesh");

    REQUIRE(editor.change([&](Document& d) { d.remove(other); }, {.ifItBreaks = IfItBreaks::Allow}));
    mesher.remesh(editor, false);
    EXPECT((mesher.mesh()->panels.size() == 1 && !mesher.takeProblem() && !mesher.failed(editor.shapesVersion())), "a panel taken away is gone from it at once");
}
