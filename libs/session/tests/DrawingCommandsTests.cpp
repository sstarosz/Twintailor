#include <cmath>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Editor.h"
#include "twintailor/session/Locks.h"
#include "twintailor/session/TableSeams.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

template <class T>
std::size_t layers(const Document& doc,
                   PanelId panel) {
    std::size_t n = 0;
    for (const OpId op : doc.operations(panel)) {
        n += std::holds_alternative<T>(doc.get(op));
    }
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

}  // namespace

TEST_CASE("a new panel is added with its starting shape and the first free name of its kind") {
    Editor editor;
    const auto first = editor.run(AddPanel{.shape = Rect{.width = 20_cm, .height = 10_cm}, .at = {5, 6}});
    const auto second = editor.run(AddPanel{.shape = Rect{.width = 20_cm, .height = 10_cm}, .at = {50, 6}});
    const auto round = editor.run(AddPanel{.shape = Circle{.radius = 10_cm}, .at = {}});
    const auto skirt =
        editor.run(AddPanel{.shape = RingSector{.innerLength = 60_cm, .sweep = 180_deg, .depth = 40_cm}, .at = {}, .name = "flounce"});
    REQUIRE((first && second && round && skirt));
    const Document& doc = editor.document();
    EXPECT((doc.get(first->panel).name == "panel1" && doc.get(second->panel).name == "panel2" && doc.get(round->panel).name == "circle1"),
           "numbered by kind");
    EXPECT((doc.get(skirt->panel).name == "flounce"), "or named as asked");
    EXPECT((doc.get(first->panel).at.x == 5.0 && editor.shapes()[first->panel].length(OpRef<Rect>(first->shape).bottom()) == 20.0),
           "where and as big as asked");
    EXPECT((editor.undo() && editor.document().panels().size() == 3), "each is one undo step");
}

TEST_CASE("a new ring is named ring1, as its tool and its layer call it") {
    Editor editor;
    const auto ring = editor.run(AddPanel{.shape = RingSector{.innerLength = 60_cm, .sweep = 360_deg, .depth = 40_cm}, .at = {}});
    REQUIRE(ring);
    EXPECT((editor.document().get(ring->panel).name == "ring1"), "a ring is called a ring");
}

TEST_CASE("an operation on the table that is refused adds no layer: a line over a ring's hole") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "ring"});
    const OpRef<RingSector> ring = doc.add(panel, RingSector{.innerLength = 60_cm, .sweep = 360_deg, .depth = 20_cm});
    Editor editor(doc);
    const std::size_t layers = editor.document().operations(panel).size();
    const auto across = editor.run(AddLine{panel, EdgePoint{ring.outer(), 0.25}, EdgePoint{ring.outer(), 0.75}});
    EXPECT((!across.has_value() && !across.error().empty()), "a line from one side of the ring to the other is refused, with why");
    EXPECT((editor.document().operations(panel).size() == layers && editor.shapes().errors.empty()),
           "and adds no layer: no point, no line, no problem");
    const auto beside = editor.run(AddLine{panel, EdgePoint{ring.outer(), 0.1}, EdgePoint{ring.outer(), 0.2}});
    EXPECT((beside.has_value()), "a line beside the hole is drawn");
}

