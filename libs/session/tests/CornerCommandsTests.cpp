#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Editor.h"
#include "CommandsHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

static_assert(MoveCorners::rules().grows == Grows::WhereDragged,
              "corners dragged leave the panel's own coordinates where they are");

// Where the table has a corner.
Vec2 onTable(const Editor& editor,
             PanelId panel,
             const CornerRef& corner) {
    const Panel& placed = editor.document().get(panel);
    return turned(editor.shapes()[panel].position(corner), placed.angle) + placed.at;
}

}  // namespace

// #277
TEST_CASE("corners of several panels move together on the table, however each panel is turned, as one undo step") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const OpRef<Rect> first = doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId b = doc.add(Panel{.name = "b", .at = {50, 0}, .angle = 90});
    const OpRef<Rect> second = doc.add(b, Rect{.width = 20_cm, .height = 10_cm});
    Editor editor(doc);
    const Vec2 one = onTable(editor, a, first.topRight());
    const Vec2 two = onTable(editor, b, second.topRight());
    REQUIRE(editor.run(MoveCorners{.corners = {{a, first.topRight()}, {b, second.topRight()}}, .by = {3, 1}}));
    EXPECT((length(onTable(editor, a, first.topRight()) - one - Vec2{3, 1}) < 1e-9), "the first goes as far");
    EXPECT((length(onTable(editor, b, second.topRight()) - two - Vec2{3, 1}) < 1e-9),
           "and so does the turned one, the same way on the table");
    EXPECT((editor.undo() && editor.document().operations(a).size() == 1 && editor.document().operations(b).size() == 1),
           "one undo takes both back");
}

TEST_CASE("an instance's corner that moves in its source too only follows it") {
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
    EXPECT((editor.document().operations(other).size() == 2 && heightOf(editor, start.panel, corner) == before + 2.0),
           "moved by itself, it gets one, and the source stays");
}

TEST_CASE("each corner keeps one adjustment while only other corners are adjusted after it") {
    Plain start;
    Editor editor(start.doc);
    const CornerRef left = start.rect.topLeft();
    const CornerRef right = start.rect.topRight();
    const auto layers = [&] { return editor.document().operations(start.panel).size(); };
    const auto move = [&](const std::vector<CornerRef>& corners) {
        std::vector<PanelCorner> of;
        for (const CornerRef& corner : corners) {
            of.push_back({start.panel, corner});
        }
        REQUIRE(editor.run(MoveCorners{.corners = of, .by = {0, 1}}));
    };

    move({left, right});
    move({left, right});
    EXPECT((layers() == 3), "two corners dragged twice: the rectangle and one adjustment each");
    move({left});
    move({right});
    move({left});
    EXPECT((layers() == 3), "one corner, then the other, then the first again: the same two");
    EXPECT((heightOf(editor, start.panel, left) == 44.0 && heightOf(editor, start.panel, right) == 43.0),
           "and each has moved as far as it was dragged");
}

TEST_CASE("a corner gets a new adjustment when another kind of layer came after its own, or its own is off") {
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
    EXPECT((layers() == 5 && heightOf(editor, start.panel, corner) == before + 1.0),
           "one that is off is left as it is, and the corner still moves");
}

