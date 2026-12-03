// Unit tests of SeamCommands.cpp: what sewing, twisting and removing seams do
// to the work.

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/Commands.h"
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

TEST_CASE("two edges are sewn once; the seam is twisted and removed by commands")
{
    Two start;
    Editor editor(start.doc);
    const Seam side = Seam::between({start.front, start.a.right()}, {start.back, start.b.left()});
    const auto sewn = editor.run(AddSeam{side});
    REQUIRE(sewn.has_value());
    const auto again = editor.run(AddSeam{Seam{.a = side.b, .b = side.a}});
    EXPECT((!again && again.error().find("already sewn") != std::string::npos && editor.document().seams().size() == 1), "either way round, they are sewn already");
    REQUIRE(editor.run(SetSeamReversed{sewn->seam, true}));
    EXPECT((editor.document().get(sewn->seam).reversed), "twisted");
    REQUIRE(editor.run(RemoveSeam{sewn->seam}));
    EXPECT((editor.document().seams().empty()), "removed");
    EXPECT((editor.undo() && editor.undo() && editor.undo() && !editor.canUndo()), "one undo step each");
}

TEST_CASE("a panel is sewn when a seam joins it, and an edge when a seam joins that one")
{
    Two start;
    Document doc = start.doc;
    EXPECT((!sewn(doc, start.front) && !sewn(doc, PanelEdge{start.front, start.a.right()})), "nothing is sewn yet");
    doc.add(Seam::between({start.front, start.a.right()}, {start.back, start.b.left()}));
    EXPECT((sewn(doc, start.front) && sewn(doc, start.back)), "both panels");
    EXPECT((sewn(doc, PanelEdge{start.back, start.b.left()}) && !sewn(doc, PanelEdge{start.back, start.b.right()})), "and only the edges joined");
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
    const std::vector<SeamId> added = doc.sewAsSource(other);
    REQUIRE(added.size() == 1);
    EXPECT(!doc.get(added.front()).on, "sewn as its source is");
}

TEST_CASE("a seam of several edges to several is made in one command, and is refused for an edge twice, a side with none, or an edge that has another seam")
{
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId right = doc.add(Panel{.name = "right", .at = {30, 0}});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId band = doc.add(Panel{.name = "band", .at = {0, 40}});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 40_cm, .height = 4_cm});
    Editor editor(doc);
    const PanelEdge bandBottom{band, bandRect.bottom()}, leftTop{left, leftRect.top()}, rightTop{right, rightRect.top()};

    Seam chain = Seam::between(bandBottom, leftTop);
    chain.b.push_back(SeamEdge{rightTop});
    const auto made = editor.run(AddSeam{chain});
    REQUIRE(made.has_value());
    EXPECT((editor.document().get(made->seam) == chain && sewn(editor.document(), rightTop) && sewn(editor.document(), right)), "one seam, with all its edges, which the panels know");

    Seam twice = Seam::between({left, leftRect.left()}, {left, leftRect.left()});
    const auto refusedTwice = editor.run(AddSeam{twice});
    EXPECT((!refusedTwice && refusedTwice.error().contains("once")), "an edge on both sides is refused");
    Seam none;
    none.a = {SeamEdge{{left, leftRect.left()}}};
    const auto refusedNone = editor.run(AddSeam{none});
    EXPECT((!refusedNone && refusedNone.error().contains("each side")), "a side with no edge is refused");

    Seam again;
    again.a = chain.b;
    again.b = chain.a;
    const auto refusedAgain = editor.run(AddSeam{again});
    EXPECT((!refusedAgain && refusedAgain.error().contains("already sewn")), "the same seam the other way round is sewn already");

    const auto taken = editor.run(AddSeam{Seam::between(leftTop, {right, rightRect.left()})});
    EXPECT((!taken && taken.error().contains("no other seam")), "an edge of a seam of several cannot also be in a seam of its own");
    Seam another = Seam::between({left, leftRect.left()}, {right, rightRect.right()});
    another.b.push_back(SeamEdge{rightTop});
    const auto takenByChain = editor.run(AddSeam{another});
    EXPECT((!takenByChain && takenByChain.error().contains("no other seam") && editor.document().seams().size() == 1), "nor in another seam of several");
}
