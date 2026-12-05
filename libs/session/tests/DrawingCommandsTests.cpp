// Unit tests of DrawingCommands.cpp: what drawing, shaping, cutting and
// mirroring do to the work, run as a script or a test would run them.

#include <cmath>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/session/Commands.h"
#include "twintailor/session/Editor.h"
#include "twintailor/session/Locks.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

template <class T> std::size_t layers(const Document& doc, PanelId panel) {
    std::size_t n = 0;
    for (const OpId op : doc.operations(panel)) n += std::holds_alternative<T>(doc.get(op));
    return n;
}

// A rectangle 20 by 10 cm.
struct Box {
    Document doc;
    PanelId panel;
    OpRef<Rect> rect;
    Box() {
        panel = doc.add(Panel{.name = "box"});
        rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    }
};

// Half of a symmetric panel: 10 by 20 cm, mirrored across its left edge.
struct Half {
    Document doc;
    PanelId panel;
    OpRef<Rect> rect;
    OpRef<Mirror> fold;
    Half() {
        panel = doc.add(Panel{.name = "half"});
        rect = doc.add(panel, Rect{.width = 10_cm, .height = 20_cm});
        fold = doc.add(panel, Mirror{.across = rect.left()});
    }
};

} // namespace

TEST_CASE("a new panel is added with its starting shape and the first free name of its kind")
{
    Editor editor;
    const auto first = editor.run(AddPanel{.shape = Rect{.width = 20_cm, .height = 10_cm}, .at = {5, 6}});
    const auto second = editor.run(AddPanel{.shape = Rect{.width = 20_cm, .height = 10_cm}, .at = {50, 6}});
    const auto round = editor.run(AddPanel{.shape = Circle{.radius = 10_cm}, .at = {}});
    const auto skirt = editor.run(AddPanel{.shape = RingSector{.innerLength = 60_cm, .sweep = 180_deg, .depth = 40_cm}, .at = {}, .name = "flounce"});
    REQUIRE((first && second && round && skirt));
    const Document& doc = editor.document();
    EXPECT((doc.get(first->panel).name == "panel1" && doc.get(second->panel).name == "panel2" && doc.get(round->panel).name == "circle1"), "numbered by kind");
    EXPECT((doc.get(skirt->panel).name == "flounce"), "or named as asked");
    EXPECT((doc.get(first->panel).at.x == 5.0 && editor.shapes()[first->panel].length(OpRef<Rect>(first->shape).bottom()) == 20.0), "where and as big as asked");
    EXPECT((editor.undo() && editor.document().panels().size() == 3), "each is one undo step");
}

TEST_CASE("an edge is made a free curve that starts as it is drawn; it is made one once")
{
    Box start;
    const PanelId round = start.doc.add(Panel{.name = "round"});
    const OpRef<Circle> circle = start.doc.add(round, Circle{.radius = 10_cm});
    Editor editor(start.doc);
    const auto curved = editor.run(CurveEdge{start.panel, start.rect.bottom()});
    REQUIRE(curved.has_value());
    EXPECT((editor.shapes()[start.panel].edge(start.rect.bottom()).cubic.has_value()), "it is a curve");
    EXPECT((std::abs(editor.shapes()[start.panel].length(start.rect.bottom()) - 20.0) < 1e-6), "still straight");
    const auto again = editor.run(CurveEdge{start.panel, start.rect.bottom()});
    EXPECT((!again && again.error().find("already") != std::string::npos), "not twice");
    const auto whole = editor.run(CurveEdge{round, circle.arc()});
    EXPECT((!whole && whole.error().find("whole circle") != std::string::npos), "a whole circle has no ends to bend between");
}

TEST_CASE("a curve's handle is moved by as much on the table; the preview of a drag says how far in all")
{
    Box start;
    Editor editor(start.doc);
    const auto curved = editor.run(CurveEdge{start.panel, start.rect.bottom()});
    REQUIRE(curved.has_value());
    const double was = *asNumber(editor.document().get(curved->curve).startHandle.y);
    const Edit drag = editor.begin();
    REQUIRE(editor.preview(drag, MoveCurveHandle{start.panel, start.rect.bottom(), false, {0, -1}}));
    REQUIRE(editor.preview(drag, MoveCurveHandle{start.panel, start.rect.bottom(), false, {0, -3}}));
    editor.commit(drag);
    EXPECT((*asNumber(editor.document().get(curved->curve).startHandle.y) == was - 3.0), "3 cm in all");

    REQUIRE(editor.change([&](Document& doc) { doc.add(start.panel, Scale{.x = 1.0, .y = 2.0}); }));
    REQUIRE(editor.run(MoveCurveHandle{start.panel, start.rect.bottom(), false, {0, -4}}));
    EXPECT((*asNumber(editor.document().get(curved->curve).startHandle.y) == was - 5.0), "under a Scale twice as tall, 4 cm is 2 cm of offset");

    const auto none = editor.run(MoveCurveHandle{start.panel, start.rect.top(), false, {1, 0}});
    EXPECT((!none && !none.error().empty()), "an edge that is no curve has no handle to move, and it says so");
}