TEST_CASE("an edge is made a free curve that starts as it is drawn; it is made one once") {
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

TEST_CASE("a curve's handle is moved by as much on the table; the preview of a drag says how far in all") {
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
    EXPECT((*asNumber(editor.document().get(curved->curve).startHandle.y) == was - 5.0),
           "under a Scale twice as tall, 4 cm is 2 cm of offset");

    const auto none = editor.run(MoveCurveHandle{start.panel, start.rect.top(), false, {1, 0}});
    EXPECT((!none && !none.error().empty()), "an edge that is no curve has no handle to move, and it says so");
}

// #96
TEST_CASE("a corner is added on the drawn side of a symmetric panel; a seam over the edge stays one, over both parts") {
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
    const double side = editor.shapes()[half.panel].length(half.rect.right()) +
                        editor.shapes()[half.panel].length(OpRef<AddPoint>(sewn->corner.op).after(half.rect.right()));
    EXPECT((point.at.edge == half.rect.right() && point.measured == AddPoint::Measured::FromEnd),
           "on the original edge, which runs the other way: nearer its end");
    EXPECT_NEAR((*asNumber(point.at.along)), (side * 0.25), "a quarter of the edge from it, in cm");
    const EdgeRef after = OpRef<AddPoint>(sewn->corner.op).after(half.rect.right());
    REQUIRE(editor.document().seams().size() == 1);
    const Seam& whole = editor.document().get(seam);
    EXPECT((whole.a.size() == 1 && whole.a.front().from == OnEdge{half.rect.right(), 0.0} && whole.a.front().to == OnEdge{after, 1.0}),
           "it sews from the start of the part before the corner to the end of the part after it");
    EXPECT_NEAR(editor.shapes()[seam].lengthA, 20.0, "20 cm");
    EXPECT_NEAR(editor.shapes()[seam].lengthB, 20.0, "to 20 cm of the other panel's edge");
    EXPECT((editor.undo() && editor.document().seams().size() == 1 && editor.document().get(seam) == half.doc.get(seam)),
           "one undo takes the corner and the change of the seam back");
}

// #100
TEST_CASE(
    "a dart added 9 cm along a waist sewn to a band is 2 cm wide and 10 cm deep, its legs are sewn to each other, and the waist seam is divided at it; one undo takes all back") {
    // A skirt's back, 40 cm at the waist, and its band of 38 cm: the dart takes up the 2 cm.
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> body = doc.add(back, Rect{.width = 40_cm, .height = 30_cm});
    const PanelId band = doc.add(Panel{.name = "band", .at = {0, 40}});
    const OpRef<Rect> strip = doc.add(band, Rect{.width = 38_cm, .height = 4_cm});
    const SeamId waist = doc.add(Seam::between({back, body.top()}, {band, strip.bottom()}));
    Editor editor(doc);
    const auto added = editor.run(AddDart{back, {body.top(), Expr(9.02 / 40.0)}});
    REQUIRE(added.has_value());
    const OpRef<Dart> dart = added->dart;
    const Dart& made = editor.document().get(dart);
    EXPECT((made.at.edge == body.top() && made.measured == AddPoint::Measured::FromStart && asNumber(made.at.along) == 9.0),
           "its middle is 9 cm from the corner it is nearer to, to a tenth of a centimetre");
    EXPECT(
        (asNumber(made.width) == 2.0 && asNumber(made.height) == 10.0 && asNumber(made.depth) == 0.0 && made.legs == Dart::Legs::Straight),
        "2 cm wide and 10 cm high, with straight legs");
    EXPECT((editor.shapes().ok()), "with no problem");

    REQUIRE(editor.document().seams().size() == 3);
    const std::vector<SeamId> seams = editor.document().seams();
    const Seam& first = editor.document().get(seams[0]);
    const Seam& second = editor.document().get(seams[1]);
    const Seam& legs = editor.document().get(seams[2]);
    EXPECT((seams[0] == waist && first.a.size() == 1 && first.a.front().from == OnEdge{body.top(), 0.0} &&
            first.a.front().to == OnEdge{body.top(), 1.0}),
           "the waist seam sews the waist before the dart");
    EXPECT((second.a.size() == 1 && second.a.front().from == OnEdge{dart.after(body.top()), 0.0} &&
            second.a.front().to == OnEdge{dart.after(body.top()), 1.0}),
           "a second seam sews the waist after it");
    EXPECT_NEAR(editor.shapes()[seams[0]].lengthA, 8.0, "the first sews 8 cm of waist");
    EXPECT_NEAR(editor.shapes()[seams[0]].lengthB, 8.0, "to 8 cm of the band");
    EXPECT_NEAR(editor.shapes()[seams[1]].lengthA, 30.0, "the second 30 cm");
    EXPECT_NEAR(editor.shapes()[seams[1]].lengthB, 30.0, "to the 30 cm that is left of the band: no leg of the dart is sewn to it");
    EXPECT((legs.a.size() == 1 && legs.a.front() == SeamStretch::whole({back, dart.firstLeg()}) &&
            legs.b.front() == SeamStretch::whole({back, dart.secondLeg()}, false)),
           "the third sews the first leg to the second, from the waist to the tip");
    EXPECT((editor.shapes()[seams[2]].sewn()), "it can be sewn");
    EXPECT_NEAR(editor.shapes()[seams[2]].lengthA, std::hypot(1.0, 10.0), "along the whole leg");
    EXPECT_NEAR(editor.shapes()[seams[2]].lengthB, editor.shapes()[seams[2]].lengthA, "to as much of the other");

    REQUIRE(editor.run(SetDartLegs{dart, Dart::Legs::Convex}));
    EXPECT((editor.document().get(dart).legs == Dart::Legs::Convex && editor.shapes()[seams[2]].lengthA > std::hypot(1.0, 10.0)),
           "made convex, its legs are longer, and still sewn");
    REQUIRE(editor.run(SetField{OperationField{dart, FieldId{4}}, Expr(0.4_cm)}));
    REQUIRE(editor.run(SetDartLegs{dart, Dart::Legs::Concave}));
    EXPECT((asNumber(editor.document().get(dart).bow) == 0.25 && editor.shapes().ok()),
           "made concave with a bow of 0.4 cm, its bow is 0.25 cm: the most its legs can bow without crossing");
    EXPECT((editor.undo() && editor.undo()), "(taken back)");
    EXPECT((editor.undo() && editor.undo() && editor.document().seams().size() == 1 && editor.document().get(waist) == doc.get(waist) &&
            editor.document().operations(back).size() == 1),
           "one undo takes the dart, its seam and the division of the waist seam back");
}

TEST_CASE(
    "a dart added near a corner keeps the room it needs; on a short edge it is narrower; on the image of a mirrored edge it goes on the drawn half, and both halves' legs are sewn") {
    Half half;  // 10 by 20 cm, mirrored across its left edge
    Editor editor(half.doc);
    const auto added = editor.run(AddDart{half.panel, {half.fold.image(half.rect.top()), Expr(0.98)}});
    REQUIRE(added.has_value());
    const Dart& made = editor.document().get(added->dart);
    EXPECT((made.at.edge == half.rect.top() && editor.shapes().ok()), "it is a dart of the drawn top, with no problem");
    EXPECT((asNumber(made.width) == 2.0 && asNumber(made.at.along) == 1.1),
           "clicked 0.2 cm from the corner, its middle is 1.1 cm from it: half its width and a millimetre");
    EXPECT((editor.document().seams().size() == 2 && editor.shapes()[editor.document().seams()[0]].sewn() &&
            editor.shapes()[editor.document().seams()[1]].sewn()),
           "the legs of the drawn dart are sewn, and those of its image");

    const PanelId tab = editor.run(AddPanel{.shape = Rect{.width = 2_cm, .height = 6_cm}, .at = {30, 0}, .name = "tab"})->panel;
    const OpRef<Rect> small(editor.document().operations(tab).front());
    const auto narrow = editor.run(AddDart{tab, {small.top(), Expr(0.5)}});
    REQUIRE(narrow.has_value());
    EXPECT((asNumber(editor.document().get(narrow->dart).width) == 0.5 && asNumber(editor.document().get(narrow->dart).height) == 2.5 &&
            editor.shapes().ok()),
           "on an edge of 2 cm it is 0.5 cm wide and 2.5 cm high");
}

TEST_CASE(
    "a dart put inside a panel is a diamond measured from the edge under it, its legs sewn from the tail to the tip; a seam over that edge stays one seam, which passes its foot") {
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> body = doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
    const PanelId facing = doc.add(Panel{.name = "facing", .at = {0, -10}});
    const OpRef<Rect> strip = doc.add(facing, Rect{.width = 40_cm, .height = 4_cm});
    const SeamId hem = doc.add(Seam::between({back, body.bottom()}, {facing, strip.top()}));
    Editor editor(doc);

    const Pattern& plain = editor.shapes()[back];
    const std::optional<DartFoot> under = dartFootFor(plain, {10.02, 20.04});
    REQUIRE(under.has_value());
    EXPECT((under->foot.edge == body.bottom() && length(under->foot.position - Vec2{10.02, 0.0}) < 1e-6),
           "a place 20 cm over the hem is measured from the hem, square under it");
    EXPECT_NEAR(under->fromEdge, 20.04, "that far in");
    EXPECT((dartFootFor(plain, {10.0, 45.0})->foot.edge == body.top()), "a place nearer the top from the top");
    EXPECT((dartFootFor(plain, {1.0, 20.0})->foot.edge == body.bottom()),
           "a place 1 cm from the side all the same from the hem: the dart stands upright, along the grain");
    // A shoulder that slopes 14 degrees, as a shirt's: the top's right end 10 cm lower.
    Document shirt;
    const PanelId sloped = shirt.add(Panel{.name = "sloped"});
    const OpRef<Rect> half = shirt.add(sloped, Rect{.width = 40_cm, .height = 50_cm});
    shirt.add(sloped, AdjustPoint{.corner = half.topRight(), .dx = 0_cm, .dy = -10_cm});
    EXPECT((dartFootFor(evaluate(shirt)[sloped], {20.0, 30.0})->foot.edge == half.bottom()),
           "under a sloping shoulder that is nearer, from the hem: the dart stands more upright on it");
    {
        // Drawn by hand: its tips are where it was pressed and where it was let go, along its middle line.
        const std::optional<DartFoot> up = dartFootFor(plain, {10.0, 14.0}, Vec2{10.0, 26.0});
        REQUIRE(up.has_value());
        EXPECT((up->foot.edge == body.bottom() && length(up->foot.position - Vec2{10.0, 0.0}) < 1e-6 && up->lean == 0.0),
               "a dart drawn up the panel is square to the hem and measured from it, square under what was drawn");
        EXPECT((std::abs(up->fromEdge - 20.0) < 1e-9 && std::abs(up->depth - 6.0) < 1e-9 && std::abs(up->tail - 6.0) < 1e-9),
               "drawn from 14 cm to 26 cm over the hem its widest place is 20 cm in, half way, and its tips are 6 cm from there");
        // How far the dart's nearer tip is from a place.
        const auto tipFrom = [&](const DartFoot& drawn, Vec2 place) {
            const Vec2 in = normalized(drawn.widest - drawn.foot.position), ahead{in.y, -in.x};
            const Vec2 way = in * std::cos(radians(drawn.lean)) + ahead * std::sin(radians(drawn.lean));
            return std::min(length(drawn.widest - way * drawn.tail - place), length(drawn.widest + way * drawn.depth - place));
        };
        for (const Vec2 pointer :
             {Vec2{10.4, 26.0}, Vec2{12.5, 26.0}, Vec2{18.0, 26.0}, Vec2{3.0, 22.0}, Vec2{20.0, 15.0}, Vec2{11.0, 5.0}, Vec2{14.0, 8.0}}) {
            INFO("pressed at (10, 14), the pointer at (" << pointer.x << ", " << pointer.y << ")");
            const DartFoot free = *dartFootFor(plain, {10.0, 14.0}, pointer), held = *dartFootFor(plain, {10.0, 14.0}, pointer, true);
            EXPECT((tipFrom(free, {10.0, 14.0}) < 1e-6 && tipFrom(held, {10.0, 14.0}) < 1e-6),
                   "one tip of the dart is where it was pressed, snapping or not");
            EXPECT((tipFrom(free, pointer) < 0.02), "the other tip is where the pointer is, to a tenth of a degree");
            EXPECT((held.lean == 0.0 || std::abs(held.lean) == 45.0), "snapping, it is square to its edge or leans 45 degrees");
        }
        EXPECT((dartFootFor(plain, {10.0, 14.0}, Vec2{10.4, 26.0})->lean == 1.9),
               "drawn 0.4 cm off to the side over 12 cm it leans 1.9 degrees: nothing is snapped unless asked for");
        const DartFoot squared = *dartFootFor(plain, {10.0, 14.0}, Vec2{13.5, 26.0}, true);
        EXPECT((squared.lean == 0.0 && length(squared.foot.position - Vec2{10.0, 0.0}) < 1e-6 && std::abs(squared.depth - 6.0) < 1e-9),
               "snapping, drawn 16 degrees off it is square to the hem, under where it was pressed, as long as the pointer went up");
        EXPECT((dartFootFor(plain, {10.0, 14.0}, Vec2{18.0, 26.0}, true)->lean == 45.0 &&
                dartFootFor(plain, {10.0, 14.0}, Vec2{2.0, 26.0}, true)->lean == -45.0),
               "snapping, drawn 34 degrees off it leans 45, either way");
        EXPECT((leanByHand(-14.94, false) == -14.9 && leanByHand(89.0, false) == 80.0 && leanByHand(22.4, true) == 0.0 &&
                leanByHand(-23.0, true) == -45.0 && leanByHand(89.0, true) == 45.0),
               "a lean by hand is to a tenth of a degree, at most 80; snapping, none or 45 degrees");
        const std::optional<DartFoot> across = dartFootFor(plain, {30.0, 25.0}, Vec2{36.0, 25.0});
        REQUIRE(across.has_value());
        EXPECT((across->foot.edge == body.right() && std::abs(across->fromEdge - 7.0) < 1e-9 && std::abs(across->depth - 3.0) < 1e-9 &&
                across->lean == 0.0),
               "a dart drawn across the panel is measured from the side it runs to: from 10 cm to 4 cm from it, 7 cm in and 3 cm deep");
        const std::optional<DartFoot> leaning = dartFootFor(plain, {10.0, 10.0}, Vec2{18.0, 22.0});
        REQUIRE(leaning.has_value());
        EXPECT((leaning->foot.edge == body.bottom() && leaning->lean == 33.7 && std::abs(leaning->fromEdge - 16.0) < 0.01),
               "drawn 8 cm across and 12 cm up it leans 33.7 degrees towards the end of the hem, its widest place 16 cm in");
        EXPECT((dartFootFor(plain, {18.0, 22.0}, Vec2{10.0, 10.0})->lean == 33.7),
               "drawn the other way, from its tip to its tail, it is the same dart");
        EXPECT((dartFootFor(plain, {18.0, 10.0}, Vec2{10.0, 22.0})->lean == -33.7),
               "drawn up and towards the start of the hem it leans the other way");
        const std::optional<DartFoot> short_ = dartFootFor(plain, {10.0, 20.0}, Vec2{10.5, 20.0});
        EXPECT((short_ && short_->foot.edge == body.bottom() && short_->depth == 10.0 && short_->tail == 8.0),
               "drawn under 1 cm long it is as one clicked");
    }

    EXPECT((!editor.run(AddDart{back, {body.bottom(), Expr(0.25)}, 0.6}).has_value() && editor.document().operations(back).size() == 1),
           "0.6 cm in from the edge is refused: it needs 1 cm");
    const auto added = editor.run(AddDart{back, {under->foot.edge, Expr(under->foot.along)}, under->fromEdge});
    REQUIRE(added.has_value());
    const OpRef<Dart> dart = added->dart;
    const Dart& made = editor.document().get(dart);
    EXPECT((made.at.edge == body.bottom() && made.measured == AddPoint::Measured::FromStart && asNumber(made.at.along) == 10.0 &&
            asNumber(made.fromEdge) == 20.0),
           "its foot is 10 cm from the corner it is nearer to and it is 20 cm in, each to a tenth of a centimetre");
    EXPECT((asNumber(made.width) == 2.0 && asNumber(made.height) == 18.0 && asNumber(made.depth) == 1.0 && asNumber(made.tail) == -1.0 &&
            made.legs == Dart::Legs::Straight),
           "2 cm wide and 18 cm high, its tip 10 cm from its widest place and its tail 8 cm, with straight legs");
    EXPECT((editor.shapes().ok()), "with no problem");

    REQUIRE(editor.document().seams().size() == 2);
    EXPECT((editor.document().seams()[0] == hem && editor.shapes()[hem].sewn()), "the hem's seam is still one seam");
    EXPECT_NEAR(editor.shapes()[hem].lengthA, 40.0, "that sews all 40 cm of the hem, past the foot of the dart");
    EXPECT_NEAR(editor.shapes()[hem].lengthB, 40.0, "to all of the facing");
    const SeamId legsSeam = editor.document().seams()[1];
    const Seam& legs = editor.document().get(legsSeam);
    EXPECT((legs.a.size() == 2 && legs.a[0] == SeamStretch::whole({back, dart.firstTailLeg()}) &&
            legs.a[1] == SeamStretch::whole({back, dart.firstLeg()})),
           "the second seam sews the first tail leg and the first leg, from the tail to the tip");
    EXPECT((legs.b.size() == 2 && legs.b[0] == SeamStretch::whole({back, dart.secondTailLeg()}, false) &&
            legs.b[1] == SeamStretch::whole({back, dart.secondLeg()}, false)),
           "to the second tail leg and the second leg");
    EXPECT((editor.shapes()[legsSeam].sewn()), "it can be sewn");
    EXPECT_NEAR(editor.shapes()[legsSeam].lengthA, std::hypot(1.0, 8.0) + std::hypot(1.0, 10.0), "along both legs of one side");
    EXPECT_NEAR(editor.shapes()[legsSeam].lengthB, editor.shapes()[legsSeam].lengthA, "to as much of the other");
    const std::vector<TableSeam> onTable = tableSeams(editor.document(), editor.shapes());
    EXPECT((onTable[1].fromOnePlace && onTable[1].links.empty()), "on the table it is sewn from one place, with no links");
    EXPECT((onTable[0].links.size() == 2), "and the hem's seam has a link at each end of the hem, none at the foot of the dart");

    REQUIRE(editor.run(SetDartLegs{dart, Dart::Legs::Concave}));
    EXPECT((editor.shapes().ok() && *asNumber(editor.document().get(dart).bow) <= Dart::mostConcave(2.0, 8.0)),
           "made concave, its legs bow no more than those of its shorter end may");

    const PanelId tab = editor.run(AddPanel{.shape = Rect{.width = 6_cm, .height = 8_cm}, .at = {60, 0}, .name = "tab"})->panel;
    const OpRef<Rect> small(editor.document().operations(tab).front());
    const auto tight = editor.run(AddDart{tab, {small.bottom(), Expr(0.5)}, 4.0});
    REQUIRE(tight.has_value());
    const Dart& little = editor.document().get(tight->dart);
    EXPECT((asNumber(little.width) == 0.5 && asNumber(little.height) == 4.5 && Dart::toTip(4.5, *asNumber(little.depth), true) == 2.5 &&
            Dart::toTail(4.5, *asNumber(little.tail)) == 2.0 && editor.shapes().ok()),
           "in a panel 8 cm tall it is a quarter of the size: the panel has no room for more");
}

TEST_CASE("a dart put inside the mirrored half of a panel is a dart of the drawn half; the legs of both are sewn, each from one place") {
    Half half;  // 10 by 20 cm, mirrored across its left edge
    Editor editor(half.doc);
    const std::optional<DartFoot> under = dartFootFor(editor.shapes()[half.panel], {-5.0, 8.0});
    REQUIRE(under.has_value());
    EXPECT((under->foot.edge == half.fold.image(half.rect.bottom())), "a place in the mirrored half is measured from the image of the hem");
    const auto added = editor.run(AddDart{half.panel, {under->foot.edge, Expr(under->foot.along)}, under->fromEdge});
    REQUIRE(added.has_value());
    const Dart& made = editor.document().get(added->dart);
    EXPECT((made.at.edge == half.rect.bottom() && asNumber(made.fromEdge) == 8.0 && editor.shapes().ok()),
           "it is a dart of the drawn hem, 8 cm in, with no problem");
    EXPECT((length(editor.shapes()[half.panel].position(added->dart.tip()) - Vec2{5.0, 18.0}) < 1e-9),
           "as far from the fold on the drawn half as the click was on the other");
    REQUIRE(editor.document().seams().size() == 2);
    for (const TableSeam& seam : tableSeams(editor.document(), editor.shapes())) {
        EXPECT((seam.fromOnePlace && seam.parts.size() == 4),
               "the four legs of the drawn dart are sewn from one place, and those of its image");
    }
    for (const SeamId seam : editor.document().seams()) {
        EXPECT((editor.shapes()[seam].sewn()), "both can be sewn");
    }
}

TEST_CASE("a corner on a sewn part of an edge leaves the seam one, its ends where they were") {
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
    REQUIRE(editor.document().seams().size() == 1);
    const SeamStretch& part = editor.document().get(seam).a.front();
    EXPECT((part.from == OnEdge{start.rect.bottom(), 0.5} && part.to == OnEdge{after, 0.5}),
           "it sews from 5 cm along the box's bottom, over the new corner, to 15 cm");
    EXPECT_NEAR(editor.shapes()[seam].lengthA, 10.0, "10 cm");
    EXPECT((editor.document().get(seam).b == start.doc.get(seam).b), "the other side stays as it was");

    const auto line = editor.run(AddLine{other, EdgePoint{otherRect.top(), 0.5}, EdgePoint{otherRect.bottom(), 0.5}});
    REQUIRE(line.has_value());
    EXPECT((editor.document().seams().size() == 1 && editor.shapes()[seam].sewn()),
           "a line's end on the sewn edge leaves the seam one, and sewn");
    EXPECT_NEAR(editor.shapes()[seam].lengthB, 10.0, "over the same 10 cm");
}

// A front and a back, each 10 by 30 cm, sewn side to side: the front's right to the back's left, 30 cm to 30 cm.
struct SidesSewn {
    Document doc;
    PanelId front, back;
    OpRef<Rect> frontRect, backRect;
    SeamId seam;
    SidesSewn() {
        front = doc.add(Panel{.name = "front"});
        frontRect = doc.add(front, Rect{.width = 10_cm, .height = 30_cm});
        back = doc.add(Panel{.name = "back", .at = {40, 0}});
        backRect = doc.add(back, Rect{.width = 10_cm, .height = 30_cm});
        seam = doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
    }
};

TEST_CASE("a point put on a side sewn to another leaves one seam of 30 cm to 30 cm, also when the point is moved") {
    SidesSewn sewn;
    Editor editor(sewn.doc);
    const auto added = editor.run(AddCorner{sewn.front, {sewn.frontRect.right(), 1.0 / 3.0}});
    REQUIRE(added.has_value());
    REQUIRE(editor.document().seams() == std::vector<SeamId>{sewn.seam});
    const auto even = [&] {
        const SeamResult& result = editor.shapes()[sewn.seam];
        return result.sewn() && std::abs(result.lengthA - 30.0) < 1e-6 && std::abs(result.lengthB - 30.0) < 1e-6;
    };
    EXPECT((even()), "the whole side is sewn to the whole side");
    EXPECT((editor.document().get(sewn.seam).b == sewn.doc.get(sewn.seam).b), "the other side stays as it was");

    REQUIRE(editor.run(SetField{OperationField{added->corner.op, FieldId{0}}, Expr(18.0_cm)}));
    EXPECT((even()), "and moving the point leaves it so");
    REQUIRE(editor.run(AddCorner{sewn.back, {sewn.backRect.left(), 0.8}}));
    EXPECT((editor.document().seams().size() == 1 && even()), "a point on the other side as well: still one seam, 30 cm to 30 cm");
}

TEST_CASE("a seam of several stretches stays one when a point is put on it") {
    // A front 30 cm sewn to two backs, 10 cm and 20 cm.
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 10_cm, .height = 30_cm});
    const PanelId low = doc.add(Panel{.name = "low", .at = {40, 0}});
    const OpRef<Rect> lowRect = doc.add(low, Rect{.width = 10_cm, .height = 10_cm});
    const PanelId high = doc.add(Panel{.name = "high", .at = {40, 20}});
    const OpRef<Rect> highRect = doc.add(high, Rect{.width = 10_cm, .height = 20_cm});
    const SeamId seam =
        doc.add(Seam{.a = {SeamStretch::whole({front, frontRect.right()})},
                     .b = {SeamStretch::whole({low, lowRect.left()}, true), SeamStretch::whole({high, highRect.left()}, true)}});
    Editor editor(doc);
    REQUIRE(editor.run(AddCorner{front, {frontRect.right(), 0.5}}));
    REQUIRE(editor.document().seams() == std::vector<SeamId>{seam});
    EXPECT((editor.document().get(seam).b == doc.get(seam).b), "the two backs are sewn as they were");
    EXPECT_NEAR(editor.shapes()[seam].lengthA, 30.0, "to the whole 30 cm of the front");
}

