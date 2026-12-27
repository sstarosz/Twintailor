#include <cmath>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Text.h"

using namespace twintailor;

TEST_CASE("panels have a place and clicks snap to the outline") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel", .at = {5.0, 7.0}});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    EXPECT_NEAR((doc.get(panel).at.x), (5.0), "a panel can be created at a place");
    doc.place(panel, {100.0, -20.0});
    EXPECT_NEAR((doc.get(panel).at.y), (-20.0), "and moved");
    const Result result = evaluate(doc);
    EXPECT_NEAR((result[panel].position(rect.bottomLeft()).x), (0.0), "placing does not change the panel's own shape");

    const std::optional<OutlinePoint> hit = nearestOnOutline(result[panel], Vec2{10.0, 22.0});
    EXPECT((hit.has_value() && hit->edge == rect.top()), "a point above the top edge snaps to the top edge");
    EXPECT_NEAR((hit->along), (0.75), "three quarters along it, counting from its start at the right");
    EXPECT_NEAR((hit->position.y), (20.0), "on the edge");
    EXPECT((!nearestOnOutline(Pattern{}, Vec2{}).has_value()), "nothing to snap to on an empty outline");
}

TEST_CASE("how far along an edge a point is, from its start, straight or curved") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "p"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    doc.add(panel, Curve{.edge = rect.right(), .bulge = 5_cm});
    const Result result = evaluate(doc);
    const Pattern& shape = result[panel];
    const Edge& top = shape.edge(rect.top());  // from the right to the left
    EXPECT_NEAR(fractionAlong(shape, top, {30.0, 23.0}), 0.25, "a quarter from its start, though the point is beside it");
    EXPECT_NEAR(fractionAlong(shape, top, {70.0, 20.0}), 0.0, "past its start is its start");
    EXPECT_NEAR(fractionAlong(shape, top, {-70.0, 20.0}), 1.0, "past its end is its end");
    const Edge& right = shape.edge(rect.right());  // bows out to the right, from the bottom up
    EXPECT_NEAR(fractionAlong(shape, right, {45.0, 10.0}), 0.5, "the middle of a curve is half way along it");
    EXPECT((fractionAlong(shape, right, {41.0, 2.0}) < 0.2 && fractionAlong(shape, right, {41.0, 18.0}) > 0.8),
           "near an end, near that end's number");
}

TEST_CASE("outlines can be drawn and hit-tested") {
    Document doc;
    const PanelId square = doc.add(Panel{.name = "square"});
    doc.add(square, Rect{.width = 10_cm, .height = 20_cm});
    const PanelId ring = doc.add(Panel{.name = "ring"});
    const OpRef<RingSector> sector = doc.add(ring, RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 60_cm});
    const PanelId empty = doc.add(Panel{.name = "empty"});

    const Result result = evaluate(doc);
    EXPECT((outlinePoints(result[square]).size() == 4), "a rectangle is its four corners");
    EXPECT((outlinePoints(result[ring]).size() > 40), "arcs become many short pieces");
    EXPECT_NEAR((bounds(result[square])->max.y), (20.0), "bounds of the rectangle");
    const double outer = 70.0 / pi + 60.0;
    EXPECT_NEAR((bounds(result[ring])->min.x), (-outer), "bounds follow the arc");
    EXPECT((std::abs(bounds(result[ring])->min.y + outer) < 0.01), "to the bottom of the arc, within tolerance");
    EXPECT((!bounds(result[empty]).has_value()), "an empty panel has no bounds");

    EXPECT((encloses(result[square], Vec2{5.0, 5.0})), "inside the rectangle");
    EXPECT((!encloses(result[square], Vec2{15.0, 5.0})), "outside the rectangle");
    EXPECT((encloses(result[ring], Vec2{0.0, -50.0})), "inside the ring's cloth");
    EXPECT((!encloses(result[ring], Vec2{0.0, -5.0})), "the hole in the middle is outside");
    EXPECT_NEAR((midpoint(result[ring], result[ring].edge(sector.inner())).y), (-70.0 / pi), "midpoint lies on the arc");
}

