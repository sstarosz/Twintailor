#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/File.h"
#include "twintailor/core/Text.h"

using namespace twintailor;

// #344
TEST_CASE(
    "a share parameter of 30 % places a point at 0.3 of its edge; a length parameter there is a problem that says which kind it takes") {
    Document doc;
    const Param along = doc.add(Parameter{.name = "along", .value = 0.3, .unit = Unit::Fraction});
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm, .unit = Unit::Length});
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const OpRef<AddPoint> point = doc.add(panel, AddPoint{.at = {.edge = rect.bottom(), .along = along}});
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR((shapes[panel].position(point.corner()).x), (6.0), "0.3 of the 20 cm bottom is 6 cm from its start");

    doc.set(point, &AddPoint::at, EdgePoint{.edge = rect.bottom(), .along = waist});
    const Result wrong = evaluate(doc);
    REQUIRE(wrong.errors.size() == 1);
    EXPECT((wrong.errors.front().message.contains("takes a share, and waist is a length")),
           "it says the field takes a share and the parameter is a length");
    doc.set(point, &AddPoint::at, EdgePoint{.edge = rect.bottom(), .along = Expr(10.0) / waist});
    EXPECT((evaluate(doc).ok()), "a formula of a length makes what it makes: it is no problem");
}

TEST_CASE("parameter may be defined before the one it uses") {
    Document doc;
    const Param hip = doc.add(Parameter{.name = "hip", .value = 0});
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    doc.set(hip, waist + 20_cm);

    const Result result = evaluate(doc);
    EXPECT((result.ok()), "no errors");
    EXPECT_NEAR((result[hip]), (90.0), "hip follows waist");
}

TEST_CASE("circular parameters are errors") {
    Document doc;
    Param a = doc.add(Parameter{.name = "a", .value = 1});
    const Param b = doc.add(Parameter{.name = "b", .value = a + 1});
    const Param fine = doc.add(Parameter{.name = "fine", .value = 5});
    doc.set(a, b + 1);

    Result result = evaluate(doc);
    EXPECT((result.failed(a)), "a is reported");
    EXPECT((result.failed(b)), "b is reported");
    EXPECT((!result.failed(fine)), "an unrelated parameter is not");
    EXPECT_NEAR((result[fine]), (5.0), "an unrelated parameter still has a value");
    EXPECT_THROWS([&] { (void)result[a]; }, std::out_of_range, "a has no value");
}

// #154: each made of the next, which only a program writing files would do.
TEST_CASE("a very long chain of parameters is worked out, and one that goes round is reported") {
    constexpr uint32_t length = 100'000;
    Document doc;
    // A new document gives its ids in turn from 1, so each can name the next before it is there.
    for (uint32_t i = 1; i < length; ++i) {
        doc.add(Parameter{.name = "p" + std::to_string(i), .value = Expr(Param{i + 1}) + 1});
    }
    const Param last = doc.add(Parameter{.name = "last", .value = 1});
    const Param first{1};
    REQUIRE((last.value == length && doc.contains(first)));
    {
        const Result result = evaluate(doc);
        REQUIRE(result.errors.empty());
        REQUIRE(result.values.size() == length);
        EXPECT((result.values.front().parameter == first && result.values.back().parameter == last), "in the document's order");
        EXPECT((result[first] == length && result[last] == 1.0), "each is one more than the next");
    }
    doc.set(last, Expr(first));
    const Result round = evaluate(doc);
    EXPECT((round.errors.size() == length && round.values.empty()), "every one of them is reported");
    EXPECT(
        (round.errors.front().where == decltype(Error::where)(last) && round.errors.front().message == "circular reference through 'p1'"),
        "the one that closes the circle first");
}

// #154
TEST_CASE("a very long chain of instances is built, and one that goes round is reported") {
    constexpr std::size_t length = 3'000;
    Document doc;
    std::vector<PanelId> panels;
    for (std::size_t i = 0; i < length; ++i) {
        panels.push_back(doc.add(Panel{.name = "panel " + std::to_string(i)}));
    }
    for (std::size_t i = 0; i + 1 < length; ++i) {
        doc.add(panels[i], Instance{.source = panels[i + 1]});
    }
    const OpRef<Rect> rect = doc.add(panels.back(), Rect{.width = 30_cm, .height = 10_cm});
    {
        const Result result = evaluate(doc);
        REQUIRE(result.errors.empty());
        EXPECT((result[panels.front()].length(rect.bottom()) == 30.0), "the first has the shape of the last");
    }
    doc.remove(rect);
    doc.add(panels.back(), Instance{.source = panels.front()});
    const Result round = evaluate(doc);
    REQUIRE(round.errors.size() == 1);
    EXPECT((round.errors.front().message.contains("instance of itself")), "said once, where the circle closes");
}

TEST_CASE("division by zero is an error") {
    Document doc;
    const Param zero = doc.add(Parameter{.name = "zero", .value = 0});
    const Param bad = doc.add(Parameter{.name = "bad", .value = 1 / Expr(zero)});

    const Result result = evaluate(doc);
    EXPECT((result.failed(bad)), "reported on the dividing parameter");
    EXPECT((!result.failed(zero)), "not on the divisor");
}

TEST_CASE("a formula comes to the same in evaluation and when worked out from its result") {
    Document doc;
    const Param six = doc.add(Parameter{.name = "six", .value = 6});
    const Param two = doc.add(Parameter{.name = "two", .value = 2});
    const auto formula = [&](const char* name, Expr value) { return doc.add(Parameter{.name = name, .value = std::move(value)}); };
    const std::vector<std::pair<Param, double>> expected = {
        {formula("sum", Expr(six) + two), 8.0},           {formula("difference", Expr(six) - two), 4.0},
        {formula("product", Expr(six) * two), 12.0},      {formula("quotient", Expr(six) / two), 3.0},
        {formula("negative", -Expr(six)), -6.0},          {formula("size", abs(Expr(two) - six)), 4.0},
        {formula("least", min(Expr(six), two)), 2.0},     {formula("most", max(Expr(six), two)), 6.0},
        {formula("held", clamp(Expr(six), 0, two)), 2.0},
    };
    const Param byZero = formula("byZero", Expr(six) / (Expr(two) - two));
    const Param gone = doc.add(Parameter{.name = "gone", .value = 1});
    const Param orphan = formula("orphan", Expr(six) + gone);
    doc.remove(gone);

    const Result result = evaluate(doc);
    for (const auto& [parameter, value] : expected) {
        EXPECT_NEAR((result[parameter]), (value), "evaluated");
        EXPECT_NEAR((valueOf(doc.get(parameter).value, result).value()), (value), "worked out from the result");
    }
    EXPECT((!valueOf(doc.get(byZero).value, result)), "dividing by zero gives no value");
    EXPECT((!valueOf(doc.get(orphan).value, result)), "nor does a removed parameter");

    const auto saidOf = [&](Param parameter) {
        for (const Error& error : result.errors) {
            if (const Param* where = std::get_if<Param>(&error.where); where && *where == parameter) {
                return error.message;
            }
        }
        return std::string();
    };
    EXPECT((saidOf(byZero) == "division by zero"), "and evaluation says why");
    EXPECT((saidOf(orphan) == "refers to a parameter that no longer exists"), "for each of them");
}

TEST_CASE("an operation that cannot be done says why, once, and leaves the outline as it was") {
    Document doc;
    const PanelId other = doc.add(Panel{.name = "other"});
    const OpRef<Rect> elsewhere = doc.add(other, Rect{.width = 1_cm, .height = 1_cm});
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    doc.add(panel, Curve{.edge = rect.top(), .bulge = 2_cm});
    const PanelId round = doc.add(Panel{.name = "round"});
    const OpRef<Circle> circle = doc.add(round, Circle{.radius = 10_cm});

    // Adds the operation to a panel, checks what is said about it, and takes it off again.
    const auto refused = [&](PanelId on, auto operation, const std::string& why) {
        const Pattern before = evaluate(doc)[on];
        const OpId added = doc.add(on, std::move(operation));
        const Result result = evaluate(doc);
        std::vector<std::string> said;
        for (const Error& error : result.errors) {
            if (const OpId* where = std::get_if<OpId>(&error.where); where && *where == added) {
                said.push_back(error.message);
            }
        }
        INFO(why);
        CHECK(said == std::vector<std::string>{why});
        CHECK(result[on] == before);
        doc.remove(added);
    };
    const std::string gone = " does not exist; an earlier operation may have removed it";

    refused(panel, Curve{.edge = elsewhere.top(), .bulge = 1_cm}, "the edge to curve" + gone);
    refused(panel, Bezier{.edge = elsewhere.top()}, "the edge to curve" + gone);
    refused(panel, Line{.from = elsewhere.topLeft(), .angle = 45_deg}, "the corner the line starts from" + gone);
    refused(panel, LineBetween{.from = elsewhere.topLeft(), .to = rect.topRight()}, "the corner the line starts from" + gone);
    refused(panel, LineBetween{.from = rect.topLeft(), .to = elsewhere.topRight()}, "the corner the line ends at" + gone);
    refused(panel, AdjustPoint{.corner = elsewhere.topLeft()}, "the corner to adjust" + gone);
    refused(panel, SetLength{.edge = elsewhere.top(), .length = 5_cm}, "the edge to give a length" + gone);
    refused(panel, AddPoint{.at = {elsewhere.top(), 0.5}}, "the edge to add a point to" + gone);
    refused(panel, Cut{.along = LineRef{}}, "the line to cut along does not exist in this panel");
    refused(panel, Mirror{.across = rect.top()}, "the edge to mirror across must be straight");
    refused(round, AdjustPoint{.corner = circle.start(), .dx = 1_cm},
            "the corner belongs to a whole turn of a circle, which has no ends to move; change its radius instead");
    refused(round, Scale{.x = 2.0}, "a whole circle can only be scaled evenly: give x and y the same scale, or change its radius instead");

    const PanelId follower = doc.add(Panel{.name = "follower"});
    refused(follower, Instance{.source = follower}, "the panel is an instance of itself, directly or through other panels");
    refused(follower, Instance{.source = PanelId{9999}}, "the source panel no longer exists");
}

TEST_CASE("rectangle with bad size is an error on that operation") {
    Document doc;
    const PanelId good = doc.add(Panel{.name = "good"});
    const PanelId bad = doc.add(Panel{.name = "bad"});
    const OpRef<Rect> goodRect = doc.add(good, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<Rect> badRect = doc.add(bad, Rect{.width = 0_cm, .height = 10_cm});

    const Result result = evaluate(doc);
    EXPECT((result.failed(badRect)), "the bad rectangle is reported");
    EXPECT((!result.failed(goodRect)), "the good one is not");
    EXPECT((result[bad].edges.empty()), "the bad panel has no outline");
    EXPECT_NEAR((result[good].length(goodRect.top())), (10.0), "the good panel is still computed");
}

TEST_CASE("second rectangle in a panel is an error") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> first = doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<Rect> second = doc.add(panel, Rect{.width = 99_cm, .height = 99_cm});

    const Result result = evaluate(doc);
    EXPECT((result.failed(second)), "the second rectangle is reported");
    EXPECT_NEAR((result[panel].length(first.top())), (10.0), "the panel keeps the last good result");
}

TEST_CASE("operation using a removed parameter is an error") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = waist, .height = 4_cm});

    doc.remove(waist);

    const Result result = evaluate(doc);
    EXPECT((result.failed(rect)), "the rectangle is reported");
}

TEST_CASE("ring sector with bad sweep is an error") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<RingSector> tooWide = doc.add(panel, RingSector{.innerLength = 70_cm, .sweep = 400_deg, .depth = 60_cm});
    EXPECT((evaluate(doc).failed(tooWide)), "more than 360 degrees");

    doc.set(tooWide, &RingSector::sweep, 0_deg);
    EXPECT((evaluate(doc).failed(tooWide)), "zero degrees");

    doc.set(tooWide, &RingSector::sweep, 90_deg);
    EXPECT((evaluate(doc).ok()), "a quarter circle is fine");
}

TEST_CASE("curve bends an edge and keeps its name") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 10_cm, .height = 20_cm});
    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = rect.bottom(), .bulge = 5_cm});

    const Result result = evaluate(doc);
    EXPECT((result.ok()), "no errors");
    // A bulge of half the edge length is a semicircle.
    EXPECT_NEAR((result[panel].length(rect.bottom())), (pi * 5.0), "semicircle length");
    EXPECT_NEAR((result[panel].edge(rect.bottom()).arc->radius), (5.0), "semicircle radius");
    EXPECT_NEAR((result[panel].edge(rect.bottom()).arc->center.y), (0.0), "centre on the old edge");
    EXPECT((result[panel].edge(rect.bottom()).arc->sweep > 0.0), "positive bulge goes outward");
    EXPECT_NEAR((result[panel].length(rect.top())), (10.0), "other edges untouched");

    doc.set(curve, &Curve::bulge, 0_cm);
    EXPECT((!evaluate(doc)[panel].edge(rect.bottom()).arc.has_value()), "zero bulge is straight again");
}

TEST_CASE("curve on a missing edge is an error") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const PanelId b = doc.add(Panel{.name = "b"});
    const OpRef<Rect> inA = doc.add(a, Rect{.width = 10_cm, .height = 10_cm});
    doc.add(b, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<Curve> wrongPanel = doc.add(b, Curve{.edge = inA.top(), .bulge = 1_cm});

    EXPECT((evaluate(doc).failed(wrongPanel)), "an edge from another panel is not found");
}

TEST_CASE("bezier follows its corners and replaces an arc") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 30_cm});
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = width, .height = 20_cm});
    doc.add(panel, Curve{.edge = rect.top(), .bulge = 3_cm});
    doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {0_cm, 5_cm}, .endHandle = {0_cm, 5_cm}});
    doc.add(panel, AdjustPoint{.corner = rect.topLeft(), .dx = 0_cm, .dy = 4_cm});

    const Result result = evaluate(doc);
    const Edge& top = result[panel].edge(rect.top());
    EXPECT((result.ok()), "no errors, including adjusting a corner of the free curve");
    EXPECT((top.cubic.has_value() && !top.arc.has_value()), "the free curve replaced the arc");
    EXPECT_NEAR((top.cubic->control1.x), (30.0), "start handle above the top-right corner");
    EXPECT_NEAR((top.cubic->control1.y), (25.0), "by its offset");
    EXPECT_NEAR((top.cubic->control2.y), (29.0), "the end handle moved up with its adjusted corner");

    doc.set(width, 40_cm);
    EXPECT_NEAR((evaluate(doc)[panel].edge(rect.top()).cubic->control1.x), (40.0), "handles follow when the panel changes");
}

TEST_CASE("operation after a cut that removed its edge is an error") {
    Document doc;
    const Param angle = doc.add(Parameter{.name = "angle", .value = 20_deg});
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});
    const OpRef<Line> line = doc.add(panel, Line{.from = rect.bottomLeft(), .angle = angle});
    doc.add(panel, Cut{.along = line.line(), .keep = Cut::Side::Left});
    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = rect.right(), .bulge = 1_cm});

    EXPECT((evaluate(doc).ok()), "at 20 degrees the right edge survives");
    doc.set(angle, 60_deg);
    const Result result = evaluate(doc);
    EXPECT((result.failed(curve)), "at 60 degrees the cut removes it, and the curve says so");
    EXPECT((result[panel].edges.size() == 3), "the panel keeps the cut result");
}

TEST_CASE("split is a cut plus its offcut") {
    Document doc;
    const Param position = doc.add(Parameter{.name = "position", .value = 0.25, .unit = Unit::Fraction});
    const PanelId kept = doc.add(Panel{.name = "kept"});
    const OpRef<Rect> rect = doc.add(kept, Rect{.width = 40_cm, .height = 20_cm});
    // A level line, `position` of the way down the left edge. It runs left to
    // right, so its right-hand side is the part below it.
    const auto drawn = lineOnEdges(doc, kept, EdgePoint{rect.left(), position}, EdgePoint{rect.right(), 1 - Expr(position)});
    const OpRef<Cut> cut = doc.add(kept, Cut{.along = drawn.line.line(), .keep = Cut::Side::Right});
    const EdgeRef keptLeft = drawn.first.after(rect.left());
    const EdgeRef keptRight = rect.right();
    const EdgeRef removedRight = drawn.second.after(rect.right());
    doc.add(kept, Curve{.edge = keptLeft, .bulge = 1_cm});  // after the cut
    const PanelId removed = doc.add(Panel{.name = "removed"});
    const OpRef<Offcut> offcut = doc.add(removed, Offcut{.of = cut});

    Result result = evaluate(doc);
    EXPECT((result.ok()), "no errors");
    EXPECT_NEAR((result[removed].length(rect.left())), (5.0), "the offcut is the quarter above the line");
    EXPECT_NEAR((result[kept].length(keptRight) + result[removed].length(removedRight)), (20.0), "right edge: the pieces add up");
    EXPECT_NEAR((result[removed].length(cut.edge())), (result[kept].length(cut.edge())), "both pieces have the cut edge, equally long");
    EXPECT((result[removed].contains(rect.top()) && !result[kept].contains(rect.top())), "the top edge went to the offcut");
    EXPECT((result[kept].contains(rect.bottom()) && !result[removed].contains(rect.bottom())), "the bottom edge stayed");
    EXPECT((result[kept].edge(keptLeft).arc.has_value()), "the kept piece was curved after its cut");
    EXPECT((!result[removed].edge(rect.left()).arc.has_value()), "which does not reach the offcut");

    doc.set(position, 0.5);
    result = evaluate(doc);
    EXPECT_NEAR((result[removed].length(rect.left())), (10.0), "moving the line changes the offcut");
    EXPECT_NEAR((result[kept].length(keptRight)), (10.0), "and the kept piece, together");

    doc.set(cut, &Cut::keep, Cut::Side::Left);
    result = evaluate(doc);
    EXPECT((result[kept].contains(rect.top()) && result[removed].contains(rect.bottom())), "flipping the cut swaps the pieces");

    doc.remove(OpId(cut));
    result = evaluate(doc);
    EXPECT((result.failed(offcut)), "without its cut the offcut is an error");
    EXPECT((result[removed].edges.empty()), "and has no outline");
}

TEST_CASE("a piece whose cut is switched off is empty until the cut is switched on") {
    Document doc;
    const PanelId kept = doc.add(Panel{.name = "kept"});
    const OpRef<Rect> rect = doc.add(kept, Rect{.width = 40_cm, .height = 20_cm});
    const OpRef<LineBetween> line = lineOnEdges(doc, kept, EdgePoint{rect.left(), 0.25}, EdgePoint{rect.right(), 0.75});
    const OpRef<Cut> cut = doc.add(kept, Cut{.along = line.line(), .keep = Cut::Side::Right});
    const PanelId piece = doc.add(Panel{.name = "piece"});
    const OpRef<Offcut> offcut = doc.add(piece, Offcut{.of = cut});
    const SeamId seam = doc.add(Seam::between({kept, cut.edge()}, {piece, cut.edge()}));
    const Result before = evaluate(doc);
    REQUIRE((before.ok() && before[seam].sewn()));

    doc.setEnabled(cut, false);
    const Result off = evaluate(doc);
    CHECK(off[piece].edges.empty());
    CHECK(!off[seam].sewn());
    REQUIRE(off.errors.size() == 1);
    CHECK(off.failed(offcut));
    CHECK(off.errors.front().message == "the cut this piece comes from is switched off; switch it on to have the piece back");

    doc.setEnabled(cut, true);
    const Result on = evaluate(doc);
    CHECK((on.ok() && on[piece] == before[piece] && on[seam].sewn()));
}

TEST_CASE("offcuts of each other are an error, not a hang") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const PanelId b = doc.add(Panel{.name = "b"});
    const OpRef<Rect> rect = doc.add(a, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<LineBetween> lineA = lineOnEdges(doc, a, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.right(), 0.5});
    const OpRef<Cut> cutA = doc.add(a, Cut{.along = lineA.line()});
    const OpRef<Offcut> offcutB = doc.add(b, Offcut{.of = cutA});
    const OpRef<LineBetween> lineB = lineOnEdges(doc, b, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.top(), 0.5});
    const OpRef<Cut> cutB = doc.add(b, Cut{.along = lineB.line()});
    // Now make a's first operation an offcut of b's cut: each needs the other first.
    doc.remove(OpId(rect));
    const OpRef<Offcut> offcutA = doc.add(a, Offcut{.of = cutB});
    doc.move(OpId(offcutA), 0);

    const Result result = evaluate(doc);
    EXPECT((result.failed(offcutA) || result.failed(offcutB)), "reported");
}

TEST_CASE("mirror applied last keeps later edits symmetric") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> half = doc.add(panel, Rect{.width = 10_cm, .height = 20_cm});
    const OpRef<Mirror> mirror = doc.add(panel, Mirror{.across = half.left()});
    // Added after the mirror in the list, but the mirror waits for them.
    doc.add(panel, AdjustPoint{.corner = half.bottomRight(), .dx = -3_cm, .dy = 0_cm});
    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = half.top(), .bulge = 2_cm});

    Result result = evaluate(doc);
    const Pattern* shape = &result[panel];
    EXPECT((result.ok()), "no errors");
    EXPECT_NEAR((shape->position(half.bottomRight()).x), (7.0), "the drawn corner moved");
    EXPECT_NEAR((shape->position(mirror.image(half.bottomRight())).x), (-7.0), "and so did its mirror image");
    EXPECT((shape->edge(half.top()).arc.has_value() && shape->edge(mirror.image(half.top())).arc.has_value()),
           "the later curve is on both halves");
    EXPECT((!outlineBefore(doc, curve).contains(mirror.image(half.top()))), "to the curve, the mirror has not happened yet");

    // The old behaviour is still available: the mirror runs in its place.
    doc.set(mirror, &Mirror::appliedLast, false);
    result = evaluate(doc);
    shape = &result[panel];
    EXPECT_NEAR((shape->position(half.bottomRight()).x), (7.0), "in place: the drawn corner moved");
    EXPECT_NEAR((shape->position(mirror.image(half.bottomRight())).x), (-10.0), "in place: its image did not");
    EXPECT((!shape->edge(mirror.image(half.top())).arc.has_value()), "in place: the curve is on one half only");
}

TEST_CASE("operations can be switched off and stepped through") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> half = doc.add(panel, Rect{.width = 10_cm, .height = 20_cm});
    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = half.top(), .bulge = 2_cm});
    const OpRef<Mirror> mirror = doc.add(panel, Mirror{.across = half.left()});
    const OpRef<AdjustPoint> adjust = doc.add(panel, AdjustPoint{.corner = half.bottomRight(), .dx = -3_cm, .dy = 0_cm});

    EXPECT((doc.enabled(curve)), "operations start switched on");
    doc.setEnabled(curve, false);
    const Result result = evaluate(doc);
    EXPECT((result.ok() && !result[panel].edge(half.top()).arc.has_value()), "switched off: the curve is skipped");
    EXPECT_NEAR((result[panel].position(half.bottomRight()).x), (7.0), "the others still run");
    doc.setEnabled(curve, true);
    EXPECT((evaluate(doc)[panel].edge(half.top()).arc.has_value()), "switched back on");

    // Stepping back: the panel as it was after each operation, mirror included.
    const Result afterRect = evaluateUpTo(doc, half);
    EXPECT((!afterRect[panel].edge(half.top()).arc.has_value()), "after step 1: not yet curved");
    EXPECT((afterRect[panel].contains(mirror.image(half.top()))), "but already shown mirrored, since the mirror is applied last");
    EXPECT_NEAR((afterRect[panel].position(half.bottomRight()).x), (10.0), "after step 1: corner not yet moved");
    const Result afterCurve = evaluateUpTo(doc, curve);
    EXPECT((afterCurve[panel].edge(half.top()).arc.has_value()), "after step 2: curved");
    EXPECT_NEAR((afterCurve[panel].position(half.bottomRight()).x), (10.0), "after step 2: corner still not moved");
    EXPECT_NEAR((evaluateUpTo(doc, adjust)[panel].position(half.bottomRight()).x), (7.0), "after the last step: everything");
    EXPECT((doc.enabled(adjust)), "stepping back changes nothing in the document");

    const PanelCopy copy = doc.copy(panel, Panel{.name = "copy"});
    doc.setEnabled(copy[curve], false);
    EXPECT((doc.enabled(curve) && !doc.enabled(copy[curve])), "each operation has its own switch");
}