// #96
TEST_CASE("a corner is added on the drawn side of a symmetric panel; a seam over the edge passes it and stays whole")
{
    Half half;
    const PanelId other = half.doc.add(Panel{.name = "other", .at = {40, 0}});
    const OpRef<Rect> otherRect = half.doc.add(other, Rect{.width = 10_cm, .height = 20_cm});
    const SeamId seam = half.doc.add(Seam::between({half.panel, half.rect.right()}, {other, otherRect.left()}));
    Editor editor(half.doc);

    const auto plain = editor.run(AddCorner{other, {otherRect.top(), 0.5}});
    EXPECT((plain && editor.document().get(seam) == half.doc.get(seam)), "a corner on an edge that is not sewn leaves the seam as it was");
    const auto sewn = editor.run(AddCorner{half.panel, {half.fold.image(half.rect.right()), 0.25}});
    REQUIRE(sewn.has_value());
    const AddPoint& point = std::get<AddPoint>(editor.document().get(sewn->corner.op));
    EXPECT((point.at.edge == half.rect.right() && asNumber(point.at.along) == 0.75), "on the original edge, which runs the other way");
    const Seam& whole = editor.document().get(seam);
    const EdgeRef after = OpRef<AddPoint>(sewn->corner.op).after(half.rect.right());
    EXPECT((whole.a.front().from == OnEdge{half.rect.right(), 0.0} && whole.a.front().to == OnEdge{after, 1.0}), "its stretch runs over both pieces");
    const SeamResult& result = editor.shapes()[seam];
    EXPECT((result.sewn() && std::abs(result.lengthA - 20.0) < 1e-6 && std::abs(result.lengthB - 20.0) < 1e-6), "and sews the whole edge, as before");
    EXPECT((partsOf(editor.shapes()[half.panel], whole.a.front()).size() == 2), "in two parts, one each side of the new corner");
    EXPECT((editor.undo() && editor.document().get(seam) == half.doc.get(seam)), "one undo takes the corner and the change of the seam back");
}

TEST_CASE("a corner or a line's end on a sewn part of an edge keeps the part's ends where they were")
{
    Box start;
    const PanelId other = start.doc.add(Panel{.name = "other", .at = {40, 0}});
    const OpRef<Rect> otherRect = start.doc.add(other, Rect{.width = 20_cm, .height = 10_cm});
    // The middle 10 cm of the box's bottom, from 5 cm to 15 cm, sewn to the other's top.
    const SeamId seam = start.doc.add(Seam{.a = {{start.panel, {start.rect.bottom(), 0.25}, {start.rect.bottom(), 0.75}, true}},
                                           .b = {{other, {otherRect.top(), 0.25}, {otherRect.top(), 0.75}, true}}});
    Editor editor(start.doc);
    const auto added = editor.run(AddCorner{start.panel, {start.rect.bottom(), 0.5}});
    REQUIRE(added.has_value());
    const EdgeRef after = OpRef<AddPoint>(added->corner.op).after(start.rect.bottom());
    const SeamStretch& stretch = editor.document().get(seam).a.front();
    EXPECT((stretch.from == OnEdge{start.rect.bottom(), 0.5} && stretch.to == OnEdge{after, 0.5}), "5 cm along the first half, 5 cm along the second");
    EXPECT((std::abs(editor.shapes()[seam].lengthA - 10.0) < 1e-6), "still 10 cm");

    // A line from the other panel's top, inside the sewn part, to its bottom.
    const auto line = editor.run(AddLine{other, EdgePoint{otherRect.top(), 0.5}, EdgePoint{otherRect.bottom(), 0.5}});
    REQUIRE(line.has_value());
    EXPECT((std::abs(editor.shapes()[seam].lengthB - 10.0) < 1e-6 && editor.shapes()[seam].sewn()), "a line's end on it keeps it whole too");
}