// #134
TEST_CASE(
    "a drag of a point's corner changes the Point layer's offset, with a curve, a line and other points after it; a corner an Adjust point moves keeps that one adjustment") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 21_cm, .height = 44.8_cm});
    Editor editor(doc);
    const auto count = [&](auto holds) {
        std::size_t found = 0;
        for (const OpId op : editor.document().operations(panel)) {
            found += holds(editor.document().get(op)) ? 1 : 0;
        }
        return found;
    };
    const auto adjustments = [&] { return count([](const OpData& data) { return std::holds_alternative<AdjustPoint>(data); }); };

    const auto neck = editor.run(AddCorner{panel, {rect.top(), 0.6}});
    REQUIRE(neck.has_value());
    const OpRef<AddPoint> point(neck->corner.op);
    const Vec2 was = editor.shapes()[panel].position(neck->corner);
    REQUIRE(editor.run(MoveCorners{.corners = {{panel, neck->corner}}, .by = {0, -1}}));
    EXPECT((adjustments() == 0), "the drag adds no Adjust point");
    EXPECT((asNumber(editor.document().get(point).offset.y) == -1.0 && asNumber(editor.document().get(point).offset.x) == 0.0),
           "the Point layer's offset is 1 cm down");
    EXPECT((length(editor.shapes()[panel].position(neck->corner) - was - Vec2{0, -1}) < 1e-9), "and the corner is 1 cm lower");

    // A neckline curve, another point and a line come after it: the same layer goes on moving it.
    REQUIRE(editor.run(CurveEdge{panel, rect.top()}));
    const auto armhole = editor.run(AddCorner{panel, {rect.right(), 0.8}});
    REQUIRE(armhole.has_value());
    REQUIRE(editor.run(AddLine{panel, neck->corner, armhole->corner}));
    REQUIRE(editor.run(MoveCorners{.corners = {{panel, neck->corner}}, .by = {0.5, -1}}));
    EXPECT((adjustments() == 0 && asNumber(editor.document().get(point).offset.y) == -2.0 &&
            asNumber(editor.document().get(point).offset.x) == 0.5),
           "dragged again after a curve, a point and a line: still the one layer, its offset 0.5 cm across and 2 cm down");
    EXPECT((length(editor.shapes()[panel].position(neck->corner) - was - Vec2{0.5, -2}) < 1e-9),
           "and the corner is where it was dragged to");

    // The rectangle's own corner gets an Adjust point, and keeps that one when points and curves follow.
    REQUIRE(editor.run(MoveCorners{.corners = {{panel, rect.bottomLeft()}}, .by = {0, 1}}));
    REQUIRE(editor.run(AddCorner{panel, {rect.right(), 0.3}}));
    REQUIRE(editor.run(MoveCorners{.corners = {{panel, rect.bottomLeft()}}, .by = {0, 1}}));
    EXPECT((adjustments() == 1), "a shape's corner dragged, a point added on another edge, the corner dragged again: one Adjust point");

    // A point on the piece of the top that ends at the neck point: a drag of the neck point leaves it where it is.
    const auto shoulder = editor.run(AddCorner{panel, {rect.top(), 0.5}});
    REQUIRE(shoulder.has_value());
    const Vec2 shoulderWas = editor.shapes()[panel].position(shoulder->corner);
    const Vec2 neckWas = editor.shapes()[panel].position(neck->corner);
    REQUIRE(editor.run(MoveCorners{.corners = {{panel, neck->corner}}, .by = {1, 1}}));
    EXPECT((length(editor.shapes()[panel].position(shoulder->corner) - shoulderWas) < 1e-9),
           "a drag of one point does not move a point put on an edge it ends");
    EXPECT((length(editor.shapes()[panel].position(neck->corner) - neckWas - Vec2{1, 1}) < 1e-9),
           "and the dragged one goes where it was dragged");
    EXPECT((adjustments() == 2 && asNumber(editor.document().get(point).offset.y) == -2.0),
           "the drag is an Adjust point then, after the other point");
    REQUIRE(editor.run(MoveCorners{.corners = {{panel, neck->corner}}, .by = {0, 1}}));
    EXPECT((adjustments() == 2 && length(editor.shapes()[panel].position(shoulder->corner) - shoulderWas) < 1e-9),
           "dragged again, that one Adjust point goes on");

    // A Scale stretches what is before it: after one, the drag is a layer of its own.
    REQUIRE(editor.change([&](Document& changed) { changed.add(panel, Scale{.x = 1.0, .y = 2.0}); }));
    REQUIRE(editor.run(MoveCorners{.corners = {{panel, neck->corner}}, .by = {0, 1}}));
    EXPECT((adjustments() == 3 && asNumber(editor.document().get(point).offset.y) == -2.0),
           "after a Scale the point's drag is an Adjust point of its own, and its offset stays");
}

// #134
TEST_CASE("points dragged together, one on an edge the other ends, each change their own Point layer and go as far as they were dragged") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 21_cm, .height = 44.8_cm});
    Editor editor(doc);
    const auto neck = editor.run(AddCorner{panel, {rect.top(), 0.6}});
    REQUIRE(neck.has_value());
    REQUIRE(editor.run(MoveCorners{.corners = {{panel, neck->corner}}, .by = {0, -2}}));
    // On the slanted piece of the top that ends at the neck point, and one more on the piece between them.
    const auto shoulder = editor.run(AddCorner{panel, {rect.top(), 0.5}});
    REQUIRE(shoulder.has_value());
    const auto between = editor.run(AddCorner{panel, {OpRef<AddPoint>(shoulder->corner.op).after(rect.top()), 0.5}});
    REQUIRE(between.has_value());
    const std::size_t layers = editor.document().operations(panel).size();
    const auto at = [&](const CornerRef& corner) { return editor.shapes()[panel].position(corner); };
    const Vec2 neckWas = at(neck->corner);
    const Vec2 shoulderWas = at(shoulder->corner);
    const Vec2 betweenWas = at(between->corner);
    const Vec2 cornerWas = at(rect.topRight());

    REQUIRE(
        editor.run(MoveCorners{.corners = {{panel, neck->corner}, {panel, shoulder->corner}, {panel, between->corner}}, .by = {1.5, 1}}));
    EXPECT((editor.document().operations(panel).size() == layers), "the three points dragged together: no Adjust point is added");
    EXPECT((length(at(neck->corner) - neckWas - Vec2{1.5, 1}) < 1e-6 && length(at(shoulder->corner) - shoulderWas - Vec2{1.5, 1}) < 1e-6 &&
            length(at(between->corner) - betweenWas - Vec2{1.5, 1}) < 1e-6),
           "each is where it was dragged to, as far as the others");
    EXPECT((length(at(rect.topRight()) - cornerWas) < 1e-9), "and the rectangle's corner has stayed");

    REQUIRE(editor.run(MoveCorners{.corners = {{panel, neck->corner}, {panel, between->corner}}, .by = {0, 1}}));
    EXPECT(
        (editor.document().operations(panel).size() == layers + 1),
        "without the shoulder point, which lies on an edge the neck point ends: the neck point gets an Adjust point, and the last point, with none on its edges, changes its own layer");
    EXPECT((length(at(neck->corner) - neckWas - Vec2{1.5, 2}) < 1e-6 && length(at(between->corner) - betweenWas - Vec2{1.5, 2}) < 1e-6),
           "both go as far as they were dragged");
    EXPECT((length(at(shoulder->corner) - shoulderWas - Vec2{1.5, 1}) < 1e-6), "and the one left out stays where it is");
}