TEST_CASE("instance follows its source") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 10_cm});
    const PanelId instancePanel = doc.add(Panel{.name = "instance"});  // listed before its source
    const PanelId source = doc.add(Panel{.name = "source", .construction = true});
    const OpRef<Rect> rect = doc.add(source, Rect{.width = width, .height = 20_cm});
    doc.add(source, Curve{.edge = rect.top(), .bulge = 2_cm});
    doc.add(instancePanel, Instance{.source = source, .mirrored = true});

    const Result result = evaluate(doc);
    EXPECT((result.ok()), "no errors");
    EXPECT((doc.get(source).construction), "source is a construction panel");
    EXPECT((result[instancePanel].flipped && !result[source].flipped), "only the instance is flipped");
    EXPECT_NEAR((result[instancePanel].position(rect.bottomRight()).x), (-10.0), "flipped corner");
    EXPECT_NEAR((result[instancePanel].length(rect.top())), (result[source].length(rect.top())), "curved edge has the same length");
    EXPECT_NEAR((result[instancePanel].edge(rect.top()).arc->sweep), (result[source].edge(rect.top()).arc->sweep),
                "and bulges the same way");

    doc.set(width, 16_cm);
    EXPECT_NEAR((evaluate(doc)[instancePanel].length(rect.bottom())), (16.0), "follows the source");
}

TEST_CASE("instance loops and missing sources are errors") {
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const PanelId b = doc.add(Panel{.name = "b"});
    const PanelId gone = doc.add(Panel{.name = "gone"});
    const OpRef<Instance> aOfB = doc.add(a, Instance{.source = b});
    const OpRef<Instance> bOfA = doc.add(b, Instance{.source = a});
    const PanelId c = doc.add(Panel{.name = "c"});
    const OpRef<Instance> cOfGone = doc.add(c, Instance{.source = gone});
    doc.remove(gone);

    const Result result = evaluate(doc);
    EXPECT((result.failed(aOfB) || result.failed(bOfA)), "the loop is reported");
    EXPECT((result.failed(cOfGone)), "the missing source is reported");
}

TEST_CASE("adjust point moves one corner") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 40_cm});
    doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = -30_cm, .dy = 0_cm});

    const Result result = evaluate(doc);
    EXPECT((result.ok()), "no errors");
    EXPECT_NEAR((result[panel].length(rect.top())), (0.0), "top edge collapses");
    EXPECT_NEAR((result[panel].length(rect.right())), (50.0), "right edge becomes the 30-40-50 diagonal");
}

TEST_CASE("add point splits an edge, and the new corner can be moved") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 40});
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = width, .height = 60_cm});
    const OpRef<AddPoint> shoulder = doc.add(panel, AddPoint{.at = {rect.top(), 0.25}});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& front = result[panel];
    EXPECT((front.vertices.size() == 5U && front.edges.size() == 5U), "one more corner and one more edge");
    // The top edge runs from the top-right corner to the top-left one.
    EXPECT_NEAR((front.position(shoulder.corner()).x), (30.0), "a quarter of the way along the top, from its start at the right");
    EXPECT_NEAR((front.position(shoulder.corner()).y), (60.0), "on the top edge");
    EXPECT_NEAR((front.length(rect.top())), (10.0), "the part before the point keeps the top's name");
    EXPECT_NEAR((front.length(shoulder.after(rect.top()))), (30.0), "the part after it is the top's after-part");

    // The new corner is a corner like any other: it can be moved, and it
    // keeps its place along the edge when the panel changes.
    doc.add(panel, AdjustPoint{.corner = shoulder.corner(), .dx = 0_cm, .dy = -5_cm});
    doc.set(width, Expr(48));
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(shoulder.corner()).x), (36.0), "wider, it is still a quarter of the way along");
    EXPECT_NEAR((result[panel].position(shoulder.corner()).y), (55.0), "moved down 5 cm");
    EXPECT_NEAR((result[panel].length(rect.top())), (std::hypot(12.0, 5.0)), "the shoulder slopes from the corner to it");
}

TEST_CASE(
    "a point 5 cm from an edge's start or end stays 5 cm from it when the edge grows; a share keeps its share; its offset moves it from there") {
    // The shirt front: 21 cm wide, the neck point 8.3 cm from the centre front along the top, the armhole
    // point 18 cm down the side and 2 cm in.
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 21});
    const Param neck = doc.add(Parameter{.name = "neck_width", .value = 16.6});
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = width, .height = 44.8_cm});
    // The top runs from the right corner to the left one, the centre front: the neck is measured from its end.
    const OpRef<AddPoint> neckPoint = doc.add(panel, AddPoint{.at = {rect.top(), Expr(neck) / 2}, .measured = AddPoint::Measured::FromEnd});
    // The right side runs up: the armhole is measured from its end, the top.
    const OpRef<AddPoint> armhole =
        doc.add(panel, AddPoint{.at = {rect.right(), 18_cm}, .measured = AddPoint::Measured::FromEnd, .offset = {-2_cm, 0_cm}});
    const OpRef<AddPoint> hem = doc.add(panel, AddPoint{.at = {rect.bottom(), 5_cm}, .measured = AddPoint::Measured::FromStart});
    const OpRef<AddPoint> waist = doc.add(panel, AddPoint{.at = {rect.left(), 0.3}, .offset = {1_cm, 0_cm}});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(neckPoint.corner()).x), (8.3), "the neck point is 8.3 cm from the centre front");
    EXPECT_NEAR((result[panel].position(armhole.corner()).y), (44.8 - 18.0), "the armhole point is 18 cm down from the top");
    EXPECT_NEAR((result[panel].position(armhole.corner()).x), (21.0 - 2.0), "and 2 cm in from the side, by its offset");
    EXPECT_NEAR((result[panel].position(hem.corner()).x), (5.0), "a point 5 cm from the start of the bottom");
    EXPECT((result[panel].vertices.size() == 8U), "each is one corner more: four layers, four corners");

    doc.set(width, Expr(23));
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(neckPoint.corner()).x), (8.3), "wider, the neck point is still 8.3 cm from the centre front");
    EXPECT_NEAR((result[panel].position(armhole.corner()).x), (23.0 - 2.0), "the armhole point is still 2 cm in from the side");
    EXPECT_NEAR((result[panel].position(hem.corner()).x), (5.0), "and the hem's point still 5 cm from its start");
    // The left side runs down from the top: 30% along it, and 1 cm in.
    EXPECT_NEAR((result[panel].position(waist.corner()).y), (44.8 * 0.7), "a share keeps its share");
    EXPECT_NEAR((result[panel].position(waist.corner()).x), (1.0), "moved by its offset");

    doc.set(neck, Expr(50));
    result = evaluate(doc);
    EXPECT((result.failed(neckPoint.id)), "a point further from the end than the edge is long is a problem");
    const bool said = std::ranges::any_of(result.errors, [](const Error& error) {
        return error.message.contains("25 cm from the end is past the edge, which is 23 cm long");
    });
    EXPECT(said, "that says how far and how long");
}

TEST_CASE(
    "a point in cm with an offset is mirrored with its half, followed by an instance, stretched by a Scale, and kept by a length set on the piece after it") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 21});
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = width, .height = 44.8_cm});
    const OpRef<Mirror> mirror = doc.add(panel, Mirror{.across = rect.left()});
    // After the mirror, which is applied last: the point is on the drawn half and its image on the other.
    const OpRef<AddPoint> neck =
        doc.add(panel, AddPoint{.at = {rect.top(), 8.3_cm}, .measured = AddPoint::Measured::FromEnd, .offset = {0_cm, 1_cm}});
    const PanelId copy = doc.add(Panel{.name = "copy"});
    doc.add(copy, Instance{.source = panel});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(neck.corner()).x), (8.3), "the point is 8.3 cm from the mirror line");
    EXPECT_NEAR((result[panel].position(mirror.image(neck.corner())).x), (-8.3), "and its image as far on the other side");
    EXPECT_NEAR((result[panel].position(mirror.image(neck.corner())).y), (45.8), "moved up 1 cm by the offset, as the point is");
    EXPECT((length(result[copy].position(neck.corner()) - result[panel].position(neck.corner())) < 1e-9),
           "an instance has the point where its source has it");

    doc.set(width, Expr(23));
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(neck.corner()).x), (8.3), "wider, it is still 8.3 cm from the mirror line");
    EXPECT_NEAR((result[copy].position(mirror.image(neck.corner())).x), (-8.3), "in the instance too");

    // The shoulder, the piece of the top before the point, gets a length of its own: the point stays.
    const OpRef<SetLength> shoulder = doc.add(panel, SetLength{.edge = rect.top(), .length = 12_cm, .keeping = SetLength::Keeping::End});
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(neck.corner()).x), (8.3), "a length set on the piece beside it, keeping its end, leaves the point");
    doc.remove(shoulder);

    doc.add(panel, Scale{.x = 2.0, .y = 1.0});
    result = evaluate(doc);
    REQUIRE(result.ok());
    // The drawn half, 23 cm wide, is stretched about its middle: 11.5 - 2 * (11.5 - 8.3).
    EXPECT_NEAR((result[panel].position(neck.corner()).x), (5.1),
                "a Scale after it stretches the point's place with the panel, about its middle");
}

// #346
TEST_CASE("a corner on the line a panel is mirrored across moves only along it: an offset across the line is a problem") {
    // The shirt front, mirrored across its left edge, the centre front.
    Document doc;
    const Param neckDepth = doc.add(Parameter{.name = "neck_depth", .value = 7});
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 21_cm, .height = 44.8_cm});
    const OpRef<Mirror> mirror = doc.add(panel, Mirror{.across = rect.left()});
    const OpRef<AdjustPoint> neck = doc.add(panel, AdjustPoint{.corner = rect.topLeft(), .dx = 0_cm, .dy = -Expr(neckDepth)});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(rect.topLeft()).y), (44.8 - 7.0), "down the centre front it moves: the neck is 7 cm deep");
    EXPECT_NEAR((result[panel].position(rect.topLeft()).x), (0.0), "on the line");

    doc.set(neck, &AdjustPoint::dx, Expr(2_cm));
    result = evaluate(doc);
    EXPECT((result.failed(neck.id)), "moved 2 cm across the line too, it is a problem");
    const bool said = std::ranges::any_of(result.errors, [](const Error& error) { return error.message.contains("moves only along it"); });
    EXPECT(said, "that says it moves only along the line");
    EXPECT_NEAR((result[panel].position(rect.topLeft()).y), (44.8), "and the layer is left out, as any layer with a problem");
    doc.set(neck, &AdjustPoint::dx, Expr(0_cm));

    // A point on the centre front, with an offset: along the line it is taken, across it not.
    const OpRef<AddPoint> waist = doc.add(panel, AddPoint{.at = {rect.left(), 0.5}, .offset = {0_cm, 1_cm}});
    result = evaluate(doc);
    EXPECT((result.ok()), "a point on the centre front moved along it is no problem");
    doc.set(waist, &AddPoint::offset, Offset{1_cm, 0_cm});
    result = evaluate(doc);
    EXPECT((result.failed(waist.id)), "moved across it, it is");
    doc.remove(waist);

    // Any other corner moves freely on its own side of the line, and does not cross it. The line goes
    // on past the centre front both ways: the shoulder, moved above the neck, does not cross it there.
    const OpRef<AdjustPoint> shoulder = doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = -3_cm, .dy = 1_cm});
    EXPECT((evaluate(doc).ok()), "a corner off the line moves any way on its side");
    doc.set(shoulder, &AdjustPoint::dx, Expr(-22_cm));
    doc.set(shoulder, &AdjustPoint::dy, Expr(10_cm));
    result = evaluate(doc);
    EXPECT((result.failed(shoulder.id)), "moved 1 cm past the line, above the end of the centre front, it is a problem");
    const bool crossing =
        std::ranges::any_of(result.errors, [](const Error& error) { return error.message.contains("would cross the line"); });
    EXPECT(crossing, "that says it would cross the line");
    doc.set(shoulder, &AdjustPoint::dx, Expr(-21_cm));
    EXPECT((evaluate(doc).ok()), "moved up to the line it is none");
    doc.set(shoulder, &AdjustPoint::dx, Expr(-3_cm));
    const OpRef<AddPoint> hem = doc.add(panel, AddPoint{.at = {rect.bottom(), 0.5}, .offset = {-11_cm, 0_cm}});
    EXPECT((evaluate(doc).failed(hem.id)), "a point on the hem, 10.5 cm from the line and moved 11 cm towards it, is a problem too");
    doc.remove(hem);

    // A mirror in place holds nothing: the layers after it shape each half alone.
    doc.set(mirror, &Mirror::appliedLast, false);
    doc.set(neck, &AdjustPoint::dx, Expr(2_cm));
    EXPECT((!evaluate(doc).failed(neck.id)), "after a mirror in place the corner is one of the whole panel's, and moves any way");
}

// #100
TEST_CASE(
    "a dart 2.5 cm wide and 12 cm deep, 9 cm along a waist, has two legs of the same length and a tip 12 cm in; it stays 9 cm along when the waist grows") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 40});
    const PanelId panel = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = width, .height = 30_cm});
    // The top edge runs from the top-right corner (40, 30) to the top-left one.
    const OpRef<Dart> dart = doc.add(panel, Dart{.at = {rect.top(), 9_cm}, .width = 2.5_cm, .height = 12_cm});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern* back = &result[panel];
    EXPECT((back->vertices.size() == 7U && back->edges.size() == 7U), "three more corners and three more edges");
    EXPECT_NEAR((back->position(dart.start()).x), (40.0 - 9.0 + 1.25), "the dart opens 1.25 cm before 9 cm along the waist");
    EXPECT_NEAR((back->position(dart.end()).x), (40.0 - 9.0 - 1.25), "and ends 1.25 cm after it: 2.5 cm wide");
    EXPECT_NEAR((back->position(dart.tip()).x), (31.0), "the tip is under the middle of the opening");
    EXPECT_NEAR((back->position(dart.tip()).y), (18.0), "12 cm in from the waist");
    EXPECT_NEAR((back->length(dart.firstLeg())), (std::hypot(1.25, 12.0)), "the first leg runs from the opening to the tip");
    EXPECT_NEAR((back->length(dart.secondLeg())), (back->length(dart.firstLeg())), "the two legs are the same length");
    EXPECT_NEAR((back->length(rect.top())), (7.75), "the waist before the dart keeps its name");
    EXPECT_NEAR((back->length(dart.after(rect.top()))), (29.75), "the waist after it is the top's after-part");

    doc.set(width, Expr(48));
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(dart.tip()).x), (48.0 - 9.0), "wider, the dart is still 9 cm from the waist's start");
    doc.set(dart, &Dart::measured, AddPoint::Measured::FromEnd);
    EXPECT_NEAR((evaluate(doc)[panel].position(dart.tip()).x), (9.0), "measured from the end, 9 cm from the other corner");
    doc.set(dart, &Dart::measured, AddPoint::Measured::Share);
    doc.set(dart, &Dart::at, EdgePoint{rect.top(), 0.5});
    EXPECT_NEAR((evaluate(doc)[panel].position(dart.tip()).x), (24.0), "as a share, in the middle of the waist");
}

TEST_CASE("the legs of a concave dart bow into the dart and those of a convex one out of it, by the bow; straight legs have none") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});
    const OpRef<Dart> dart = doc.add(panel, Dart{.at = {rect.top(), 20_cm}, .width = 4_cm, .height = 12_cm, .bow = 0.4_cm});
    // How far the middle of the first leg is from the dart's middle line, at x = 20.
    const auto out = [&] {
        const Result result = evaluate(doc);
        REQUIRE(result.ok());
        return midpoint(result[panel], result[panel].edge(dart.firstLeg())).x - 20.0;
    };
    const auto legs = [&] {
        const Result result = evaluate(doc);
        return std::pair{result[panel].length(dart.firstLeg()), result[panel].length(dart.secondLeg())};
    };
    const double straight = out();
    EXPECT_NEAR(straight, 1.0, "a straight leg is 1 cm from the middle line halfway down: half of half the width");
    EXPECT((!evaluate(doc)[panel].edge(dart.firstLeg()).arc), "and is a straight edge, whatever its bow says");
    doc.set(dart, &Dart::legs, Dart::Legs::Concave);
    EXPECT((out() < straight - 0.35 && out() > straight - 0.45),
           "a concave leg is 0.4 cm nearer the middle line there: less cloth is taken");
    EXPECT_NEAR(legs().first, legs().second, "its two legs are the same length");
    doc.set(dart, &Dart::legs, Dart::Legs::Convex);
    EXPECT((out() > straight + 0.35 && out() < straight + 0.45), "a convex leg is 0.4 cm further from it: more cloth is taken");
    EXPECT_NEAR(legs().first, legs().second, "its two legs are the same length");
    EXPECT((legs().first > std::hypot(2.0, 12.0)), "and longer than straight ones");

    // Concave legs bowed too far would cross each other before the tip: 4 cm wide and 12 cm deep, they can bow 0.5 cm.
    EXPECT_NEAR(Dart::mostConcave(4.0, 12.0), std::hypot(2.0, 12.0) / 2.0 * std::tan(std::atan2(2.0, 12.0) / 2.0),
                "the most a concave leg can bow is where the legs meet along the middle line at the tip");
    doc.set(dart, &Dart::bow, Expr(0.6_cm));
    EXPECT((evaluate(doc).ok()), "convex legs bow as far as is asked");
    doc.set(dart, &Dart::legs, Dart::Legs::Concave);
    const Result crossed = evaluate(doc);
    const bool said = std::ranges::any_of(crossed.errors, [](const Error& error) {
        return error.message.contains("would cross each other before the tip") && error.message.contains("0.50 cm or less");
    });
    EXPECT((crossed.failed(dart.id) && said),
           "concave legs that bow 0.6 cm would cross each other before the tip: a problem that says 0.50 cm or less");
    doc.set(dart, &Dart::bow, Expr(0.5_cm));
    EXPECT((evaluate(doc).ok()), "0.5 cm is none");
}

TEST_CASE(
    "a dart that does not fit on its edge, or whose tip would be outside the panel, is a problem that says what to do; on a curved waist and on a mirrored half it is made as on a straight one") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});
    const OpRef<Dart> dart = doc.add(panel, Dart{.at = {rect.top(), 1_cm}, .width = 2.5_cm, .height = 12_cm});
    Result result = evaluate(doc);
    EXPECT((result.failed(dart.id)), "1 cm from the corner a dart 2.5 cm wide does not fit");
    const auto says = [&](std::string_view words) {
        return std::ranges::any_of(result.errors, [&](const Error& error) { return error.message.contains(words); });
    };
    EXPECT((says("does not fit on its edge") && says("2 cm of room")), "it says so, and how much room there is");
    EXPECT((result[panel].edges.size() == 4U), "and the layer is left out");

    doc.set(dart, &Dart::at, EdgePoint{rect.top(), 20_cm});
    doc.set(dart, &Dart::height, Expr(31_cm));
    result = evaluate(doc);
    EXPECT((result.failed(dart.id) && says("less deep")), "31 cm deep in a panel 30 cm tall, its tip would be outside: make it less deep");
    doc.set(dart, &Dart::height, Expr(12_cm));

    doc.remove(dart);
    doc.add(panel, Curve{.edge = rect.top(), .bulge = -2_cm});
    const OpRef<Mirror> fold = doc.add(panel, Mirror{.across = rect.left()});
    const OpRef<Dart> curved = doc.add(panel, Dart{.at = {rect.top(), 15_cm}, .width = 3_cm, .height = 10_cm});
    result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& back = result[panel];
    EXPECT_NEAR((back.length(rect.top())), (13.5),
                "on a curved waist the dart is measured along the curve: 13.5 cm of it before the opening");
    EXPECT_NEAR((back.length(curved.firstLeg())), (back.length(curved.secondLeg())), "its legs are the same length");
    EXPECT((back.contains(fold.image(curved.tip())) && back.contains(fold.image(curved.firstLeg()))),
           "and the mirrored half has the dart too");
}

TEST_CASE(
    "a dart 14 cm in from a hem is a diamond inside the panel: a hole with two tips and four legs, measured from its foot on the hem; it stays 10 cm along when the hem grows") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 40});
    const PanelId panel = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = width, .height = 30_cm});
    // The bottom edge runs from the bottom-left corner (0, 0) to the bottom-right one.
    const OpRef<Dart> dart =
        doc.add(panel, Dart{.at = {rect.bottom(), 10_cm}, .width = 3_cm, .height = 22_cm, .depth = 1_cm, .fromEdge = 14_cm, .tail = -1_cm});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern* back = &result[panel];
    EXPECT((back->vertices.size() == 11U && back->edges.size() == 11U), "seven more corners and seven more edges");
    const auto at = [&](const CornerRef& corner, Vec2 place) { return length(back->position(corner) - place) < 1e-9; };
    EXPECT((at(dart.start(), {8.5, 14.0}) && at(dart.end(), {11.5, 14.0})),
           "its widest place is 14 cm in from the hem, 3 cm wide about 10 cm along it");
    EXPECT((at(dart.tip(), {10.0, 26.0})), "the tip is 12 cm further in");
    EXPECT((at(dart.tail(), {10.0, 4.0}) && at(dart.tailAgain(), {10.0, 4.0})), "the tail 10 cm back towards the hem");
    EXPECT((at(dart.foot(), {10.0, 0.0}) && at(dart.footAgain(), {10.0, 0.0})), "the foot on the hem under them");
    EXPECT_NEAR((back->length(dart.firstLeg())), (std::hypot(1.5, 12.0)), "a leg runs from the widest place to the tip");
    EXPECT_NEAR((back->length(dart.secondLeg())), (back->length(dart.firstLeg())), "the two legs are the same length");
    EXPECT_NEAR((back->length(dart.firstTailLeg())), (std::hypot(1.5, 10.0)), "a tail leg from the tail to the widest place");
    EXPECT_NEAR((back->length(dart.secondTailLeg())), (back->length(dart.firstTailLeg())), "the two tail legs are the same length");
    EXPECT((back->edge(dart.wayIn()).seam && back->edge(dart.wayOut()).seam),
           "the way in and the way out are slits, not edges of the cloth");
    EXPECT((!back->edge(dart.firstLeg()).seam && !back->edge(dart.firstTailLeg()).seam), "the legs are edges of the cloth");
    EXPECT_NEAR((back->length(rect.bottom())), (10.0), "the hem before the foot keeps its name");
    EXPECT_NEAR((back->length(dart.after(rect.bottom()))), (30.0), "the hem after it is the bottom's after-part");
    EXPECT((!encloses(*back, {10.0, 14.0}) && !encloses(*back, {10.0, 20.0})), "the dart is a hole: no cloth inside it");
    EXPECT((encloses(*back, {10.5, 2.0}) && encloses(*back, {13.0, 14.0}) && encloses(*back, {10.0, 28.0})), "and cloth all round it");
    EXPECT((!encloses(*back, {9.35, 20.0}) && !encloses(*back, {10.65, 20.0})), "none 0.1 cm inside a straight leg");
    for (const bool forwards : {true, false}) {
        const SeamStretch hem = forwards ? SeamStretch{panel, {rect.bottom(), 0.0}, {dart.after(rect.bottom()), 1.0}, true}
                                         : SeamStretch{panel, {dart.after(rect.bottom()), 1.0}, {rect.bottom(), 0.0}, false};
        const std::vector<SewnPart> parts = partsOf(*back, hem);
        REQUIRE(parts.size() == 2);
        EXPECT((parts[0].edge.edge == (forwards ? rect.bottom() : dart.after(rect.bottom())) &&
                std::abs(parts[0].length + parts[1].length - 40.0) < 1e-9),
               "a stretch over the hem passes the foot of the dart: it sews the hem on both sides of it, 40 cm, and no leg");
    }

    doc.set(dart, &Dart::legs, Dart::Legs::Concave);
    result = evaluate(doc);
    REQUIRE(result.ok());
    for (const EdgeRef& leg : {dart.firstLeg(), dart.secondLeg(), dart.firstTailLeg(), dart.secondTailLeg()}) {
        EXPECT((result[panel].edge(leg).arc.has_value()), "concave, each of the four legs is an arc");
    }
    EXPECT((!encloses(result[panel], {10.0, 14.0}) && encloses(result[panel], {9.35, 20.0}) && encloses(result[panel], {10.65, 20.0})),
           "that bows into the dart: cloth where a straight leg had none");
    doc.set(dart, &Dart::legs, Dart::Legs::Straight);

    doc.set(width, Expr(48));
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(dart.tip()).x), (10.0), "wider, the dart is still 10 cm from the hem's start");
    doc.set(dart, &Dart::measured, AddPoint::Measured::FromEnd);
    EXPECT_NEAR((evaluate(doc)[panel].position(dart.tip()).x), (38.0), "measured from the end, 10 cm from the other corner");
}

