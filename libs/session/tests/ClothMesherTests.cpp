// Unit tests of ClothMesher.cpp: when the mesh is made again and arranged again.

#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "ClothMesher.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/session/ChangeRules.h"
#include "twintailor/session/Editor.h"
#include "twintailor/sim/Body.h"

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
    EXPECT((made && mesher.arrange(editor.document(), sim::Body{}, made) && mesher.mesh()->panels.size() == 2 && mesher.made() == 1), "made and arranged");
    EXPECT((!mesher.remesh(editor, false) && !mesher.arrange(editor.document(), sim::Body{}, false)), "nothing has changed");

    Arrangement higher = editor.document().get(panel).arrangement;
    higher.at.y += 10.0;
    REQUIRE(editor.change([&](Document& d) { d.arrange(panel, higher); }, {.touches = Touches::PlacementOnly}));
    EXPECT((!mesher.remesh(editor, false) && mesher.arrange(editor.document(), sim::Body{}, false) && mesher.made() == 1), "a panel moved is arranged, not meshed");

    // A wrapped panel with pleats is laid round the body, so another body is another arrangement.
    BodySurface box;
    for (int i = 0; i < 8; ++i) box.points.push_back({i & 1 ? 10.0 : -10.0, i & 2 ? 100.0 : 0.0, i & 4 ? 10.0 : -10.0});
    box.triangles = {{0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
    const sim::Body body{.field = std::make_shared<const sim::DistanceField>(box)};
    EXPECT((mesher.arrange(editor.document(), body, false) && mesher.made() == 1), "another body is arranged round, not meshed");
    EXPECT((!mesher.arrange(editor.document(), body, false)), "the same body again changes nothing");

    REQUIRE(editor.change([&](Document& d) { d.set(rect, &Rect::width, Expr(30_cm)); }));
    EXPECT((mesher.remesh(editor, false) && mesher.made() == 2), "another outline is another mesh");

    REQUIRE(editor.change([&](Document& d) { d.remove(other); }, {.ifItBreaks = IfItBreaks::Allow}));
    mesher.remesh(editor, false);
    EXPECT((mesher.mesh()->panels.size() == 1 && !mesher.takeProblem() && !mesher.failed(editor.shapesVersion())), "a panel taken away is gone from it at once");
}