TEST_CASE("an arc can become a free curve that follows it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "slice"});
    const OpRef<Circle> circle = doc.add(panel, Circle{.radius = 10_cm, .sweep = 90_deg});
    const Pattern shape = evaluate(doc)[panel];
    const Edge& arc = shape.edge(circle.arc());
    const std::optional<CubicCurve> follow = cubicFromArc(shape, arc);
    EXPECT((follow.has_value()), "an arc has a matching free curve");
    if (!follow) {
        return;
    }
    const Vec2 start = shape.vertices[arc.start].position;
    const Vec2 end = shape.vertices[arc.end].position;
    doc.add(panel, Bezier{.edge = circle.arc(),
                          .startHandle = {follow->control1.x - start.x, follow->control1.y - start.y},
                          .endHandle = {follow->control2.x - end.x, follow->control2.y - end.y}});
    const Result r = evaluate(doc);
    EXPECT((r.ok()), "no errors");
    EXPECT((std::abs(r[panel].length(circle.arc()) - 10.0 * pi / 2.0) < 0.01), "same length as the arc it replaced");
}

// So large that a straight piece of it strays from the arc by less than numbers can tell.
TEST_CASE("an arc of an enormous radius is still drawn as a curve") {
    for (const double radius : {1e12, 1e18, 1e300}) {
        INFO(radius << " cm");
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "disc"});
        doc.add(panel, Circle{.radius = radius});
        const Result result = evaluate(doc);
        for (const Edge& edge : result[panel].edges) {
            if (edge.arc) {
                EXPECT((edgePoints(result[panel], edge).size() == 513), "as many pieces as any large arc");
            }
        }
    }
}

TEST_CASE("small things the window needs") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
    doc.add(panel, Curve{.edge = rect.top(), .bulge = 5_cm});
    doc.setConstruction(panel, true);
    EXPECT((doc.get(panel).construction), "a panel can be made a base");

    const Result result = evaluate(doc);
    const std::vector<Vec2> straight = edgePoints(result[panel], result[panel].edge(rect.left()));
    const std::vector<Vec2> curved = edgePoints(result[panel], result[panel].edge(rect.top()));
    EXPECT((straight.size() == 2), "a straight edge is its two ends");
    EXPECT((curved.size() > 10), "a curved edge is many points");
    EXPECT_NEAR((curved.front().x), (10.0), "from its start");
    EXPECT_NEAR((curved.back().x), (0.0), "to its end");

    EXPECT((canBeTypedInFormulas("waist") && canBeTypedInFormulas("skirt_length2")), "ordinary names");
    EXPECT((!canBeTypedInFormulas("") && !canBeTypedInFormulas("2waist") && !canBeTypedInFormulas("hip size")),
           "not empty, digit-first or spaced");
    EXPECT((!canBeTypedInFormulas("pi") && !canBeTypedInFormulas("min") && !canBeTypedInFormulas("cm")), "not a word formulas use");
}

TEST_CASE("a pleat a split goes through says its stitches in both pieces: the one has its fold, the other the line it is laid on") {
    // 12 cm at the band, two pleats 3 cm deep stitched 8 cm down, split down the inner fold of the first from the right.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 12_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .stitchedDown = 8_cm});
    const OpRef<AddPoint> top = doc.add(panel, AddPoint{.at = {rect.top(), Expr(0.25)}});
    const OpRef<Line> down = doc.add(panel, Line{.from = top.corner(), .angle = 270_deg});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = down.line(), .keep = Cut::Side::Right});
    const PanelId piece = doc.add(Panel{.name = "piece"});
    doc.add(piece, Offcut{.of = cut});
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const auto split = [&](PanelId of, std::size_t has) -> const Pleat* {
        for (const Pleat& pleat : result[of].pleats) {
            if (const PleatLines lines = linesOf(pleat); lines.inPanel[has] && !lines.inPanel[2 - has]) {
                return &pleat;
            }
        }
        return nullptr;
    };
    const Pleat* const withFold = split(piece, 0);
    const Pleat* const withLine = split(panel, 2);
    REQUIRE((withFold && withLine));
    const std::vector<PleatStitches> one = stitchesOf(*withFold);
    const std::vector<PleatStitches> other = stitchesOf(*withLine);
    REQUIRE((one.size() == 1 && other.size() == 1));
    EXPECT((one[0].fold == other[0].fold && one[0].laidOn == other[0].laidOn), "both pieces say the same stretch");
    EXPECT((std::abs(length(one[0].fold[1] - one[0].fold[0]) - 8.0) < 1e-9), "8 cm down, as a whole pleat's");
}