TEST_CASE(
    "a dart inside a panel that leans is turned about the middle of its widest place, towards the end of its edge; its legs stay two equal pairs") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 40_cm});
    const OpRef<Dart> dart =
        doc.add(panel, Dart{.at = {rect.bottom(), 20_cm}, .width = 2_cm, .height = 20_cm, .fromEdge = 20_cm, .lean = 90.0});
    // 90 degrees is past what a dart may lean; the layer says so.
    EXPECT((evaluate(doc).failed(dart.id)), "a lean of 90 degrees is refused: it is at most 80");
    doc.set(dart, &Dart::lean, Expr(30.0));
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& back = result[panel];
    const auto at = [&](const CornerRef& corner, Vec2 place) { return length(back.position(corner) - place) < 1e-9; };
    const double s = std::sin(radians(30.0));
    const double c = std::cos(radians(30.0));
    EXPECT((at(dart.foot(), {20.0, 0.0})), "its foot stays on the hem, square under the middle of its widest place");
    EXPECT((at(dart.tip(), {20.0 + 10.0 * s, 20.0 + 10.0 * c})),
           "leaning 30 degrees its tip is 10 cm from there, towards the end of the hem");
    EXPECT((at(dart.tail(), {20.0 - 10.0 * s, 20.0 - 10.0 * c})), "and its tail as far the other way");
    EXPECT((at(dart.start(), {20.0 - c, 20.0 + s}) && at(dart.end(), {20.0 + c, 20.0 - s})), "its widest place is across its middle line");
    EXPECT_NEAR((back.length(dart.firstLeg())), (back.length(dart.secondLeg())), "the two legs are the same length");
    EXPECT_NEAR((back.length(dart.firstTailLeg())), (back.length(dart.secondTailLeg())), "and the two tail legs");

    doc.set(dart, &Dart::lean, Expr(-30.0));
    EXPECT((length(evaluate(doc)[panel].position(dart.tip()) - Vec2{20.0 - 10.0 * s, 20.0 + 10.0 * c}) < 1e-9),
           "a lean below 0 is towards the start of the hem");
    // Leaning, a longer tail has room: it comes nearer the hem only by its upright part.
    doc.set(dart, &Dart::lean, Expr(60.0));
    doc.set(dart, &Dart::fromEdge, Expr(6.0));
    doc.set(dart, &Dart::tail, Expr(1.0));
    EXPECT((evaluate(doc).ok()),
           "a tail of 11 cm (1 cm past half the height), 6 cm in, has room when the dart leans 60 degrees: it comes 5.5 cm nearer the hem");
    doc.set(dart, &Dart::tail, Expr(2.0));
    EXPECT((evaluate(doc).failed(dart.id)), "one of 12 cm would reach the hem");
}

TEST_CASE(
    "a dart's height moves its tip and its tail together, half each way from its widest place; its depth and its tail move only their own") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 50_cm});
    const OpRef<Dart> dart = doc.add(panel, Dart{.at = {rect.bottom(), 20_cm}, .height = 20_cm, .fromEdge = 20_cm});
    const auto at = [&](const CornerRef& corner) { return evaluate(doc)[panel].position(corner); };
    EXPECT((length(at(dart.tip()) - Vec2{20.0, 30.0}) < 1e-9 && length(at(dart.tail()) - Vec2{20.0, 10.0}) < 1e-9),
           "20 cm high, the tip and the tail are 10 cm from the widest place");
    doc.set(dart, &Dart::height, Expr(30_cm));
    EXPECT((length(at(dart.tip()) - Vec2{20.0, 35.0}) < 1e-9 && length(at(dart.tail()) - Vec2{20.0, 5.0}) < 1e-9),
           "30 cm high, both move 5 cm further");
    doc.set(dart, &Dart::depth, Expr(2_cm));
    doc.set(dart, &Dart::tail, Expr(-3_cm));
    EXPECT((length(at(dart.tip()) - Vec2{20.0, 37.0}) < 1e-9 && length(at(dart.tail()) - Vec2{20.0, 8.0}) < 1e-9),
           "a depth of 2 cm takes the tip 2 cm further, a tail of -3 cm the tail 3 cm back");
    doc.set(dart, &Dart::tail, Expr(-15_cm));
    EXPECT((evaluate(doc).failed(dart.id)), "a tail that would end past the widest place is refused");

    const OpRef<Dart> into = doc.add(panel, Dart{.at = {rect.top(), 10_cm}, .height = 8_cm, .depth = 1_cm});
    doc.set(dart, &Dart::tail, Expr(0_cm));
    EXPECT_NEAR((at(into.tip()).y), (50.0 - 9.0), "into an edge, the height is from the edge to the tip, and the depth goes further");
}

TEST_CASE(
    "a dart inside a panel whose tail would reach its edge, or that would reach out of the panel, is a problem that says what to do; a mirrored half has the dart too") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<Dart> dart =
        doc.add(panel, Dart{.at = {rect.bottom(), 10_cm}, .width = 3_cm, .height = 26_cm, .depth = -1_cm, .fromEdge = 14_cm, .tail = 1_cm});
    Result result = evaluate(doc);
    const auto says = [&](std::string_view words) {
        return std::ranges::any_of(result.errors, [&](const Error& error) { return error.message.contains(words); });
    };
    EXPECT((result.failed(dart.id) && says("would reach the edge") && says("13.9 cm or less")),
           "a tail as long as the dart is far from the hem would reach it: it says how long the tail may be");
    EXPECT((result[panel].edges.size() == 4U), "and the layer is left out");

    // The tail 10 cm and the tip 17 cm from the widest place: half the height, 13 cm, and their own.
    doc.set(dart, &Dart::tail, Expr(-3_cm));
    doc.set(dart, &Dart::depth, Expr(4_cm));
    result = evaluate(doc);
    EXPECT((result.failed(dart.id) && says("reach out of the panel")),
           "17 cm deep from 14 cm in, in a panel 30 cm tall, the tip would be outside");
    doc.set(dart, &Dart::depth, Expr(-1_cm));
    doc.set(dart, &Dart::legs, Dart::Legs::Concave);
    doc.set(dart, &Dart::bow, Expr(1_cm));
    result = evaluate(doc);
    EXPECT((result.failed(dart.id) && says("cross each other")), "concave legs that bow 1 cm in a dart 3 cm wide would cross each other");
    doc.set(dart, &Dart::legs, Dart::Legs::Straight);

    const OpRef<Mirror> fold = doc.add(panel, Mirror{.across = rect.left()});
    result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& back = result[panel];
    EXPECT((back.contains(fold.image(dart.tip())) && back.contains(fold.image(dart.firstTailLeg()))), "the mirrored half has the dart too");
    EXPECT((length(back.position(fold.image(dart.tail())) - Vec2{-10.0, 4.0}) < 1e-9), "its tail 10 cm on the other side of the fold");
    EXPECT((back.edge(fold.image(dart.wayIn())).seam), "with slits of its own");
    EXPECT((!encloses(back, {-10.0, 14.0}) && !encloses(back, {10.0, 14.0}) && encloses(back, {0.0, 14.0})),
           "both darts are holes, with cloth between them");
}

TEST_CASE(
    "a cut beside a dart inside a panel keeps the dart in the piece it is in, and leaves the other piece without it; a cut through the dart is a problem that says what to do") {
    for (const Cut::Side keep : {Cut::Side::Left, Cut::Side::Right}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "back"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 50_cm});
        const OpRef<Dart> dart = doc.add(panel, Dart{.at = {rect.bottom(), 10_cm}, .fromEdge = 20_cm});
        // Straight up the middle, 20 cm along the hem: the dart is in the left piece.
        const OpRef<LineBetween> line =
            lineOnEdges(doc, panel, EdgePoint{dart.after(rect.bottom()), 1.0 / 3.0}, EdgePoint{rect.top(), 0.5});
        doc.add(panel, Cut{.along = line.line(), .keep = keep});
        const Result result = evaluate(doc);
        REQUIRE(result.ok());
        const Pattern& piece = result[panel];
        if (keep == Cut::Side::Left) {
            EXPECT((piece.contains(dart.tip()) && piece.contains(dart.wayIn()) && !encloses(piece, {10.0, 20.0}) &&
                    encloses(piece, {15.0, 20.0})),
                   "the left piece has the dart, a hole in it still");
        } else {
            EXPECT((!piece.contains(dart.tip()) && !piece.contains(dart.wayIn()) && encloses(piece, {30.0, 20.0}) &&
                    !encloses(piece, {15.0, 20.0})),
                   "the right piece has no dart");
        }
    }
    for (const Cut::Side keep : {Cut::Side::Left, Cut::Side::Right}) {
        Document doc;
        const PanelId panel = doc.add(Panel{.name = "back"});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 50_cm});
        const OpRef<Dart> dart = doc.add(panel, Dart{.at = {rect.bottom(), 10_cm}, .fromEdge = 20_cm});
        // Across the panel 20 cm over the hem: through the dart's widest place.
        const OpRef<LineBetween> through = lineOnEdges(doc, panel, EdgePoint{rect.left(), 0.6}, EdgePoint{rect.right(), 0.4});
        const OpRef<Cut> cut = doc.add(panel, Cut{.along = through.line(), .keep = keep});
        const Result result = evaluate(doc);
        EXPECT((result.failed(cut.id) &&
                std::ranges::any_of(result.errors,
                                    [](const Error& error) { return error.message.contains("through a dart inside the panel"); })),
               "a cut through the dart is refused: it says to move the line clear of the dart");
        EXPECT((result[panel].contains(dart.tip()) && result[panel].contains(dart.tail()) && result[panel].contains(rect.top()) &&
                result[panel].contains(rect.bottom())),
               "and the panel is whole, with its dart");
    }
}

TEST_CASE("a point 5 cm from the start of a free curve has 5 cm of the curve before it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    // Lopsided: the curve is not walked at one speed, so 5 cm is not the same share of it.
    doc.add(panel, Bezier{.edge = rect.left(), .startHandle = {-12, -2}, .endHandle = {-1, 3}});
    const double whole = evaluate(doc)[panel].length(rect.left());
    const OpRef<AddPoint> fromStart = doc.add(panel, AddPoint{.at = {rect.left(), 5_cm}, .measured = AddPoint::Measured::FromStart});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].length(rect.left())), (5.0), "the piece before the point is 5 cm long");
    EXPECT((std::abs(result[panel].length(fromStart.after(rect.left())) - (whole - 5.0)) < 1e-4), "and the piece after it the rest");

    doc.set(fromStart, &AddPoint::measured, AddPoint::Measured::FromEnd);
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].length(fromStart.after(rect.left()))), (5.0), "from the end, the piece after it is 5 cm long");
}

TEST_CASE("add point keeps a curved edge the same curve, in two pieces") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    doc.add(panel, Curve{.edge = rect.right(), .bulge = 4_cm});
    const double arc = evaluate(doc)[panel].length(rect.right());
    const OpRef<AddPoint> onArc = doc.add(panel, AddPoint{.at = {rect.right(), 0.4}});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& p = result[panel];
    EXPECT((p.edge(rect.right()).arc && p.edge(onArc.after(rect.right())).arc), "both parts are arcs");
    EXPECT_NEAR((p.length(rect.right()) + p.length(onArc.after(rect.right()))), (arc), "together as long as the arc was");
    EXPECT_NEAR((p.length(rect.right()) / arc), (0.4), "split 40 cm in a hundred along it");

    doc.add(panel, Bezier{.edge = rect.left(), .startHandle = {-6, -4}, .endHandle = {-6, 4}});
    const double curve = evaluate(doc)[panel].length(rect.left());
    const OpRef<AddPoint> onCurve = doc.add(panel, AddPoint{.at = {rect.left(), 0.5}});
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT((result[panel].edge(rect.left()).cubic && result[panel].edge(onCurve.after(rect.left())).cubic),
           "a free curve splits into two free curves");
    EXPECT((std::abs(result[panel].length(rect.left()) + result[panel].length(onCurve.after(rect.left())) - curve) < 0.01),
           "of the same length, within a tenth of a millimetre");
}

TEST_CASE("add point fails where it should, in words") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 30_cm});
    const OpRef<AddPoint> atEnd = doc.add(panel, AddPoint{.at = {rect.top(), 1.0}});
    EXPECT((evaluate(doc).failed(atEnd.id)), "not at the very end of the edge, where there is a corner already");
    doc.set(atEnd, &AddPoint::at, EdgePoint{rect.top(), 0.5});
    EXPECT((evaluate(doc).ok()), "half way is fine");
    const OpRef<Cut> cut =
        doc.add(panel, Cut{.along = lineOnEdges(doc, panel, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.right(), 0.5}).line.line(),
                           .keep = Cut::Side::Right});
    const OpRef<AddPoint> gone = doc.add(panel, AddPoint{.at = {rect.top(), 0.5}});
    const Result result = evaluate(doc);
    EXPECT((result.failed(gone.id) && !result.failed(cut.id)), "on an edge a cut took away, it is an error on the point alone");
}

TEST_CASE("a point added to a half is mirrored with it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "back"});
    const OpRef<Rect> half = doc.add(panel, Rect{.width = 25_cm, .height = 60_cm});
    const OpRef<Mirror> mirror = doc.add(panel, Mirror{.across = half.left()});
    const OpRef<AddPoint> shoulder = doc.add(panel, AddPoint{.at = {half.top(), 0.4}});  // added after the mirror: still applied first
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Vec2 drawn = result[panel].position(shoulder.corner());
    const Vec2 image = result[panel].position(mirror.image(shoulder.corner()));
    EXPECT_NEAR((image.x), (-drawn.x), "the point has a mirror image");
    EXPECT_NEAR((image.y), (drawn.y), "at the same height");
}

TEST_CASE("scale makes the outline bigger along x and y about the middle of its box") {
    Document doc;
    const Param wide = doc.add(Parameter{.name = "wide", .value = 1.5, .unit = Unit::Fraction});
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 60_cm});
    doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {-10, 0}, .endHandle = {10, 0}});  // flat: the box stays the rectangle's
    const OpRef<LineBetween> line = doc.add(
        panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {0_cm, 30_cm}, .to = rect.bottomRight(), .toOffset = {0_cm, 30_cm}});
    const OpRef<Scale> scale = doc.add(panel, Scale{.x = wide, .y = 0.5});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& front = result[panel];
    EXPECT_NEAR((front.length(rect.bottom())), (60.0), "half as wide again");
    EXPECT_NEAR((front.length(rect.left())), (30.0), "half as tall");
    EXPECT_NEAR((front.position(rect.bottomLeft()).x), (-10.0), "about the middle of the box: it grows both ways");
    EXPECT_NEAR((front.position(rect.bottomLeft()).y), (15.0), "and shrinks towards the middle");
    const CubicCurve& top = *front.edge(rect.top()).cubic;
    EXPECT_NEAR((top.control1.x - front.position(rect.topRight()).x), (-15.0), "a free curve's handles stretch with it");
    EXPECT_NEAR((front.line(line.line()).start.y), (front.position(rect.bottomLeft()).y + 15.0), "an internal line moves with the outline");

    // Non-destructive: the rectangle underneath still drives it.
    doc.set(rect, &Rect::width, Expr(20_cm));
    doc.set(wide, Expr(2.0));
    result = evaluate(doc);
    EXPECT_NEAR((result[panel].length(rect.bottom())), (40.0), "a narrower rectangle and a bigger scale, worked out again");
    doc.set(scale, &Scale::x, Expr(1.0));
    doc.set(scale, &Scale::y, Expr(1.0));
    EXPECT_NEAR((evaluate(doc)[panel].length(rect.left())), (60.0), "a scale of 1 keeps the size");
}

TEST_CASE("scale keeps arcs round, and refuses to stretch a whole circle one way only") {
    Document doc;
    const PanelId slice = doc.add(Panel{.name = "slice"});
    const OpRef<Circle> circle = doc.add(slice, Circle{.radius = 10_cm, .sweep = 90_deg});
    const double arc = evaluate(doc)[slice].length(circle.arc());
    const OpRef<Scale> scale = doc.add(slice, Scale{.x = 2.0, .y = 2.0});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[slice].length(circle.arc())), (2.0 * arc), "scaled evenly, an arc is twice as long at twice the size");
    EXPECT_NEAR((result[slice].edge(circle.arc()).arc->radius), (20.0), "with twice the radius");
    doc.set(scale, &Scale::y, Expr(1.0));
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[slice].edge(circle.arc()).arc->sweep), (90.0), "stretched one way, the arc turns through the same angle");

    const PanelId round = doc.add(Panel{.name = "round"});
    doc.add(round, Circle{.radius = 10_cm});
    const OpRef<Scale> oval = doc.add(round, Scale{.x = 1.2, .y = 1.0});
    EXPECT((evaluate(doc).failed(oval.id)), "a whole circle cannot be stretched one way only");
    doc.set(oval, &Scale::y, Expr(1.2));
    EXPECT((evaluate(doc).ok()), "but it can be scaled evenly");
    doc.set(oval, &Scale::x, Expr(0.0));
    EXPECT((evaluate(doc).failed(oval.id)), "a scale must be more than nothing");
    const PanelId empty = doc.add(Panel{.name = "empty"});
    const OpRef<Scale> alone = doc.add(empty, Scale{});
    EXPECT((evaluate(doc).failed(alone.id)), "a scale needs an outline before it");
}

TEST_CASE("corners of arcs can move") {
    Document doc;
    const PanelId slice = doc.add(Panel{.name = "slice"});
    const OpRef<Circle> circle = doc.add(slice, Circle{.radius = 10_cm, .sweep = 90_deg});
    const double before = evaluate(doc)[slice].length(circle.arc());
    doc.add(slice, AdjustPoint{.corner = circle.start(), .dx = 1_cm, .dy = 0_cm});
    const Result moved = evaluate(doc);
    EXPECT((moved.ok()), "moving a corner of a slice's arc is fine");
    EXPECT((std::abs(moved[slice].length(circle.arc()) - before) > 1e-6), "the arc follows its corner");
    EXPECT((std::abs(moved[slice].edge(circle.arc()).arc->sweep - 90.0) < 1e-6), "and keeps turning through the same angle");

    Document whole;
    const PanelId disc = whole.add(Panel{.name = "disc"});
    const OpRef<Circle> full = whole.add(disc, Circle{.radius = 10_cm});
    whole.add(disc, AdjustPoint{.corner = full.start(), .dx = 1_cm, .dy = 0_cm});
    EXPECT((!evaluate(whole).ok()), "a whole circle's only point cannot be moved");

    const PanelId ringPanel = doc.add(Panel{.name = "ring"});
    const OpRef<RingSector> ring = doc.add(ringPanel, RingSector{.innerLength = 40_cm, .sweep = 120_deg, .depth = 20_cm});
    doc.add(ringPanel, AdjustPoint{.corner = ring.outerStart(), .dx = 2_cm, .dy = 1_cm});
    EXPECT((evaluate(doc).ok()), "a ring's corners move too");
}

TEST_CASE("baking replaces formulas with numbers") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 80});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> rect = doc.add(band, Rect{.width = waist / 2, .height = 10_cm});
    EXPECT((bake(doc, band) == 1), "one formula was replaced");
    doc.set(waist, Expr(100));
    const Result r = evaluate(doc);
    EXPECT((r.ok()), "no errors");
    EXPECT_NEAR((r[band].length(rect.bottom())), (40.0), "the width no longer follows the parameter");
    EXPECT((bake(doc, band) == 0), "baking again changes nothing");
}

TEST_CASE("a mirrored pair of instances is sewn as its sources are, through every edit") {
    Document doc;
    const Param length = doc.add(Parameter{.name = "length", .value = 90_cm});
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = length});
    doc.add(front, AdjustPoint{.corner = frontRect.topRight(), .dx = 5_cm, .dy = 0_cm});  // the two sides differ
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 24_cm, .height = length});
    const SeamId seam = doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    const auto mirroredOf = [&](PanelId source) {
        const PanelId panel = doc.add(Panel{.name = "mirrored"});
        doc.add(panel, Instance{.source = source, .mirrored = true});
        return panel;
    };
    mirroredOf(front);
    const std::vector<SeamId> added = doc.sewAsSource(mirroredOf(back)).added;
    REQUIRE(added.size() == 1);

    // The corners a seam brings together: the start of one side meets the start of the other, the end the end.
    const auto stitched = [&](const Result& result, SeamId id) {
        const SeamResult& sewn = result[id];
        const auto corner = [&](const SewnPart& part, double at) {
            const Pattern& pattern = result[part.edge.panel];
            const Edge& edge = pattern.edge(part.edge.edge);
            return pattern.vertices[at < 0.5 ? edge.start : edge.end].name;
        };
        return std::vector<std::pair<CornerRef, CornerRef>>{
            {corner(sewn.partsA.front(), sewn.partsA.front().from), corner(sewn.partsB.front(), sewn.partsB.front().from)},
            {corner(sewn.partsA.back(), sewn.partsA.back().to), corner(sewn.partsB.back(), sewn.partsB.back().to)}};
    };
    for (const double now : {90.0, 104.0}) {
        doc.set(length, Expr(now));
        const Result result = evaluate(doc);
        REQUIRE((result.ok() && result[added.front()].sewn()));
        EXPECT_NEAR((result[added.front()].lengthA), (result[seam].lengthA), "one side is as long as the source's");
        EXPECT_NEAR((result[added.front()].lengthB), (result[seam].lengthB), "and so is the other");
        const auto source = stitched(result, seam);
        const auto copy = stitched(result, added.front());
        // A flip turns both edges round, so the same two pairs of corners meet.
        EXPECT((copy[0] == source[1] && copy[1] == source[0]), "the same corners are brought together");
    }
}