TEST_CASE("a line with both ends on one sewn side leaves the seam one") {
    SidesSewn sewn;
    Editor editor(sewn.doc);
    const auto line = editor.run(AddLine{sewn.front, EdgePoint{sewn.frontRect.right(), 0.2}, EdgePoint{sewn.frontRect.right(), 0.7}});
    REQUIRE(line.has_value());
    REQUIRE(editor.document().seams() == std::vector<SeamId>{sewn.seam});
    EXPECT_NEAR(editor.shapes()[sewn.seam].lengthA, 30.0, "over all three parts of the front's side");
    EXPECT_NEAR(editor.shapes()[sewn.seam].lengthB, 30.0, "to the back's 30 cm");
    EXPECT((editor.undo() && editor.document().get(sewn.seam) == sewn.doc.get(sewn.seam) && !editor.canUndo()),
           "the line, its points and the change of the seam are one undo step");
}

TEST_CASE("moving an end of one line leaves another line on the same edge where it is") {
    Box start;
    Editor editor(start.doc);
    const auto first = editor.run(AddLine{start.panel, EdgePoint{start.rect.top(), 0.5}, EdgePoint{start.rect.bottom(), 0.5}});
    REQUIRE(first.has_value());
    const CornerRef firstEnd = std::get<LineBetween>(editor.document().get(first->line.id)).from;
    const EdgeRef beyond = OpRef<AddPoint>(firstEnd.op).after(start.rect.top());
    // One line on each side of the first: an end on the part of the top before its end, and one on the part after.
    const auto before = editor.run(AddLine{start.panel, EdgePoint{start.rect.top(), 0.6}, Vec2{4.0, 5.0}});
    const auto after = editor.run(AddLine{start.panel, EdgePoint{beyond, 0.4}, Vec2{16.0, 5.0}});
    REQUIRE((before.has_value() && after.has_value()));
    const CornerRef endBefore = std::get<LineBetween>(editor.document().get(before->line.id)).from;
    const CornerRef endAfter = std::get<LineBetween>(editor.document().get(after->line.id)).from;
    const Vec2 wasBefore = editor.shapes()[start.panel].position(endBefore), wasAfter = editor.shapes()[start.panel].position(endAfter);
    const Vec2 wasFirst = editor.shapes()[start.panel].position(firstEnd);

    REQUIRE(editor.run(SetField{OperationField{firstEnd.op, FieldId{0}}, Expr(8.5_cm)}));
    const Pattern& shape = editor.shapes()[start.panel];
    EXPECT((length(shape.position(firstEnd) - wasFirst) > 1.0), "the first line's end is moved along the edge");
    EXPECT((length(shape.position(endBefore) - wasBefore) < 1e-9), "the end of the line before it stays where it is");
    EXPECT((length(shape.position(endAfter) - wasAfter) < 1e-9), "the end of the line after it stays where it is");
}

