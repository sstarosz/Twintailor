#include <cmath>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/session/Editor.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// A rectangle 20 by 10 cm, made twice as wide and then 5 cm longer at one corner.
struct Layered {
    Document doc;
    PanelId panel;
    OpRef<Rect> rect;
    OpRef<Scale> wide;
    OpRef<AdjustPoint> up;
    Layered() {
        panel = doc.add(Panel{.name = "box"});
        rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
        wide = doc.add(panel, Scale{.x = 2.0, .y = 1.0});
        up = doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 0_cm, .dy = 5_cm});
    }
};

double width(const Editor& editor,
             PanelId panel) {
    const Bounds box = *bounds(editor.shapes()[panel]);
    return box.max.x - box.min.x;
}

}  // namespace

TEST_CASE("a layer is added as the list offers it, and says what is still to be chosen for it") {
    Layered start;
    const PanelId empty = start.doc.add(Panel{.name = "empty"});
    Editor editor(start.doc);
    const auto shape = editor.run(AddLayer{empty, Offer::Rectangle});
    REQUIRE(shape.has_value());
    EXPECT((!shape->toChoose && editor.shapes().ok()), "a shape needs nothing more");
    const auto curve = editor.run(AddLayer{start.panel, Offer::Curve});
    REQUIRE(curve.has_value());
    EXPECT((curve->toChoose.has_value() && editor.document().operations(start.panel).back() == curve->operation),
           "a curve still needs its edge");
    REQUIRE(editor.run(SetReference{curve->operation, *curve->toChoose, Reference(start.rect.bottom())}));
    EXPECT((editor.shapes().ok()), "chosen, there is no problem");
    EXPECT((editor.undo() && editor.undo() && editor.document().operations(start.panel).size() == 3), "one undo step each");
}

// #340
TEST_CASE("a layer is named for what it is for in one undo step; spaces are dropped, and nothing typed gives back its kind") {
    Layered start;
    Editor editor(start.doc);
    REQUIRE(editor.run(RenameLayer{start.up, "  shoulder point "}));
    EXPECT((editor.document().name(start.up) == "shoulder point"), "named, without the spaces around it");
    EXPECT((editor.undo() && editor.document().name(start.up).empty()), "one undo takes the name away");
    REQUIRE(editor.run(RenameLayer{start.up, "shoulder point"}));
    REQUIRE(editor.run(RenameLayer{start.up, "   "}));
    EXPECT((editor.document().name(start.up).empty()), "nothing typed: called by its kind again");
    const auto tooLong = editor.run(RenameLayer{start.up, std::string(61, 'a')});
    EXPECT((!tooLong && tooLong.error().find("at most 60") != std::string::npos),
           "a name too long is refused, and says how long it may be");
}

TEST_CASE("a layer is switched off and on, and removed; a problem that leaves is shown, not refused") {
    Layered start;
    Editor editor(start.doc);
    REQUIRE(editor.run(SwitchLayer{start.wide, false}));
    EXPECT((width(editor, start.panel) == 20.0 && !editor.document().enabled(start.wide)), "off, it is skipped");
    REQUIRE(editor.run(SwitchLayer{start.wide, true}));
    REQUIRE(editor.run(RemoveLayer{start.rect}));
    EXPECT((!editor.shapes().errors.empty()), "without its shape the panel has a problem");
    EXPECT((editor.undo() && editor.shapes().errors.empty() && width(editor, start.panel) == 40.0), "undo brings it back");
    const auto gone = editor.run(RemoveLayer{OpId{999}});
    EXPECT((!gone && !gone.error().empty()), "a layer that is not there is said");
}

TEST_CASE("a layer is moved among its panel's layers; the starting shape stays first") {
    Layered start;
    Editor editor(start.doc);
    REQUIRE(editor.run(MoveLayer{start.up, 1}));
    EXPECT((editor.document().operations(start.panel)[1] == OpId(start.up) &&
            editor.document().operations(start.panel)[2] == OpId(start.wide)),
           "moved up");
    REQUIRE(editor.undo());
    const std::uint64_t version = editor.version();
    const auto first = editor.run(MoveLayer{start.up, 0});
    EXPECT((!first && first.error().find("starting shape") != std::string::npos), "nothing goes before the shape");
    EXPECT((!editor.run(MoveLayer{start.rect, 1}) && !editor.run(MoveLayer{start.up, 7}) && !editor.run(MoveLayer{start.up, 2})),
           "nor does the shape move, nor past the end, nor to where it is");
    EXPECT((editor.version() == version), "and nothing changed");
}