TEST_CASE("seams follow their edges") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 80});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = waist, .height = 4_cm});
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> skirtRect = doc.add(skirt, Rect{.width = waist * 1.5, .height = 60_cm});
    const SeamId seam = doc.add(Seam::between({band, bandRect.bottom()}, {skirt, skirtRect.top()}));

    const Result r = evaluate(doc);
    EXPECT((r.ok() && r.seams.size() == 1 && r[seam].sewn()), "the seam is sewn");
    EXPECT_NEAR((r[seam].lengthA), (80.0), "one side is the band");
    EXPECT_NEAR((r[seam].lengthB), (120.0), "the other is gathered onto it");
    EXPECT(r[seam].uneven(), "its sides differ in length: it is uneven");

    doc.set(waist, Expr(90));
    EXPECT_NEAR((evaluate(doc)[seam].lengthA), (90.0), "it follows the parameter");

    // Cutting the sewn edge away breaks the seam but is no error.
    const OpRef<Line> line = doc.add(skirt, Line{.from = skirtRect.topLeft(), .angle = -45_deg});
    const OpRef<Cut> cut = doc.add(skirt, Cut{.along = line.line(), .keep = Cut::Side::Right});
    const Result afterCut = evaluate(doc);
    EXPECT((afterCut.ok()), "cutting is not an error");
    const bool topRemains = afterCut[skirt].contains(skirtRect.top());
    EXPECT((afterCut[seam].sewn() == topRemains), "the seam is broken exactly when its edge is gone");
    doc.remove(OpId(cut));
    EXPECT((evaluate(doc)[seam].sewn()), "and comes back with the edge");

    doc.remove(skirt);
    EXPECT((doc.seams().empty()), "removing a panel removes its seams");
}

// #308
TEST_CASE("a seam whose end is on the piece of an edge a cut took away sews what is left of the edge, and all of it with the cut off") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId other = doc.add(Panel{.name = "other"});
    const OpRef<Rect> otherRect = doc.add(other, Rect{.width = 20_cm, .height = 10_cm});
    // A corner 4 cm up each side splits it, and each side's seam sews both pieces, as the table makes it.
    const OpRef<AddPoint> onRight = doc.add(panel, AddPoint{.at = {rect.right(), 0.4}});
    const OpRef<AddPoint> onLeft = doc.add(panel, AddPoint{.at = {rect.left(), 0.6}});
    const SeamId right = doc.add(Seam{.a = {{panel, {rect.right(), 0.0}, {onRight.after(rect.right()), 1.0}, true}},
                                      .b = {SeamStretch::whole({other, otherRect.left()}, false)}});
    const SeamId left = doc.add(Seam{.a = {SeamStretch::whole({other, otherRect.right()}, false)},
                                     .b = {{panel, {rect.left(), 0.0}, {onLeft.after(rect.left()), 1.0}, true}}});
    const OpRef<LineBetween> across = doc.add(panel, LineBetween{.from = onLeft.corner(), .to = onRight.corner()});
    for (const Cut::Side keep : {Cut::Side::Left, Cut::Side::Right}) {
        const OpRef<Cut> cut = doc.add(panel, Cut{.along = across.line(), .keep = keep});
        Result r = evaluate(doc);
        REQUIRE(r.ok());
        const double kept = keep == Cut::Side::Left ? 6.0 : 4.0;
        EXPECT((r[right].sewn() && r[left].sewn()), "the seams are not broken: each side's edge is still there, shorter");
        EXPECT_NEAR((r[right].lengthA), (kept), "the right seam sews what is left of the right side");
        EXPECT_NEAR((r[left].lengthB), (kept), "the left seam sews what is left of the left side");
        doc.remove(OpId(cut));
        r = evaluate(doc);
        EXPECT((std::abs(r[right].lengthA - 10.0) < 1e-9 && std::abs(r[left].lengthB - 10.0) < 1e-9),
               "with the cut gone, each seam sews all of its side again");
    }
}

// #350
TEST_CASE("a seam over only the cloth a cut took away is broken, and does not sew again what another seam sews") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId other = doc.add(Panel{.name = "other"});
    const OpRef<Rect> otherRect = doc.add(other, Rect{.width = 20_cm, .height = 10_cm});
    // The corners 4 cm up each side divide it in two pieces, and a seam sews each piece, as the table makes them.
    const OpRef<AddPoint> onRight = doc.add(panel, AddPoint{.at = {rect.right(), 0.4}});
    const OpRef<AddPoint> onLeft = doc.add(panel, AddPoint{.at = {rect.left(), 0.6}});
    const EdgeRef lowerRight = rect.right();
    const EdgeRef upperRight = onRight.after(rect.right());
    const SeamId lower =
        doc.add(Seam{.a = {SeamStretch::whole({panel, lowerRight})}, .b = {SeamStretch::whole({other, otherRect.left()}, false)}});
    const SeamId upper =
        doc.add(Seam{.a = {SeamStretch::whole({panel, upperRight})}, .b = {SeamStretch::whole({other, otherRect.left()}, false)}});
    const OpRef<LineBetween> across = doc.add(panel, LineBetween{.from = onLeft.corner(), .to = onRight.corner()});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = across.line(), .keep = Cut::Side::Left});

    Result r = evaluate(doc);
    REQUIRE(r.ok());
    EXPECT((r[upper].sewn()), "the seam over the cloth the cut leaves is sewn");
    EXPECT_NEAR((r[upper].lengthA), (6.0), "and sews all of it");
    EXPECT((!r[lower].sewn()), "the seam over the cloth the cut took is broken: its edge is gone");
    EXPECT((!r[lower].sews({panel, upperRight})), "it does not sew the edge that the other seam sews");

    doc.setEnabled(OpId(cut), false);
    r = evaluate(doc);
    EXPECT((r[lower].sewn() && r[upper].sewn()), "with the cut off, both seams are sewn again");
    EXPECT_NEAR((r[lower].lengthA), (4.0), "the lower one over its 4 cm");
    EXPECT_NEAR((r[upper].lengthA), (6.0), "the upper one over its 6 cm");
}

TEST_CASE(
    "a seam follows its edge across a split: a side the split takes whole is sewn on the piece that has it, an edge it divides on both pieces, and with the cut off the whole edge again") {
    // A skirt 30 cm wide, its top sewn to a band and its right side to a back; split down its length 7.5 cm from
    // the right side, the larger part kept and the rest a piece of its own.
    Document doc;
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(skirt, Rect{.width = 30_cm, .height = 40_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 30_cm, .height = 4_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 30_cm, .height = 40_cm});
    const SeamId waist = doc.add(Seam::between({band, bandRect.bottom()}, {skirt, rect.top()}));
    const SeamId side = doc.add(Seam::between({skirt, rect.right()}, {back, backRect.left()}));
    const OpRef<LineBetween> line = doc.add(
        skirt, LineBetween{.from = rect.topRight(), .fromOffset = {-7.5_cm, 0_cm}, .to = rect.bottomRight(), .toOffset = {-7.5_cm, 0_cm}});
    const OpRef<Cut> cut = doc.add(skirt, Cut{.along = line.line(), .keep = Cut::Side::Right});
    const PanelId piece = doc.add(Panel{.name = "piece"});
    doc.add(piece, Offcut{.of = cut});

    Result r = evaluate(doc);
    REQUIRE(r.ok());
    const auto onlyOn = [](const std::vector<SewnPart>& parts, PanelId panel) {
        return std::ranges::all_of(parts, [&](const SewnPart& part) { return part.edge.panel == panel; });
    };
    EXPECT((r[side].sewn() && onlyOn(r[side].partsA, piece) && std::abs(r[side].lengthA - 40.0) < 1e-9),
           "the side seam goes with the side to the piece");
    REQUIRE(r[waist].sewn());
    const std::vector<SewnPart>& top = r[waist].partsB;
    EXPECT((std::abs(r[waist].lengthB - 30.0) < 1e-9), "the band is sewn to the whole top, both pieces' parts");
    EXPECT((!top.empty() && top.front().edge.panel == skirt && top.back().edge.panel == piece),
           "walked as they lie along the top: from its left end, the skirt's part, then the piece's");

    doc.setEnabled(cut.id, false);
    r = evaluate(doc);
    EXPECT((r[side].sewn() && onlyOn(r[side].partsA, skirt) && std::abs(r[side].lengthA - 40.0) < 1e-9),
           "with the cut off, the side seam is on the skirt's side again");
    EXPECT((r[waist].sewn() && onlyOn(r[waist].partsB, skirt) && std::abs(r[waist].lengthB - 30.0) < 1e-9),
           "and the band on its whole top");

    // A seam of its own on the piece's part of the top takes it: the band's seam does not sew it too.
    doc.setEnabled(cut.id, true);
    const SeamId own = doc.add(Seam::between({band, bandRect.top()}, {piece, rect.top()}));
    r = evaluate(doc);
    EXPECT((r[own].sewn() && r[waist].sewn() && onlyOn(r[waist].partsB, skirt) && std::abs(r[waist].lengthB - 22.5) < 1e-9),
           "a part a seam of its own sews is left to it, and the band's seam sews what the skirt has left");
}

TEST_CASE("a seam over an edge that points divide follows it across a split as over a whole edge") {
    Document doc;
    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(skirt, Rect{.width = 30_cm, .height = 40_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 30_cm, .height = 4_cm});
    const OpRef<AddPoint> point = doc.add(skirt, AddPoint{.at = {rect.top(), 0.5}});
    // As the Point tool leaves a seam that was over the whole top: from the start of one part to the end of the other.
    const SeamId waist = doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                                      .b = {{skirt, {rect.top(), 0.0}, {point.after(rect.top()), 1.0}, true}}});
    const OpRef<LineBetween> line = doc.add(
        skirt, LineBetween{.from = rect.topRight(), .fromOffset = {-7.5_cm, 0_cm}, .to = rect.bottomRight(), .toOffset = {-7.5_cm, 0_cm}});
    const OpRef<Cut> cut = doc.add(skirt, Cut{.along = line.line(), .keep = Cut::Side::Right});
    const PanelId piece = doc.add(Panel{.name = "piece"});
    doc.add(piece, Offcut{.of = cut});

    const Result r = evaluate(doc);
    REQUIRE((r.ok() && r[waist].sewn()));
    EXPECT_NEAR(r[waist].lengthB, 30.0, "the band is sewn to the whole top, both pieces' parts");
    EXPECT((std::ranges::any_of(r[waist].partsB, [&](const SewnPart& part) { return part.edge.panel == piece; })), "the piece's part too");
}

namespace {

// Whether the parts are these: the same edges, places and ways, and lengths to a hundredth of a millimetre.
bool sameParts(const std::vector<SewnPart>& parts,
               const std::vector<SewnPart>& expected) {
    return std::ranges::equal(parts, expected, [](const SewnPart& p, const SewnPart& q) {
        return p.edge == q.edge && p.from == q.from && p.to == q.to && std::abs(p.length - q.length) < 1e-3;
    });
}

}  // namespace

TEST_CASE("a stretch is the pieces of the edges it passes, from where it starts to where it ends") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 40_cm, .height = 4_cm});
    const SeamStretch past{panel, {rect.bottom(), 0.2}, {rect.right(), 0.5}, true};
    const SeamId seam = doc.add(Seam{.a = {past}, .b = {SeamStretch::whole({band, bandRect.top()})}});

    Result r = evaluate(doc);
    REQUIRE(r[seam].sewn());
    EXPECT((sameParts(r[seam].partsA,
                      std::vector<SewnPart>{{{panel, rect.bottom()}, 0.2, 1.0, 16.0}, {{panel, rect.right()}, 0.0, 0.5, 15.0}})),
           "from 20 % of the bottom past the corner to half the side");
    EXPECT_NEAR((r[seam].lengthA), (31.0), "as long as both pieces");
    EXPECT_NEAR((r[seam].lengthB), (40.0), "the other side, a whole edge");

    doc.set(seam, Seam{.a = {past.turned()}, .b = {SeamStretch::whole({band, bandRect.top()})}});
    r = evaluate(doc);
    EXPECT((sameParts(r[seam].partsA,
                      std::vector<SewnPart>{{{panel, rect.right()}, 0.5, 0.0, 15.0}, {{panel, rect.bottom()}, 1.0, 0.2, 16.0}})),
           "turned round, it runs against the outline: the same pieces, backwards and the other way round");

    doc.set(seam, Seam{.a = {{panel, {rect.left(), 0.5}, {rect.bottom(), 0.5}, true}}, .b = {SeamStretch::whole({band, bandRect.top()})}});
    r = evaluate(doc);
    EXPECT((sameParts(r[seam].partsA,
                      std::vector<SewnPart>{{{panel, rect.left()}, 0.5, 1.0, 15.0}, {{panel, rect.bottom()}, 0.0, 0.5, 10.0}})),
           "the outline is a ring: a stretch passes from its last edge to its first");

    doc.set(seam,
            Seam{.a = {{panel, {rect.bottom(), 0.5}, {rect.bottom(), 0.25}, true}}, .b = {SeamStretch::whole({band, bandRect.top()})}});
    EXPECT_NEAR((evaluate(doc)[seam].lengthA), (95.0), "a stretch from a place to one before it goes all the way round");
}

TEST_CASE("a seam of several stretches on a side is as long as all of them, in their order") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 30_cm, .height = 60_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 34_cm, .height = 60_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 60_cm, .height = 4_cm});
    const SeamId seam =
        doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                     .b = {SeamStretch::whole({front, frontRect.top()}, false), SeamStretch::whole({back, backRect.top()}, false)}});
    const Result r = evaluate(doc);
    REQUIRE(r[seam].sewn());
    EXPECT_NEAR((r[seam].lengthB), (64.0), "the two waists together");
    EXPECT((r[seam].partsB.size() == 2 && r[seam].partsB[0].edge.panel == front && r[seam].partsB[1].edge.panel == back &&
            r[seam].partsB[1].backwards()),
           "the front first, then the back, each the way it was given");
    EXPECT((r[seam].partsB[0].stretch == 0 && r[seam].partsB[1].stretch == 1), "each part says which stretch it is a piece of");
    EXPECT((r[seam].sews(PanelEdge{back, backRect.top()}) && !r[seam].sews(PanelEdge{back, backRect.bottom()})),
           "it sews the edges it passes, and no others");
}

TEST_CASE("a stretch sewn to a stretch of the same edge that it overlaps is a problem; one beside it is not") {
    Document doc;
    const PanelId tube = doc.add(Panel{.name = "tube"});
    const OpRef<Rect> rect = doc.add(tube, Rect{.width = 30_cm, .height = 60_cm});
    const SeamId seam = doc.add(Seam{.a = {{tube, {rect.bottom(), 0.0}, {rect.bottom(), 0.6}, true}},
                                     .b = {{tube, {rect.bottom(), 1.0}, {rect.bottom(), 0.5}, false}}});
    EXPECT((!evaluate(doc)[seam].sewn()), "the two halves share a piece");
    doc.set(seam, Seam{.a = {{tube, {rect.bottom(), 0.0}, {rect.bottom(), 0.5}, true}},
                       .b = {{tube, {rect.bottom(), 1.0}, {rect.bottom(), 0.5}, false}}});
    EXPECT((evaluate(doc)[seam].sewn()), "the two halves of one edge sewn together");
}

TEST_CASE("removing a panel takes its stretches out of its seams; a side left with none takes the seam") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 30_cm, .height = 60_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 34_cm, .height = 60_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 60_cm, .height = 4_cm});
    const SeamId waist =
        doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                     .b = {SeamStretch::whole({front, frontRect.top()}, false), SeamStretch::whole({back, backRect.top()}, false)}});
    const SeamId side = doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    EXPECT_THROWS([&] { doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.top()})}}); }, std::invalid_argument,
                  "a seam needs something on each side");

    doc.remove(back);
    EXPECT((doc.contains(waist) && doc.get(waist).b.size() == 1 && evaluate(doc)[waist].sewn()), "the band stays sewn to the front");
    EXPECT((!doc.contains(side)), "the side seam had nothing else on its side");
}

TEST_CASE("modifying operation cannot come first") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Mirror> mirror = doc.add(panel, Mirror{.across = EdgeRef{}});

    EXPECT((evaluate(doc).failed(mirror)), "reported");
}

TEST_CASE("outline before an operation is what it works on") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});
    const OpRef<Line> line = doc.add(panel, Line{.from = rect.bottomLeft(), .angle = 45_deg});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = line.line(), .keep = Cut::Side::Left});
    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = rect.left(), .bulge = 1_cm});

    EXPECT((outlineBefore(doc, rect).edges.empty()), "nothing exists before the first operation");
    EXPECT((outlineBefore(doc, cut).edges.size() == 4), "before the cut: the whole rectangle");
    EXPECT((outlineBefore(doc, cut).contains(line.line())), "and the line to cut along");
    EXPECT((outlineBefore(doc, curve).edges.size() == 3), "before the curve: the cut triangle");
    EXPECT((!outlineBefore(doc, curve).contains(rect.right())), "without the edge the cut removed");
    EXPECT((!outlineBefore(doc, curve).edge(rect.left()).arc.has_value()), "and not yet curved");
    EXPECT((evaluate(doc)[panel].edge(rect.left()).arc.has_value()), "the document itself is untouched");
    EXPECT((outlineBefore(doc, OpId{9999}).edges.empty()), "an unknown operation gives nothing");
}

TEST_CASE("outline before an operation follows the panels it is made from, and skips what is off") {
    Document doc;
    const PanelId source = doc.add(Panel{.name = "source"});
    const OpRef<Rect> half = doc.add(source, Rect{.width = 10_cm, .height = 20_cm});
    const OpRef<Mirror> mirror = doc.add(source, Mirror{.across = half.left()});

    const PanelId follower = doc.add(Panel{.name = "follower"});
    doc.add(follower, Instance{.source = source});
    const OpRef<Curve> off = doc.add(follower, Curve{.edge = half.top(), .bulge = 2_cm});
    const OpRef<Curve> next = doc.add(follower, Curve{.edge = half.bottom(), .bulge = 1_cm});
    doc.setEnabled(off, false);

    const Pattern before = outlineBefore(doc, next);
    EXPECT((before.contains(mirror.image(half.top()))), "the source is finished, its mirror included");
    EXPECT((before.contains(half.top()) && !before.edge(half.top()).arc), "an operation that is off is skipped");

    const PanelId looped = doc.add(Panel{.name = "looped"});
    doc.add(looped, Instance{.source = looped});
    const OpRef<Curve> after = doc.add(looped, Curve{.edge = half.top(), .bulge = 1_cm});
    EXPECT((outlineBefore(doc, after).edges.empty()), "a panel that is an instance of itself has no outline");
}

TEST_CASE("a set length gives one edge its own length, and the edges beside it slant") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 50_cm});
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<SetLength> top = doc.add(panel, SetLength{.edge = rect.top(), .length = waist});

    Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].length(rect.top())), (50.0), "the top is as long as asked");
    EXPECT_NEAR((result[panel].length(rect.bottom())), (20.0), "the bottom keeps the rectangle's width");
    EXPECT_NEAR((result[panel].position(rect.topRight()).x), (35.0), "by default both ends move by the same amount: right");
    EXPECT_NEAR((result[panel].position(rect.topLeft()).x), (-15.0), "and left");
    EXPECT_NEAR((result[panel].position(rect.topLeft()).y), (30.0), "along the edge, not away from it");
    EXPECT_NEAR((result[panel].position(rect.bottomRight()).x), (20.0), "the corners of the other edges stay");
    EXPECT((result[panel].length(rect.right()) > 30.0 + 1e-6), "so the side edge slants and is longer");

    doc.set(waist, Expr(40_cm));
    result = evaluate(doc);
    EXPECT_NEAR((result[panel].length(rect.top())), (40.0), "changing the parameter moves the top");
    EXPECT_NEAR((result[panel].length(rect.bottom())), (20.0), "and not the bottom");

    doc.set(waist, Expr(10_cm));
    EXPECT_NEAR((evaluate(doc)[panel].position(rect.topRight()).x), (15.0), "a shorter edge pulls its ends in");
    EXPECT_NEAR((evaluate(doc)[panel].position(rect.topLeft()).x), (5.0), "from both sides");

    const OpRef<SetLength> again = doc.add(panel, SetLength{.edge = rect.top(), .length = 30_cm});
    doc.set(waist, Expr(50_cm));
    EXPECT_NEAR((evaluate(doc)[panel].length(rect.top())), (30.0), "a later length of the same edge wins");
    doc.set(again, &SetLength::length, Expr(-1.0));
    EXPECT((evaluate(doc).failed(again.id) && !evaluate(doc).failed(top.id)), "a length must be more than nothing, and says where");
}

TEST_CASE("a set length can keep one end where it is") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<SetLength> top = doc.add(panel, SetLength{.edge = rect.top(), .length = 50_cm, .keeping = SetLength::Keeping::Start});

    Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(rect.topRight()).x), (20.0), "the top edge starts at the top-right corner, which stays");
    EXPECT_NEAR((result[panel].position(rect.topLeft()).x), (-30.0), "the end moves");
    EXPECT_NEAR((result[panel].length(rect.top())), (50.0), "to the right length");

    doc.set(top, &SetLength::keeping, SetLength::Keeping::End);
    result = evaluate(doc);
    EXPECT_NEAR((result[panel].position(rect.topLeft()).x), (0.0), "keeping the end, the top-left corner stays");
    EXPECT_NEAR((result[panel].position(rect.topRight()).x), (50.0), "and the start moves");
    EXPECT_NEAR((result[panel].length(rect.top())), (50.0), "to the right length");
}

TEST_CASE("a set length works on curved edges and next to them") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(panel, Curve{.edge = rect.top(), .bulge = 3_cm});
    doc.add(panel, Curve{.edge = rect.right(), .bulge = 2_cm});
    const double topAngle = evaluate(doc)[panel].edge(rect.top()).arc->sweep;
    const double rightAngle = evaluate(doc)[panel].edge(rect.right()).arc->sweep;
    doc.add(panel, SetLength{.edge = rect.top(), .length = 30_cm});

    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].length(rect.top())), (30.0), "the length of an arc is along the arc");
    EXPECT((std::abs(result[panel].edge(rect.top()).arc->sweep - topAngle) < 1e-6), "and it turns through the same angle");
    EXPECT((std::abs(result[panel].edge(rect.right()).arc->sweep - rightAngle) < 1e-6),
           "an arc beside it keeps its angle between its moved ends");

    Document slice;
    const PanelId piece = slice.add(Panel{.name = "slice"});
    const OpRef<Circle> circle = slice.add(piece, Circle{.radius = 10_cm, .sweep = 90_deg});
    slice.add(piece, SetLength{.edge = circle.arc(), .length = 20_cm});
    const Result sliced = evaluate(slice);
    REQUIRE(sliced.ok());
    EXPECT_NEAR((sliced[piece].length(circle.arc())), (20.0), "the arc of a slice can be given a length");
    EXPECT((std::abs(sliced[piece].edge(circle.arc()).arc->sweep - 90.0) < 1e-6), "keeping its angle");
}

TEST_CASE("a set length keeps a half panel's fold where it is") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> half = doc.add(panel, Rect{.width = 10_cm, .height = 30_cm});
    const OpRef<Mirror> fold = doc.add(panel, Mirror{.across = half.left()});
    doc.add(panel, SetLength{.edge = half.top(), .length = 15_cm, .keeping = SetLength::Keeping::End});

    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(half.topLeft()).x), (0.0), "the corner on the fold stays");
    EXPECT_NEAR((result[panel].position(half.topRight()).x), (15.0), "the drawn side grows");
    EXPECT_NEAR((result[panel].position(fold.image(half.topRight())).x), (-15.0), "and its mirror image with it");
    EXPECT_NEAR((result[panel].length(fold.image(half.top()))), (15.0), "so both halves of the top are as long");
}

