// Unit tests of DrawingCommands.cpp: what drawing, shaping, cutting and
// mirroring do to the work, run as a script or a test would run them.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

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

TEST_CASE("a corner is added on the drawn side of a symmetric panel; it says when it splits a seam")
{
    Half half;
    const PanelId other = half.doc.add(Panel{.name = "other", .at = {40, 0}});
    const OpRef<Rect> otherRect = half.doc.add(other, Rect{.width = 10_cm, .height = 20_cm});
    half.doc.add(Seam{.a = {half.panel, half.rect.right()}, .b = {other, otherRect.left()}});
    Editor editor(half.doc);

    const auto plain = editor.run(AddCorner{other, {otherRect.top(), 0.5}});
    EXPECT((plain && !plain->splitsSeam), "an edge that is not sewn");
    const auto sewn = editor.run(AddCorner{half.panel, {half.fold.image(half.rect.right()), 0.25}});
    REQUIRE(sewn.has_value());
    EXPECT((sewn->splitsSeam), "the sewn edge");
    const AddPoint& point = std::get<AddPoint>(editor.document().get(sewn->corner.op));
    EXPECT((point.at.edge == half.rect.right() && asNumber(point.at.along) == 0.75), "on the original edge, which runs the other way");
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

namespace {

// How far a place is from the outline of the panel.
double offOutline(const Pattern& shape, Vec2 at) {
    const std::optional<OutlinePoint> near = nearestOnOutline(shape, at);
    return near ? length(near->position - at) : 1e300;
}

} // namespace

TEST_CASE("the end of a line is carried on to an edge: it gets a corner there, made before the line")
{
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, Vec2{4.0, 5.0}, Vec2{10.0, 5.0}});
    REQUIRE(line.has_value());
    const auto done = editor.run(ExtendLine{start.panel, line->line.line(), true, start.rect.right()});
    REQUIRE(done.has_value());
    const Pattern& shape = editor.shapes()[start.panel];
    const LineBetween& made = editor.document().get(line->line);
    EXPECT_NEAR((shape.position(made.to).x), (20.0), "the end is where the line, carried on, meets the edge");
    EXPECT_NEAR((shape.position(made.to).y), (5.0), "in line with where it was heading");
    EXPECT((shape.vertices.size() == 5 && offOutline(shape, shape.position(made.to)) < 1e-9), "on a corner of its own on the outline");
    EXPECT((asNumber(made.toOffset.x) == 0.0 && asNumber(made.toOffset.y) == 0.0), "with no offset from it");
    EXPECT_NEAR((shape.line(line->line.line()).start.x), (4.0), "the other end stays");
    const std::vector<OpId> layersNow = editor.document().operations(start.panel);
    EXPECT((std::holds_alternative<AddPoint>(editor.document().get(layersNow[layersNow.size() - 2])) && OpId(line->line) == layersNow.back()), "the corner's layer is just before the line's");
    EXPECT((editor.undo() && editor.shapes()[start.panel].vertices.size() == 4 && editor.shapes()[start.panel].line(line->line.line()).end.x == 10.0), "one undo puts it back");
    REQUIRE(editor.run(ExtendLine{start.panel, line->line.line(), true, start.rect.right()}));

    // The line can now cut the panel: both its ends are on the outline.
    const auto cut = editor.run(ExtendLine{start.panel, line->line.line(), false, start.rect.left()});
    REQUIRE(cut.has_value());
    EXPECT_NEAR((editor.shapes()[start.panel].line(line->line.line()).start.x), (0.0), "the start goes on to the other edge, too");
    EXPECT((editor.run(CutPanel{start.panel, line->line.line(), Cut::Side::Left}).has_value()), "so that the panel can be cut along it");
}