TEST_CASE(
    "a pleat's stitches run down its visible fold from the pleated edge as far as it is stitched down, each stretch with one as long of the line it is laid on") {
    // 24 cm wide and 20 cm high, two pleats 3 cm deep fitted to 30 cm 8 cm down.
    const auto stitched = [](double hipDown, double down) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "skirt"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
        doc.add(panel, Pleats{.edge = rect.top(),
                              .count = 2,
                              .depth = 3_cm,
                              .hipDown = Expr(hipDown),
                              .hipWidth = Expr(hipDown > 0.0 ? 30.0 : 0.0),
                              .stitchedDown = Expr(down)});
        const Result result = evaluate(doc);
        REQUIRE(result.ok());
        return std::pair{stitchesOf(result[panel].pleats[0]), linesOf(result[panel].pleats[0])};
    };
    const auto downTo = [](const std::vector<PleatStitches>& stitches) { return stitches.front().fold[0].y - stitches.back().fold[1].y; };
    const auto asLong = [](const std::vector<PleatStitches>& stitches) {
        return std::ranges::all_of(stitches, [](const PleatStitches& s) {
            return std::abs(length(s.fold[1] - s.fold[0]) - length(s.laidOn[1] - s.laidOn[0])) < 1e-9;
        });
    };
    EXPECT(stitched(8, 0).first.empty(), "not stitched: none");
    const auto [half, lines] = stitched(8, 4);
    REQUIRE(half.size() == 1);
    EXPECT(
        (half[0].fold[0] == lines.fold[0] && half[0].laidOn[0] == lines.laidOn[0] && std::abs(downTo(half) - 4.0) < 1e-9 && asLong(half)),
        "4 cm of 8: one stretch from the pleated edge, 4 cm down");
    const auto toTheHip = stitched(8, 8).first;
    EXPECT((toTheHip.size() == 1 && toTheHip[0].fold[1] == lines.fold[1] && toTheHip[0].laidOn[1] == lines.laidOn[1]),
           "8 cm: to the hip line");
    const auto past = stitched(8, 14).first;
    EXPECT((past.size() == 2 && past[1].fold[0] == lines.fold[1] && std::abs(downTo(past) - 14.0) < 1e-9 && asLong(past)),
           "14 cm: to the hip line and 6 cm on under it");
    const auto all = stitched(8, 100).first;
    EXPECT((all.size() == 2 && all[1].fold[1] == lines.fold[2] && all[1].laidOn[1] == lines.laidOn[2]),
           "further than the panel reaches: all the way");
    const auto noHip = stitched(0, 5).first;
    EXPECT((noHip.size() == 1 && std::abs(downTo(noHip) - 5.0) < 1e-9 && asLong(noHip)), "with no hip line: one stretch straight down");
}

TEST_CASE(
    "the hip line of pleats crosses the panel from side to side, as wide as the panel is there folded; pleats without one have none") {
    // 36 cm at the waist with 12 pleats 3 cm deep, so 108 cm of cloth; 18 cm down, 50 cm wide folded.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 45_cm});
    const OpRef<Pleats> pleats =
        doc.add(panel, Pleats{.edge = rect.top(), .count = 12, .depth = 3_cm, .hipDown = 18_cm, .hipWidth = 50_cm});
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const std::vector<HipLine> lines = hipLinesOf(result[panel]);
    REQUIRE(lines.size() == 1);
    const HipLine& hips = lines[0];
    EXPECT((std::abs(hips.from.y - 27.0) < 1e-6 && std::abs(hips.to.y - 27.0) < 1e-6), "18 cm down from the top");
    EXPECT_NEAR((std::abs(hips.to.x - hips.from.x)), (108.0), "from one side of the cloth to the other");
    EXPECT_NEAR((hips.folded), (50.0), "50 cm wide there with the pleats folded");

    doc.set(pleats, &Pleats::hipDown, Expr(0_cm));
    EXPECT(hipLinesOf(evaluate(doc)[panel]).empty(), "pleats without a hip line have none");
}