// #200
TEST_CASE("a free curve is given a length: its corners slide along the line between them with their handles until it is as long as asked") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<Bezier> bezier = doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {-2_cm, 3_cm}, .endHandle = {2_cm, 3_cm}});
    const Result before = evaluate(doc);
    const Vec2 startHandleWas = before[panel].edge(rect.top()).cubic->control1 - before[panel].position(rect.topRight());
    const OpRef<SetLength> longer = doc.add(panel, SetLength{.edge = rect.top(), .length = 30_cm});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT((std::abs(result[panel].length(rect.top()) - 30.0) < 1e-6), "the curve is as long as asked");
    EXPECT_NEAR((result[panel].position(rect.topRight()).y), (30.0), "its corners slide along the line between them");
    const Vec2 startHandle = result[panel].edge(rect.top()).cubic->control1 - result[panel].position(rect.topRight());
    EXPECT_NEAR((length(startHandle - startHandleWas)), (0.0), "and carry their handles with them");
    EXPECT((std::abs(result[panel].position(rect.topRight()).x + result[panel].position(rect.topLeft()).x - 20.0) < 1e-6),
           "both ends moved by the same, keeping the middle");

    doc.set(longer, &SetLength::length, 12_cm);
    doc.set(longer, &SetLength::keeping, SetLength::Keeping::Start);
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT((std::abs(result[panel].length(rect.top()) - 12.0) < 1e-6), "shorter too");
    EXPECT_NEAR((result[panel].position(rect.topRight()).x), (20.0), "keeping its start where it was");
    EXPECT((!result.failed(bezier.id)), "the free curve itself is as before");
}

TEST_CASE("a set length that cannot be done says why and changes nothing") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<Bezier> bezier = doc.add(panel, Bezier{.edge = rect.top(), .startHandle = {-2_cm, 3_cm}, .endHandle = {2_cm, 3_cm}});
    const double before = evaluate(doc)[panel].length(rect.top());
    const OpRef<SetLength> onCurve = doc.add(panel, SetLength{.edge = rect.top(), .length = 2_cm});
    const Result result = evaluate(doc);
    EXPECT((result.failed(onCurve.id) && !result.failed(bezier.id)),
           "a free curve whose handles alone are longer than asked cannot be given that length");
    EXPECT_NEAR((result[panel].length(rect.top())), (before), "and stays as it was");
    EXPECT_NEAR((result[panel].position(rect.topRight()).x), (20.0), "with its corners where they were");

    doc.remove(onCurve);
    doc.remove(bezier);
    const OpRef<SetLength> nowhere = doc.add(panel, SetLength{.edge = {}, .length = 30_cm});
    EXPECT((evaluate(doc).failed(nowhere.id)), "an edge that is not there is reported");

    Document circles;
    const PanelId disc = circles.add(Panel{.name = "disc"});
    const OpRef<Circle> circle = circles.add(disc, Circle{.radius = 10_cm});
    const OpRef<SetLength> round = circles.add(disc, SetLength{.edge = circle.arc(), .length = 30_cm});
    EXPECT((evaluate(circles).failed(round.id)), "a whole circle has no ends to move");

    Document rings;
    const PanelId skirt = rings.add(Panel{.name = "skirt"});
    const OpRef<RingSector> ring = rings.add(skirt, RingSector{.innerLength = 70_cm, .sweep = 360_deg, .depth = 60_cm});
    const OpRef<SetLength> slit = rings.add(skirt, SetLength{.edge = ring.startSide(), .length = 30_cm});
    EXPECT((evaluate(rings).failed(slit.id)), "a full ring's closing slit is not an edge of the cloth");

    Document empty;
    const PanelId bare = empty.add(Panel{.name = "bare"});
    const OpRef<SetLength> first = empty.add(bare, SetLength{.edge = {}, .length = 30_cm});
    EXPECT((evaluate(empty).failed(first.id)), "a length needs an outline before it");
}

TEST_CASE("a broken limit is said with its rule and the number that broke it") {
    Document doc;
    const PanelId narrow = doc.add(Panel{.name = "narrow"});
    const OpRef<Rect> rect = doc.add(narrow, Rect{.width = -1234567.0, .height = 10_cm});
    const PanelId round = doc.add(Panel{.name = "round"});
    const OpRef<Circle> circle = doc.add(round, Circle{.radius = 10_cm, .sweep = 400.5});
    const PanelId lined = doc.add(Panel{.name = "lined"});
    const OpRef<Rect> base = doc.add(lined, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<AddPoint> point = doc.add(lined, AddPoint{.at = {base.top(), 1.0}});

    const Result result = evaluate(doc);
    const auto saidOf = [&](OpId operation) {
        for (const Error& error : result.errors) {
            if (const OpId* where = std::get_if<OpId>(&error.where); where && *where == operation) {
                return error.message;
            }
        }
        return std::string();
    };
    CHECK(saidOf(rect) == "Width must be greater than 0; it is -1.23457e+06");
    CHECK(saidOf(circle) == "Sweep must be greater than 0 and at most 360; it is 400.5");
    CHECK(saidOf(point) == "Position must be greater than 0 and less than 1; it is 1");
}

TEST_CASE("a result too large to be a number is an error, and baking never saves it") {
    Document doc;
    const Param big = doc.add(Parameter{.name = "big", .value = 1e200});
    const Param square = doc.add(Parameter{.name = "square", .value = Expr(big) * Expr(big)});
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<AdjustPoint> moved = doc.add(panel, AdjustPoint{.corner = rect.topLeft(), .dx = Expr(big) * Expr(big), .dy = 0.0});

    const Result result = evaluate(doc);
    CHECK(result.failed(square));
    CHECK(result.failed(moved));
    for (const Expr& huge : {Expr(big) * Expr(big), -Expr(big) * Expr(big), Expr(1e308) + Expr(1e308), Expr(-1e308) - Expr(1e308),
                             Expr(big) / Expr(1e-200), min(Expr(1.0), Expr(big) * Expr(big))}) {
        CHECK(!valueOf(huge, result).has_value());
    }

    CHECK(bake(doc, panel) == 0);
    CHECK(std::holds_alternative<SavedScene>(fromText(toText(doc))));
}

// #250
TEST_CASE("a parameter takes its value from a measurement, and says so when the measurement is gone") {
    Document doc;
    const MeasurementId hip = doc.add(Measurement{.name = "hip", .length = 96.5});
    const MeasurementId unused = doc.add(Measurement{.name = "calf", .length = 35.0});
    const Param half = doc.add(Parameter{.name = "half", .value = Expr(hip) / 2});

    Result result = evaluate(doc);
    EXPECT_NEAR(result[half], (48.25), "half of the measured length");
    EXPECT_NEAR((valueOf(Expr(hip) + 4, result).value()), (100.5), "a formula worked out from the result");
    EXPECT((result.measurements.size() == 2 && result.measurements[0].used && !result.measurements[1].used),
           "the one a formula reached is marked");
    static_cast<void>(unused);

    doc.set(hip, Measurement{.name = "hip", .length = 100.0});
    EXPECT_NEAR((evaluate(doc)[half]), (50.0), "it follows the measurement");

    doc.remove(hip);
    result = evaluate(doc);
    EXPECT(result.failed(half), "no value once the measurement is gone");
    EXPECT(!valueOf(Expr(hip), result).has_value(), "nor from the result");
    REQUIRE(!result.errors.empty());
    EXPECT(result.errors[0].message.contains("measurement that no longer exists"), "and it says why");
}

TEST_CASE("a line ends where its corner and offset say, and its ends are corners that another line may start from") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    const OpRef<LineBetween> first =
        doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {12_cm, 5_cm}, .to = rect.topRight()});
    const OpRef<LineBetween> second = doc.add(panel, LineBetween{.from = first.start(), .to = rect.topLeft(), .toOffset = {3_cm, -2_cm}});

    const Result result = evaluate(doc);
    REQUIRE((result.ok()));
    const Pattern& shape = result[panel];
    const Vec2 bottomLeft = shape.position(rect.bottomLeft());
    EXPECT((shape.vertices.size() == 4), "the ends are no corners of the outline");
    EXPECT((shape.contains(first.start()) && shape.contains(first.end()) && shape.contains(second.start())), "but the pattern knows them");
    EXPECT_NEAR((shape.position(first.start()).x - bottomLeft.x), (12.0), "12 cm across from its corner");
    EXPECT_NEAR((shape.position(first.start()).y - bottomLeft.y), (5.0), "and 5 cm up");
    const InternalLine& made = shape.line(first.line());
    EXPECT((made.start == shape.position(first.start()) && made.end == shape.position(rect.topRight())),
           "the line runs from the one to the other");
    EXPECT((shape.line(second.line()).start == shape.position(first.start())),
           "a line that starts from the end of another starts where it is");
    EXPECT_NEAR((shape.line(second.line()).end.x - shape.position(rect.topLeft()).x), (3.0), "an end may be off its corner too");
}

TEST_CASE("a line follows the corners it hangs on when they change") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 40_cm});
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = width, .height = 20_cm});
    const OpRef<LineBetween> first =
        doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {5_cm, 5_cm}, .to = rect.topRight()});
    const OpRef<LineBetween> second = doc.add(panel, LineBetween{.from = first.start(), .to = rect.topLeft()});
    doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 0_cm, .dy = -3_cm});

    Result result = evaluate(doc);
    REQUIRE((result.ok()));
    const auto joined = [&](const Result& r) {
        const Pattern& shape = r[panel];
        return shape.line(first.line()).end == shape.position(rect.topRight()) &&
               shape.line(second.line()).start == shape.position(first.start()) &&
               shape.position(first.start()) == shape.position(rect.bottomLeft()) + Vec2{5, 5};
    };
    EXPECT((joined(result)), "moved after the line was drawn, a corner takes the line's end with it");

    doc.set(width, 60_cm);
    result = evaluate(doc);
    EXPECT((result.ok() && joined(result)), "a wider panel moves a corner and the lines go with it");
}

// #199
TEST_CASE("lines drawn before a corner moves still end on the outline: from edge to edge, and at an angle") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    const OpRef<AddPoint> low = doc.add(panel, AddPoint{.at = {rect.bottom(), 0.5}});
    const OpRef<AddPoint> high = doc.add(panel, AddPoint{.at = {rect.top(), 0.25}});
    const OpRef<LineBetween> across = doc.add(panel, LineBetween{.from = low.corner(), .to = high.corner()});
    const OpRef<Line> slant = doc.add(panel, Line{.from = rect.bottomLeft(), .angle = 45_deg});
    const auto onOutline = [&](const Pattern& shape, Vec2 point) {
        const std::optional<OutlinePoint> nearest = nearestOnOutline(shape, point);
        return nearest && length(nearest->position - point) < 1e-6;
    };
    const auto ends = [&](const Result& r) {
        const Pattern& shape = r[panel];
        return onOutline(shape, shape.line(across.line()).start) && onOutline(shape, shape.line(across.line()).end) &&
               onOutline(shape, shape.line(slant.line()).start) && onOutline(shape, shape.line(slant.line()).end);
    };
    REQUIRE((evaluate(doc).ok() && ends(evaluate(doc))));

    const OpId taller = doc.add(panel, SetLength{.edge = rect.left(), .length = 30_cm, .keeping = SetLength::Keeping::Start}).id;
    Result result = evaluate(doc);
    EXPECT((result.ok() && ends(result)), "a length set after the lines leaves every end on the outline");
    doc.remove(taller);

    doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 0_cm, .dy = 8_cm});
    result = evaluate(doc);
    EXPECT((result.ok() && ends(result)), "and so does a corner moved after them");
}

// #190
TEST_CASE("a layer that makes the outline cross itself is an error of that layer, and the panel keeps its last good shape") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    const OpId across = doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = -60_cm, .dy = 0_cm}).id;
    Result result = evaluate(doc);
    REQUIRE(result.failed(across));
    const auto said = [&](const Result& r, OpId op) {
        return std::ranges::any_of(
            r.errors, [&](const Error& e) { return e.where == std::variant<Param, OpId>(op) && e.message.contains("cross itself"); });
    };
    EXPECT((said(result, across)), "a corner dragged across the panel: the outline would cross itself, says the layer");
    EXPECT((result[panel].position(rect.topRight()) == Vec2{40, 20}), "and the corner stays where it was");

    doc.set(OpRef<AdjustPoint>(across), &AdjustPoint::dx, -30_cm);
    result = evaluate(doc);
    EXPECT((result.ok()), "a corner moved within the panel is no crossing");

    Document curve;
    const PanelId curved = curve.add(Panel{.name = "curved"});
    const OpRef<Rect> box = curve.add(curved, Rect{.width = 20_cm, .height = 30_cm});
    curve.add(curved, Bezier{.edge = box.top(), .startHandle = {-2_cm, -30_cm}, .endHandle = {2_cm, -30_cm}});
    REQUIRE(evaluate(curve).ok());
    const OpId shorter = curve.add(curved, SetLength{.edge = box.left(), .length = 12_cm, .keeping = SetLength::Keeping::End}).id;
    result = evaluate(curve);
    EXPECT((said(result, shorter)), "a length that pulls a free curve through the edge below it is refused too");
}

TEST_CASE("a line between corners says what is missing") {
    Document doc;
    const PanelId other = doc.add(Panel{.name = "other"});
    const OpRef<Rect> elsewhere = doc.add(other, Rect{.width = 1_cm, .height = 1_cm});
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});

    const auto said = [&](auto operation) {
        const OpId added = doc.add(panel, std::move(operation));
        const Result result = evaluate(doc);
        std::vector<std::string> messages;
        for (const Error& error : result.errors) {
            if (const OpId* where = std::get_if<OpId>(&error.where); where && *where == added) {
                messages.push_back(error.message);
            }
        }
        doc.remove(added);
        return messages;
    };
    const std::string gone = " does not exist; an earlier operation may have removed it";
    using Said = std::vector<std::string>;
    CHECK(said(LineBetween{.from = elsewhere.topLeft(), .to = rect.topRight()}) == Said{"the corner the line starts from" + gone});
    CHECK(said(LineBetween{.from = rect.topLeft(), .to = elsewhere.topRight()}) == Said{"the corner the line ends at" + gone});
    CHECK(said(LineBetween{.from = rect.topLeft(), .to = rect.topLeft()}) == Said{"the line starts and ends at the same point"});
}

TEST_CASE("a line across a ring's hole leaves the cloth and is refused; a line beside the hole is not") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "ring"});
    const OpRef<RingSector> ring = doc.add(panel, RingSector{.innerLength = 60_cm, .sweep = 360_deg, .depth = 20_cm});
    const OpRef<AddPoint> left = doc.add(panel, AddPoint{.at = {ring.outer(), 0.25}});
    const OpRef<AddPoint> right = doc.add(panel, AddPoint{.at = {left.after(ring.outer()), 2.0 / 3.0}});
    const OpRef<AddPoint> near = doc.add(panel, AddPoint{.at = {ring.outer(), 0.1}});
    const OpRef<LineBetween> across = doc.add(panel, LineBetween{.from = left.corner(), .to = right.corner()});
    const OpRef<LineBetween> beside = doc.add(panel, LineBetween{.from = near.corner(), .to = left.corner()});
    const Result result = evaluate(doc);
    EXPECT((result.failed(across)), "a line from one side of the ring to the other goes over the hole");
    EXPECT((!result.failed(beside)), "a short line between two points of the outer edge stays in the cloth");

    Document back;
    const PanelId bodice = back.add(Panel{.name = "back"});
    const OpRef<Rect> rect = back.add(bodice, Rect{.width = 40_cm, .height = 50_cm});
    back.add(bodice, Dart{.at = {rect.bottom(), 10_cm}, .fromEdge = 20_cm});
    const OpRef<LineBetween> waist = lineOnEdges(back, bodice, EdgePoint{rect.left(), 0.6}, EdgePoint{rect.right(), 0.4});
    EXPECT((!evaluate(back).failed(waist)), "a line across a dart's opening is on the cloth, as a waist line across a dart is");
}

TEST_CASE("a cut keeps the lines inside what is left: one wholly outside goes, one across is cut short, one on the cut stays") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    // The first is left of the cut and the second right of it, the third across it; the fourth is the cut's own.
    const OpRef<LineBetween> left = doc.add(
        panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {5_cm, 5_cm}, .to = rect.bottomLeft(), .toOffset = {8_cm, 12_cm}});
    const OpRef<LineBetween> right = doc.add(
        panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {30_cm, 5_cm}, .to = rect.bottomLeft(), .toOffset = {35_cm, 12_cm}});
    const OpRef<LineBetween> across = doc.add(
        panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {15_cm, 2_cm}, .to = rect.bottomLeft(), .toOffset = {26_cm, 2_cm}});
    const OpRef<LineBetween> sideToSide = lineOnEdges(doc, panel, {rect.bottom(), 0.5}, {rect.top(), 0.5});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = sideToSide.line(), .keep = Cut::Side::Left});

    const Result result = evaluate(doc);
    REQUIRE((result.ok()));
    const Pattern& shape = result[panel];
    EXPECT((shape.contains(left.line()) && shape.contains(sideToSide.line())), "the line on the kept side and the cut's own line stay");
    EXPECT((!shape.contains(right.line())), "a line wholly on the discarded side is gone");
    EXPECT((!shape.contains(right.start()) && !shape.contains(right.end())), "with the points at its ends");
    REQUIRE((shape.contains(across.line())));
    EXPECT_NEAR((shape.line(across.line()).end.x - shape.position(rect.bottomLeft()).x), (20.0),
                "a line across the cut is cut short at it");
    EXPECT((shape.line(across.line()).start == shape.position(across.start())), "and the end that stays is where it was");
    EXPECT((shape.points.size() == 6), "the three lines that are left have their two points each");
    EXPECT((cut.edge().op == OpId(cut) && shape.contains(cut.edge())), "the cut edge is there");

    // The piece the cut takes off gets the lines on its side, the other way round.
    const PanelId piece = doc.add(Panel{.name = "piece"});
    doc.add(piece, Offcut{.of = cut});
    const Result both = evaluate(doc);
    REQUIRE((both.ok()));
    EXPECT((both[piece].contains(right.line()) && !both[piece].contains(left.line())),
           "the offcut has the line on its side, and not the other");
    EXPECT_NEAR((both[piece].line(across.line()).start.x - both[piece].position(rect.bottomRight()).x), (-20.0),
                "and the other part of the line across");
}

TEST_CASE("a line may bulge: an arc through its ends, rising to the right of its direction") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    const OpRef<LineBetween> line = doc.add(
        panel,
        LineBetween{
            .from = rect.bottomLeft(), .fromOffset = {0_cm, 10_cm}, .to = rect.bottomRight(), .toOffset = {0_cm, 10_cm}, .bulge = 3_cm});
    const OpRef<LineBetween> straight = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .to = rect.topRight()});
    const Result result = evaluate(doc);
    REQUIRE((result.ok()));
    const Pattern& shape = result[panel];
    const InternalLine& made = shape.line(line.line());
    EXPECT_NEAR((made.bulge), (3.0), "the line keeps how far it bulges");
    EXPECT_NEAR((pointOnLine(made, 0.5).y), (shape.position(rect.bottomLeft()).y + 10.0 - 3.0),
                "halfway it is 3 cm to the right of left-to-right, which is down");
    EXPECT_NEAR((pointOnLine(made, 0.5).x), (20.0), "in the middle");
    EXPECT((pointOnLine(made, 0.0) == made.start && pointOnLine(made, 1.0) == made.end), "and it begins and ends where the line does");
    const std::vector<Vec2> drawn = linePoints(made);
    EXPECT((drawn.size() > 3 && drawn.front() == made.start && drawn.back() == made.end),
           "drawn as many pieces, from one end to the other");
    EXPECT((linePoints(shape.line(straight.line())).size() == 2), "a straight one is its two ends");
}

TEST_CASE("a cut along a curved line leaves a curved edge, the same on both pieces") {
    Document doc;
    const PanelId kept = doc.add(Panel{.name = "kept"});
    const OpRef<Rect> rect = doc.add(kept, Rect{.width = 40_cm, .height = 20_cm});
    const auto drawn = lineOnEdges(doc, kept, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.right(), 0.5});
    doc.set(drawn.line, &LineBetween::bulge, Expr(4_cm));
    const OpRef<Cut> cut = doc.add(kept, Cut{.along = drawn.line.line(), .keep = Cut::Side::Left});
    const PanelId removed = doc.add(Panel{.name = "removed"});
    doc.add(removed, Offcut{.of = cut});

    const Result result = evaluate(doc);
    REQUIRE((result.ok()));
    const Edge& keptEdge = result[kept].edge(cut.edge());
    const Edge& removedEdge = result[removed].edge(cut.edge());
    REQUIRE((keptEdge.arc && removedEdge.arc));
    EXPECT_NEAR((std::abs(keptEdge.arc->sweep)), (std::abs(removedEdge.arc->sweep)), "both pieces have the same curve");
    EXPECT((keptEdge.arc->sweep * removedEdge.arc->sweep < 0.0), "walked the other way round");
    EXPECT_NEAR((result[kept].length(cut.edge())), (result[removed].length(cut.edge())), "and are the same length");
    EXPECT((result[kept].length(cut.edge()) > 40.0), "longer than the straight line between the sides");
    // Looking from left to right, the line bulges down: the part kept on the left of it (up) is smaller at the middle.
    EXPECT_NEAR((midpoint(result[kept], keptEdge).y), (10.0 - 4.0), "the middle of the cut edge is the middle of the line");
    EXPECT_NEAR((midpoint(result[removed], removedEdge).y), (10.0 - 4.0), "on the other piece too");
}

TEST_CASE("a curved line is scaled and mirrored with its panel, and cut short by a cut across it along the same circle") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    const OpRef<LineBetween> curved = doc.add(
        panel,
        LineBetween{
            .from = rect.bottomLeft(), .fromOffset = {10_cm, 8_cm}, .to = rect.bottomLeft(), .toOffset = {30_cm, 8_cm}, .bulge = 5_cm});
    const OpRef<Scale> scale = doc.add(panel, Scale{.x = 2.0, .y = 2.0});
    const PanelId twin = doc.add(Panel{.name = "twin"});
    doc.add(twin, Instance{.source = panel, .mirrored = true});
    Result result = evaluate(doc);
    REQUIRE((result.ok()));
    EXPECT_NEAR((result[panel].line(curved.line()).bulge), (10.0), "an even scale scales the bulge");
    EXPECT_NEAR((result[twin].line(curved.line()).bulge), (-10.0), "a mirror image bulges the other way round");
    doc.set(scale, &Scale::x, Expr(1.0));
    doc.set(scale, &Scale::y, Expr(1.0));

    // A cut across it: only the part on the kept side stays, on the same circle.
    const auto across = lineOnEdges(doc, panel, EdgePoint{rect.bottom(), 0.5}, EdgePoint{rect.top(), 0.5});
    doc.add(panel, Cut{.along = across.line.line(), .keep = Cut::Side::Left});
    result = evaluate(doc);
    REQUIRE((result.ok()));
    const InternalLine& cutShort = result[panel].line(curved.line());
    const auto radiusOf = [](const InternalLine& line) {
        const double chord = length(line.end - line.start);
        return (chord * chord / 4.0 + line.bulge * line.bulge) / (2.0 * std::abs(line.bulge));
    };
    const double whole = (100.0 + 25.0) / (2.0 * 5.0);
    EXPECT((std::abs(radiusOf(cutShort) - whole) < 1e-6), "what is left of it is part of the same circle");
    EXPECT((length(cutShort.end - cutShort.start) < 20.0 - 1e-6), "shorter than the whole line");
}

TEST_CASE("a cut along a curved line leaves the line as it was, on both pieces") {
    Document doc;
    const PanelId kept = doc.add(Panel{.name = "kept"});
    const OpRef<Rect> rect = doc.add(kept, Rect{.width = 47_cm, .height = 30_cm});
    const auto drawn = lineOnEdges(doc, kept, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.right(), 0.5});
    doc.set(drawn.line, &LineBetween::bulge, Expr(4_cm));
    const OpRef<Cut> cut = doc.add(kept, Cut{.along = drawn.line.line(), .keep = Cut::Side::Left});
    const PanelId removed = doc.add(Panel{.name = "removed"});
    doc.add(removed, Offcut{.of = cut});

    const Result result = evaluate(doc);
    REQUIRE((result.ok()));
    for (const PanelId piece : {kept, removed}) {
        const InternalLine& line = result[piece].line(drawn.line.line());
        EXPECT_NEAR((line.bulge), (4.0), "the line is as bent as it was drawn");
        EXPECT_NEAR((length(line.end - line.start)), (47.0), "and as long");
    }
}

