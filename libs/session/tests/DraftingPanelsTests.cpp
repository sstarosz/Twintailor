// Unit tests of DraftingPanels.cpp: panels deleted, copied, pasted, added beside and sewn as others.

#include <algorithm>
#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/sim/Layout.h"
#include "DraftingHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

TEST_CASE("a panel is deleted with its layers, one undo step; what used it shows a problem")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId twin = doc.add(Panel{.name = "twin"});
    doc.add(twin, Instance{.source = front});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanel{front});

    const Outcome done = drafting.handle(session, DeletePanel{front});
    EXPECT((done.notice.empty() && !session.document().contains(front)), "the panel is gone");
    EXPECT((!drafting.selection.panel.has_value()), "and nothing is selected any more");
    EXPECT((!session.editor().shapes().ok()), "the instance that followed it shows a problem; the delete was not refused");
    EXPECT((session.undo() && session.document().contains(front) && session.editor().shapes().ok()), "one undo brings it back, and the instance is well again");
    EXPECT((!session.editor().canUndo()), "that was one step");

    drafting.handle(session, DeletePanel{PanelId{999}});
    EXPECT((!session.editor().canUndo()), "a panel that does not exist is nothing to delete");
}

TEST_CASE("Delete with no corner selected deletes the selected panel; with nothing selected it says so")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome nothing = drafting.handle(session, DeleteSelection{});
    EXPECT((nothing.refused && !nothing.notice.empty() && session.document().contains(front)), "nothing selected: a sentence and no change");

    drafting.handle(session, SelectPanel{front});
    drafting.handle(session, DeleteSelection{});
    EXPECT((!session.document().contains(front) && !drafting.selection.panel), "the selected panel goes");
    EXPECT((session.undo() && session.document().contains(front) && !session.editor().canUndo()), "as one undo step");
}

TEST_CASE("Delete removes corners added with the Point tool and refuses the corners of a shape")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, AddPointOn{front, OutlinePoint{.edge = rect.bottom(), .along = 0.25, .position = {}}});
    drafting.handle(session, AddPointOn{front, OutlinePoint{.edge = rect.top(), .along = 0.5, .position = {}}});
    REQUIRE(session.document().operations(front).size() == 3);
    const std::vector<OpId> layers = session.document().operations(front);
    const CornerRef first = OpRef<AddPoint>(layers[1]).corner(), second = OpRef<AddPoint>(layers[2]).corner();

    drafting.handle(session, SelectCorners{{{front, first}}, Pick::Replace});
    const Outcome done = drafting.handle(session, DeleteSelection{});
    EXPECT((!done.refused && session.document().operations(front).size() == 2 && session.document().operations(front)[1] == layers[2]), "that point's layer is dropped");
    EXPECT((drafting.selection.corners.empty() && drafting.selection.panel == front), "no corner is selected now, the panel still is");
    EXPECT((session.undo() && session.document().operations(front).size() == 3), "undo brings the point back");

    drafting.handle(session, SelectCorners{{{front, first}, {front, second}}, Pick::Replace});
    drafting.handle(session, DeleteSelection{});
    EXPECT((session.document().operations(front).size() == 1), "two points go together");
    EXPECT((session.undo() && session.document().operations(front).size() == 3), "in one undo step");

    drafting.handle(session, SelectCorners{{{front, rect.topLeft()}}, Pick::Replace});
    const std::size_t steps = session.editor().version();
    const Outcome refused = drafting.handle(session, DeleteSelection{});
    EXPECT((refused.refused && refused.notice.find("1. Rectangle") != std::string::npos && refused.notice.find("Remove or change that layer") != std::string::npos),
           "a corner of the rectangle says which layer it belongs to");
    EXPECT((session.editor().version() == steps && drafting.selection.corners.size() == 1), "and nothing changes");

    drafting.handle(session, SelectCorners{{{front, first}, {front, rect.topLeft()}}, Pick::Replace});
    const Outcome mixed = drafting.handle(session, DeleteSelection{});
    EXPECT((mixed.refused && session.document().operations(front).size() == 3), "one corner of a shape among the points refuses all of them");
}