TEST_CASE("with no target an end goes on to the first edge or line it meets, and one with nothing ahead says so")
{
    Box start;
    const OpRef<LineBetween> line = start.doc.add(start.panel, LineBetween{.from = start.rect.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = start.rect.bottomLeft(), .toOffset = {10_cm, 5_cm}});
    const OpRef<LineBetween> wall = start.doc.add(start.panel, LineBetween{.from = start.rect.bottomLeft(), .fromOffset = {14_cm, 2_cm}, .to = start.rect.bottomLeft(), .toOffset = {14_cm, 8_cm}});
    Editor editor(start.doc);
    const auto nearer = editor.run(ExtendLine{start.panel, line.line(), true, std::nullopt});
    EXPECT(nearer.has_value(), (nearer ? std::string() : nearer.error()));
    EXPECT_NEAR(editor.shapes()[start.panel].line(line.line()).end.x, 14.0, "the line in the way is met before the edge beyond it");
    EXPECT((layers<AddPoint>(editor.document(), start.panel) == 0), "and no corner is made for it");
    const auto behind = editor.run(ExtendLine{start.panel, line.line(), false, std::nullopt});
    EXPECT_NEAR(editor.shapes()[start.panel].line(line.line()).start.x, 0.0, "the other end goes on to the left edge");
    EXPECT((behind.has_value() && layers<AddPoint>(editor.document(), start.panel) == 1), "which gets a corner");
    const auto sideways = editor.run(ExtendLine{start.panel, wall.line(), true, std::nullopt});
    EXPECT((sideways.has_value() == false || sideways->splitsSeam == false), "an end straight up goes on to the top edge");
    EXPECT_NEAR(editor.shapes()[start.panel].line(wall.line()).end.y, 10.0, "at the top");
    Box none;
    const OpRef<LineBetween> corner = none.doc.add(none.panel, LineBetween{.from = none.rect.bottomLeft(), .fromOffset = {}, .to = none.rect.topRight(), .toOffset = {}});
    Editor stuck(none.doc);
    const auto nothing = stuck.run(ExtendLine{none.panel, corner.line(), true, std::nullopt});
    EXPECT((!nothing && nothing.error().find("ahead") != std::string::npos), "a line that ends in a corner has nothing ahead, and says so");
}

TEST_CASE("a line carried on to a corner uses the corner; and what the later layers do to the panel does not change where it goes")
{
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, Vec2{4.0, 2.0}, Vec2{8.0, 4.0}});
    REQUIRE(line.has_value());
    const auto reached = editor.run(ExtendLine{start.panel, line->line.line(), true, start.rect.top()});
    EXPECT(reached.has_value(), (reached ? std::string() : reached.error()));
    EXPECT((layers<AddPoint>(editor.document(), start.panel) == 0 && editor.document().get(line->line).to == start.rect.topRight()), "no new corner where it meets one already");

    Box scaled;
    const OpRef<LineBetween> drawn = scaled.doc.add(scaled.panel, LineBetween{.from = scaled.rect.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = scaled.rect.bottomLeft(), .toOffset = {10_cm, 5_cm}});
    scaled.doc.add(scaled.panel, Scale{.x = 2.0, .y = 1.0});
    Editor after(scaled.doc);
    const auto scaledOn = after.run(ExtendLine{scaled.panel, drawn.line(), true, scaled.rect.right()});
    EXPECT(scaledOn.has_value(), (scaledOn ? std::string() : scaledOn.error()));
    const Pattern& shape = after.shapes()[scaled.panel];
    EXPECT((offOutline(shape, shape.line(drawn.line()).end) < 1e-9 && shape.line(drawn.line()).end.x > shape.line(drawn.line()).start.x + 20.0), "after a Scale the end is still on the edge it was carried on to");
}

