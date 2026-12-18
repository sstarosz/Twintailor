// Unit tests of SeamCommands.cpp: what sewing, twisting and removing seams do
// to the work.

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/Editor.h"
#include "Sewn.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// A front and a back, 20 by 40 cm.
struct Two {
    Document doc;
    PanelId front, back;
    OpRef<Rect> a, b;
    Two() {
        front = doc.add(Panel{.name = "front"});
        a = doc.add(front, Rect{.width = 20_cm, .height = 40_cm});
        back = doc.add(Panel{.name = "back", .at = {40, 0}});
        b = doc.add(back, Rect{.width = 20_cm, .height = 40_cm});
    }
};

} // namespace

TEST_CASE("two edges are sewn once; the seam is changed and removed by commands")
{
    Two start;
    Editor editor(start.doc);
    const Seam side = Seam::between({start.front, start.a.right()}, {start.back, start.b.left()});
    const auto sewn = editor.run(AddSeam{side});
    REQUIRE(sewn.has_value());
    const auto again = editor.run(AddSeam{Seam{.a = side.b, .b = side.a}});
    EXPECT((!again && again.error().find("already sewn") != std::string::npos && editor.document().seams().size() == 1), "either side first, they are sewn already");
    Seam twisted = side;
    twisted.b = {twisted.b.front().turned()};
    REQUIRE(editor.run(SetSeam{sewn->seam, twisted}));
    EXPECT((editor.document().get(sewn->seam) == twisted), "one side turned round");
    const auto other = editor.run(AddSeam{side});
    REQUIRE(other.has_value());
    EXPECT((!editor.run(SetSeam{other->seam, twisted}) && editor.document().get(other->seam) == side), "a seam cannot be changed into one that is there");
    REQUIRE(editor.run(RemoveSeam{other->seam}));
    REQUIRE(editor.run(RemoveSeam{sewn->seam}));
    EXPECT((editor.document().seams().empty()), "removed");
    EXPECT((editor.undo() && editor.undo() && editor.undo() && editor.undo() && editor.undo() && !editor.canUndo()), "one undo step each");
}

TEST_CASE("a panel is sewn when a seam joins it")
{
    Two start;
    Document doc = start.doc;
    EXPECT((!sewn(doc, start.front)), "nothing is sewn yet");
    doc.add(Seam::between({start.front, start.a.right()}, {start.back, start.b.left()}));
    EXPECT((sewn(doc, start.front) && sewn(doc, start.back)), "both panels");
}

TEST_CASE("instances are sewn as their sources are; with nothing to add it says why, with no undo step")
{
    Two start;
    Editor editor(start.doc);
    const auto none = editor.run(SewInstances{{start.front}});
    EXPECT((!none && !none.error().empty()), "a panel that follows no other");
    const auto copies = editor.run(DuplicatePanels{.panels = {start.front, start.back}, .how = Follow::Instance});
    REQUIRE(copies.has_value());
    const auto unsewn = editor.run(SewInstances{copies->panels});
    EXPECT((!unsewn && unsewn.error().find("without seams") != std::string::npos), "the sources have no seams");

    REQUIRE(editor.run(AddSeam{Seam::between({start.front, start.a.right()}, {start.back, start.b.left()})}));
    const auto sewn = editor.run(SewInstances{copies->panels});
    REQUIRE(sewn.has_value());
    EXPECT((sewn->seams == 1 && editor.document().seams().size() == 2), "sewn as the sources");
    const std::uint64_t version = editor.version();
    const auto full = editor.run(SewInstances{copies->panels});
    EXPECT((!full && full.error().find("Nothing to add") == 0 && editor.version() == version), "all there");
}