TEST_CASE("a copied panel is pasted with its middle at the pointer and follows the same parameter")
{
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 20_cm});
    const PanelId front = doc.add(Panel{.name = "front", .at = {5, 5}});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = width, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    EXPECT((drafting.copied().empty()), "nothing is copied at first");

    const Outcome nothing = drafting.handle(session, PastePanel{Vec2{0, 0}});
    EXPECT((nothing.refused && !nothing.notice.empty() && !session.editor().canUndo()), "pasting before copying says so");

    const Outcome noneChosen = drafting.handle(session, CopySelection{});
    EXPECT((noneChosen.refused && !noneChosen.notice.empty() && drafting.copied().empty()), "with nothing selected there is nothing to copy");
    drafting.handle(session, SelectPanel{front});
    const Outcome copied = drafting.handle(session, CopySelection{});
    EXPECT((!copied.refused && !copied.notice.empty() && drafting.copied() == std::vector<PanelId>{front} && !session.editor().canUndo()), "copying remembers the panel and changes no document");

    drafting.handle(session, PastePanel{Vec2{100, 40}});
    const std::vector<PanelId> panels = session.document().panels();
    REQUIRE(panels.size() == 2);
    const PanelId pasted = panels[1];
    EXPECT((drafting.selection.panel == pasted && session.document().get(pasted).name == "front copy"), "the copy is selected and named for its source");
    const Panel& placed = session.document().get(pasted);
    EXPECT_NEAR(placed.at.x + 10.0, 100.0, "the middle of its 20 cm width is under the pointer in x");
    EXPECT_NEAR(placed.at.y + 5.0, 40.0, "and its 10 cm height in y");
    EXPECT((session.undo() && session.document().panels().size() == 1 && !session.editor().canUndo()), "a paste is one undo step");
    session.redo();

    drafting.handle(session, PastePanel{Vec2{100, 80}});
    EXPECT((session.document().panels().size() == 3 && session.document().get(session.document().panels()[2]).name == "front copy 2"), "pasting again copies the same panel, with a free name");

    EXPECT(tests::change(session, [&](Document& d) { d.set(width, Expr(30_cm)); }).has_value(), "the parameter is changed");
    EXPECT_NEAR(session.editor().shapes()[front].length(rect.bottom()), 30.0, "the source follows the parameter");
    EXPECT_NEAR(session.editor().shapes()[pasted].length(OpRef<Rect>(session.document().operations(pasted)[0]).bottom()), 30.0, "and so does the copy");
}

TEST_CASE("pasting without a place goes beside the original; a copied panel that is gone is refused")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanel{front});
    drafting.handle(session, CopySelection{});
    drafting.handle(session, PastePanel{std::nullopt});
    const PanelId pasted = session.document().panels()[1];
    EXPECT((session.document().get(pasted).at.x > 20.0 && session.document().get(pasted).at.y == 0.0), "just right of the original, as Duplicate does");

    drafting.handle(session, DeletePanel{front});
    const std::uint64_t version = session.editor().version();
    const Outcome gone = drafting.handle(session, PastePanel{Vec2{0, 0}});
    EXPECT((gone.refused && !gone.notice.empty() && session.editor().version() == version), "the panel is gone: a sentence, and no change");
    EXPECT((drafting.copied().empty()), "and nothing stays copied");
}

TEST_CASE("a copy keeps its source's turn on the table: pasted under the pointer, duplicated clear of it")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front", .at = {5, 5}, .angle = 30.0});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    // The box a panel takes up on the table, turned as it is.
    const auto onTable = [&](PanelId panel) {
        const Panel& placed = session.document().get(panel);
        const Bounds own = *bounds(turned(session.editor().shapes()[panel], placed.angle));
        return Bounds{own.min + placed.at, own.max + placed.at};
    };
    drafting.handle(session, SelectPanel{front});
    drafting.handle(session, CopySelection{});
    drafting.handle(session, PastePanel{Vec2{100, 40}});
    REQUIRE(session.document().panels().size() == 2);
    const PanelId pasted = session.document().panels()[1];
    EXPECT(session.document().get(pasted).angle == 30.0, "the paste is turned as its source is");
    const Bounds under = onTable(pasted);
    EXPECT_NEAR((under.min.x + under.max.x) / 2.0, 100.0, "and its middle, as it stands, is under the pointer in x");
    EXPECT_NEAR((under.min.y + under.max.y) / 2.0, 40.0, "and in y");

    drafting.handle(session, SelectPanel{front});
    drafting.handle(session, DuplicateSelection{});
    REQUIRE(session.document().panels().size() == 3);
    const PanelId duplicated = session.document().panels()[2];
    EXPECT(session.document().get(duplicated).angle == 30.0, "so is a duplicate");
    EXPECT_NEAR(onTable(duplicated).min.x, onTable(front).max.x + 12.0, "12 cm clear of the source, as they stand");
    EXPECT_NEAR(onTable(duplicated).min.y, onTable(front).min.y, "beside it");
}

