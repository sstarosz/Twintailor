// Unit tests of CornerCommands.cpp: what moving and deleting corners does.

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/Commands.h"
#include "twintailor/session/Editor.h"
#include "CommandsHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

static_assert(MoveCorners::rules().grows == Grows::WhereDragged, "corners dragged leave the panel's own coordinates where they are");

// Where the table has a corner.
Vec2 onTable(const Editor& editor, PanelId panel, const CornerRef& corner) {
    const Panel& placed = editor.document().get(panel);
    return turned(editor.shapes()[panel].position(corner), placed.angle) + placed.at;
}

} // namespace

// #277
TEST_CASE("corners of several panels move together on the table, however each panel is turned, as one undo step")
{
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const OpRef<Rect> first = doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId b = doc.add(Panel{.name = "b", .at = {50, 0}, .angle = 90});
    const OpRef<Rect> second = doc.add(b, Rect{.width = 20_cm, .height = 10_cm});
    Editor editor(doc);
    const Vec2 one = onTable(editor, a, first.topRight()), two = onTable(editor, b, second.topRight());
    REQUIRE(editor.run(MoveCorners{.corners = {{a, first.topRight()}, {b, second.topRight()}}, .by = {3, 1}}));
    EXPECT((length(onTable(editor, a, first.topRight()) - one - Vec2{3, 1}) < 1e-9), "the first goes as far");
    EXPECT((length(onTable(editor, b, second.topRight()) - two - Vec2{3, 1}) < 1e-9), "and so does the turned one, the same way on the table");
    EXPECT((editor.undo() && editor.document().operations(a).size() == 1 && editor.document().operations(b).size() == 1), "one undo takes both back");
}

TEST_CASE("an instance's corner that moves in its source too only follows it")
{
    Plain start;
    const PanelId other = start.doc.add(Panel{.name = "other", .at = {50, 0}});
    start.doc.add(other, Instance{.source = start.panel});
    Editor editor(start.doc);
    const CornerRef corner = start.rect.topRight();
    const double before = heightOf(editor, other, corner);
    REQUIRE(editor.run(MoveCorners{.corners = {{start.panel, corner}, {other, corner}}, .by = {0, 2}}));
    EXPECT_NEAR(heightOf(editor, other, corner), before + 2.0, 1e-9);
    EXPECT((editor.document().operations(other).size() == 1), "with no layer of its own");
    REQUIRE(editor.run(MoveCorners{.corners = {{other, corner}}, .by = {0, 1}}));
    EXPECT((editor.document().operations(other).size() == 2 && heightOf(editor, start.panel, corner) == before + 2.0), "moved by itself, it gets one, and the source stays");
}

TEST_CASE("each corner keeps one adjustment while only other corners are adjusted after it")
{
    Plain start;
    Editor editor(start.doc);
    const CornerRef left = start.rect.topLeft(), right = start.rect.topRight();
    const auto layers = [&] { return editor.document().operations(start.panel).size(); };
    const auto move = [&](const std::vector<CornerRef>& corners) {
        std::vector<PanelCorner> of;
        for (const CornerRef& corner : corners) of.push_back({start.panel, corner});
        REQUIRE(editor.run(MoveCorners{.corners = std::move(of), .by = {0, 1}}));
    };

    move({left, right});
    move({left, right});
    EXPECT((layers() == 3), "two corners dragged twice: the rectangle and one adjustment each");
    move({left});
    move({right});
    move({left});
    EXPECT((layers() == 3), "one corner, then the other, then the first again: the same two");
    EXPECT((heightOf(editor, start.panel, left) == 44.0 && heightOf(editor, start.panel, right) == 43.0), "and each has moved as far as it was dragged");
}