TEST_CASE("a line with both ends on one edge: moving one end leaves the other where it is") {
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, EdgePoint{start.rect.top(), 0.2}, EdgePoint{start.rect.top(), 0.7}});
    REQUIRE(line.has_value());
    const LineBetween drawn = std::get<LineBetween>(editor.document().get(line->line.id));
    const Vec2 wasFrom = editor.shapes()[start.panel].position(drawn.from), wasTo = editor.shapes()[start.panel].position(drawn.to);
    EXPECT_NEAR(length(wasFrom - wasTo), 10.0, "the ends are 10 cm apart, as drawn");

    REQUIRE(editor.run(SetField{OperationField{drawn.to.op, FieldId{0}}, Expr(3.0_cm)}));
    EXPECT((length(editor.shapes()[start.panel].position(drawn.to) - wasTo) > 1.0), "the further end is moved");
    EXPECT((length(editor.shapes()[start.panel].position(drawn.from) - wasFrom) < 1e-9), "the nearer end stays where it is");
    REQUIRE(editor.run(SetField{OperationField{drawn.from.op, FieldId{0}}, Expr(2.0_cm)}));
    EXPECT((length(editor.shapes()[start.panel].position(drawn.from) - wasFrom) > 1.0), "the nearer end is moved");
    EXPECT_NEAR(length(editor.shapes()[start.panel].position(drawn.from) - editor.shapes()[start.panel].position(drawn.to)), 15.0,
                "and the further stays: 15 cm apart");
}