TEST_CASE("a group of turned panels is copied with their turns, its middle under the pointer or clear of the originals")
{
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a", .angle = 90.0});
    doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId b = doc.add(Panel{.name = "b", .construction = true, .at = {40, 0}, .angle = -45.0});
    doc.add(b, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto box = [&](PanelId first, PanelId second) {
        Bounds all{{1e300, 1e300}, {-1e300, -1e300}};
        for (PanelId panel : {first, second}) {
            const Panel& placed = session.document().get(panel);
            const Bounds own = *bounds(turned(session.editor().shapes()[panel], placed.angle));
            all.min = {std::min(all.min.x, own.min.x + placed.at.x), std::min(all.min.y, own.min.y + placed.at.y)};
            all.max = {std::max(all.max.x, own.max.x + placed.at.x), std::max(all.max.y, own.max.y + placed.at.y)};
        }
        return all;
    };
    drafting.handle(session, SelectPanels{{a, b}, Pick::Replace});
    drafting.handle(session, CopySelection{});
    drafting.handle(session, PastePanel{Vec2{200, 50}});
    std::vector<PanelId> panels = session.document().panels();
    REQUIRE(panels.size() == 4);
    const Panel& first = session.document().get(panels[2]);
    const Panel& second = session.document().get(panels[3]);
    EXPECT((first.angle == 90.0 && second.angle == -45.0), "each keeps its turn");
    EXPECT((!first.construction && second.construction), "and a base stays a base, not a piece to cut");
    const Bounds under = box(panels[2], panels[3]);
    EXPECT_NEAR((under.min.x + under.max.x) / 2.0, 200.0, "the middle of the group as it stands is under the pointer in x");
    EXPECT_NEAR((under.min.y + under.max.y) / 2.0, 50.0, "and in y");

    drafting.handle(session, SelectPanels{{a, b}, Pick::Replace});
    drafting.handle(session, DuplicateSelection{});
    panels = session.document().panels();
    REQUIRE(panels.size() == 6);
    EXPECT_NEAR(box(panels[4], panels[5]).min.x, box(a, b).max.x + 12.0, "a duplicated group is 12 cm clear of the originals");
}

TEST_CASE("Delete takes all the selected panels in one undo step; with corners selected it still takes only corners")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.c}, Pick::Replace});
    const Outcome done = drafting.handle(session, DeleteSelection{});
    EXPECT((!done.refused && session.document().panels() == std::vector<PanelId>{row.b}), "both selected panels go; the other stays");
    EXPECT((!drafting.selection.panel && drafting.selection.others.empty()), "and nothing is selected any more");
    EXPECT((session.undo() && session.document().panels().size() == 3 && !session.editor().canUndo()), "one undo brings both back");

    // The 3D view shows no corners: Delete there takes the panels, whatever corners the table has selected.
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, SelectCorners{{{*drafting.selection.panel, OpRef<Rect>(session.document().operations(*drafting.selection.panel)[0]).topRight()}}, Pick::Replace});
    const std::vector<PanelId> before = session.document().panels();
    const Outcome corners = drafting.handle(session, DeleteSelection{});
    EXPECT((corners.refused && session.document().panels() == before), "with a corner of a shape selected, Delete refuses it and takes no panel");
    drafting.handle(session, DeleteSelection{.wholePanels = true});
    EXPECT((session.document().panels() == std::vector<PanelId>{row.c}), "wholePanels takes the panels instead");
}