TEST_CASE("a line's bulge is highest where its Bulge at says: a quarter of the way along the line") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    const OpRef<LineBetween> line = doc.add(panel, LineBetween{.from = rect.bottomLeft(),
                                                               .fromOffset = {4_cm, 10_cm},
                                                               .to = rect.bottomLeft(),
                                                               .toOffset = {36_cm, 10_cm},
                                                               .bulge = 3_cm,
                                                               .bulgeAt = 0.25});
    const auto lowest = [&] { return topOfLine(evaluate(doc)[panel].line(line.line())); };
    EXPECT_NEAR((lowest().y), (7.0), "it rises as far as its bulge, to the right of its way");
    EXPECT_NEAR((lowest().x), (12.0), "a quarter of the way from its start to its end");
    EXPECT(evaluate(doc)[panel].line(line.line()).cubic.has_value(), "as a free curve");
    EXPECT(std::ranges::min(linePoints(evaluate(doc)[panel].line(line.line())), {}, &Vec2::y).y > 7.0 - 1e-9,
           "no part of it lower than its top");

    // From side to side of the panel, whatever it is highest at and up to half as high as it is long: it stays in it.
    Document across;
    const PanelId sheet = across.add(Panel{.name = "sheet"});
    const OpRef<Rect> whole = across.add(sheet, Rect{.width = 40_cm, .height = 60_cm});
    const OpRef<LineBetween> side = across.add(sheet, LineBetween{.from = whole.topLeft(), .to = whole.topRight()});
    for (const double rise : {1.0, 8.0, 20.0}) {
        for (const double at : {0.1, 0.2, 0.35, 0.49, 0.51, 0.7, 0.9}) {
            INFO(rise << " cm at " << at);
            across.set(side, &LineBetween::bulge, Expr(rise));
            across.set(side, &LineBetween::bulgeAt, Expr(at));
            const Result now = evaluate(across);
            REQUIRE(now.ok());
            CHECK(length(topOfLine(now[sheet].line(side.line())) - Vec2{40.0 * at, 60.0 - rise}) < 1e-9);
        }
    }

    doc.set(line, &LineBetween::toOffset, Offset{20_cm, 10_cm});
    EXPECT_NEAR((lowest().x), (8.0), "still a quarter of the way when an end is moved");
    doc.set(line, &LineBetween::bulgeAt, Expr(0.5));
    EXPECT(!evaluate(doc)[panel].line(line.line()).cubic, "in the middle it is an arc of a circle");
    doc.set(line, &LineBetween::bulgeAt, Expr(0.05));
    EXPECT(evaluate(doc).failed(line), "nearer an end than a tenth of the way is a problem of its layer");
}

TEST_CASE(
    "a line highest near one end leans alike whatever is done after it: moved corners, a scale, a mirrored instance, a cut across it and a split along it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 20_cm});
    const auto drawn = lineOnEdges(doc, panel, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.right(), 0.5});
    doc.set(drawn.line, &LineBetween::bulge, Expr(4_cm));
    doc.set(drawn.line, &LineBetween::bulgeAt, Expr(0.3));
    const LineRef line = drawn.line.line();
    const auto lowest = [&](const Document& of, PanelId piece) { return topOfLine(evaluate(of)[piece].line(line)); };

    Document moved = doc;
    moved.add(panel, AdjustPoint{.corner = drawn.first.corner(), .dx = -10_cm});
    moved.add(panel, AdjustPoint{.corner = drawn.second.corner(), .dx = 10_cm});
    EXPECT_NEAR((lowest(moved, panel).x), (-10.0 + 0.3 * 60.0), "corners moved after it keep the share of the way");
    EXPECT_NEAR((lowest(moved, panel).y), (6.0), "and how far it rises");

    Document scaled = doc;
    scaled.add(panel, Scale{.x = 2.0, .y = 1.5});
    EXPECT_NEAR((evaluate(scaled)[panel].line(line).bulge), (6.0), "a scale makes it rise as much more as the panel is higher");
    const InternalLine stretched = evaluate(scaled)[panel].line(line);
    EXPECT_NEAR((topOfLine(stretched).x - stretched.start.x), (0.3 * 80.0), "at the same share of the way");

    Document twins = doc;
    const PanelId twin = twins.add(Panel{.name = "twin"});
    twins.add(twin, Instance{.source = panel, .mirrored = true});
    EXPECT_NEAR((lowest(twins, twin).x), (-lowest(doc, panel).x), "a mirrored instance leans the other way on the table");

    Document split = doc;
    const OpRef<Cut> cut = split.add(panel, Cut{.along = line, .keep = Cut::Side::Left});
    const PanelId rest = split.add(Panel{.name = "rest"});
    split.add(rest, Offcut{.of = cut});
    const Result halves = evaluate(split);
    REQUIRE(halves.ok());
    EXPECT((halves[panel].edge(cut.edge()).cubic && halves[rest].edge(cut.edge()).cubic),
           "a split along it leaves both pieces the free curve");
    EXPECT_NEAR((halves[panel].length(cut.edge())), (halves[rest].length(cut.edge())), "as long as each other");
    const auto area = [](const Pattern& shape) {
        const std::vector<Vec2> loop = outlinePoints(shape);
        double twice = 0.0;
        for (std::size_t i = 0; i < loop.size(); ++i) {
            twice += cross(loop[i], loop[(i + 1) % loop.size()]);
        }
        return twice / 2.0;
    };
    EXPECT_NEAR((area(halves[panel]) + area(halves[rest])), (800.0), "and together the panel there was");

    // Cut short by an upright cut 10 cm from the left, and then the panel is cut along what is left of it.
    Document across = doc;
    const auto upright = lineOnEdges(across, panel, EdgePoint{rect.bottom(), 0.25}, EdgePoint{rect.top(), 0.75});
    across.add(panel, Cut{.along = upright.line.line(), .keep = Cut::Side::Right});
    const std::vector<Vec2> whole = linePoints(evaluate(doc)[panel].line(line));
    const InternalLine left = evaluate(across)[panel].line(line);
    EXPECT_NEAR((std::min(left.start.x, left.end.x)), (10.0), "a cut across it cuts it short");
    EXPECT(std::abs(std::ranges::min(linePoints(left), {}, &Vec2::y).y - std::ranges::min(whole, {}, &Vec2::y).y) < 1e-3,
           "along the same curve");
    const OpRef<Cut> along = across.add(panel, Cut{.along = line, .keep = Cut::Side::Left});
    EXPECT((evaluate(across).ok() && evaluate(across)[panel].contains(along.edge())), "and what is left of it can be cut along");
}

TEST_CASE("a line that leaves the panel is a problem of its layer, and is not drawn") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 10_cm});
    const OpRef<LineBetween> inside = doc.add(
        panel,
        LineBetween{
            .from = rect.bottomLeft(), .fromOffset = {0_cm, 5_cm}, .to = rect.bottomRight(), .toOffset = {0_cm, 5_cm}, .bulge = 4_cm});
    const OpRef<LineBetween> outside = doc.add(
        panel,
        LineBetween{
            .from = rect.bottomLeft(), .fromOffset = {0_cm, 5_cm}, .to = rect.bottomRight(), .toOffset = {0_cm, 5_cm}, .bulge = 9_cm});
    const OpRef<LineBetween> along = doc.add(panel, LineBetween{.from = rect.bottomLeft(), .to = rect.bottomRight()});

    const Result result = evaluate(doc);
    EXPECT((!result.failed(inside) && result[panel].contains(inside.line())), "an arc that stays inside is drawn");
    EXPECT((!result.failed(along) && result[panel].contains(along.line())), "a line along an edge is on the outline, not outside it");
    EXPECT((result.failed(outside) && !result[panel].contains(outside.line())),
           "an arc that goes out of the panel is a problem, and is not drawn");
    std::string said;
    for (const Error& error : result.errors) {
        if (const OpId* where = std::get_if<OpId>(&error.where); where && *where == OpId(outside)) {
            said = error.message;
        }
    }
    EXPECT((said.contains("leaves the panel")), "and the layer says that it leaves the panel");
}

TEST_CASE("a set line length gives the distance between two points of the outline, and the sides bend there") {
    Document doc;
    const Param knee = doc.add(Parameter{.name = "knee", .value = 30_cm});
    const PanelId panel = doc.add(Panel{.name = "leg"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 60_cm});
    const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
    const OpRef<SetLineLength> width = doc.add(panel, SetLineLength{.line = across.line.line(), .length = knee});

    Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& leg = result[panel];
    const Vec2 first = leg.position(across.first.corner());
    const Vec2 second = leg.position(across.second.corner());
    EXPECT_NEAR((length(second - first)), (30.0), "the two points are as far apart as asked");
    EXPECT_NEAR((first.y), (second.y), "along the line, not away from it");
    EXPECT_NEAR((std::min(first.x, second.x)), (-5.0), "by default both move by the same amount: out on the left");
    EXPECT_NEAR((std::max(first.x, second.x)), (25.0), "and out on the right");
    EXPECT_NEAR((leg.position(rect.bottomLeft()).x), (0.0), "the corners of the rectangle stay");
    EXPECT_NEAR((leg.position(rect.topRight()).x), (20.0), "all of them");
    EXPECT_NEAR((length(leg.line(across.line.line()).end - leg.line(across.line.line()).start)), (30.0), "and the line goes with its ends");
    EXPECT((leg.length(rect.right()) > 30.0 + 1e-6), "the side is two edges now, each slanting and longer than half");

    doc.set(knee, Expr(12_cm));
    result = evaluate(doc);
    EXPECT_NEAR((length(result[panel].position(across.second.corner()) - result[panel].position(across.first.corner()))), (12.0),
                "a parameter changes it, narrower too");

    doc.set(width, &SetLineLength::keeping, SetLength::Keeping::Start);
    doc.set(knee, Expr(30_cm));
    result = evaluate(doc);
    EXPECT_NEAR((result[panel].position(across.first.corner()).x), (0.0),
                "keeping the start, it stays where the line began, on the left edge");
    EXPECT_NEAR((length(result[panel].position(across.second.corner()) - result[panel].position(across.first.corner()))), (30.0),
                "and the other end moves");
}

TEST_CASE("a line length that cannot be done says why, where it is") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<LineBetween> inside = doc.add(
        panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {4_cm, 5_cm}, .to = rect.bottomLeft(), .toOffset = {10_cm, 5_cm}});
    const OpRef<SetLineLength> bad = doc.add(panel, SetLineLength{.line = inside.line(), .length = 20_cm});
    const Result result = evaluate(doc);
    REQUIRE(result.failed(bad.id));
    bool said = false;
    for (const Error& error : result.errors) {
        said = said || (error.where == decltype(error.where)(bad.id) && error.message.contains("not a corner of the outline"));
    }
    EXPECT(said, "a line with an end inside the panel has nothing to move, and the message says how to draw one that has");

    Document other;
    const PanelId first = other.add(Panel{.name = "first"});
    const OpRef<Rect> square = other.add(first, Rect{.width = 10_cm, .height = 10_cm});
    const LineOnEdges across = lineOnEdges(other, first, {square.left(), 0.5}, {square.right(), 0.5});
    const PanelId second = other.add(Panel{.name = "second"});
    other.add(second, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<SetLineLength> elsewhere = other.add(second, SetLineLength{.line = across.line.line(), .length = 5_cm});
    EXPECT((evaluate(other).failed(elsewhere.id)), "a line of another panel is not there");
    const OpRef<SetLineLength> nothing = other.add(first, SetLineLength{.line = across.line.line(), .length = 0_cm});
    EXPECT((evaluate(other).failed(nothing.id)), "a length must be more than nothing");
}

TEST_CASE("a crease marks its line: how far the cloth turns there and how firmly, with no change to the outline") {
    Document doc;
    const Param turn = doc.add(Parameter{.name = "turn", .value = 160_deg});
    const PanelId panel = doc.add(Panel{.name = "lapel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
    const Result plain = evaluate(doc);
    REQUIRE(plain.ok());
    EXPECT((!plain[panel].line(across.line.line()).fold), "a line has no fold until a crease is put on it");

    const OpRef<Crease> crease = doc.add(panel, Crease{.line = across.line.line(), .angle = turn, .hold = 0.75});
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const std::optional<Fold> fold = result[panel].line(across.line.line()).fold;
    REQUIRE(fold.has_value());
    EXPECT_NEAR((fold->angle), (160.0), "it turns the cloth as far as asked");
    EXPECT_NEAR((fold->hold), (0.75), "and holds it as firmly");
    EXPECT((result[panel].edges == plain[panel].edges && result[panel].vertices == plain[panel].vertices), "the outline is as it was");

    doc.set(turn, Expr(-90_deg));
    EXPECT_NEAR((evaluate(doc)[panel].line(across.line.line()).fold->angle), (-90.0),
                "a parameter changes it, and a negative angle turns it towards the back");
    doc.set(crease, &Crease::angle, Expr(0_deg));
    EXPECT((!evaluate(doc)[panel].line(across.line.line()).fold), "no turn is no crease");

    doc.set(crease, &Crease::angle, Expr(200_deg));
    EXPECT((evaluate(doc).failed(crease.id)), "a turn past a half circle says so: the cloth folds onto itself at 180");
    doc.set(crease, &Crease::angle, Expr(180_deg));
    doc.set(crease, &Crease::hold, Expr(1.5));
    EXPECT((evaluate(doc).failed(crease.id)), "a hold above 1 says so");
}

TEST_CASE(
    "a crease on a line that is not there is an error that says what to do; a cut keeps the crease of its line on the piece it keeps") {
    Document doc;
    const PanelId first = doc.add(Panel{.name = "first"});
    const OpRef<Rect> square = doc.add(first, Rect{.width = 10_cm, .height = 10_cm});
    const LineOnEdges across = lineOnEdges(doc, first, {square.left(), 0.5}, {square.right(), 0.5});
    const PanelId second = doc.add(Panel{.name = "second"});
    doc.add(second, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<Crease> elsewhere = doc.add(second, Crease{.line = across.line.line()});
    const Result result = evaluate(doc);
    REQUIRE(result.failed(elsewhere.id));
    bool said = false;
    for (const Error& error : result.errors) {
        said = said || (error.where == decltype(error.where)(elsewhere.id) && error.message.contains("choose a line"));
    }
    EXPECT(said, "a line of another panel is not there, and the message says to choose one");

    Document whole;
    const PanelId piece = whole.add(Panel{.name = "piece"});
    const OpRef<Rect> sheet = whole.add(piece, Rect{.width = 10_cm, .height = 10_cm});
    const LineOnEdges middle = lineOnEdges(whole, piece, {sheet.left(), 0.5}, {sheet.right(), 0.5});
    const LineOnEdges slanted = lineOnEdges(whole, piece, {sheet.bottom(), 0.25}, {sheet.top(), 0.75});
    whole.add(piece, Crease{.line = slanted.line.line(), .angle = 90_deg});
    whole.add(piece, Cut{.along = middle.line.line(), .keep = Cut::Side::Left});
    const Result cut = evaluate(whole);
    REQUIRE(cut.ok());
    REQUIRE(cut[piece].contains(slanted.line.line()));
    EXPECT((cut[piece].line(slanted.line.line()).fold.has_value()), "a line the cut leaves, trimmed to the piece, is still creased");
}

TEST_CASE("creases that fold the cloth right back fold away what they lay over itself, so a seam is as long as the cloth shows") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 60_cm, .height = 40_cm});
    const auto lineAt = [&](double fromLeft) {
        return doc
            .add(panel, LineBetween{.from = rect.bottomLeft(),
                                    .fromOffset = {Expr(fromLeft), 0_cm},
                                    .to = rect.topLeft(),
                                    .toOffset = {Expr(fromLeft), 0_cm}})
            .line();
    };
    const LineRef first = lineAt(20);
    const LineRef second = lineAt(23);
    const OpRef<Crease> back = doc.add(panel, Crease{.line = first, .angle = 180_deg});
    const OpRef<Crease> forth = doc.add(panel, Crease{.line = second, .angle = -180_deg});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 54_cm, .height = 4_cm});
    const SeamId seam = doc.add(Seam::between({band, bandRect.bottom()}, {panel, rect.top()}));

    const Result result = evaluate(doc);
    REQUIRE(result[seam].sewn());
    const std::vector<EdgeSpan> away = foldedAway(result[panel], result[panel].edge(rect.top()));
    REQUIRE(away.size() == 1);
    // The top runs from the right to the left: the first crease is the one at 23 cm, and what it lays over itself is 23 cm back to 17.
    EXPECT((std::abs(away[0].from - (1.0 - 23.0 / 60.0)) < 1e-9 && std::abs(away[0].to - (1.0 - 17.0 / 60.0)) < 1e-9),
           "two creases 3 cm apart lay 6 cm over itself, from the first met on");
    EXPECT_NEAR((result[seam].lengthB), (54.0), "the top is sewn as long as it shows");
    EXPECT_NEAR((result[seam].lengthA), (54.0), "as long as the band");
    const std::vector<EdgeSpan> hem = foldedAway(result[panel], result[panel].edge(rect.bottom()));
    EXPECT((hem.size() == 1 && std::abs(hem[0].from - 20.0 / 60.0) < 1e-9 && std::abs(hem[0].to - 26.0 / 60.0) < 1e-9),
           "the hem, walked from the left, from the crease at 20 cm to 26");
    EXPECT((foldedAway(result[panel], result[panel].edge(rect.left())).empty()), "a side is not");

    doc.set(forth, &Crease::angle, Expr(90_deg));
    EXPECT(
        (foldedAway(evaluate(doc)[panel], evaluate(doc)[panel].edge(rect.top())).size() == 1 && evaluate(doc)[seam].lengthB < 60.0 - 1.0),
        "a fold of less than 160 degrees lays nothing over itself: the first crease alone folds the rest of the edge away");
    doc.set(forth, &Crease::angle, Expr(-180_deg));
    doc.set(back, &Crease::hold, Expr(0.0));
    EXPECT((foldedAway(evaluate(doc)[panel], evaluate(doc)[panel].edge(rect.top())).size() == 1),
           "a crease with no hold is no crease, so one is left");
}

TEST_CASE("two sides folded alike are sewn by their whole length, as the side seam of a hem that is turned up") {
    // A tube of one panel, its hem turned up by a crease 6 cm from the bottom, right across to both sides.
    Document doc;
    const PanelId leg = doc.add(Panel{.name = "leg"});
    const OpRef<Rect> rect = doc.add(leg, Rect{.width = 40_cm, .height = 30_cm});
    const LineRef hem =
        doc.add(leg, LineBetween{.from = rect.bottomLeft(), .fromOffset = {0_cm, 6_cm}, .to = rect.bottomRight(), .toOffset = {0_cm, 6_cm}})
            .line();
    const SeamId side = doc.add(Seam::between({leg, rect.left()}, {leg, rect.right()}));
    const auto wholeLength = [&](SeamId seam) {
        const SeamResult sewn = evaluate(doc)[seam];
        return sewn.sewn() && std::abs(sewn.lengthA - 30.0) < 1e-9 && std::abs(sewn.lengthB - 30.0) < 1e-9;
    };
    REQUIRE(wholeLength(side));
    const OpRef<Crease> up = doc.add(leg, Crease{.line = hem, .angle = 180_deg});
    EXPECT((wholeLength(side)), "the turned up part to the turned up part, the leg to the leg");

    // Another panel beside it, with its own crease.
    const PanelId other = doc.add(Panel{.name = "back"});
    const OpRef<Rect> back = doc.add(other, Rect{.width = 40_cm, .height = 30_cm});
    const OpRef<LineBetween> low = doc.add(
        other, LineBetween{.from = back.bottomLeft(), .fromOffset = {0_cm, 6_cm}, .to = back.bottomRight(), .toOffset = {0_cm, 6_cm}});
    const OpRef<Crease> along = doc.add(other, Crease{.line = low.line(), .angle = 180_deg});
    doc.remove(side);
    const SeamId between = doc.add(Seam::between({leg, rect.right()}, {other, back.left()}));
    EXPECT((wholeLength(between)), "two panels turned up at the same height, to the same side");
    doc.set(along, &Crease::angle, Expr(-180_deg));
    EXPECT((!wholeLength(between)), "one turned up outside and one inside do not lie on each other");
    doc.set(along, &Crease::angle, Expr(180_deg));
    doc.set(low, &LineBetween::fromOffset, Offset{0_cm, 12_cm});
    doc.set(low, &LineBetween::toOffset, Offset{0_cm, 12_cm});
    EXPECT((!wholeLength(between)), "nor do two folded at different heights");
    doc.set(up, &Crease::hold, Expr(0.0));
    EXPECT((!wholeLength(between)), "nor a folded side and a flat one");
}

TEST_CASE("two sides folded alike are sewn by their whole length from whichever end the seam is drawn, one side eased or not") {
    Document doc;
    // Two halves of a tube, hems turned up 6 cm, a tuck 5 cm from the top; the back longer.
    const auto half = [&](const char* name, double height) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = Expr(height)});
        for (const double up : {6.0, height - 5.0}) {
            const LineRef line = doc.add(panel, LineBetween{.from = rect.bottomLeft(),
                                                            .fromOffset = {0_cm, Expr(up)},
                                                            .to = rect.bottomRight(),
                                                            .toOffset = {0_cm, Expr(up)}})
                                     .line();
            doc.add(panel, Crease{.line = line, .angle = 180_deg});
        }
        return std::pair{panel, rect};
    };
    const auto [front, frontRect] = half("front", 30.0);
    for (const double ease : {0.0, 0.4, 1.0, 4.0}) {
        CAPTURE(ease);
        const auto [back, backRect] = half("back", 30.0 + ease);
        const SeamStretch a = SeamStretch::whole({front, frontRect.right()});
        const SeamStretch b = SeamStretch::whole({back, backRect.left()}, false);
        for (const bool fromTheTop : {false, true}) {
            CAPTURE(fromTheTop);
            const SeamId seam = doc.add(Seam{.a = {fromTheTop ? a.turned() : a}, .b = {fromTheTop ? b.turned() : b}});
            const SeamResult sewn = evaluate(doc)[seam];
            doc.remove(seam);
            REQUIRE(sewn.sewn());
            CHECK(std::abs(sewn.lengthA - 30.0) < 1e-9);
            CHECK(std::abs(sewn.lengthB - 30.0 - ease) < 1e-9);
        }
        doc.remove(back);
    }
}