// #336
TEST_CASE("an end of a line put on another corner refers to that corner and follows it, also when a later layer made the corner") {
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, start.rect.bottomLeft(), Vec2{8.0, 5.0}});
    REQUIRE(line.has_value());
    const auto point = editor.run(AddCorner{start.panel, {start.rect.top(), 0.5}});  // below the line's layer
    REQUIRE(point.has_value());
    const auto end = [&] { return editor.shapes()[start.panel].line(line->line.line()).end; };
    const auto put = [&](LineEnd to) {
        return editor.run(MoveLineEnd{start.panel, line->line.line(), LineBetween::Corner::End, std::move(to)});
    };

    REQUIRE(put(start.rect.topRight()));
    EXPECT((editor.document().get(line->line).to == start.rect.topRight() &&
            end() == editor.shapes()[start.panel].position(start.rect.topRight())),
           "on a corner of the shape it is that corner's, with no offset");
    REQUIRE(editor.run(MoveCorners{.corners = {{start.panel, start.rect.topRight()}}, .by = {3.0, 1.0}}));
    EXPECT((length(end() - editor.shapes()[start.panel].position(start.rect.topRight())) < 1e-9), "and goes where the corner goes");

    REQUIRE(put(point->corner));
    EXPECT((editor.shapes().ok() && length(end() - editor.shapes()[start.panel].position(point->corner)) < 1e-9),
           "on the point a later layer made, with the line's layer now below it");
    REQUIRE(put(Vec2{6.0, 4.0}));
    EXPECT((editor.document().get(line->line).to == point->corner && length(end() - Vec2{6.0, 4.0}) < 0.051),
           "inside the panel it keeps its corner, with an offset");
    EXPECT(!put(start.rect.bottomLeft()).has_value(), "its other end's corner is refused: the line would have no length");
    EXPECT(!put(line->line.start()).has_value(), "and so is its own start");
}

// #336
TEST_CASE("an end of a line put on an edge gets a corner there, and what is cut and creased along the line stays so") {
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, EdgePoint{start.rect.left(), 0.5}, EdgePoint{start.rect.right(), 0.5}});
    REQUIRE(line.has_value());
    REQUIRE(editor.run(FoldLine{start.panel, line->line.line()}));
    REQUIRE(editor.run(MoveLineEnd{start.panel, line->line.line(), LineBetween::Corner::Start, EdgePoint{start.rect.bottom(), 0.25}}));
    const InternalLine& now = editor.shapes()[start.panel].line(line->line.line());
    EXPECT((editor.shapes().ok() && length(now.start - Vec2{5.0, 0.0}) < 1e-9), "a quarter along the bottom, with nothing broken");
    EXPECT((now.fold && std::holds_alternative<AddPoint>(editor.document().get(editor.document().get(line->line).from.op))),
           "on a point of its own, and the crease on the line goes with it");
    EXPECT((editor.undo() && editor.document().get(line->line).from.op != now.name.op &&
            std::abs(editor.shapes()[start.panel].line(line->line.line()).start.x) < 1e-9),
           "in one undo step");
}

// #336
TEST_CASE("an end of a line that a formula places, and one put across the mirror of a symmetric panel, stay where they are and say why") {
    Box start;
    const Param far = start.doc.add(Parameter{.name = "far", .value = 4_cm});
    const OpRef<LineBetween> driven =
        start.doc.add(start.panel, LineBetween{.from = start.rect.bottomLeft(), .fromOffset = {far, 2_cm}, .to = start.rect.topRight()});
    Editor editor(start.doc);
    const auto locked = editor.run(MoveLineEnd{start.panel, driven.line(), LineBetween::Corner::Start, start.rect.topLeft()});
    REQUIRE(!locked.has_value());
    EXPECT(locked.error().find("formula") != std::string::npos, "a formula's end is locked");

    Box half;
    const OpRef<LineBetween> drawn =
        half.doc.add(half.panel, LineBetween{.from = half.rect.bottomLeft(), .to = half.rect.topLeft(), .toOffset = {5_cm, -3_cm}});
    const OpRef<Mirror> mirror = half.doc.add(half.panel, Mirror{.across = half.rect.right(), .appliedLast = true});
    Editor symmetric(half.doc);
    CornerRef image = half.rect.topLeft();
    image.via.push_back(mirror.id);
    REQUIRE(symmetric.shapes()[half.panel].contains(image));
    const auto across = symmetric.run(MoveLineEnd{half.panel, drawn.line(), LineBetween::Corner::End, image});
    REQUIRE(!across.has_value());
    EXPECT(across.error().find("mirror") != std::string::npos, "the other half is across the mirror");
}

// #336
TEST_CASE("a bend goes where the pointer takes it along the line too, and a formula for where it is highest stays") {
    Box start;
    const Param share = start.doc.add(Parameter{.name = "share", .value = 0.3, .unit = Unit::Fraction});
    const OpRef<LineBetween> line = start.doc.add(
        start.panel,
        LineBetween{.from = start.rect.bottomLeft(), .fromOffset = {0_cm, 5_cm}, .to = start.rect.bottomRight(), .toOffset = {0_cm, 5_cm}});
    const OpRef<LineBetween> driven = start.doc.add(start.panel, LineBetween{.from = start.rect.bottomLeft(),
                                                                             .fromOffset = {0_cm, 5_cm},
                                                                             .to = start.rect.bottomRight(),
                                                                             .toOffset = {0_cm, 5_cm},
                                                                             .bulgeAt = share});
    Editor editor(start.doc);
    const auto top = [&](OpRef<LineBetween> of) { return topOfLine(editor.shapes()[start.panel].line(of.line())); };
    REQUIRE(editor.run(BendLine{start.panel, line.line(), Vec2{5.0, 3.0}}));
    EXPECT((length(top(line) - Vec2{5.0, 3.0}) < 1e-9), "highest a quarter of the way along, at the pointer");
    REQUIRE(editor.run(BendLine{start.panel, line.line(), Vec2{12.0, 2.0}}));
    EXPECT((length(top(line) - Vec2{12.0, 2.0}) < 1e-9), "and again from there");
    REQUIRE(editor.run(BendLine{start.panel, line.line(), Vec2{0.5, 3.0}}));
    EXPECT_NEAR(top(line).x, 2.0, "no nearer an end than a tenth of the way");
    REQUIRE(editor.run(BendLine{start.panel, driven.line(), Vec2{15.0, 3.0}}));
    EXPECT((length(top(driven) - Vec2{6.0, 3.0}) < 1e-9), "where a formula says is highest is kept, and only the bulge changes");
}