TEST_CASE("copied panels are pasted as a group with their places in it kept, selected, in one undo step")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.c}, Pick::Replace});
    const Outcome copied = drafting.handle(session, CopySelection{});
    EXPECT((!copied.refused && drafting.copied() == std::vector<PanelId>{row.a, row.c} && !session.editor().canUndo()), "both are remembered, in the document's order, and nothing changes");

    drafting.handle(session, PastePanel{Vec2{200, 50}});
    const std::vector<PanelId> panels = session.document().panels();
    REQUIRE(panels.size() == 5);
    const Panel& first = session.document().get(panels[3]);
    const Panel& second = session.document().get(panels[4]);
    EXPECT((first.name == "a copy" && second.name == "c copy"), "each is named for its source");
    EXPECT_NEAR(second.at.x - first.at.x, 80.0, "they are as far apart as the originals were");
    EXPECT_NEAR(first.at.x + (80.0 + 20.0) / 2.0, 200.0, "the middle of the group's box is under the pointer in x");
    EXPECT_NEAR(first.at.y + 5.0, 50.0, "and in y");
    EXPECT((drafting.selection.panels() == std::vector<PanelId>{panels[3], panels[4]}), "the copies are selected");
    EXPECT((session.undo() && session.document().panels().size() == 3 && !session.editor().canUndo()), "a paste is one undo step");
    session.redo();

    drafting.handle(session, PastePanel{std::nullopt});
    const std::vector<PanelId> again = session.document().panels();
    REQUIRE(again.size() == 7);
    EXPECT((session.document().get(again[5]).at.x >= 0.0 + 100.0 && session.document().get(again[5]).at.y == 0.0), "without a place the group goes just right of the originals");
    EXPECT((session.document().get(again[5]).name == "a copy 2"), "with a free name");

    REQUIRE(tests::change(session, [&](Document& d) { d.remove(row.a); }, {.ifItBreaks = IfItBreaks::Allow}).has_value());
    const std::size_t count = session.document().panels().size();
    drafting.handle(session, PastePanel{std::nullopt});
    EXPECT((session.document().panels().size() == count + 1 && drafting.copied() == std::vector<PanelId>{row.c}), "a panel deleted since is left out; the rest are pasted");
}

TEST_CASE("Duplicate copies the selected panels just right of the group, keeping their layout, as one undo step")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const Outcome nothing = drafting.handle(session, DuplicateSelection{});
    EXPECT((nothing.refused && !nothing.notice.empty() && session.document().panels().size() == 3), "with nothing selected it says what to do and changes nothing");

    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, DuplicateSelection{});
    const Document& doc = session.document();
    REQUIRE(doc.panels().size() == 5);
    const std::vector<PanelId> copies = drafting.selection.panels();
    REQUIRE(copies.size() == 2);
    EXPECT((!drafting.selection.has(row.a) && !drafting.selection.has(row.b)), "the copies are the selection now, not the originals");
    // The originals' box is 0 to 60; the copies go 12 cm beyond it, as far apart as the originals are.
    const PanelId first = doc.panels()[3], second = doc.panels()[4];
    EXPECT((std::abs(doc.get(first).at.x - 72.0) < 1e-9 && std::abs(doc.get(second).at.x - 112.0) < 1e-9 && doc.get(first).at.y == 0.0), "just right of the group, at the same distance from each other");
    EXPECT((doc.get(first).name == "a copy" && doc.get(second).name == "b copy"), "each named after its source");
    EXPECT((session.undo() && session.document().panels().size() == 3), "one undo takes both copies away");

    drafting.handle(session, SelectPanel{row.c});
    drafting.handle(session, DuplicateSelection{});
    EXPECT((session.document().panels().size() == 4 && drafting.selection.panel && *drafting.selection.panel != row.c && drafting.selection.others.empty()), "one selected panel is duplicated as Add beside does");
}

TEST_CASE("Add beside makes a copy, an instance or a mirrored instance just right of the source, selected")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front", .at = {10, 3}});
    doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, AddBeside{front, Follow::Copy});
    const PanelId copy = session.document().panels()[1];
    EXPECT((session.document().get(copy).name == "front copy" && drafting.selection.panel == copy), "a copy, named for its source and selected");
    EXPECT((session.document().get(copy).at.x >= 10.0 + 20.0 && session.document().get(copy).at.y == 3.0), "clear of the source's right edge, on its row");
    EXPECT((count<Rect>(session.document(), copy) == 1), "with the source's layers");

    drafting.handle(session, AddBeside{front, Follow::Instance});
    const PanelId instance = session.document().panels()[2];
    EXPECT((count<Instance>(session.document(), instance) == 1 && !last<Instance>(session.document(), instance).mirrored), "an instance follows the source");
    drafting.handle(session, AddBeside{front, Follow::MirroredInstance});
    const PanelId mirrored = session.document().panels()[3];
    EXPECT((last<Instance>(session.document(), mirrored).mirrored), "a mirrored instance is its mirror image");
    EXPECT((session.editor().shapes().ok()), "all of them evaluate");
    EXPECT((session.undo() && session.undo() && session.undo() && session.document().panels().size() == 1), "each is one undo step");
}