TEST_CASE("a crease that opens turns the cloth its angle at the line's upper end and that much less at its lower, evenly between") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 60_cm, .height = 40_cm});
    // Drawn from the bottom up and from the top down: the upper end counts, not the one drawn first.
    const LineRef up =
        doc.add(panel, LineBetween{.from = rect.bottomLeft(), .fromOffset = {20_cm, 0_cm}, .to = rect.topLeft(), .toOffset = {20_cm, 0_cm}})
            .line();
    const LineRef down =
        doc.add(panel, LineBetween{.from = rect.topLeft(), .fromOffset = {23_cm, 0_cm}, .to = rect.bottomLeft(), .toOffset = {23_cm, 0_cm}})
            .line();
    const OpRef<Crease> back = doc.add(panel, Crease{.line = up, .angle = 180_deg, .opens = 80_deg});
    doc.add(panel, Crease{.line = down, .angle = -180_deg, .opens = 80_deg});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    const InternalLine& first = result[panel].line(up);
    const InternalLine& second = result[panel].line(down);
    EXPECT_NEAR(foldAngleAt(first, {20, 40}), 180.0, "its angle at the top");
    EXPECT_NEAR(foldAngleAt(first, {20, 20}), 140.0, "half the opening half way down");
    EXPECT_NEAR(foldAngleAt(first, {20, 0}), 100.0, "80 degrees less at the bottom");
    EXPECT_NEAR(foldAngleAt(second, {23, 40}), -180.0, "a line drawn from the top down is the same");
    EXPECT_NEAR(foldAngleAt(second, {23, 0}), -100.0, "opening by as much, towards the back");

    // At the top the cloth is laid over itself and not sewn; at the hem the folds are open and the whole edge shows.
    EXPECT((foldedAway(result[panel], result[panel].edge(rect.top())).size() == 1), "folded right back where they meet the top");
    EXPECT((foldedAway(result[panel], result[panel].edge(rect.bottom())).empty()), "open where they meet the hem");

    doc.set(back, &Crease::angle, Expr(100_deg));
    doc.set(back, &Crease::opens, Expr(-120_deg));
    result = evaluate(doc);
    EXPECT_NEAR(foldAngleAt(result[panel].line(up), {20, 0}), 180.0,
                "a negative opening turns it further at the bottom, never more than 180");

    // A level line: its left end counts as the upper.
    Document level;
    const PanelId other = level.add(Panel{.name = "cuff"});
    const OpRef<Rect> cuff = level.add(other, Rect{.width = 30_cm, .height = 10_cm});
    const LineRef across =
        level
            .add(other,
                 LineBetween{.from = cuff.bottomLeft(), .fromOffset = {30_cm, 5_cm}, .to = cuff.bottomLeft(), .toOffset = {0_cm, 5_cm}})
            .line();
    level.add(other, Crease{.line = across, .angle = 90_deg, .opens = 90_deg});
    const Result flat = evaluate(level);
    EXPECT_NEAR(foldAngleAt(flat[other].line(across), {0, 5}), 90.0, "its angle at the left");
    EXPECT_NEAR(foldAngleAt(flat[other].line(across), {30, 5}), 0.0, "none left at the right");
}

TEST_CASE("creases that fold the cloth right back, slanted across the edge, fold nothing away") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 60_cm, .height = 40_cm});
    const auto slantedAt = [&](double fromLeft) {
        return doc
            .add(panel, LineBetween{.from = rect.bottomLeft(),
                                    .fromOffset = {Expr(fromLeft + 20.0), 0_cm},
                                    .to = rect.topLeft(),
                                    .toOffset = {Expr(fromLeft), 0_cm}})
            .line();
    };
    doc.add(panel, Crease{.line = slantedAt(20), .angle = 180_deg});
    doc.add(panel, Crease{.line = slantedAt(23), .angle = -180_deg});
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT((foldedAway(result[panel], result[panel].edge(rect.top())).empty()),
           "a fold across at a slant turns the edge off its line, so it is sewn at its length");
}

TEST_CASE("a measurement with an ease gives formulas its length with the ease: in cm or as a share") {
    Document doc;
    const MeasurementId calf = doc.add(Measurement{.name = "calf", .length = 36.0});
    const PanelId panel = doc.add(Panel{.name = "stocking"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = Expr(calf), .height = 10_cm});
    EXPECT_NEAR((evaluate(doc)[panel].length(rect.top())), (36.0), "with no ease it is as measured");

    doc.set(calf, Measurement{.name = "calf", .length = 36.0, .ease = 4.0});
    EXPECT_NEAR((evaluate(doc)[panel].length(rect.top())), (40.0), "an ease of 4 cm is added");
    doc.set(calf, Measurement{.name = "calf", .length = 36.0, .ease = -2.5});
    EXPECT_NEAR((evaluate(doc)[panel].length(rect.top())), (33.5), "a negative one is taken away");
    doc.set(calf, Measurement{.name = "calf", .length = 36.0, .ease = -25.0, .easeInPercent = true});
    EXPECT_NEAR((evaluate(doc)[panel].length(rect.top())), (27.0), "a share is of the length: 25 % less");
    EXPECT_NEAR((doc.get(calf).eased()), (27.0), "and the measurement says what it comes to");
    EXPECT_NEAR((doc.get(calf).length), (36.0), "while the length stays what was measured");
}

TEST_CASE("pleats widen a panel by the cloth they take, and their lines run across it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats = doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 6_cm});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& skirt = result[panel];
    EXPECT_NEAR((skirt.length(rect.top())), (48.0), "24 cm with two knife pleats 6 cm deep is 48 cm wide");
    EXPECT_NEAR((skirt.length(rect.bottom())), (48.0), "the side across too");
    EXPECT_NEAR((skirt.length(rect.left())), (20.0), "and as high as it was");
    REQUIRE(skirt.pleats.size() == 2);
    // The top runs from the right to the left: the first pleat is a quarter of the way from the right.
    const PleatLines first = linesOf(skirt.pleats[0]);
    EXPECT((first.fold[0] == Vec2{18, 20} && first.fold[2] == Vec2{18, 0}), "the first fold, 6 cm in, runs from the top to the bottom");
    EXPECT((first.inner[0] == Vec2{12, 20} && first.laidOn[0] == Vec2{6, 20}), "its inner fold 6 cm on, and where it is laid 6 cm further");
    EXPECT((linesOf(skirt.pleats[1]).fold[0] == Vec2{-6, 20}), "the second 12 cm on from the first, as it is worn");
    EXPECT((skirt.position(rect.topRight()) == Vec2{24, 20} && skirt.position(rect.topLeft()) == Vec2{-24, 20}),
           "the panel grows towards the edge's end");

    doc.set(pleats, &Pleats::kind, Pleats::Kind::TowardsStart);
    result = evaluate(doc);
    EXPECT((linesOf(result[panel].pleats[0]).fold[0] == Vec2{6, 20} && linesOf(result[panel].pleats[0]).laidOn[0] == Vec2{18, 20}),
           "laid towards the start, the fold is at the far end of its cloth");
}

// #322
TEST_CASE(
    "pleats on the inner edge of a ring fan out: the ring goes further round by the cloth they take, and their lines run along its radii") {
    // A sixth of a ring, 36 cm at the waist and 40 cm long, with 6 knife pleats 3 cm deep at the waist.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<RingSector> ring = doc.add(panel, RingSector{.innerLength = 36_cm, .sweep = 60_deg, .depth = 40_cm});
    const OpRef<Pleats> pleats = doc.add(panel, Pleats{.edge = ring.inner(), .count = 6, .depth = 3_cm, .stitchedDown = 10_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 36_cm, .height = 4_cm});
    const SeamId seam = doc.add(Seam::between({band, bandRect.bottom()}, {panel, ring.inner()}));
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& skirt = result[panel];
    const double radius = 36.0 / radians(60.0);
    EXPECT_NEAR((skirt.length(ring.inner())), (72.0), "36 cm with six knife pleats 3 cm deep is 72 cm of cloth at the waist");
    EXPECT_NEAR((skirt.length(ring.outer())), (72.0 * (radius + 40.0) / radius),
                "and the hem is longer as it is further from the centre: each pleat is deeper there");
    EXPECT_NEAR((skirt.length(ring.startSide())), (40.0), "as long as it was");
    EXPECT_NEAR((skirt.edge(ring.inner()).arc->sweep), (-120.0), "the ring goes twice as far round");
    EXPECT_NEAR((length(skirt.position(ring.innerStart()) - unitAt(radians(-150.0)) * radius)), (0.0),
                "it grows as much either way about the same centre, and hangs as it did");
    EXPECT_NEAR((length(skirt.position(ring.innerEnd()) - unitAt(radians(-30.0)) * radius)), (0.0), "30 degrees further at each side");
    REQUIRE(skirt.pleats.size() == 6);
    for (const Pleat& pleat : skirt.pleats) {
        const PleatLines lines = linesOf(pleat);
        for (const std::array<Vec2, 3>* line : {&lines.fold, &lines.inner, &lines.laidOn}) {
            EXPECT_NEAR((length((*line)[0])), (radius), "a line starts on the waist");
            EXPECT_NEAR((length((*line)[2])), (radius + 40.0), "and ends on the hem");
            EXPECT_NEAR((cross((*line)[0], (*line)[2])), (0.0), "along a radius");
        }
        EXPECT_NEAR((length(lines.fold[0] - lines.laidOn[0])), (2.0 * radius * std::sin(3.0 / radius)),
                    "6 cm of the waist lie between the fold and where it is laid");
        const std::vector<PleatStitches> stitches = stitchesOf(pleat);
        REQUIRE(stitches.size() == 1);
        EXPECT_NEAR((length(stitches[0].fold[1] - stitches[0].fold[0])), (10.0), "stitched down 10 cm along the fold");
        EXPECT_NEAR((length(stitches[0].laidOn[1] - stitches[0].laidOn[0])), (10.0), "to as much of the line it is laid on");
    }
    REQUIRE(result[seam].sewn());
    EXPECT_NEAR((result[seam].lengthB), (36.0), "a seam sews the waist as it is folded: only what shows");
    const std::vector<EdgeSpan> hidden = foldedAway(skirt, skirt.edge(ring.outer()));
    REQUIRE(hidden.size() == 6);
    EXPECT((std::abs(hidden[0].to - hidden[0].from - 1.0 / 12.0) < 1e-5), "the hem folds away the same share of itself");
    EXPECT((foldedAway(skirt, skirt.edge(ring.startSide())).empty()), "a side does not");

    // A hem cut after the pleats: every line ends on it.
    const OpRef<LineBetween> hem = doc.add(panel, LineBetween{.from = ring.outerStart(), .to = ring.outerEnd()});
    doc.add(panel, Cut{.along = hem.line(), .keep = Cut::Side::Left});
    result = evaluate(doc);
    REQUIRE(result.ok());
    for (const Pleat& pleat : result[panel].pleats) {
        for (const Vec2 end : {pleat.farStart, pleat.farMiddle, pleat.farEnd}) {
            EXPECT((nearestOnOutline(result[panel], end) && length(nearestOnOutline(result[panel], end)->position - end) < 1e-6),
                   "a line ends on the outline");
            EXPECT((length(end) < radius + 40.0 - 1.0), "on the chord, short of where the hem was");
        }
    }

    // Three box pleats are six knife pleats laid in pairs, and take as much.
    doc.set(pleats, &Pleats::count, Expr(3.0));
    doc.set(pleats, &Pleats::kind, Pleats::Kind::Box);
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT((result[panel].pleats.size() == 6 &&
            std::ranges::all_of(result[panel].pleats, [](const Pleat& pleat) { return pleat.centre.has_value(); })),
           "box pleats fan out too");
    EXPECT_NEAR((result[panel].length(ring.inner())), (72.0), "three boxes take four times their depth each");
    doc.set(pleats, &Pleats::kind, Pleats::Kind::TowardsEnd);

    doc.set(pleats, &Pleats::count, Expr(30.0));
    EXPECT((evaluate(doc).failed(pleats.id)), "pleats that would take the ring all the way round are refused");
}

TEST_CASE("pleats on a curved edge that cannot be made say why") {
    const auto problem = [](const Document& doc, OpId layer, const char* words) {
        const Result result = evaluate(doc);
        for (const Error& error : result.errors) {
            if (error.where == decltype(error.where)(layer) && error.message.contains(words)) {
                return true;
            }
        }
        return false;
    };
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<RingSector> ring = doc.add(panel, RingSector{.innerLength = 72_cm, .sweep = 200_deg, .depth = 40_cm});
    const OpRef<Pleats> pleats = doc.add(panel, Pleats{.edge = ring.inner(), .count = 24, .depth = 3_cm});
    EXPECT((problem(doc, pleats, "does not fit round the ring: it would go 600 degrees round")),
           "144 cm of cloth more does not fit round a ring 72 cm long over 200 degrees");
    doc.set(ring, &RingSector::sweep, Expr(100_deg));
    EXPECT((!evaluate(doc).failed(pleats.id)), "over 100 degrees it does, 300 degrees round");
    doc.set(pleats, &Pleats::hipDown, Expr(10_cm));
    doc.set(pleats, &Pleats::hipWidth, Expr(100_cm));
    EXPECT((problem(doc, pleats, "have no hip line: set Hip line down to 0")), "pleats that fan out have no hip line");
    doc.set(pleats, &Pleats::hipDown, Expr(0_cm));
    doc.set(pleats, &Pleats::edge, ring.outer());
    EXPECT((problem(doc, pleats, "must curve into its panel")), "the hem of a ring bulges out of it: its pleats would run together");
    doc.set(pleats, &Pleats::edge, ring.startSide());
    EXPECT((problem(doc, pleats, "parallel")), "and a ring's side has no straight side across");
}

// #232
TEST_CASE("a hip line fits pleats to the hips: shallower there, and as deep from there to the side across") {
    // The school skirt's front: 36 cm at the waist, 12 pleats 3 cm deep, so 108 cm of cloth; 18 cm down the
    // hips need 50 cm, so there each pleat hides (108 - 50) / 12 cm.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 45_cm});
    const OpRef<Pleats> pleats =
        doc.add(panel, Pleats{.edge = rect.top(), .count = 12, .depth = 3_cm, .hipDown = 18_cm, .hipWidth = 50_cm});
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& front = result[panel];
    EXPECT_NEAR((front.length(rect.top())), (108.0), "the cloth is as wide as the waist and its pleats");
    REQUIRE(front.pleats.size() == 12);
    const Pleat& first = front.pleats[0];
    EXPECT_NEAR((length(first.end - first.start)), (6.0), "at the waist a pleat hides twice its depth");
    EXPECT_NEAR((length(first.hipEnd - first.hipStart)), (58.0 / 12.0), "at the hip line what leaves 50 cm showing");
    EXPECT_NEAR((first.hipStart.y), (27.0), "18 cm down from the top");
    EXPECT((std::abs(first.farStart.x - first.hipStart.x) < 1e-9 && std::abs(first.farStart.y) < 1e-9),
           "from there straight down to the hem");
    double hidden = 0.0;
    for (const EdgeSpan& span : foldedAway(front, front.edge(rect.bottom()))) {
        hidden += (span.to - span.from) * 108.0;
    }
    EXPECT_NEAR((hidden), (58.0), "the hem hides as much as the hip line, and shows 50 cm");

    const auto problem = [&](const char* words) {
        return std::ranges::any_of(evaluate(doc).errors, [&](const Error& error) {
            return error.where == decltype(error.where)(OpId(pleats)) && error.message.contains(words);
        });
    };
    doc.set(pleats, &Pleats::hipWidth, Expr(120_cm));
    EXPECT((problem("more than the cloth")), "the hips cannot be wider than the cloth");
    doc.set(pleats, &Pleats::hipWidth, Expr(0_cm));
    EXPECT((problem("width at the hip")), "a hip line needs its width");
    doc.set(pleats, &Pleats::hipWidth, Expr(50_cm));
    doc.set(pleats, &Pleats::hipDown, Expr(50_cm));
    EXPECT((problem("further across")), "nor can it lie past the hem");
}

TEST_CASE("a box pleat is two knife pleats laid away from each other, with a box between them") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 2_cm, .kind = Pleats::Kind::Box});
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& skirt = result[panel];
    EXPECT_NEAR((skirt.length(rect.top())), (40.0), "each box takes four times its depth");
    REQUIRE(skirt.pleats.size() == 4);
    EXPECT((!skirt.pleats[0].foldAtStart && skirt.pleats[1].foldAtStart), "the two sides of a box fold away from it");
    EXPECT_NEAR((length(linesOf(skirt.pleats[1]).fold[0] - linesOf(skirt.pleats[0]).fold[0])), (4.0), "the box is twice the depth wide");
}

TEST_CASE(
    "an inverted box pleat is two knife pleats laid towards each other: the box between them lies behind, as much cloth and in the same places as a box pleat") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats = doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 2_cm, .kind = Pleats::Kind::Box});
    const Pattern box = evaluate(doc)[panel];
    doc.set(pleats, &Pleats::kind, Pleats::Kind::InvertedBox);
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& skirt = result[panel];
    EXPECT_NEAR((skirt.length(rect.top())), (40.0), "each takes four times its depth, as a box does");
    REQUIRE((skirt.pleats.size() == 4 && box.pleats.size() == 4));
    EXPECT((skirt.pleats[0].foldAtStart && !skirt.pleats[1].foldAtStart), "the two sides fold towards the box");
    bool samePlaces = true;
    for (std::size_t k = 0; k < 4; ++k) {
        samePlaces = samePlaces && length(skirt.pleats[k].start - box.pleats[k].start) < 1e-9 &&
                     length(skirt.pleats[k].end - box.pleats[k].end) < 1e-9;
    }
    EXPECT(samePlaces, "the cloth goes in where a box pleat's does");
    // Folded, a fold lies on the line it is laid on: the two of a box are then 4 cm apart, the box between them.
    EXPECT_NEAR((length(linesOf(skirt.pleats[1]).laidOn[0] - linesOf(skirt.pleats[0]).laidOn[0])), (4.0),
                "the box behind is twice the depth wide");
    EXPECT_NEAR((length(linesOf(skirt.pleats[1]).fold[0] - linesOf(skirt.pleats[0]).fold[0])), (12.0),
                "its folds, flat, are the box and the cloth of both pleats apart");
}

TEST_CASE("inverted box pleats so deep that the folds of two neighbours would lie on each other are a problem that says which depths fit") {
    // 12 cm for each pleat: the cloth in front of two boxes covers a fold from each side, so 3 cm is the deepest.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats = doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .kind = Pleats::Kind::InvertedBox});
    const auto problem = [&] {
        const Result result = evaluate(doc);
        for (const Error& error : result.errors) {
            if (error.where == decltype(error.where)(pleats)) {
                return error.message;
            }
        }
        return std::string();
    };
    EXPECT((problem().empty()), "3 cm deep, the folds of two neighbours just meet");
    doc.set(pleats, &Pleats::depth, 3.5_cm);
    EXPECT((problem().contains("the folds of two neighbours would lie on each other")), "3.5 cm deep they would overlap");
    EXPECT((problem().contains("make them 0.5 to 3 cm deep")), "and the problem says 0.5 to 3 cm fit");
    doc.set(pleats, &Pleats::kind, Pleats::Kind::Box);
    EXPECT((problem().empty()), "a box pleat that deep fits: its folds lie under the box");
}

TEST_CASE("a seam sews a pleated edge as it is folded: only what shows") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 6_cm});
    const PanelId band = doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 24_cm, .height = 4_cm});
    const SeamId seam = doc.add(Seam::between({band, bandRect.bottom()}, {panel, rect.top()}));
    const Result result = evaluate(doc);
    REQUIRE(result[seam].sewn());
    EXPECT_NEAR((result[seam].lengthB), (24.0), "the pleated top, folded, is as long as it was");
    EXPECT_NEAR((result[seam].lengthA), (24.0), "and as long as the band");
    const std::vector<SewnPart>& parts = result[seam].partsB;
    REQUIRE(parts.size() == 3);
    // The top runs from the right to the left, and is walked backwards from the band's start: the left end first.
    EXPECT((parts[0].backwards() && std::abs(parts[0].from - 1.0) < 1e-9 && std::abs(parts[0].to - 42.0 / 48.0) < 1e-9 &&
            std::abs(parts[0].length - 6.0) < 1e-9),
           "the left end first, 6 cm");
    EXPECT((std::abs(parts[1].from - 30.0 / 48.0) < 1e-9 && std::abs(parts[1].to - 18.0 / 48.0) < 1e-9 &&
            std::abs(parts[1].length - 12.0) < 1e-9),
           "the face between the pleats, 12 cm");
    EXPECT((std::abs(parts[2].from - 6.0 / 48.0) < 1e-9 && std::abs(parts[2].to - 0.0) < 1e-9), "then the right end");

    const Pattern& skirt = result[panel];
    EXPECT((foldedAway(skirt, skirt.edge(rect.bottom())).size() == 2), "the side across folds away the same");
    EXPECT((foldedAway(skirt, skirt.edge(rect.left())).empty()), "a side does not");
}

TEST_CASE("a problem the depth can mend says which depths fit, and they do") {
    // The pleated skirt sample's front: half a 72 cm waist, fitted to 110 cm hips 14 cm down.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 36_cm, .height = 45_cm});
    const OpRef<Pleats> pleats = doc.add(
        panel, Pleats{.edge = rect.top(), .count = 12, .depth = 3_cm, .hipDown = 14_cm, .hipWidth = 55_cm, .kind = Pleats::Kind::Box});
    const auto problem = [&] {
        const Result result = evaluate(doc);
        for (const Error& error : result.errors) {
            if (error.where == decltype(error.where)(pleats)) {
                return error.message;
            }
        }
        return std::string();
    };
    EXPECT((problem().contains("make them 0.9 to 1 cm deep")), "12 box pleats 3 cm deep do not fit, and the problem says 0.9 to 1 cm do");
    for (const double depth : {0.9, 1.0}) {
        doc.set(pleats, &Pleats::depth, Expr(depth));
        EXPECT((problem().empty()), std::format("box pleats {} cm deep fit", depth));
    }
    for (const double depth : {0.8, 1.1}) {
        doc.set(pleats, &Pleats::depth, Expr(depth));
        EXPECT((problem().contains("make them 0.9 to 1 cm deep")), std::format("{} cm do not, and say so", depth));
    }

    doc.set(pleats, &Pleats::kind, Pleats::Kind::TowardsEnd);
    doc.set(pleats, &Pleats::count, Expr(6.0));
    doc.set(pleats, &Pleats::depth, Expr(1.2));
    EXPECT((problem().contains("make it less than 50.4 cm, or make them at least 1.6 cm deep")),
           "6 knife pleats 1.2 cm deep are too little cloth for the hips: at least 1.6 cm");
    doc.set(pleats, &Pleats::depth, Expr(1.6));
    EXPECT((problem().empty()), "and 1.6 cm fits");

    doc.set(pleats, &Pleats::kind, Pleats::Kind::Box);
    doc.set(pleats, &Pleats::count, Expr(30.0));
    doc.set(pleats, &Pleats::depth, Expr(1.0));
    EXPECT((problem().contains("no depth fits so many pleats here: make them fewer")), "30 box pleats on 36 cm fit no depth");
}

