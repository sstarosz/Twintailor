// Unit tests of ClothMesher.cpp: when the mesh is made again and arranged again.

#include <chrono>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "ClothMesher.h"
#include "twintailor/session/ChangeRules.h"
#include "twintailor/session/Editor.h"
#include "twintailor/session/SettingCommands.h"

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
    EXPECT((mesher.mesh()->panels.size() == 1 && !mesher.takeProblem() && !mesher.failed(editor.meshVersion())), "a panel taken away is gone from it at once");
}

// #23
TEST_CASE("a particle distance dragged is meshed when it stands still or is let go, not at every move")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "a"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
    Editor editor(doc);
    ClothMesher mesher(Threading::OwnThread);
    mesher.remesh(editor, true);
    REQUIRE(mesher.made() == 1);
    const std::uint64_t outlines = editor.shapesVersion();
    const auto distance = [&] { return mesher.mesh()->panels.front().particleDistance; };
    const auto untilMade = [&](std::uint64_t meshes) {
        for (int i = 0; i < 2000 && mesher.made() < meshes; ++i) {
            mesher.remesh(editor, false);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };

    const Edit drag = editor.begin();
    for (int move = 1; move <= 30; ++move) {
        REQUIRE(editor.preview(drag, SetParticleDistance{{panel}, Expr((40 - move) / 20.0)}));
        mesher.remesh(editor, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    EXPECT((mesher.made() == 1 && mesher.behind(editor.meshVersion())), "no mesh is made of the numbers the drag passes");
    EXPECT((editor.shapesVersion() == outlines), "and no outline is worked out again");
    untilMade(2);
    EXPECT((mesher.made() == 2 && distance() == 0.5 && editor.editing(drag)), "held still it is meshed, though the drag is not over");

    REQUIRE(editor.preview(drag, SetParticleDistance{{panel}, Expr(1.0)}));
    editor.commit(drag);
    mesher.remesh(editor, false);
    mesher.remesh(editor, true);  // waits for the one begun
    EXPECT((mesher.made() == 3 && distance() == 1.0 && !mesher.behind(editor.meshVersion())), "let go it is meshed at once");

    // A shape dragged is followed as it goes: its mesh is not held back.
    const Edit corner = editor.begin();
    REQUIRE(editor.change(corner, [&](Document& d) { d.set(rect, &Rect::width, Expr(30_cm)); }));
    mesher.remesh(editor, false);
    REQUIRE(editor.change(corner, [&](Document& d) { d.set(rect, &Rect::width, Expr(31_cm)); }));
    untilMade(4);
    EXPECT((mesher.made() >= 4 && editor.editing(corner)), "an outline dragged is meshed while it moves");
}