TEST_CASE("a mirrored instance of a panel at one side stands in space as its mirror image, in the same undo step")
{
    Document doc;
    const PanelId leg = doc.add(Panel{.name = "leg", .at = {40, 3}});
    doc.add(leg, Rect{.width = 30_cm, .height = 50_cm});
    // Off its middle, and turned every way it can be, so that a wrong sign shows.
    doc.arrange(leg, Arrangement{.placed = true, .at = {11.5, 60, 20}, .turn = 20, .tilt = 10, .roll = 5, .wrap = 180, .anchor = Vec2{9, 31}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, AddBeside{leg, Follow::MirroredInstance});
    const PanelId other = session.document().panels()[1];
    const Arrangement there = session.document().get(other).arrangement;
    EXPECT((there.placed && there.at.x == -11.5 && there.at.y == 60.0 && there.at.z == 20.0), "across the body's middle, as high and as far forward");
    EXPECT((there.turn == -20.0 && there.tilt == 10.0 && there.roll == -5.0 && there.wrap == 180.0), "turned and rolled the other way, tilted and wrapped the same");
    EXPECT((there.anchor == Vec2{-9, 31}), "about the mirror image of the same spot");

    // Every corner of the source has its mirror image in the instance, in space too.
    const sim::ClothMesh mesh = sim::meshOf(session.document(), session.editor().shapes(), {.particleDistance = 3_cm});
    const sim::Placement placed = sim::arranged(session.document(), mesh);
    REQUIRE(mesh.panels.size() == 2);
    const auto at = [&](std::size_t panel, Vec2 own) {
        const std::vector<Vec2>& points = mesh.panels[panel].points;
        const auto found = std::ranges::find_if(points, [&](Vec2 point) { return length(point - own) < 1e-6; });
        REQUIRE(found != points.end());  // a particle is at that corner
        return placed[panel][static_cast<std::size_t>(found - points.begin())];
    };
    for (const Vec2 corner : {Vec2{0, 0}, Vec2{30, 0}, Vec2{30, 50}, Vec2{0, 50}}) {
        const Vec3 source = at(0, corner), image = at(1, {-corner.x, corner.y});
        EXPECT((length(image - Vec3{-source.x, source.y, source.z}) < 1e-9), "its mirror image in space");
    }

    REQUIRE(tests::change(session, [&](Document& d) { d.arrange(leg, Arrangement{.placed = true, .at = {30, 80, 5}}); }));
    EXPECT((session.document().get(other).arrangement == there), "a first place only: moving the source later leaves the instance where it is");
    EXPECT((session.undo() && session.undo() && session.document().panels().size() == 1), "the instance and its place are one undo step");
}

TEST_CASE("a source with no anchor of its own is mirrored about the middle of its outline")
{
    Document doc;
    const PanelId leg = doc.add(Panel{.name = "leg"});
    doc.add(leg, Rect{.width = 30_cm, .height = 50_cm});
    doc.arrange(leg, Arrangement{.placed = true, .at = {-12, 60, -20}, .turn = 180});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, AddBeside{leg, Follow::MirroredInstance});
    const Arrangement there = session.document().get(session.document().panels()[1]).arrangement;
    EXPECT((there.at.x == 12.0 && there.at.z == -20.0 && there.turn == -180.0), "the mirror image");
    EXPECT((there.anchor == Vec2{-15, 25}), "the middle of the instance's outline");
}