TEST_CASE("a corner gets a new adjustment when another kind of layer came after its own, or its own is off")
{
    Plain start;
    Editor editor(start.doc);
    const CornerRef corner = start.rect.topRight();
    const auto layers = [&] { return editor.document().operations(start.panel).size(); };
    const MoveCorners up{.corners = {{start.panel, corner}}, .by = {0, 1}};

    REQUIRE(editor.run(up));
    REQUIRE(editor.change([&](Document& doc) { doc.add(start.panel, Scale{.x = 1.0, .y = 2.0}); }));
    REQUIRE(editor.run(up));
    EXPECT((layers() == 4), "after a Scale, the drag is a layer of its own: it is not stretched");

    const OpId own = editor.document().operations(start.panel).back();
    REQUIRE(editor.change([&](Document& doc) { doc.setEnabled(own, false); }, {.ifItBreaks = IfItBreaks::Allow}));
    const double before = heightOf(editor, start.panel, corner);
    REQUIRE(editor.run(up));
    EXPECT((layers() == 5 && heightOf(editor, start.panel, corner) == before + 1.0), "one that is off is left as it is, and the corner still moves");
}

TEST_CASE("a corner that a formula places is not moved, and the command says why")
{
    Front start;
    Editor editor(start.doc);
    // The bottom right corner is where the width parameter puts it.
    const auto locked = editor.run(MoveCorners{.corners = {{start.panel, start.rect.bottomRight()}}, .by = {1, 0}});
    EXPECT((!locked && locked.error().find("formula") != std::string::npos && !editor.canUndo()), "it says that a formula sets it");
}

TEST_CASE("only a corner added as a point is deleted; a shape's corner says which layer to change")
{
    Front start;
    const OpRef<AddPoint> point = start.doc.add(start.panel, AddPoint{.at = {start.rect.top(), Expr(0.5)}});
    Editor editor(start.doc);
    const auto shapes = editor.run(DeleteCorners{.corners = {{start.panel, start.rect.topLeft()}}});
    EXPECT((!shapes && shapes.error().find("1. Rectangle") != std::string::npos && !editor.canUndo()), "a rectangle's corner stays");
    REQUIRE(editor.run(DeleteCorners{.corners = {{start.panel, point.corner()}}}));
    EXPECT((editor.document().operations(start.panel).size() == 1), "the point's layer is gone");
}

TEST_CASE("a point inside the panel is deleted like a point on an edge; a line that was on it then says so")
{
    Front start;
    const OpRef<AddInnerPoint> inside = start.doc.add(start.panel, AddInnerPoint{.from = start.rect.bottomLeft(), .offset = {3_cm, 3_cm}});
    const OpRef<LineBetweenCorners> line = start.doc.add(start.panel, LineBetweenCorners{.from = inside.corner(), .to = start.rect.topRight()});
    Editor editor(start.doc);
    REQUIRE(editor.run(DeleteCorners{.corners = {{start.panel, inside.corner()}}}));
    EXPECT((!editor.document().contains(OpId(inside)) && editor.document().contains(OpId(line))), "the point's layer is gone, and the line's stays");
    EXPECT((editor.shapes().failed(OpId(line))), "the line says that its corner does not exist");
}

TEST_CASE("points of several panels are deleted together; an instance's goes with its source's")
{
    Plain start;
    const OpRef<AddPoint> point = start.doc.add(start.panel, AddPoint{.at = {start.rect.top(), Expr(0.5)}});
    const PanelId other = start.doc.add(Panel{.name = "other", .at = {50, 0}});
    start.doc.add(other, Instance{.source = start.panel});
    const PanelId third = start.doc.add(Panel{.name = "third", .at = {100, 0}});
    const OpRef<Rect> rect = start.doc.add(third, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<AddPoint> own = start.doc.add(third, AddPoint{.at = {rect.top(), Expr(0.5)}});
    Editor editor(start.doc);
    const auto theirs = editor.run(DeleteCorners{.corners = {{other, point.corner()}, {third, own.corner()}}});
    EXPECT((!theirs && theirs.error().find("plain") != std::string::npos && !editor.canUndo()), "the instance's alone is its source's to take out");
    REQUIRE(editor.run(DeleteCorners{.corners = {{start.panel, point.corner()}, {other, point.corner()}, {third, own.corner()}}}));
    EXPECT((editor.document().operations(start.panel).size() == 1 && editor.document().operations(third).size() == 1), "both points are gone");
    EXPECT((editor.undo() && editor.document().operations(third).size() == 2), "in one undo step");
}