TEST_CASE("a seam is switched off and on, each as one undo step; sewing its edges again says to switch it on")
{
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const OpRef<Rect> first = doc.add(a, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId b = doc.add(Panel{.name = "b", .at = {40, 0}});
    const OpRef<Rect> second = doc.add(b, Rect{.width = 20_cm, .height = 30_cm});
    const SeamId seam = doc.add(Seam::between({a, first.right()}, {b, second.left()}));
    Editor editor(doc);
    REQUIRE(editor.run(SwitchSeam{seam, false}));
    EXPECT((!editor.document().get(seam).on), "off");
    const auto again = editor.run(AddSeam{editor.document().get(seam)});
    EXPECT((!again && again.error().find("switched off") != std::string::npos && editor.document().seams().size() == 1),
           "the same edges are not sewn twice, and the way back is named");
    REQUIRE(editor.run(SwitchSeam{seam, true}));
    EXPECT((editor.document().get(seam).on), "on");
    EXPECT((editor.undo() && !editor.document().get(seam).on && editor.undo() && editor.document().get(seam).on && !editor.canUndo()), "one undo step each");
}

TEST_CASE("how far a seam folds the cloth is set by a command, kept when the seam is changed, and refused past a half turn")
{
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const OpRef<Rect> first = doc.add(a, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId b = doc.add(Panel{.name = "b", .at = {40, 0}});
    const OpRef<Rect> second = doc.add(b, Rect{.width = 20_cm, .height = 30_cm});
    const SeamId seam = doc.add(Seam::between({a, first.right()}, {b, second.left()}));
    Editor editor(doc);
    EXPECT((editor.document().get(seam).fold == 0.0), "a new seam folds nothing");
    REQUIRE(editor.run(FoldSeam{seam, 180.0}));
    EXPECT((editor.document().get(seam).fold == 180.0), "folded right back");
    REQUIRE(editor.run(SetSeam{seam, editor.document().get(seam).turned()}));
    EXPECT((editor.document().get(seam).fold == 180.0), "a seam changed as a whole folds as it did");
    const auto refused = editor.run(FoldSeam{seam, 200.0});
    EXPECT((!refused && refused.error().find("-180 to 180") != std::string::npos && editor.document().get(seam).fold == 180.0), "200 degrees is refused, saying what fits");
    REQUIRE(editor.run(FoldSeam{.seam = seam, .opens = 120.0}));
    REQUIRE(editor.run(FoldSeam{.seam = seam, .hold = 0.5}));
    const Seam opening = editor.document().get(seam);
    EXPECT((opening.fold == 180.0 && opening.opens == 120.0 && opening.hold == 0.5), "how far it opens and how firmly it holds are set one by one, the others kept");
    REQUIRE(editor.run(SetSeam{seam, editor.document().get(seam).turned()}));
    EXPECT((editor.document().get(seam).opens == 120.0 && editor.document().get(seam).hold == 0.5), "a seam changed as a whole opens and holds as it did");
    const auto tooFirm = editor.run(FoldSeam{.seam = seam, .hold = 1.5});
    EXPECT((!tooFirm && tooFirm.error().find("0 to 1") != std::string::npos && editor.document().get(seam).hold == 0.5), "a hold of 1.5 is refused, saying what fits");
    EXPECT((editor.undo() && editor.undo() && editor.undo() && editor.undo() && editor.undo() && editor.document().get(seam).fold == 0.0), "and undone");
}

TEST_CASE("an instance's seam is copied off from a source's seam that is off")
{
    Document doc;
    const PanelId tube = doc.add(Panel{.name = "tube"});
    const OpRef<Rect> rect = doc.add(tube, Rect{.width = 30_cm, .height = 60_cm});
    Seam off = Seam::between({tube, rect.left()}, {tube, rect.right()});
    off.on = false;
    doc.add(off);
    const PanelId other = doc.add(Panel{.name = "other"});
    doc.add(other, Instance{.source = tube});
    const std::vector<SeamId> added = doc.sewAsSource(other).added;
    REQUIRE(added.size() == 1);
    EXPECT(!doc.get(added.front()).on, "sewn as its source is");
}