TEST_CASE("a point beside another on one edge stays where it is when the other is moved") {
    Box start;
    Editor editor(start.doc);
    const auto first = editor.run(AddCorner{start.panel, {start.rect.top(), 0.5}});
    REQUIRE(first.has_value());
    // 2 cm beyond the first point: nearer to it than to the corner of the box.
    const auto second = editor.run(AddCorner{start.panel, {OpRef<AddPoint>(first->corner.op).after(start.rect.top()), 0.2}});
    REQUIRE(second.has_value());
    const Vec2 was = editor.shapes()[start.panel].position(second->corner);
    EXPECT((*asNumber(std::get<AddPoint>(editor.document().get(second->corner.op)).at.along) == 8.0),
           "it is kept as 8 cm from the corner of the box");

    REQUIRE(editor.run(SetField{OperationField{first->corner.op, FieldId{0}}, Expr(7.0_cm)}));
    EXPECT((length(editor.shapes()[start.panel].position(second->corner) - was) < 1e-9), "the second point stays where it is");
}

// #304
TEST_CASE("folding along a line makes a crease of 180 degrees; folding again turns it the other way, with its angle kept") {
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, EdgePoint{start.rect.bottom(), 0.5}, EdgePoint{start.rect.top(), 0.5}});
    REQUIRE(line.has_value());
    const auto folded = editor.run(FoldLine{start.panel, line->line.line()});
    REQUIRE(folded.has_value());
    REQUIRE(editor.shapes()[start.panel].line(line->line.line()).fold.has_value());
    EXPECT_NEAR(editor.shapes()[start.panel].line(line->line.line()).fold->angle, 180.0, "folded flat towards the front");
    EXPECT_NEAR(editor.shapes()[start.panel].line(line->line.line()).fold->hold, 1.0, "and held");
    EXPECT((layers<Crease>(editor.document(), start.panel) == 1), "in one layer");

    REQUIRE(editor.run(SetField{OperationField{folded->crease.id, FieldId{0}}, Expr(160.0)}));
    REQUIRE(editor.run(FoldLine{start.panel, line->line.line()}));
    EXPECT((layers<Crease>(editor.document(), start.panel) == 1), "folded again it is the same layer");
    EXPECT_NEAR(editor.shapes()[start.panel].line(line->line.line()).fold->angle, -160.0, "turned to fold the other way, its angle kept");
    EXPECT((editor.undo() && editor.undo() && editor.undo() && !editor.shapes()[start.panel].line(line->line.line()).fold),
           "each is an undo step");

    const auto none = editor.run(FoldLine{start.panel, LineRef{OpId{9999}}});
    EXPECT((!none && none.error().find("no such line") != std::string::npos), "a line that is not there says so");
}

TEST_CASE(
    "folding along a fold of a pleat gives that fold a Crease layer with the numbers it had; a second time is refused, with where its numbers are") {
    Box start;
    Editor editor(start.doc);
    const auto added = editor.run(AddPleats{start.panel, start.rect.top()});
    REQUIRE(added.has_value());
    const OpRef<Pleats> pleats = added->pleats;
    REQUIRE(editor.run(SetField{OperationField{pleats.id, FieldId{7}}, Expr(60.0)}));  // Opens
    REQUIRE(editor.shapes()[start.panel].pleats.size() >= 2);

    const auto folded = editor.run(FoldLine{start.panel, pleats.innerFold(2)});
    REQUIRE(folded.has_value());
    const Crease& own = editor.document().get(folded->crease);
    EXPECT((own.line == pleats.innerFold(2) && asNumber(own.angle) == 180.0 && asNumber(own.hold) == 1.0 && asNumber(own.opens) == 60.0),
           "the crease is on that fold, with the numbers the fold had");
    REQUIRE(editor.run(SetField{OperationField{folded->crease.id, FieldId{0}}, Expr(90.0)}));
    const Pleat& second = editor.shapes()[start.panel].pleats[1];
    EXPECT((second.creased[1] && second.pressed[1].angle == 90.0 && !second.creased[0] && second.pressed[0].angle == -180.0),
           "its angle changed in that layer changes that fold alone");

    const auto again = editor.run(FoldLine{start.panel, pleats.innerFold(2)});
    EXPECT(
        (!again && again.error().find("in its Crease layer") != std::string::npos && layers<Crease>(editor.document(), start.panel) == 1),
        "a fold that has a crease of its own is not folded again: its numbers are in its layer");
    const auto none = editor.run(FoldLine{start.panel, pleats.fold(99)});
    EXPECT((!none && none.error().find("no such line") != std::string::npos), "a fold of a pleat that is not there says so");
}

TEST_CASE("a line is drawn between two points of the outline and the panel cut along it") {
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, EdgePoint{start.rect.bottom(), 0.5}, EdgePoint{start.rect.top(), 0.5}});
    REQUIRE(line.has_value());
    EXPECT((editor.shapes()[start.panel].vertices.size() == 6), "a corner is made at each end, on the edge it ends on");
    EXPECT((layers<LineBetween>(editor.document(), start.panel) == 1), "and one layer for the line");
    REQUIRE(editor.run(CutPanel{start.panel, line->line.line(), Cut::Side::Left}));
    const Bounds box = *bounds(editor.shapes()[start.panel]);
    EXPECT((std::abs(box.max.x - box.min.x - 10.0) < 1e-9), "half of it is left");
    EXPECT((editor.undo() && editor.undo() && !editor.canUndo() && editor.shapes()[start.panel].vertices.size() == 4),
           "the line and its two corners are one undo step");

    Half half;
    Editor mirrored(half.doc);
    const auto across =
        mirrored.run(AddLine{half.panel, EdgePoint{half.rect.bottom(), 0.5}, EdgePoint{half.fold.image(half.rect.bottom()), 0.5}});
    EXPECT((!across && across.error().find("mirror") != std::string::npos && !mirrored.canUndo()), "a line may not cross the mirror");
}

TEST_CASE("a cut that would keep nothing of the panel, or take nothing away, is refused, with why, and adds no layer") {
    Box start;
    Editor editor(start.doc);
    const auto line = editor.run(AddLine{start.panel, EdgePoint{start.rect.bottom(), 0.5}, EdgePoint{start.rect.top(), 0.5}});
    REQUIRE(line.has_value());
    REQUIRE(editor.run(CutPanel{start.panel, line->line.line(), Cut::Side::Left}));
    const std::size_t layers = editor.document().operations(start.panel).size();
    // The line is the outline now: keeping its other side keeps nothing.
    const auto again = editor.run(CutPanel{start.panel, line->line.line(), Cut::Side::Right});
    EXPECT((!again && again.error().find("nothing of the panel") != std::string::npos), "the cut is refused, with why");
    EXPECT((editor.document().operations(start.panel).size() == layers && editor.shapes().ok()), "and no Cut layer is added");
    // Keeping the same side again takes nothing away: clicked again and again, it adds no layer.
    const auto same = editor.run(CutPanel{start.panel, line->line.line(), Cut::Side::Left});
    EXPECT((!same && same.error().find("takes nothing away") != std::string::npos),
           "a cut along the line on the edge that keeps the panel as it is is refused, with why");
    EXPECT((editor.document().operations(start.panel).size() == layers), "and adds no Cut layer either");
}