TEST_CASE("a line is drawn between two points of the outline and the panel cut along it")
{
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, EdgePoint{start.rect.bottom(), 0.5}, EdgePoint{start.rect.top(), 0.5}});
    REQUIRE(line.has_value());
    EXPECT((editor.shapes()[start.panel].vertices.size() == 6), "a corner is made at each end, on the edge it ends on");
    EXPECT((layers<LineBetween>(editor.document(), start.panel) == 1), "and one layer for the line");
    REQUIRE(editor.run(CutPanel{start.panel, line->line.line(), Cut::Side::Left}));
    const Bounds box = *bounds(editor.shapes()[start.panel]);
    EXPECT((std::abs(box.max.x - box.min.x - 10.0) < 1e-9), "half of it is left");
    EXPECT((editor.undo() && editor.undo() && !editor.canUndo() && editor.shapes()[start.panel].vertices.size() == 4), "the line and its two corners are one undo step");

    Half half;
    Editor mirrored(half.doc);
    const auto across = mirrored.run(AddLine{half.panel, EdgePoint{half.rect.bottom(), 0.5}, EdgePoint{half.fold.image(half.rect.bottom()), 0.5}});
    EXPECT((!across && across.error().find("mirror") != std::string::npos && !mirrored.canUndo()), "a line may not cross the mirror");
}

// #308
TEST_CASE("a cut along a line that ends on sewn edges keeps the seams on what is left of them")
{
    for (const Cut::Side keep : {Cut::Side::Left, Cut::Side::Right}) {
        Box start;
        const PanelId other = start.doc.add(Panel{.name = "other", .at = {40, 0}});
        const OpRef<Rect> otherRect = start.doc.add(other, Rect{.width = 20_cm, .height = 10_cm});
        const SeamId right = start.doc.add(Seam::between({start.panel, start.rect.right()}, {other, otherRect.left()}));
        const SeamId left = start.doc.add(Seam::between({other, otherRect.right()}, {start.panel, start.rect.left()}));
        Editor editor(start.doc);
        // Across the box from side to side, 4 cm up: each end splits a sewn side, and the seam is made to sew both pieces.
        const auto line = editor.run(AddLine{start.panel, EdgePoint{start.rect.left(), 0.6}, EdgePoint{start.rect.right(), 0.4}});
        REQUIRE(line.has_value());
        const Seam beforeCut = editor.document().get(right);
        REQUIRE(editor.run(CutPanel{start.panel, line->line.line(), keep}));
        const double kept = keep == Cut::Side::Left ? 6.0 : 4.0;
        for (const SeamId seam : {right, left}) {
            const SeamResult& result = editor.shapes()[seam];
            const double box = seam == right ? result.lengthA : result.lengthB;
            EXPECT((result.sewn()), "the seam is not broken by the piece the cut took away");
            EXPECT_NEAR(box, kept, "it sews what is left of the box's side");
        }
        EXPECT((editor.undo() && editor.document().get(right) == beforeCut), "one undo takes the cut and the change of the seams back");
    }
}

TEST_CASE("a line may end on corners, on the end of another line, or on a place inside the panel that is an offset")
{
    Box start;
    Editor editor(start.doc);
    const auto diagonal = editor.run(AddLine{start.panel, start.rect.bottomLeft(), start.rect.topRight()});
    REQUIRE(diagonal.has_value());
    EXPECT((editor.shapes()[start.panel].vertices.size() == 4 && editor.shapes()[start.panel].lines.size() == 1), "between two corners nothing is added but the line");

    const auto inside = editor.run(AddLine{start.panel, start.rect.bottomRight(), Vec2{12.34, 5.0}});
    REQUIRE(inside.has_value());
    const Pattern& shape = editor.shapes()[start.panel];
    EXPECT((layers<LineBetween>(editor.document(), start.panel) == 2 && layers<AddPoint>(editor.document(), start.panel) == 0), "still one layer for the line");
    EXPECT_NEAR((shape.position(inside->line.end()).x), (12.3), "the end is where it was clicked, to a tenth of a centimetre");
    const LineBetween& made = editor.document().get(inside->line);
    EXPECT((asNumber(made.toOffset.x) && asNumber(made.toOffset.y) && shape.contains(made.to)), "an offset from a corner or the end of a line");

    const auto onward = editor.run(AddLine{start.panel, inside->line.end(), start.rect.topLeft()});
    EXPECT((onward.has_value() && editor.document().get(onward->line).from == inside->line.end()), "a line starts from the end of the one before");
    EXPECT((!editor.run(AddLine{start.panel, start.rect.topLeft(), start.rect.topLeft()})), "a line needs two different ends");
}