TEST_CASE("instances of a panel on the body's middle, plain instances and copies stand where the table has them")
{
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front", .at = {10, 60}});
    doc.add(front, Rect{.width = 40_cm, .height = 20_cm});
    // Less than a quarter of its width to a side: its mirror image would start inside it.
    doc.arrange(front, Arrangement{.placed = true, .at = {9.9, 104, 14}, .wrap = 165, .anchor = Vec2{20, 10}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto standsFromTheTable = [&](PanelId panel) {
        const Arrangement in = session.document().get(panel).arrangement;
        return in == sim::firstPlace(session.document().get(panel), session.editor().shapes()[panel]);
    };

    drafting.handle(session, AddBeside{front, Follow::MirroredInstance});
    EXPECT(standsFromTheTable(session.document().panels()[1]), "on the middle: from the table, as any new panel");

    REQUIRE(tests::change(session, [&](Document& d) { d.arrange(front, Arrangement{.placed = true, .at = {10, 104, 14}, .anchor = Vec2{20, 10}}); }));
    drafting.handle(session, AddBeside{front, Follow::MirroredInstance});
    EXPECT((session.document().get(session.document().panels()[2]).arrangement.at.x == -10.0), "a quarter of its width to a side: mirrored");

    drafting.handle(session, AddBeside{front, Follow::Instance});
    EXPECT(standsFromTheTable(session.document().panels()[3]), "a plain instance: from the table");
    drafting.handle(session, AddBeside{front, Follow::Copy});
    EXPECT(standsFromTheTable(session.document().panels()[4]), "a copy: from the table");
}

TEST_CASE("an instance is sewn as its source as it is made, in the same undo step, and says so")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a).front()), b(row.doc.operations(row.b).front());
    row.doc.add(Seam{.a = {row.a, a.right()}, .b = {row.b, b.left()}});
    row.doc.add(Seam{.a = {row.a, a.left()}, .b = {row.b, b.right()}});
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    const Outcome alone = drafting.handle(session, AddBeside{row.a, Follow::MirroredInstance});
    EXPECT((session.document().seams().size() == 2 && alone.notice.empty()), "the back has no instance yet: nothing is sewn, and nothing to say");
    const Outcome second = drafting.handle(session, AddBeside{row.b, Follow::MirroredInstance});
    EXPECT((session.document().seams().size() == 4 && session.editor().shapes().seams.back().sewn()), "both seams come with the other instance");
    EXPECT((second.notice == "2 seams sewn as on b." && !second.refused), "and the help line says so");
    EXPECT((session.undo() && session.document().seams().size() == 2 && session.document().panels().size() == 4), "one undo takes the instance and its seams");

    const Outcome copied = drafting.handle(session, AddBeside{row.b, Follow::Copy});
    EXPECT((session.document().seams().size() == 2 && copied.notice.empty()), "a copy brings no seams");
}

TEST_CASE("instances of several selected panels are sewn to each other, in one undo step")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a).front()), b(row.doc.operations(row.b).front());
    row.doc.add(Seam{.a = {row.a, a.right()}, .b = {row.b, b.left()}});
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});

    const Outcome made = drafting.handle(session, DuplicateSelection{Follow::Instance});
    const Document& doc = session.document();
    REQUIRE((doc.panels().size() == 5 && doc.seams().size() == 2));
    const PanelId first = doc.panels()[3], second = doc.panels()[4];
    EXPECT((doc.instanceOf(first) && doc.instanceOf(first)->source == row.a && !doc.instanceOf(first)->mirrored && doc.instanceOf(second)->source == row.b), "an instance of each");
    EXPECT((doc.get(first).name == "a instance" && doc.get(second).name == "b instance"), "named after its source");
    const Seam& sewn = doc.get(doc.seams().back());
    EXPECT((sewn.a.panel == first && sewn.b.panel == second), "sewn to each other");
    EXPECT((made.notice == "1 seam sewn as on the panels they follow."), "and the help line says so");
    EXPECT((std::abs(doc.get(first).at.x - 72.0) < 1e-9 && std::abs(doc.get(second).at.x - 112.0) < 1e-9), "laid out as their sources are");
    EXPECT((drafting.selection.panels() == std::vector<PanelId>{first, second}), "and selected");
    EXPECT((session.undo() && session.document().panels().size() == 3 && session.document().seams().size() == 1), "one undo step");
}