TEST_CASE("a corner that a formula places is not moved, and the command says why") {
    Front start;
    Editor editor(start.doc);
    // The bottom right corner is where the width parameter puts it.
    const auto locked = editor.run(MoveCorners{.corners = {{start.panel, start.rect.bottomRight()}}, .by = {1, 0}});
    EXPECT((!locked && locked.error().contains("width") && !editor.canUndo()), "it says which parameter sets it");
}

TEST_CASE("only a corner added as a point is deleted; a shape's corner says which layer to change") {
    Front start;
    const OpRef<AddPoint> point = start.doc.add(start.panel, AddPoint{.at = {start.rect.top(), Expr(0.5)}});
    Editor editor(start.doc);
    const auto shapes = editor.run(DeleteCorners{.corners = {{start.panel, start.rect.topLeft()}}});
    EXPECT((!shapes && shapes.error().contains("1. Rectangle") && !editor.canUndo()), "a rectangle's corner stays");
    REQUIRE(editor.run(DeleteCorners{.corners = {{start.panel, point.corner()}}}));
    EXPECT((editor.document().operations(start.panel).size() == 1), "the point's layer is gone");
}

TEST_CASE(
    "a corner of a dart deleted takes the dart and the seam of its legs, into an edge or inside the panel; the seam over the edge stays") {
    for (const double fromEdge : {0.0, 20.0}) {
        Document doc;
        const PanelId back = doc.add(Panel{.name = "back"});
        const OpRef<Rect> body = doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
        const PanelId facing = doc.add(Panel{.name = "facing", .at = {0, -10}});
        const OpRef<Rect> strip = doc.add(facing, Rect{.width = 40_cm, .height = 4_cm});
        doc.add(Seam::between({back, body.bottom()}, {facing, strip.top()}));
        Editor editor(doc);
        const auto added = editor.run(AddDart{back, {body.bottom(), Expr(0.25)}, fromEdge});
        REQUIRE(added.has_value());
        const std::size_t sewn = editor.document().seams().size();
        REQUIRE(editor.run(DeleteCorners{.corners = {{back, added->dart.tip()}}}));
        INFO((fromEdge > 0.0 ? "inside the panel" : "into the edge"));
        EXPECT((editor.document().operations(back).size() == 1), "the dart is gone");
        EXPECT((editor.document().seams().size() == sewn - 1), "and the seam of its legs");
        EXPECT((editor.shapes().ok()), "nothing is left with a problem");
        editor.undo();
        EXPECT((editor.document().operations(back).size() == 2 && editor.document().seams().size() == sewn && editor.shapes().ok()),
               "one undo brings both back");
    }
}

TEST_CASE("points of several panels are deleted together; an instance's goes with its source's") {
    Plain start;
    const OpRef<AddPoint> point = start.doc.add(start.panel, AddPoint{.at = {start.rect.top(), Expr(0.5)}});
    const PanelId other = start.doc.add(Panel{.name = "other", .at = {50, 0}});
    start.doc.add(other, Instance{.source = start.panel});
    const PanelId third = start.doc.add(Panel{.name = "third", .at = {100, 0}});
    const OpRef<Rect> rect = start.doc.add(third, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<AddPoint> own = start.doc.add(third, AddPoint{.at = {rect.top(), Expr(0.5)}});
    Editor editor(start.doc);
    const auto theirs = editor.run(DeleteCorners{.corners = {{other, point.corner()}, {third, own.corner()}}});
    EXPECT((!theirs && theirs.error().contains("plain") && !editor.canUndo()), "the instance's alone is its source's to take out");
    REQUIRE(editor.run(DeleteCorners{.corners = {{start.panel, point.corner()}, {other, point.corner()}, {third, own.corner()}}}));
    EXPECT((editor.document().operations(start.panel).size() == 1 && editor.document().operations(third).size() == 1),
           "both points are gone");
    EXPECT((editor.undo() && editor.document().operations(third).size() == 2), "in one undo step");
}