TEST_CASE(
    "a Pleats layer presses every fold by its angle, hold and opening; a Crease on one fold presses that fold its own way, and one on a pleat that is gone says so") {
    // A front 24 cm wide and 20 cm long with 4 knife pleats 2 cm deep.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats = doc.add(panel, Pleats{.edge = rect.top(), .count = 4, .depth = 2_cm});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    REQUIRE(result[panel].pleats.size() == 4);
    for (const Pleat& pleat : result[panel].pleats) {
        EXPECT((pleat.pressed[0] == Fold{-180.0, 1.0, 0.0} && pleat.pressed[1] == Fold{180.0, 1.0, 0.0} && !pleat.creased[0] &&
                !pleat.creased[1]),
               "as made, each fold is folded flat and held: the fold that shows towards the back, the inner one towards the front");
    }
    // Numbered from the edge's start, whichever way the pleats are laid.
    const Vec2 edgeStart = result[panel].position(rect.topRight());
    for (std::size_t k = 0; k < 4; ++k) {
        const Pleat& pleat = result[panel].pleats[k];
        EXPECT((pleat.folds[0] == pleats.fold(static_cast<uint16_t>(k + 1)) &&
                pleat.folds[1] == pleats.innerFold(static_cast<uint16_t>(k + 1))),
               "a pleat's two folds have its number in their names");
        EXPECT((k == 0 || length(pleat.start - edgeStart) > length(result[panel].pleats[k - 1].start - edgeStart)),
               "counted from the edge's start");
    }

    doc.set(pleats, &Pleats::angle, Expr(150.0));
    doc.set(pleats, &Pleats::hold, Expr(0.5));
    doc.set(pleats, &Pleats::opens, Expr(60.0));
    result = evaluate(doc);
    REQUIRE(result.ok());
    for (const Pleat& pleat : result[panel].pleats) {
        EXPECT((pleat.pressed[0] == Fold{-150.0, 0.5, 60.0} && pleat.pressed[1] == Fold{150.0, 0.5, 60.0}),
               "the layer's angle, hold and opening press every fold, each the way it turns");
        const PleatLines lines = linesOf(pleat);
        EXPECT_NEAR((foldAngleAt(pleat, 0, lines.fold[0])), (-150.0), "150 degrees at the pleated edge");
        EXPECT_NEAR((foldAngleAt(pleat, 0, lines.fold[2])), (-90.0), "60 less at the side across");
        EXPECT_NEAR((foldAngleAt(pleat, 1, (lines.inner[0] + lines.inner[2]) * 0.5)), (120.0), "and halfway between, half way down");
    }

    // The third pleat's fold a right angle, firmly: the others stay as the layer says.
    const OpRef<Crease> own = doc.add(panel, Crease{.line = pleats.fold(3), .angle = 90_deg});
    result = evaluate(doc);
    REQUIRE(result.ok());
    for (std::size_t k = 0; k < 4; ++k) {
        const Pleat& pleat = result[panel].pleats[k];
        if (k == 2) {
            EXPECT((pleat.pressed[0] == Fold{-90.0, 1.0, 0.0} && pleat.creased[0]),
                   "a Crease on a fold presses it by its own numbers, the way the pleat turns it");
        } else {
            EXPECT((pleat.pressed[0] == Fold{-150.0, 0.5, 60.0} && !pleat.creased[0]), "the other folds are the layer's");
        }
        EXPECT((pleat.pressed[1] == Fold{150.0, 0.5, 60.0} && !pleat.creased[1]), "and so is every inner fold");
    }
    doc.set(own, &Crease::angle, Expr(-120.0));
    EXPECT_NEAR((evaluate(doc)[panel].pleats[2].pressed[0].angle), (-120.0), "only the size of its angle counts");
    doc.set(pleats, &Pleats::angle, Expr(180.0));
    EXPECT_NEAR((evaluate(doc)[panel].pleats[2].pressed[0].angle), (-120.0), "and it stays when the layer's angle changes");
    EXPECT_NEAR((evaluate(doc)[panel].length(rect.top())), (40.0), "the pattern is as it was: 24 cm and four pleats of 4 cm");

    // Mirrored, the image of the third pleat has its crease too.
    const OpRef<Mirror> mirror = doc.add(panel, Mirror{.across = rect.left()});
    result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT((std::ranges::count_if(result[panel].pleats, [](const Pleat& pleat) { return pleat.creased[0]; }) == 2),
           "a mirror's image of the fold is creased as the fold is");
    doc.remove(mirror);

    doc.set(pleats, &Pleats::count, Expr(2.0));
    result = evaluate(doc);
    EXPECT((result.failed(own.id) && !result.failed(pleats.id)),
           "with two pleats the third is gone: the crease says so, and the pleats are made");
    EXPECT((std::ranges::any_of(result.errors,
                                [](const Error& error) { return error.message.contains("Give that layer more pleats again"); })),
           "and says what to do");
    doc.set(pleats, &Pleats::count, Expr(4.0));
    result = evaluate(doc);
    EXPECT((result.ok() && result[panel].pleats[2].creased[0]), "with four again the crease is back on its fold");
}

TEST_CASE("pleats that cannot be made say why, and change nothing") {
    const auto problem = [](const Document& doc, OpId layer, const char* words) {
        const Result result = evaluate(doc);
        for (const Error& error : result.errors) {
            if (error.where == decltype(error.where)(layer) && error.message.contains(words)) {
                return true;
            }
        }
        return false;
    };
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> half = doc.add(panel, Pleats{.edge = rect.top(), .count = 2.5, .depth = 3_cm});
    EXPECT((problem(doc, half, "whole number")), "a count of pleats is whole");
    doc.set(half, &Pleats::count, Expr(2.0));
    doc.set(half, &Pleats::kind, Pleats::Kind::Box);
    doc.set(half, &Pleats::depth, Expr(6_cm));
    EXPECT((problem(doc, half, "boxes are wider than the room each pleat has: make them 0.5 to 5.5 cm deep")),
           "boxes wider than their room, with the depths that fit");
    EXPECT_NEAR((evaluate(doc)[panel].length(rect.top())), (24.0), "and the panel stays as it was");
    // A mesh as fine as folds a few millimetres apart takes minutes to drape: the window stopped answering.
    doc.set(half, &Pleats::kind, Pleats::Kind::TowardsEnd);
    doc.set(half, &Pleats::depth, Expr(0.2));
    EXPECT((problem(doc, half, "at least 0.5 cm deep")), "a pleat is at least 0.5 cm deep");
    doc.set(half, &Pleats::depth, Expr(3_cm));
    doc.set(half, &Pleats::count, Expr(30.0));
    EXPECT((problem(doc, half, "at least 1 cm must: make the pleats fewer")), "at least 1 cm of cloth shows between two folds");
    doc.set(half, &Pleats::count, Expr(2.0));
    doc.set(half, &Pleats::hipDown, Expr(10_cm));
    doc.set(half, &Pleats::hipWidth, Expr(1.5));
    EXPECT((problem(doc, half, "at the hip line only 0.75 cm")), "and at the hip line");
    doc.set(half, &Pleats::hipWidth, Expr(20_cm));
    EXPECT((!evaluate(doc).failed(half.id)), "wide enough there, it works");
    doc.remove(half);

    const OpRef<Curve> curved = doc.add(panel, Curve{.edge = rect.bottom(), .bulge = 3_cm});
    const OpRef<Pleats> onCurve = doc.add(panel, Pleats{.edge = rect.bottom(), .count = 2, .depth = 3_cm});
    EXPECT((problem(doc, onCurve, "must curve into its panel")), "not on an edge that bulges out of its panel");
    const OpRef<Pleats> acrossCurve = doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    EXPECT((problem(doc, acrossCurve, "parallel")), "nor where the side across is curved");
    doc.remove(curved);
    EXPECT((!evaluate(doc).failed(acrossCurve.id)), "with the side straight again, it works");
}

TEST_CASE("pleats are mirrored and flipped with their panel, and a cut keeps those still on the outline") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "half"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm});
    doc.add(panel, Mirror{.across = rect.right()});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    REQUIRE(result[panel].pleats.size() == 4);
    EXPECT((result[panel].pleats[2].start.x > 24.0 && std::abs(result[panel].pleats[2].start.x - 30.0) < 1e-9),
           "the mirror's image has the drawn half's pleats, on its own side");

    const PanelId twin = doc.add(Panel{.name = "twin"});
    doc.add(twin, Instance{.source = panel, .mirrored = true});
    result = evaluate(doc);
    EXPECT((result[twin].pleats.size() == 4 && result[twin].pleats[0].start.x == -result[panel].pleats[0].start.x),
           "a mirrored instance has them flipped");

    const PanelId shorter = doc.add(Panel{.name = "shorter"});
    const OpRef<Rect> body = doc.add(shorter, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(shorter, Pleats{.edge = body.top(), .count = 2, .depth = 3_cm});
    const LineOnEdges hem = lineOnEdges(doc, shorter, {body.left(), 0.5}, {body.right(), 0.5});
    doc.add(shorter, Cut{.along = hem.line.line(), .keep = Cut::Side::Left});
    result = evaluate(doc);
    REQUIRE(result.ok());
    REQUIRE(result[shorter].pleats.size() == 2);
    EXPECT_NEAR((result[shorter].pleats[0].farStart.y), (10.0), "a cut across the pleats shortens their lines to it");
}

namespace {

// Whether an edge is `hem`, or a piece truing made of it.
bool pieceOf(const EdgeRef& edge,
             const EdgeRef& hem) {
    if (edge.op != hem.op || edge.role != hem.role || edge.via.size() < hem.via.size()) {
        return false;
    }
    for (std::size_t i = 0; i < edge.via.size(); ++i) {
        if (edge.via[i] != (i < hem.via.size() ? hem.via[i] : hem.op)) {
            return false;
        }
    }
    return true;
}

// Whether the place on the outline nearest a point is on `hem` and folded away by the pleats.
bool foldedAwayAt(const Pattern& pattern,
                  const EdgeRef& hem,
                  Vec2 point) {
    const std::optional<OutlinePoint> on = nearestOnOutline(pattern, point);
    if (!on || !pieceOf(on->edge, hem)) {
        return false;
    }
    const double at = fractionAlong(pattern, pattern.edge(on->edge), on->position);
    return std::ranges::any_of(foldedAway(pattern, pattern.edge(on->edge)),
                               [&](const EdgeSpan& span) { return at > span.from - 1e-9 && at < span.to + 1e-9; });
}

// Whether every line of a pattern's pleats runs inside it, square to the top below the hip line,
// and ends on `hem` (or a piece of it), which folds away the stretch between each pleat's lines.
bool pleatLinesEndOn(const Pattern& pattern,
                     const EdgeRef& hem) {
    if (pattern.pleats.empty()) {
        return false;
    }
    for (const Pleat& pleat : pattern.pleats) {
        const PleatLines lines = linesOf(pleat);
        for (const std::array<Vec2, 3>& line : {lines.fold, lines.inner, lines.laidOn}) {
            const std::optional<OutlinePoint> end = nearestOnOutline(pattern, line[2]);
            if (!end || !pieceOf(end->edge, hem) || length(end->position - line[2]) > 1e-6) {
                return false;
            }
            if (std::abs(line[2].x - line[1].x) > 1e-9 || !encloses(pattern, (line[1] + line[2]) * 0.5)) {
                return false;
            }
        }
        if (!foldedAwayAt(pattern, hem, (pleat.farStart + pleat.farMiddle) * 0.5) ||
            !foldedAwayAt(pattern, hem, (pleat.farMiddle + pleat.farEnd) * 0.5)) {
            return false;
        }
    }
    return true;
}

}  // namespace

TEST_CASE("pleats follow a cut, a curve or a length set after them: every pleat line ends on the outline") {
    // 24 cm wide and 20 cm high, two pleats 3 cm deep fitted to 30 cm 8 cm down, at y = 12.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    const auto failed = [&](OpId op) { return evaluate(doc).failed(op); };

    // A hem cut on a slant, from 5 cm up on the left to 10 cm up on the right.
    const LineOnEdges slant = lineOnEdges(doc, panel, {rect.left(), 0.75}, {rect.right(), 0.5});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = slant.line.line(), .keep = Cut::Side::Left});
    const Result result = evaluate(doc);
    REQUIRE(!failed(cut.id));
    EXPECT((result[panel].pleats.size() == 2 && pleatLinesEndOn(result[panel], cut.edge())),
           "after a slanted cut across the hem, every pleat line ends on the cut");
    for (const OpId op : {OpId(cut), OpId(slant.line), OpId(slant.first), OpId(slant.second)}) {
        doc.remove(op);
    }

    const OpRef<Curve> curve = doc.add(panel, Curve{.edge = rect.bottom(), .bulge = 3_cm});
    REQUIRE(!failed(curve.id));
    EXPECT((pleatLinesEndOn(evaluate(doc)[panel], rect.bottom())), "on a hem curved out, every pleat line goes on to the curve");
    doc.set(curve, &Curve::bulge, Expr(-3_cm));
    REQUIRE(!failed(curve.id));
    EXPECT((pleatLinesEndOn(evaluate(doc)[panel], rect.bottom())), "on a hem curved in, every pleat line ends where it meets the curve");
    doc.remove(curve);

    const OpRef<SetLength> side = doc.add(panel, SetLength{.edge = rect.right(), .length = 15_cm, .keeping = SetLength::Keeping::End});
    REQUIRE(!failed(side.id));
    EXPECT((pleatLinesEndOn(evaluate(doc)[panel], rect.bottom())),
           "with the side made shorter from the hem, every pleat line ends on the hem");
}

// #308
TEST_CASE(
    "a hem cut or curved after pressed pleats is trued: with the pleats folded it is one line, and every layer of a pleat ends on it") {
    // 24 cm wide and 20 cm high, two pleats 3 cm deep fitted to 30 cm 8 cm down: below the hip line each
    // pleat is 3 cm wide, and the hem is cut from 5 cm up on the left to 10 cm up on the right.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    EXPECT((evaluate(doc)[panel].edges.size() == 4), "a straight hem across is left one edge");
    const LineOnEdges slant = lineOnEdges(doc, panel, {rect.left(), 0.75}, {rect.right(), 0.5});
    const OpRef<Cut> cut = doc.add(panel, Cut{.along = slant.line.line(), .keep = Cut::Side::Left});
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& skirt = result[panel];
    REQUIRE(skirt.pleats.size() == 2);

    // Folded, a place moves back along the edge by the width of each pleat before it.
    const Vec2 along = normalized(skirt.pleats[0].end - skirt.pleats[0].start);
    const double wide = dot(skirt.pleats[0].hipEnd - skirt.pleats[0].hipStart, along);
    const auto folded = [&](Vec2 p, double before) { return Vec2{dot(p, along) - before * wide, p.y}; };
    std::vector<Vec2> hem{folded(skirt.position(slant.first.corner()), 0.0), folded(skirt.position(slant.second.corner()), 0.0)};
    for (Vec2& end : hem) {
        for (const Pleat& pleat : skirt.pleats) {
            if (dot(pleat.hipEnd, along) <= end.x + 1e-9) {
                end.x -= wide;
            }
        }
    }
    for (std::size_t k = 0; k < skirt.pleats.size(); ++k) {
        hem.push_back(folded(skirt.pleats[k].farStart, static_cast<double>(k)));
    }
    double off = 0.0;
    for (const Vec2 p : hem) {
        off = std::max(off, std::abs(cross(normalized(hem[1] - hem[0]), p - hem[0])));
    }
    EXPECT(off < 1e-6, "folded, the cut hem is one straight line from side to side, through where each pleat's fold ends");
    for (const Pleat& pleat : skirt.pleats) {
        EXPECT_NEAR((pleat.farStart.y), (pleat.farEnd.y), "a pleat's visible fold and the line it is laid on end together");
    }
    EXPECT((std::abs(skirt.pleats[0].farMiddle.y - skirt.pleats[0].farStart.y) > 0.1),
           "the layer under the face ends lower or higher than the fold: the flat hem zigzags");
    EXPECT_NEAR((length(skirt.position(slant.first.corner()) - skirt.position(rect.topLeft()))), (15.0),
                "the left side keeps the length the cut gave it");
    EXPECT_NEAR((length(skirt.position(slant.second.corner()) - skirt.position(rect.topRight()))), (10.0),
                "and so does the right: what is sewn to them still fits");
    EXPECT(pleatLinesEndOn(skirt, cut.edge()), "every pleat line ends on the trued hem, which folds away the stretch between them");
    for (const OpId op : {OpId(cut), OpId(slant.line), OpId(slant.first), OpId(slant.second)}) {
        doc.remove(op);
    }

    doc.add(panel, Curve{.edge = rect.bottom(), .bulge = 3_cm});
    const Pattern curved = evaluate(doc)[panel];
    for (const Pleat& pleat : curved.pleats) {
        EXPECT_NEAR((pleat.farStart.y), (pleat.farEnd.y), "on a hem curved after them too");
    }
}

// #228
TEST_CASE(
    "a line drawn across pressed pleats below the hip line is trued as a hem is: folded it is the line drawn, every layer of a pleat marked on it; one above the hip line is left as drawn") {
    // 24 cm wide and 20 cm high, two pleats 3 cm deep fitted to 30 cm 8 cm down, at y = 12: a ribbon's line
    // from 5 cm up on the left to 10 cm up on the right.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    const LineOnEdges ribbon = lineOnEdges(doc, panel, {rect.left(), 0.75}, {rect.right(), 0.5});
    const LineOnEdges high = lineOnEdges(doc, panel, {rect.left(), 0.2}, {rect.right(), 0.7});
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const Pattern& skirt = result[panel];
    REQUIRE(skirt.pleats.size() == 2);
    const InternalLine& line = skirt.line(ribbon.line.line());
    REQUIRE(line.flat.size() > 2);
    EXPECT((length(line.flat.front() - line.start) < 1e-9 && length(line.flat.back() - line.end) < 1e-9),
           "the trued line keeps its ends on the sides");
    EXPECT((linePoints(line) == line.flat), "and is drawn where it lies on the flat panel");

    // How high the flat line is where it meets one of a pleat's lines below the hip line.
    const auto heightAt = [&](double x) {
        std::optional<double> y;
        for (const Vec2 p : line.flat) {
            if (std::abs(p.x - x) < 1e-6) {
                y = p.y;
            }
        }
        return y;
    };
    // Folded, a place moves back along the edge by the width of each pleat before it.
    const Vec2 along = normalized(skirt.pleats[0].end - skirt.pleats[0].start);
    const double wide = dot(skirt.pleats[0].hipEnd - skirt.pleats[0].hipStart, along);
    const auto folded = [&](Vec2 p, double before) { return Vec2{dot(p, along) - before * wide, p.y}; };
    std::vector<Vec2> worn{folded(line.start, 0.0), folded(line.end, 0.0)};
    for (Vec2& end : worn) {
        for (const Pleat& pleat : skirt.pleats) {
            if (dot(pleat.hipEnd, along) <= end.x + 1e-9) {
                end.x -= wide;
            }
        }
    }
    for (std::size_t k = 0; k < skirt.pleats.size(); ++k) {
        const PleatLines lines = linesOf(skirt.pleats[k]);
        const std::optional<double> fold = heightAt(lines.fold[2].x);
        const std::optional<double> inner = heightAt(lines.inner[2].x);
        const std::optional<double> laidOn = heightAt(lines.laidOn[2].x);
        REQUIRE((fold && inner && laidOn));
        EXPECT_NEAR((*fold), (*laidOn), "a pleat's visible fold and the line it is laid on are marked as high");
        EXPECT((std::abs(*inner - *fold) > 0.1), "the layer under the face is marked lower or higher: the flat line zigzags");
        const Vec2 start = skirt.pleats[k].farStart;
        worn.push_back(folded({start.x, heightAt(start.x).value_or(0.0)}, static_cast<double>(k)));
    }
    double off = 0.0;
    for (const Vec2 p : worn) {
        off = std::max(off, std::abs(cross(normalized(worn[1] - worn[0]), p - worn[0])));
    }
    EXPECT(off < 1e-6, "folded, the line is the straight line drawn from side to side, through where it meets each pleat's fold");
    EXPECT((skirt.line(high.line.line()).flat.empty()),
           "a line that crosses the pleats above the hip line, where they slant, is left as drawn");
}

TEST_CASE("a layer after the pleats that moves their edge is refused, and says to put it above the Pleats layer") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 24_cm, .height = 20_cm});
    doc.add(panel, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .hipDown = 8_cm, .hipWidth = 30_cm});
    const Pattern pleated = evaluate(doc)[panel];
    const auto refused = [&](OpId op) {
        const Result result = evaluate(doc);
        const bool said = std::ranges::any_of(result.errors, [&](const auto& error) {
            return error.where == decltype(error.where)(op) && error.message.contains("above the Pleats layer");
        });
        return said && result[panel].pleats == pleated.pleats;
    };

    const OpRef<SetLength> side = doc.add(panel, SetLength{.edge = rect.right(), .length = 15_cm});
    EXPECT((refused(side)), "a length set on the side from its middle moves the pleated top: refused, the pleats as they were");
    doc.remove(side);
    const OpRef<Curve> top = doc.add(panel, Curve{.edge = rect.top(), .bulge = 2_cm});
    EXPECT((refused(top)), "a curve on the pleated top is refused");
}

namespace {

// The pleats one layer made, in order along its edge.
std::vector<Pleat> pleatsOf(const Pattern& pattern,
                            OpId layer) {
    std::vector<Pleat> made;
    for (const Pleat& pleat : pattern.pleats) {
        if (pleat.layer == layer) {
            made.push_back(pleat);
        }
    }
    return made;
}

bool near(Vec2 a,
          Vec2 b) {
    return length(a - b) < 1e-6;
}

// How much of an edge shows with its pleats folded, in cm.
double showing(const Pattern& pattern,
               const EdgeRef& name) {
    double hidden = 0.0;
    for (const EdgeSpan& span : foldedAway(pattern, pattern.edge(name))) {
        hidden += span.to - span.from;
    }
    return pattern.length(name) * (1.0 - hidden);
}

}  // namespace

TEST_CASE(
    "a panel split along a plain line down a pleat's inner fold leaves the pleat to both pieces, each with the lines on its side, and they fold as the whole did") {
    Document doc;
    const PanelId whole = doc.add(Panel{.name = "whole"});
    const OpRef<Rect> rect = doc.add(whole, Rect{.width = 24_cm, .height = 40_cm});
    const OpRef<Pleats> pleats = doc.add(whole, Pleats{.edge = rect.top(), .count = 4, .depth = 3_cm, .hipDown = 15_cm, .hipWidth = 30_cm});
    const Result unsplit = evaluate(doc);
    REQUIRE(unsplit.ok());

    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> same = doc.add(left, Rect{.width = 24_cm, .height = 40_cm});
    const OpRef<Pleats> samePleats =
        doc.add(left, Pleats{.edge = same.top(), .count = 4, .depth = 3_cm, .hipDown = 15_cm, .hipWidth = 30_cm});
    // Each pleat takes as much of the top, so the second's inner fold is 1.5 / 4 along it; it runs straight down,
    // the hip line taking as much from either side of it.
    const OpRef<AddPoint> top = doc.add(left, AddPoint{.at = {same.top(), 1.5 / 4.0}});
    const OpRef<Line> seam = doc.add(left, Line{.from = top.corner(), .angle = 270_deg});
    const OpRef<Cut> cut = doc.add(left, Cut{.along = seam.line(), .keep = Cut::Side::Right});
    const PanelId right = doc.add(Panel{.name = "right"});
    doc.add(right, Offcut{.of = cut});

    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const std::vector<Pleat> kept = pleatsOf(result[left], samePleats.id);
    const std::vector<Pleat> off = pleatsOf(result[right], samePleats.id);
    EXPECT((kept.size() == 4), "each piece has the four pleats, to fold as the whole does");
    EXPECT((off.size() == 4), "the offcut too");
    const auto lines = [](const std::vector<Pleat>& in) {
        std::size_t count = 0;
        for (const Pleat& pleat : in) {
            count += static_cast<std::size_t>(std::ranges::count(pleat.lines, true));
        }
        return count;
    };
    EXPECT((lines(kept) + lines(off) == 13), "but only the lines on its side: the twelve, the inner fold the cut runs along in both");
    EXPECT((kept[1].lines[1] && off[1].lines[1] && std::ranges::count(kept[1].lines, true) == 2 &&
            std::ranges::count(off[1].lines, true) == 2),
           "the second pleat is cut through, at its inner fold");
    const PleatLines second = linesOf(pleatsOf(unsplit[whole], pleats.id)[1]);
    EXPECT((near(linesOf(kept[1]).inner[2], second.inner[2]) && near(linesOf(off[1]).inner[2], second.inner[2])),
           "in both pieces the inner fold the cut runs along reaches the hem as the whole's does");
    EXPECT_NEAR((result[left].length(cut.edge())), (40.0), "the cut runs straight from the top to the hem");
    EXPECT_NEAR((result[left].length(top.after(same.top())) + result[right].length(same.top())), (unsplit[whole].length(rect.top())),
                "the two tops are the whole's cloth");
    EXPECT_NEAR((showing(result[left], top.after(same.top())) + showing(result[right], same.top())), (24.0),
                "and show as much as its top does with the pleats folded");
    EXPECT_NEAR((showing(result[left], same.bottom()) + showing(result[right], same.bottom())), (30.0),
                "as their hems do with the hip line's width");
    EXPECT((foldedAway(result[left], result[left].edge(cut.edge())).empty() &&
            foldedAway(result[right], result[right].edge(cut.edge())).empty()),
           "the cut is a side: none of it is folded away, and the pieces are sewn together all along it");
}