TEST_CASE("the choices of a cut, a mirror and an instance are set by commands") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "half"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const OpRef<LineBetween> line = lineOnEdges(doc, panel, EdgePoint{rect.bottom(), 0.25}, EdgePoint{rect.top(), 0.75});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = line.line()});
    const PanelId half = doc.add(Panel{.name = "mirrored", .at = {60, 0}});
    const OpRef<Rect> halfRect = doc.add(half, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<Mirror> mirror = doc.add(half, Mirror{.across = halfRect.left()});
    const PanelId twin = doc.add(Panel{.name = "twin", .at = {120, 0}});
    const OpRef<Instance> follows = doc.add(twin, Instance{.source = panel});
    Editor editor(doc);

    // The line runs from a quarter of the bottom to three quarters of the top: one side holds the left edge.
    const auto holdsLeft = [&] { return editor.shapes()[panel].contains(rect.left()); };
    const bool before = holdsLeft();
    REQUIRE(editor.run(SetCutSide{cut, Cut::Side::Right}));
    EXPECT((holdsLeft() != before), "the other side is kept");
    REQUIRE(editor.run(SetInstance{follows, true, true}));
    EXPECT((editor.document().get(follows).mirrored && editor.document().get(follows).exact), "mirrored, and an exact copy");
    REQUIRE(editor.run(SetMirrorLast{mirror, false}));
    EXPECT((!editor.document().get(mirror).appliedLast), "applied in its place");
}

TEST_CASE("a choice that would break the pattern is refused, and says where") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "half"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const OpRef<LineBetween> line = lineOnEdges(doc, panel, EdgePoint{rect.bottom(), 0.25}, EdgePoint{rect.top(), 0.75});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = line.line()});
    // The mirror needs the left edge, on the side that the cut keeps.
    const bool leftKept = evaluate(doc)[panel].contains(rect.left());
    if (!leftKept) {
        doc.set(cut, &Cut::keep, Cut::Side::Right);
    }
    doc.add(panel, Mirror{.across = rect.left()});
    Editor editor(doc);
    REQUIRE(editor.shapes().ok());
    const Cut::Side other = editor.document().get(cut).keep == Cut::Side::Left ? Cut::Side::Right : Cut::Side::Left;
    const auto refused = editor.run(SetCutSide{cut, other});
    EXPECT((!refused && refused.error().find("Mirror") != std::string::npos && !editor.canUndo()),
           "cutting the mirror's edge away is refused, naming the mirror");
}

TEST_CASE("baking a panel replaces its formulas by numbers and says how many; with none it is said, with no undo step") {
    Document doc;
    const Param wide = doc.add(Parameter{.name = "wide", .value = 20.0, .unit = Unit::Length});
    const PanelId panel = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = wide, .height = wide / 2});
    Editor editor(doc);
    const auto baked = editor.run(BakePanel{panel});
    REQUIRE(baked.has_value());
    EXPECT((baked->replaced == 2 && asNumber(editor.document().get(rect).height) == 10.0), "both are numbers");
    const std::uint64_t version = editor.version();
    const auto again = editor.run(BakePanel{panel});
    EXPECT((!again && again.error().find("Nothing to change") == 0 && editor.version() == version), "nothing left to bake");
}

// #134
TEST_CASE(
    "how a point's place is measured is set by a command, and the point stays where it is; a place that is a formula is refused, saying what to do") {
    Document doc;
    const Param neckWidth = doc.add(Parameter{.name = "neck_width", .value = 16.6});
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 21_cm, .height = 44.8_cm});
    // Lopsided, so that a share of the curve is not the same share of its length.
    doc.add(panel, Bezier{.edge = rect.right(), .startHandle = {8, 2}, .endHandle = {1, -3}});
    const OpRef<AddPoint> onTop = doc.add(panel, AddPoint{.at = {rect.top(), 0.25}});
    const OpRef<AddPoint> onCurve = doc.add(panel, AddPoint{.at = {rect.right(), 0.3}});
    const OpRef<AddPoint> byFormula =
        doc.add(panel, AddPoint{.at = {rect.bottom(), Expr(neckWidth) / 2}, .measured = AddPoint::Measured::FromStart});
    Editor editor(doc);
    using Measured = AddPoint::Measured;
    for (const OpRef<AddPoint>& point : {onTop, onCurve}) {
        const Vec2 was = editor.shapes()[panel].position(point.corner());
        for (const Measured measured : {Measured::FromEnd, Measured::FromStart, Measured::Share, Measured::FromEnd, Measured::Share}) {
            REQUIRE(editor.run(SetPointMeasure{point, measured}));
            EXPECT((editor.document().get(point).measured == measured), "the measure is the one chosen");
            EXPECT((length(editor.shapes()[panel].position(point.corner()) - was) < 1e-4), "and the point is where it was");
        }
    }
    REQUIRE(editor.run(SetPointMeasure{onTop, Measured::FromStart}));
    EXPECT_NEAR((*asNumber(editor.document().get(onTop).at.along)), (21.0 * 0.25), "a quarter along 21 cm is 5.25 cm from the start");

    const auto refused = editor.run(SetPointMeasure{byFormula, Measured::Share});
    EXPECT((!refused && refused.error().find("Type a number for it first") != std::string::npos),
           "a place that is a formula is refused, with what to do");
    EXPECT((editor.document().get(byFormula).measured == Measured::FromStart), "and stays as it was");
}