TEST_CASE("mirrored instances of a group are laid out as its mirror image")
{
    Document start;
    const PanelId wide = start.add(Panel{.name = "wide", .at = {0, 0}});
    start.add(wide, Rect{.width = 30_cm, .height = 10_cm});
    const PanelId narrow = start.add(Panel{.name = "narrow", .at = {35, 4}});
    start.add(narrow, Rect{.width = 10_cm, .height = 10_cm});
    Session session(start, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{wide, narrow}, Pick::Replace});

    drafting.handle(session, DuplicateSelection{Follow::MirroredInstance});
    const Document& doc = session.document();
    REQUIRE(doc.panels().size() == 4);
    const auto box = [&](PanelId panel) {
        const Bounds own = *bounds(session.editor().shapes()[panel]);
        const Panel& placed = doc.get(panel);
        return Bounds{own.min + placed.at, own.max + placed.at};
    };
    // The originals: 0 to 30 and 35 to 45. Mirrored, 12 cm beyond: the narrow one 57 to 67, the wide one 72 to 102.
    const Bounds w = box(doc.panels()[2]), n = box(doc.panels()[3]);
    EXPECT((std::abs(n.min.x - 57.0) < 1e-9 && std::abs(n.max.x - 67.0) < 1e-9), "the right one is on the left");
    EXPECT((std::abs(w.min.x - 72.0) < 1e-9 && std::abs(w.max.x - 102.0) < 1e-9), "and the left one on the right, as far apart");
    EXPECT((std::abs(w.min.y) < 1e-9 && std::abs(n.min.y - 4.0) < 1e-9), "each on its row");
}

TEST_CASE("Sew as source sews the selected instances for seams made after them, as one undo step")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a).front()), b(row.doc.operations(row.b).front());
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    const Outcome noInstance = drafting.handle(session, SewAsSource{});
    EXPECT((noInstance.refused && noInstance.notice.find("Select an instance") == 0 && !session.editor().canUndo()), "with no instance selected it says what to do");

    drafting.handle(session, DuplicateSelection{Follow::Instance});
    const std::vector<PanelId> instances = drafting.selection.panels();
    REQUIRE(instances.size() == 2);
    const std::uint64_t made = session.editor().step();
    const Outcome unsewn = drafting.handle(session, SewAsSource{});
    EXPECT((unsewn.refused && unsewn.notice.find("without seams") != std::string::npos && session.editor().step() == made), "sources without seams: it says so, and adds no undo step");

    drafting.handle(session, SewEdges{{row.a, a.right()}, {row.b, b.left()}});
    drafting.handle(session, SelectPanel{instances.front()});
    const Outcome done = drafting.handle(session, SewAsSource{});
    EXPECT((!done.refused && done.notice == "1 seam sewn as on a." && session.document().seams().size() == 2), "one selected instance brings its seam");
    EXPECT((session.undo() && session.document().seams().size() == 1), "one undo step");
    REQUIRE(session.redo());

    const std::uint64_t sewn = session.editor().step();
    drafting.handle(session, SelectPanels{instances, Pick::Replace});
    const Outcome again = drafting.handle(session, SewAsSource{});
    EXPECT((again.refused && again.notice.find("Nothing to add") == 0 && session.editor().step() == sewn && session.document().seams().size() == 2), "with all there it adds none and says so");
}

// #249
TEST_CASE("a click on a side with the Width tool sets the width there, says so, and leaves a seam it cut short to be sewn again")
{
    Document doc;
    const PanelId leg = doc.add(Panel{.name = "leg"});
    const OpRef<Rect> rect = doc.add(leg, Rect{.width = 40_cm, .height = 60_cm});
    const PanelId other = doc.add(Panel{.name = "other", .at = {80, 0}});
    const OpRef<Rect> otherRect = doc.add(other, Rect{.width = 40_cm, .height = 60_cm});
    doc.add(Seam{.a = {leg, rect.left()}, .b = {other, otherRect.right()}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Width);

    const Outcome done = drafting.handle(session, AddWidthOn{other, OutlinePoint{.edge = otherRect.left(), .along = 25.0 / 60.0, .position = {0.0, 35.0}}});
    EXPECT((!done.refused && done.notice.find("25 cm down") != std::string::npos && done.notice.find("40 cm wide") != std::string::npos), "it says where, and how wide");
    EXPECT((drafting.tool == Tool::Select && session.document().operations(other).size() == 2), "back to Select, with the layer made");
    EXPECT((session.undo() && session.document().operations(other).size() == 1), "one undo step");

    const Outcome cut = drafting.handle(session, AddWidthOn{leg, OutlinePoint{.edge = rect.left(), .along = 0.5, .position = {0.0, 30.0}}});
    EXPECT((!cut.refused && cut.notice.find("seam") != std::string::npos), "a seam that was sewn on that side now sews only the part above: said");

    const Outcome top = drafting.handle(session, AddWidthOn{other, OutlinePoint{.edge = otherRect.left(), .along = 0.0, .position = {0.0, 60.0}}});
    EXPECT((top.refused && top.notice.find("below the top") != std::string::npos), "the top has no depth: refused with what to do");
}