TEST_CASE("two ends on one edge each get a corner, and the line between them is on both")
{
    Box start;
    Editor editor(start.doc);
    const auto along = editor.run(AddLine{start.panel, EdgePoint{start.rect.bottom(), 0.25}, EdgePoint{start.rect.bottom(), 0.75}});
    REQUIRE(along.has_value());
    const Pattern& shape = editor.shapes()[start.panel];
    REQUIRE((shape.vertices.size() == 6));
    const InternalLine& line = shape.line(along->line.line());
    const double lowest = std::min(line.start.x, line.end.x), highest = std::max(line.start.x, line.end.x);
    EXPECT_NEAR((highest - lowest), (10.0), "the ends are where they were clicked, half the edge apart");
}

TEST_CASE("an end of a line is moved as a corner is, by its offset; a mirrored panel takes none inside")
{
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, Vec2{4.0, 4.0}, start.rect.topRight()});
    REQUIRE(line.has_value());
    const Vec2 was = editor.shapes()[start.panel].position(line->line.start());
    REQUIRE(editor.run(MoveCorners{.corners = {{start.panel, line->line.start()}}, .by = {3, 2}}));
    EXPECT((layers<AdjustPoint>(editor.document(), start.panel) == 0), "no layer is added: the line's own offset changes");
    EXPECT_NEAR((editor.shapes()[start.panel].position(line->line.start()).x - was.x), (3.0), "the end moved across");
    EXPECT_NEAR((editor.shapes()[start.panel].position(line->line.start()).y - was.y), (2.0), "and up");
    EXPECT((editor.undo() && editor.shapes()[start.panel].position(line->line.start()) == was), "one undo puts it back");

    Half half;
    Editor mirrored(half.doc);
    const auto refused = mirrored.run(AddLine{half.panel, Vec2{3.0, 3.0}, half.rect.topRight()});
    EXPECT((!refused && !refused.error().empty() && !mirrored.canUndo()), "a mirrored panel says why it takes no end inside it");
}

TEST_CASE("a line is bent through a point, straightened, and refused when a formula gives its bulge or another operation drew it")
{
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, Vec2{4.0, 5.0}, Vec2{16.0, 5.0}});
    REQUIRE(line.has_value());
    // Left to right, the right is down: through a point 2 cm below the middle makes it bulge 2 cm.
    REQUIRE(editor.run(BendLine{start.panel, line->line.line(), Vec2{10.0, 3.0}}));
    EXPECT_NEAR((editor.shapes()[start.panel].line(line->line.line()).bulge), (2.0), "the line bulges to the point it was pulled through");
    EXPECT_NEAR((asNumber(editor.document().get(line->line).bulge).value_or(0.0)), (2.0), "in its own layer");
    REQUIRE(editor.run(BendLine{start.panel, line->line.line(), Vec2{10.0, 5.0}}));
    EXPECT_NEAR((editor.shapes()[start.panel].line(line->line.line()).bulge), (0.0), "pulled back to the straight line it is straight");
    EXPECT((editor.undo() && editor.undo() && editor.shapes()[start.panel].line(line->line.line()).bulge == 0.0), "each is an undo step");

    // Pulled out of the panel (10 cm tall, the line 5 cm up): refused, and nothing is made.
    const auto out = editor.run(BendLine{start.panel, line->line.line(), Vec2{10.0, -8.0}});
    EXPECT((!out && out.error().find("leaves the panel") != std::string::npos), "a bend that takes the line out of the panel is refused, with why");

    const OpRef<Line> angled = start.doc.add(start.panel, Line{.from = start.rect.bottomLeft(), .angle = 30_deg});
    Editor other(start.doc);
    const auto refused = other.run(BendLine{start.panel, angled.line(), Vec2{3.0, 1.0}});
    EXPECT((!refused && !refused.error().empty()), "a line another operation drew cannot be bent, and it says so");

    Box formula;
    const Param amount = formula.doc.add(Parameter{.name = "amount", .value = 2_cm});
    const OpRef<LineBetween> driven = formula.doc.add(formula.panel, LineBetween{.from = formula.rect.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = formula.rect.bottomLeft(), .toOffset = {16_cm, 5_cm}, .bulge = amount});
    Editor locked(formula.doc);
    const auto no = locked.run(BendLine{formula.panel, driven.line(), Vec2{10.0, 3.0}});
    EXPECT((!no && no.error().find("formula") != std::string::npos && !locked.canUndo()), "a bulge from a formula is not dragged");
    EXPECT((locked.run(BendLine{formula.panel, driven.line(), std::nullopt}).has_value() == false), "nor given a gentle default bend");
}