TEST_CASE("which way pleats turn is set by a command; box pleats wider than their room are refused, saying what to do") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats = doc.add(panel, Pleats{.edge = rect.top(), .count = Expr(4.0), .depth = 2_cm});
    Editor editor(doc);
    const auto foldAtStart = [&] { return editor.shapes()[panel].pleats.front().foldAtStart; };
    const bool before = foldAtStart();
    REQUIRE(editor.run(SetPleatKind{pleats, Pleats::Kind::TowardsStart}));
    EXPECT((foldAtStart() != before), "turned the other way");
    REQUIRE(editor.run(SetPleatKind{pleats, Pleats::Kind::Box}));
    EXPECT((editor.shapes()[panel].pleats.size() == 8), "a box pleat is two knife pleats");

    REQUIRE(editor.run(SetField{OperationField{pleats, FieldId{1}}, Expr(1_cm)}));
    REQUIRE(editor.run(SetPleatKind{pleats, Pleats::Kind::TowardsEnd}));
    REQUIRE(editor.run(SetField{OperationField{pleats, FieldId{1}}, Expr(4_cm)}));
    const auto refused = editor.run(SetPleatKind{pleats, Pleats::Kind::Box});
    EXPECT((!refused && refused.error().find("make them 0.5 to 2.5 cm deep") != std::string::npos &&
            editor.document().get(pleats).kind == Pleats::Kind::TowardsEnd),
           "boxes 8 cm wide in 6 cm of room are refused, saying which depths fit");
}

TEST_CASE("the first edge chosen for a Set length from the list gives it that edge's own length") {
    Layered start;
    Editor editor(start.doc);
    const auto added = editor.run(AddLayer{start.panel, Offer::SetLength});
    REQUIRE((added.has_value() && added->toChoose.has_value()));
    const double before = width(editor, start.panel);  // 40: the rectangle made twice as wide
    REQUIRE(editor.run(SetReference{added->operation, *added->toChoose, Reference(start.rect.bottom())}));
    const auto length = [&] { return asNumber(std::get<SetLength>(editor.document().get(added->operation)).length); };
    EXPECT((editor.shapes().ok() && length() == 40.0 && width(editor, start.panel) == before),
           "choosing the edge leaves the outline as it was");
    REQUIRE(editor.run(SetReference{added->operation, *added->toChoose, Reference(start.rect.top())}));
    EXPECT((length() == 40.0), "another edge chosen later keeps the length the layer has");
}

// #337
TEST_CASE("the first edge chosen for a free curve from the list gives it handles where they can be seen, as the Curve tool does") {
    Layered start;
    Editor editor(start.doc);
    const auto added = editor.run(AddLayer{start.panel, Offer::FreeCurve});
    REQUIRE((added.has_value() && added->toChoose.has_value()));
    REQUIRE(editor.run(SetReference{added->operation, *added->toChoose, Reference(start.rect.bottom())}));
    const auto curve = [&] { return std::get<Bezier>(editor.document().get(added->operation)); };
    const auto x = [](const Offset& handle) { return asNumber(handle.x).value_or(0.0); };
    const auto y = [](const Offset& handle) { return asNumber(handle.y).value_or(0.0); };
    const double third = width(editor, start.panel) / 3.0;
    EXPECT(
        (std::abs(x(curve().startHandle) - third) < 0.05 && y(curve().startHandle) == 0.0 && std::abs(x(curve().endHandle) + third) < 0.05),
        "its handles start a third of the way along the edge, away from its corners");
    EXPECT((editor.shapes().ok() && std::abs(width(editor, start.panel) - 3.0 * third) < 1e-9), "and the edge stays straight");
    REQUIRE(editor.run(SetReference{added->operation, *added->toChoose, Reference(start.rect.left())}));
    EXPECT((std::abs(x(curve().startHandle) - third) < 0.05), "another edge chosen later keeps the handles the curve has");
}