// #308
TEST_CASE("a cut along a line that ends on sewn edges keeps the seams on what is left of them") {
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
        EXPECT((editor.document().seams().size() == 2), "one seam over each side, and the cut makes none");
        std::size_t sewn = 0;
        for (const SeamId seam : editor.document().seams()) {
            const SeamResult& result = editor.shapes()[seam];
            if (!result.sewn()) {
                continue;
            }
            ++sewn;
            const bool boxIsA = editor.document().get(seam).a.front().panel == start.panel;
            EXPECT_NEAR((boxIsA ? result.lengthA : result.lengthB), (kept), "it sews what is left of the box's side");
        }
        EXPECT((sewn == 2), "both sew what is left");
        EXPECT((editor.shapes()[right].sewn() == editor.shapes()[left].sewn()), "the two sides are alike");
        EXPECT((editor.undo() && editor.document().get(right) == beforeCut), "one undo takes the cut and the change of the seams back");
    }
}

// #350
TEST_CASE("a line from one side of a seam to the other leaves the seam one, and a cut leaves it over what is left") {
    Box start;
    // A ring: the left side sewn to the right side of the same panel.
    const SeamId side = start.doc.add(Seam::between({start.panel, start.rect.left()}, {start.panel, start.rect.right()}));
    Editor editor(start.doc);
    // From 4 cm up the left side to 3.5 cm up the right side, not the same height.
    const auto line = editor.run(AddLine{start.panel, EdgePoint{start.rect.left(), 0.6}, EdgePoint{start.rect.right(), 0.35}});
    REQUIRE(line.has_value());
    EXPECT((editor.document().seams() == std::vector<SeamId>{side}), "one seam, as it was");
    EXPECT_NEAR((editor.shapes()[side].lengthA), (10.0), "the whole left side");
    EXPECT_NEAR((editor.shapes()[side].lengthB), (10.0), "to the whole right side");

    REQUIRE(editor.run(CutPanel{start.panel, line->line.line(), Cut::Side::Left}));
    EXPECT((editor.shapes()[side].sewn() && std::abs(editor.shapes()[side].lengthA - 6.0) < 1e-9 &&
            std::abs(editor.shapes()[side].lengthB - 6.5) < 1e-9),
           "the side seam sews the part the cut leaves");
}

// #350
TEST_CASE("a seam on a piece of an edge that is gone goes on sewing the whole edge when a line puts a new corner on it") {
    Box start;
    // The right side's name is that of the piece after a point that was taken away again: the seam sews what is left of the edge.
    const EdgeRef gone{start.rect.right().op, start.rect.right().role, {OpId{99}}};
    const SeamId side = start.doc.add(Seam::between({start.panel, start.rect.left()}, {start.panel, gone}));
    Editor editor(start.doc);
    REQUIRE(editor.shapes()[side].sewn());

    const auto line = editor.run(AddLine{start.panel, EdgePoint{start.rect.left(), 0.6}, EdgePoint{start.rect.right(), 0.35}});
    REQUIRE(line.has_value());
    REQUIRE((editor.document().seams().size() == 1));
    EXPECT((editor.shapes()[side].sewn()), "it sews: it is not left over a name the new pieces of the edge do not have");
    EXPECT_NEAR((editor.shapes()[side].lengthA), (10.0), "the whole left side");
    EXPECT_NEAR((editor.shapes()[side].lengthB), (10.0), "to the whole right side");

    REQUIRE(editor.run(CutPanel{start.panel, line->line.line(), Cut::Side::Left}));
    EXPECT((editor.shapes()[side].sewn() && std::abs(editor.shapes()[side].lengthA - 6.0) < 1e-9 &&
            std::abs(editor.shapes()[side].lengthB - 6.5) < 1e-9),
           "after the cut the side seam sews what is left");
}

TEST_CASE("a line may end on corners, on the end of another line, or on a place inside the panel that is an offset") {
    Box start;
    Editor editor(start.doc);
    const auto diagonal = editor.run(AddLine{start.panel, start.rect.bottomLeft(), start.rect.topRight()});
    REQUIRE(diagonal.has_value());
    EXPECT((editor.shapes()[start.panel].vertices.size() == 4 && editor.shapes()[start.panel].lines.size() == 1),
           "between two corners nothing is added but the line");

    const auto inside = editor.run(AddLine{start.panel, start.rect.bottomRight(), Vec2{12.34, 5.0}});
    REQUIRE(inside.has_value());
    const Pattern& shape = editor.shapes()[start.panel];
    EXPECT((layers<LineBetween>(editor.document(), start.panel) == 2 && layers<AddPoint>(editor.document(), start.panel) == 0),
           "still one layer for the line");
    EXPECT_NEAR((shape.position(inside->line.end()).x), (12.3), "the end is where it was clicked, to a tenth of a centimetre");
    const LineBetween& made = editor.document().get(inside->line);
    EXPECT((asNumber(made.toOffset.x) && asNumber(made.toOffset.y) && shape.contains(made.to)),
           "an offset from a corner or the end of a line");

    const auto onward = editor.run(AddLine{start.panel, inside->line.end(), start.rect.topLeft()});
    EXPECT((onward.has_value() && editor.document().get(onward->line).from == inside->line.end()),
           "a line starts from the end of the one before");
    EXPECT((!editor.run(AddLine{start.panel, start.rect.topLeft(), start.rect.topLeft()})), "a line needs two different ends");
}

TEST_CASE("two ends on one edge each get a corner, and the line between them is on both") {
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

TEST_CASE("an end of a line is moved as a corner is, by its offset; a mirrored panel takes none inside") {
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

TEST_CASE("a line is bent through a point, straightened, and refused when a formula gives its bulge or another operation drew it") {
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
    EXPECT((!out && out.error().find("leaves the panel") != std::string::npos),
           "a bend that takes the line out of the panel is refused, with why");

    const OpRef<Line> angled = start.doc.add(start.panel, Line{.from = start.rect.bottomLeft(), .angle = 30_deg});
    Editor other(start.doc);
    const auto refused = other.run(BendLine{start.panel, angled.line(), Vec2{3.0, 1.0}});
    EXPECT((!refused && !refused.error().empty()), "a line another operation drew cannot be bent, and it says so");

    Box formula;
    const Param amount = formula.doc.add(Parameter{.name = "amount", .value = 2_cm});
    const OpRef<LineBetween> driven = formula.doc.add(formula.panel, LineBetween{.from = formula.rect.bottomLeft(),
                                                                                 .fromOffset = {4_cm, 5_cm},
                                                                                 .to = formula.rect.bottomLeft(),
                                                                                 .toOffset = {16_cm, 5_cm},
                                                                                 .bulge = amount});
    Editor locked(formula.doc);
    const auto no = locked.run(BendLine{formula.panel, driven.line(), Vec2{10.0, 3.0}});
    EXPECT((!no && no.error().find("formula") != std::string::npos && !locked.canUndo()), "a bulge from a formula is not dragged");
    EXPECT((locked.run(BendLine{formula.panel, driven.line(), std::nullopt}).has_value() == false), "nor given a gentle default bend");
}

TEST_CASE("a panel is split along a line into itself and a new part; a mirror completes a half") {
    Box start;
    const OpRef<LineBetween> line =
        lineOnEdges(start.doc, start.panel, EdgePoint{start.rect.bottom(), 0.5}, EdgePoint{start.rect.top(), 0.5});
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

TEST_CASE("a free curve that is switched off counts as absent: its handles are not dragged, and the edge can be made a curve again") {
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

// #348
TEST_CASE("pleats on a long panel get a hip line 18 cm down, as a skirt's usually is") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 65_cm});
    Editor editor(doc);
    const auto added = editor.run(AddPleats{panel, rect.top()});
    REQUIRE(added.has_value());
    const Pleats& pleats = editor.document().get(added->pleats);
    EXPECT((asNumber(pleats.hipDown) == 18.0 && asNumber(pleats.hipWidth) == 50.0 && editor.shapes().ok()),
           "18 cm down, and 50 cm wide there for a 40 cm waist");
}

TEST_CASE("pleats are added along a straight edge, about one every 4 cm, each half as deep as its room; a curved edge is refused") {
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
    EXPECT((asNumber(pleats.count) == 8.0 && asNumber(pleats.depth) == 2.0 && pleats.kind == Pleats::Kind::TowardsEnd),
           "33 cm get 8 knife pleats 2 cm deep");
    EXPECT_NEAR((editor.shapes()[panel].length(rect.top())), (33.0 + 8 * 4.0), "the top is as long as the cloth they take");
    // #348
    EXPECT((asNumber(pleats.hipDown) == 15.0 && asNumber(pleats.hipWidth) == 41.5 && editor.shapes().ok()),
           "a hip line a third of the way down the 45 cm panel, 1.25 times as wide as the 33 cm edge, the pleats shallower there");

    const auto curved = editor.run(AddPleats{yoke, band.bottom()});
    EXPECT((!curved && curved.error().find("straight") != std::string::npos && layers<Pleats>(editor.document(), yoke) == 0),
           "a curved edge is refused, with why");
    const auto across = editor.run(AddPleats{yoke, band.top()});
    EXPECT((!across && across.error().find("parallel") != std::string::npos && layers<Pleats>(editor.document(), yoke) == 0),
           "an edge whose side across is curved is refused, with why");

    Half half;
    Editor symmetric(half.doc);
    const auto mirrored = symmetric.run(AddPleats{half.panel, half.fold.image(half.rect.top())});
    REQUIRE(mirrored.has_value());
    EXPECT((symmetric.document().get(mirrored->pleats).edge == half.rect.top() && symmetric.shapes()[half.panel].pleats.size() == 2 * 3),
           "on a symmetric panel they go on the drawn side, and the mirror has them too");
}

// #322
TEST_CASE("pleats are added along the inner edge of a ring, no deeper than leaves the ring open; its hem, which bulges out, is refused") {
    // Half a ring with 70 cm at the waist: 8 pleats at first, and 4.5 cm deep they would take it 365 degrees round.
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<RingSector> ring = doc.add(panel, RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 60_cm});
    Editor editor(doc);
    const auto added = editor.run(AddPleats{panel, ring.inner()});
    REQUIRE(added.has_value());
    const Pleats& pleats = editor.document().get(added->pleats);
    EXPECT((asNumber(pleats.count) == 8.0 && asNumber(pleats.depth) == 4.0), "70 cm get 8 knife pleats, 4 cm deep and not 4.5");
    const Edge& waist = editor.shapes()[panel].edge(ring.inner());
    EXPECT((waist.arc && waist.arc->sweep < -300.0 && waist.arc->sweep > -350.0), "and the ring stays open");
    EXPECT((asNumber(pleats.hipDown) == 0.0), "pleats that fan out on a ring have no hip line");
    const auto hem = editor.run(AddPleats{panel, ring.outer()});
    EXPECT((!hem && hem.error().find("curve into its panel") != std::string::npos && layers<Pleats>(editor.document(), panel) == 1),
           "the hem is refused, with why");
}