TEST_CASE("a panel is split along a line into itself and a new part; a mirror completes a half")
{
    Box start;
    const OpRef<LineBetween> line = lineOnEdges(start.doc, start.panel, EdgePoint{start.rect.bottom(), 0.5}, EdgePoint{start.rect.top(), 0.5});
    Editor editor(start.doc);
    const auto split = editor.run(SplitPanel{start.panel, line.line()});
    REQUIRE(split.has_value());
    EXPECT((editor.document().get(split->part).name == "box part1" && editor.shapes().ok()), "the part is named after its panel");
    EXPECT((editor.undo() && editor.document().panels().size() == 1 && !editor.canUndo()), "the cut and the part are one undo step");

    const auto mirror = editor.run(AddMirror{start.panel, start.rect.left()});
    REQUIRE(mirror.has_value());
    const Bounds box = *bounds(editor.shapes()[start.panel]);
    EXPECT((std::abs(box.max.x - box.min.x - 40.0) < 1e-9), "twice as wide");
}

TEST_CASE("a free curve that is switched off counts as absent: its handles are not dragged, and the edge can be made a curve again")
{
    Box start;
    Editor editor(start.doc);
    const auto first = editor.run(CurveEdge{start.panel, start.rect.top()});
    REQUIRE(first);
    REQUIRE(editor.run(SwitchLayer{first->curve, false}));
    const Offset before = editor.document().get(first->curve).startHandle;
    EXPECT((!editor.run(MoveCurveHandle{start.panel, start.rect.top(), false, {0, 5}})), "there is no handle to drag");
    EXPECT((asNumber(editor.document().get(first->curve).startHandle.y) == asNumber(before.y)), "the switched-off layer stays as it was");
    const auto second = editor.run(CurveEdge{start.panel, start.rect.top()});
    REQUIRE(second);
    EXPECT((editor.run(MoveCurveHandle{start.panel, start.rect.top(), false, {0, 5}}) &&
            asNumber(editor.document().get(second->curve).startHandle.y) == 5.0),
           "the new curve is the one that is shaped");
}

TEST_CASE("pleats are added along a straight edge, about one every 4 cm, each half as deep as its room; a curved edge is refused")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 33_cm, .height = 45_cm});
    const PanelId yoke = doc.add(Panel{.name = "yoke"});
    const OpRef<Rect> band = doc.add(yoke, Rect{.width = 20_cm, .height = 10_cm});
    doc.add(yoke, Curve{.edge = band.bottom(), .bulge = 2_cm});
    Editor editor(doc);
    const auto added = editor.run(AddPleats{panel, rect.top()});
    REQUIRE(added.has_value());
    const Pleats& pleats = editor.document().get(added->pleats);
    EXPECT((asNumber(pleats.count) == 8.0 && asNumber(pleats.depth) == 2.0 && pleats.kind == Pleats::Kind::TowardsEnd), "33 cm get 8 knife pleats 2 cm deep");
    EXPECT_NEAR((editor.shapes()[panel].length(rect.top())), (33.0 + 8 * 4.0), "the top is as long as the cloth they take");

    const auto curved = editor.run(AddPleats{yoke, band.bottom()});
    EXPECT((!curved && curved.error().find("straight") != std::string::npos && layers<Pleats>(editor.document(), yoke) == 0), "a curved edge is refused, with why");
    const auto across = editor.run(AddPleats{yoke, band.top()});
    EXPECT((!across && across.error().find("parallel") != std::string::npos && layers<Pleats>(editor.document(), yoke) == 0), "an edge whose side across is curved is refused, with why");

    Half half;
    Editor symmetric(half.doc);
    const auto mirrored = symmetric.run(AddPleats{half.panel, half.fold.image(half.rect.top())});
    REQUIRE(mirrored.has_value());
    EXPECT((symmetric.document().get(mirrored->pleats).edge == half.rect.top() && symmetric.shapes()[half.panel].pleats.size() == 2 * 3), "on a symmetric panel they go on the drawn side, and the mirror has them too");
}