TEST_CASE("a line is cut back to another line, or carried on to it, as an offset from the nearest corner")
{
    Box start;
    Editor editor(start.doc);
    const auto across = editor.run(AddLine{start.panel, Vec2{2.0, 5.0}, Vec2{18.0, 5.0}});
    const auto upright = editor.run(AddLine{start.panel, EdgePoint{start.rect.bottom(), 0.5}, EdgePoint{start.rect.top(), 0.5}});
    REQUIRE((across.has_value() && upright.has_value()));
    const auto cutBack = editor.run(ExtendLine{start.panel, across->line.line(), true, upright->line.line()});
    EXPECT(cutBack.has_value(), (cutBack ? std::string() : cutBack.error()));
    const InternalLine& cut = editor.shapes()[start.panel].line(across->line.line());
    EXPECT_NEAR(cut.end.x, 10.0, "a line that crosses another is cut back to it");
    EXPECT_NEAR(cut.end.y, 5.0, "on the other line");
    EXPECT((layers<AddPoint>(editor.document(), start.panel) == 2), "no corner is made on a line: the end is an offset from a corner");
    const std::vector<OpId> order = editor.document().operations(start.panel);
    EXPECT((std::ranges::find(order, OpId(across->line)) > std::ranges::find(order, OpId(upright->line))), "the line made first goes after the one it is cut back to");

    const auto short1 = editor.run(AddLine{start.panel, Vec2{2.0, 8.0}, Vec2{6.0, 8.0}});
    REQUIRE(short1.has_value());
    REQUIRE(editor.run(ExtendLine{start.panel, short1->line.line(), true, upright->line.line()}));
    EXPECT_NEAR(editor.shapes()[start.panel].line(short1->line.line()).end.x, 10.0, "a short line is carried on to it");

    const auto same = editor.run(ExtendLine{start.panel, across->line.line(), true, across->line.line()});
    EXPECT((!same && !same.error().empty()), "not to itself");

    Box chain;
    Editor chained(chain.doc);
    const auto first = chained.run(AddLine{chain.panel, Vec2{2.0, 5.0}, Vec2{10.0, 5.0}});
    REQUIRE(first.has_value());
    REQUIRE(chained.run(AddLine{chain.panel, first->line.end(), Vec2{14.0, 8.0}}).has_value());
    const auto crossing = chained.run(AddLine{chain.panel, Vec2{6.0, 2.0}, Vec2{6.0, 8.0}});
    REQUIRE(crossing.has_value());
    const auto refused = chained.run(ExtendLine{chain.panel, first->line.line(), true, crossing->line.line()});
    EXPECT((!refused && refused.error().find("starts from this line") != std::string::npos && !chained.canRedo()), "a line another layer starts from cannot be moved after it: it says so");
}

TEST_CASE("a curved line goes on along its own circle")
{
    Box start;
    const OpRef<LineBetween> line = start.doc.add(start.panel, LineBetween{.from = start.rect.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = start.rect.bottomLeft(), .toOffset = {10_cm, 5_cm}, .bulge = 0.2_cm});
    Editor curved(start.doc);
    const auto went = curved.run(ExtendLine{start.panel, line.line(), true, start.rect.right()});
    EXPECT(went.has_value(), (went ? std::string() : went.error()));
    const Pattern& shape = curved.shapes()[start.panel];
    const InternalLine& after = shape.line(line.line());
    EXPECT_NEAR(after.end.x, 20.0, "it meets the edge");
    EXPECT((after.bulge > 0.2 && offOutline(shape, after.end) < 1e-9), "bulging more, over a longer way, to a place on the outline");
    const std::vector<Vec2> drawn = linePoints(after);
    EXPECT((std::ranges::all_of(drawn, [](Vec2 p) { return p.x > -1e-9 && p.x < 20.0 + 1e-9 && p.y > -1e-9 && p.y < 10.0 + 1e-9; })), "and stays in the panel");
    EXPECT((curved.run(ExtendLine{start.panel, line.line(), true, start.rect.top()}).has_value() == false), "a curve that does not reach the top edge says so");
}

TEST_CASE("a line that does not meet the edge, one another layer drew, and one with a formula are refused with why")
{
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, Vec2{4.0, 5.0}, Vec2{10.0, 5.0}});
    REQUIRE(line.has_value());
    const auto parallel = editor.run(ExtendLine{start.panel, line->line.line(), true, start.rect.top()});
    EXPECT((!parallel && parallel.error().find("never meets") != std::string::npos ), "a line running along the edge never meets it");
    const auto backwards = editor.run(ExtendLine{start.panel, line->line.line(), true, start.rect.left()});
    EXPECT((!backwards && backwards.error().find("never meets") != std::string::npos), "and the end does not go back through the other end to meet an edge behind it");

    const OpRef<Line> angled = start.doc.add(start.panel, Line{.from = start.rect.bottomLeft(), .angle = 30_deg});
    Editor other(start.doc);
    const auto refused = other.run(ExtendLine{start.panel, angled.line(), true, start.rect.right()});
    EXPECT((!refused && !refused.error().empty()), "a line another operation drew keeps its ends, and it says so");

    Box later;
    Editor tail(later.doc);
    const auto first = tail.run(AddLine{later.panel, Vec2{4.0, 5.0}, Vec2{10.0, 5.0}});
    REQUIRE(first.has_value());
    REQUIRE(tail.run(AddCorner{later.panel, {later.rect.right(), 0.5}}));
    const auto used = tail.run(ExtendLine{later.panel, first->line.line(), true, later.rect.right()});
    EXPECT((!used && used.error().find("works on that edge") != std::string::npos), "an edge a later layer works on would change meaning: it says to move the line's layer below it first");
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