TEST_CASE(
    "a seam over an edge stays sewn whatever is done with a dart in it: put anywhere along it, a second one beside it, moved, made wider, switched off, switched on again, deleted, inside the panel too; over the whole edge or a part of it") {
    for (const double along : {0.1, 0.3, 0.5, 0.75, 0.9}) {
        for (const bool mirrored : {false, true}) {
            for (const int then : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}) {
                Document doc;
                const PanelId back = doc.add(Panel{.name = "back"});
                const OpRef<Rect> body = doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
                if (mirrored) {
                    doc.add(back, Mirror{.across = body.left()});
                }
                const PanelId facing = doc.add(Panel{.name = "facing", .at = {0, -10}});
                const OpRef<Rect> strip = doc.add(facing, Rect{.width = 40_cm, .height = 4_cm});
                // The hem to the facing: all of it, or in the last three cases from 20 % to 80 % of it.
                if (then < 6) {
                    doc.add(Seam::between({back, body.bottom()}, {facing, strip.top()}));
                } else {
                    doc.add(Seam{.a = {SeamStretch{back, {body.bottom(), 0.2}, {body.bottom(), 0.8}}},
                                 .b = {SeamStretch::whole({facing, strip.top()}, false)}});
                }
                doc.add(Seam::between({back, body.right()}, {facing, strip.right()}));
                Editor editor(doc);
                const auto added = editor.run(AddDart{back, {body.bottom(), Expr(along)}, then == 8 || then == 11 ? 15.0 : 0.0});
                REQUIRE(added.has_value());
                const OpRef<Dart> dart = added->dart;
                const char* did = "put";
                if (then == 1) {
                    did = "a second one beside it";
                    REQUIRE(editor.run(AddDart{back, {body.bottom(), Expr(along > 0.5 ? 0.1 : 0.5)}}).has_value());
                }
                if (then == 2) {
                    did = "moved";
                    REQUIRE(editor.run(MoveCorners{.corners = {{back, dart.tip()}}, .by = {along > 0.5 ? -4.0 : 4.0, 1.0}}).has_value());
                }
                if (then == 3) {
                    did = "made wider";
                    REQUIRE(editor.run(SetField{OperationField{dart.id, FieldId{1}}, Expr(3.0)}).has_value());
                }
                const std::size_t sewn = editor.document().seams().size();
                if (then == 4 || then >= 9) {
                    did = then == 4    ? "switched off"
                          : then == 9  ? "switched off and on again"
                          : then == 10 ? "switched off, twice over"
                                       : "inside the panel, switched off and on again";
                    REQUIRE(editor.run(SwitchLayer{dart.id, false}).has_value());
                    EXPECT((editor.document().seams().size() == sewn), "switched off, the seam of its legs stays in the document");
                    if (then == 10) {
                        REQUIRE(editor.run(SwitchLayer{dart.id, false}).has_value());
                    }
                    if (then == 9 || then == 11) {
                        REQUIRE(editor.run(SwitchLayer{dart.id, true}).has_value());
                        EXPECT((editor.document().seams().size() == sewn), "switched on again it has as many seams as it had");
                    }
                }
                if (then == 6) {
                    did = "over a seam along a part of the hem";
                }
                if (then == 8) {
                    did = "inside the panel, deleted";
                }
                if (then == 5 || then == 7 || then == 8) {
                    if (then != 8) {
                        did = then == 5 ? "deleted" : "over a seam along a part of the hem, deleted";
                    }
                    REQUIRE(editor.run(DeleteCorners{.corners = {{back, dart.tip()}}}).has_value());
                }
                if ((then == 4 || then == 5) && !mirrored) {
                    double sewnOfTheHem = 0.0;
                    for (const SeamId seam : editor.document().seams()) {
                        for (const std::vector<SewnPart>* parts : {&editor.shapes()[seam].partsA, &editor.shapes()[seam].partsB}) {
                            for (const SewnPart& part : *parts) {
                                if (part.edge == PanelEdge{back, body.bottom()}) {
                                    sewnOfTheHem += part.length;
                                }
                            }
                        }
                    }
                    EXPECT_NEAR(
                        sewnOfTheHem, 38.0,
                        "without the dart the seams sew the hem on either side of where its 2 cm opening was, each along what it sewed, not twice over");
                }
                INFO("a dart " << along << " along the hem" << (mirrored ? " of a mirrored panel, " : ", ") << did);
                EXPECT((editor.shapes().ok()), "no layer has a problem");
                std::size_t waiting = 0;
                for (const SeamId seam : editor.document().seams()) {
                    INFO(editor.shapes()[seam].problem);
                    // The seam of the legs of a dart that is switched off sews nothing until it is switched on.
                    const OpId of = editor.document().get(seam).a.front().from.edge.op;
                    if (of == dart.id && !editor.document().enabled(of)) {
                        ++waiting;
                    } else {
                        EXPECT((editor.shapes()[seam].sewn()), "every seam is sewn");
                    }
                }
                EXPECT((waiting == (then == 4 || then == 10 ? (mirrored ? 2u : 1u) : 0u)),
                       "only the seams of a dart that is off wait for it, one on each half");
            }
        }
    }
}
