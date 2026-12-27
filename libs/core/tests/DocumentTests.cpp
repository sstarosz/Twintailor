#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Text.h"

using namespace twintailor;

TEST_CASE("copy keeps expressions and is otherwise independent") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId band = doc.add(Panel{.name = "waistband"});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = waist, .height = 4_cm});

    PanelCopy skirt = doc.copy(band, Panel{.name = "skirt"});
    OpRef<Rect> skirtRect = skirt[bandRect];
    doc.set(skirtRect, &Rect::height, 60_cm);

    EXPECT((!(OpId(skirtRect) == OpId(bandRect))), "the copy has its own operation");
    EXPECT((doc.get(skirt).name == "skirt"), "the copy has its own name");

    doc.set(waist, 80_cm);
    const Result result = evaluate(doc);
    EXPECT_NEAR((result[band].length(bandRect.top())), (80.0), "original follows waist");
    EXPECT_NEAR((result[skirt].length(skirtRect.top())), (80.0), "copy follows waist");
    EXPECT_NEAR((result[band].length(bandRect.left())), (4.0), "original keeps its height");
    EXPECT_NEAR((result[skirt].length(skirtRect.left())), (60.0), "copy has its own height");
    EXPECT_THROWS([&] { (void)skirt[skirtRect]; }, std::out_of_range, "only originals can be looked up in a copy");
}

TEST_CASE("copy points references at the copy") {
    Document doc;
    const PanelId original = doc.add(Panel{.name = "original"});
    const OpRef<Rect> rect = doc.add(original, Rect{.width = 10_cm, .height = 20_cm});
    const OpRef<Curve> curve = doc.add(original, Curve{.edge = rect.top(), .bulge = 2_cm});

    const PanelCopy copy = doc.copy(original, Panel{.name = "copy"});
    const OpRef<Rect> copyRect = copy[rect];
    const OpRef<Curve> copyCurve = copy[curve];

    EXPECT((doc.get(copyCurve).edge == copyRect.top()), "the copied curve bends the copied rectangle");
    const Result result = evaluate(doc);
    EXPECT((result.ok()), "no errors");
    EXPECT((result[copy].edge(copyRect.top()).arc.has_value()), "the copy is curved");
}

TEST_CASE("a copied scale scales the copy, and follows the same parameter") {
    Document doc;
    const Param wider = doc.add(Parameter{.name = "wider", .value = 1.25, .unit = Unit::Fraction});
    const PanelId original = doc.add(Panel{.name = "original"});
    const OpRef<Rect> rect = doc.add(original, Rect{.width = 20_cm, .height = 20_cm});
    const OpRef<Scale> scale = doc.add(original, Scale{.x = wider, .y = 1.0});

    const PanelCopy copy = doc.copy(original, Panel{.name = "copy"});
    Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[copy].length(copy[rect].bottom())), (25.0), "the copy is scaled as the original is");
    doc.set(wider, Expr(1.5));
    doc.set(copy[scale], &Scale::y, Expr(2.0));
    result = evaluate(doc);
    EXPECT_NEAR((result[copy].length(copy[rect].bottom())), (30.0), "both follow the parameter");
    EXPECT_NEAR((result[original].length(rect.left())), (20.0), "and the copy's own scale is its own");
}

TEST_CASE("a copied point is on the copy's edge, and so is its after-part") {
    Document doc;
    const PanelId original = doc.add(Panel{.name = "original"});
    const OpRef<Rect> rect = doc.add(original, Rect{.width = 10_cm, .height = 20_cm});
    const OpRef<AddPoint> point = doc.add(original, AddPoint{.at = {rect.top(), 0.5}});
    const OpRef<Curve> curve = doc.add(original, Curve{.edge = point.after(rect.top()), .bulge = 1_cm});

    const PanelCopy copy = doc.copy(original, Panel{.name = "copy"});
    const OpRef<Rect> copyRect = copy[rect];
    const OpRef<AddPoint> copyPoint = copy[point];
    EXPECT((doc.get(copyPoint).at.edge == copyRect.top()), "the copied point splits the copy's top");
    EXPECT((doc.get(copy[curve]).edge == copyPoint.after(copyRect.top())), "and what refers to its after-part follows it to the copy");
    const Result result = evaluate(doc);
    EXPECT((result.ok() && result[copy].edge(copyPoint.after(copyRect.top())).arc.has_value()),
           "the copy's after-part is curved, as the original's is");
}

TEST_CASE("a copied set length sets the length of the copy's edge") {
    Document doc;
    const PanelId original = doc.add(Panel{.name = "original"});
    const OpRef<Rect> rect = doc.add(original, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<SetLength> top = doc.add(original, SetLength{.edge = rect.top(), .length = 50_cm});

    const PanelCopy copy = doc.copy(original, Panel{.name = "copy"});
    const OpRef<Rect> copyRect = copy[rect];
    EXPECT((doc.get(copy[top]).edge == copyRect.top()), "the copied length is of the copy's top edge");
    doc.set(top, &SetLength::length, Expr(40_cm));
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[original].length(rect.top())), (40.0), "the original follows its own length");
    EXPECT_NEAR((result[copy].length(copyRect.top())), (50.0), "the copy follows its own");
}

TEST_CASE("every reference within a copied panel points into the copy, and one out of it stays") {
    Document doc;
    const PanelId other = doc.add(Panel{.name = "other"});
    const OpRef<Rect> elsewhere = doc.add(other, Rect{.width = 1_cm, .height = 1_cm});

    const PanelId original = doc.add(Panel{.name = "original"});
    const OpRef<Rect> rect = doc.add(original, Rect{.width = 10_cm, .height = 20_cm});
    const OpRef<Mirror> mirror = doc.add(original, Mirror{.across = rect.left()});
    const OpRef<Bezier> bezier = doc.add(original, Bezier{.edge = rect.top()});
    const OpRef<Line> line = doc.add(original, Line{.from = rect.bottomLeft(), .angle = 45_deg});
    const OpRef<LineBetween> across = doc.add(original, LineBetween{.from = rect.bottomLeft(), .to = mirror.image(rect.topRight())});
    const OpRef<Cut> cut = doc.add(original, Cut{.along = line.line()});
    const OpRef<AdjustPoint> adjust = doc.add(original, AdjustPoint{.corner = mirror.image(rect.topLeft())});
    const OpRef<AddPoint> point = doc.add(original, AddPoint{.at = {cut.farPart(rect.top()), 0.5}});
    const OpRef<SetLength> outside = doc.add(original, SetLength{.edge = elsewhere.top(), .length = 5_cm});
    const OpRef<Instance> instance = doc.add(original, Instance{.source = other});
    const OpRef<Offcut> offcut = doc.add(original, Offcut{.of = cut});

    const PanelCopy copy = doc.copy(original, Panel{.name = "copy"});
    const OpRef<Rect> r = copy[rect];
    const OpRef<Mirror> m = copy[mirror];

    EXPECT((doc.get(m).across == r.left()), "a mirror's edge");
    EXPECT((doc.get(copy[bezier]).edge == r.top()), "a free curve's edge");
    EXPECT((doc.get(copy[line]).from == r.bottomLeft()), "a line's corner");
    EXPECT((doc.get(copy[across]).from == r.bottomLeft()), "one end of a line between");
    EXPECT((doc.get(copy[across]).to == m.image(r.topRight())), "and the other, a mirror image");
    EXPECT((doc.get(copy[cut]).along == copy[line].line()), "a cut's line");
    EXPECT((doc.get(copy[adjust]).corner == m.image(r.topLeft())), "a mirrored corner");
    EXPECT((doc.get(copy[point]).at.edge == copy[cut].farPart(r.top())), "the far part a cut left");
    EXPECT((doc.get(copy[outside]).edge == elsewhere.top()), "an edge of another panel stays");
    EXPECT((doc.get(copy[instance]).source == other), "as does the panel an instance follows");
    EXPECT((OpId(doc.get(copy[offcut]).of) == OpId(copy[cut])), "an offcut of a cut in the panel follows it to the copy");
}

TEST_CASE("document copy is an independent snapshot") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = waist, .height = 4_cm});

    const Document snapshot = doc;  // what undo stores
    doc.set(waist, 80_cm);
    doc.rename(panel, "renamed");

    EXPECT_NEAR((evaluate(snapshot)[panel].length(rect.top())), (70.0), "snapshot keeps the old value");
    EXPECT_NEAR((evaluate(doc)[panel].length(rect.top())), (80.0), "document has the new value");
    EXPECT((snapshot.get(panel).name == "panel"), "snapshot keeps the old name");
}

TEST_CASE("remove, rename and move") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId a = doc.add(Panel{.name = "a"});
    const PanelId b = doc.add(Panel{.name = "b"});
    const OpRef<Rect> r1 = doc.add(a, Rect{.width = 1_cm, .height = 1_cm});
    const OpRef<Rect> r2 = doc.add(a, Rect{.width = 2_cm, .height = 2_cm});
    const OpRef<Rect> r3 = doc.add(a, Rect{.width = 3_cm, .height = 3_cm});

    doc.rename(waist, "waistline");
    EXPECT((doc.get(waist).name == "waistline"), "parameter renamed");

    doc.move(r3, 0);
    EXPECT((doc.operations(a) == std::vector<OpId>{r3, r1, r2}), "moved to the front");
    doc.move(r3, 2);
    EXPECT((doc.operations(a) == std::vector<OpId>{r1, r2, r3}), "moved to the back");

    doc.remove(r2);
    EXPECT((doc.operations(a) == std::vector<OpId>{r1, r3}), "operation removed");
    EXPECT((!doc.contains(OpId(r2))), "removed operation is gone");

    doc.remove(b);
    EXPECT((doc.panels() == std::vector<PanelId>{a}), "panel removed");
}

TEST_CASE("unknown handles throw") {
    Document doc;
    Document other;
    Param foreign = other.add(Parameter{.name = "x", .value = 1});
    PanelId panel = doc.add(Panel{.name = "panel"});
    OpRef<Rect> rect = doc.add(panel, Rect{.width = 1_cm, .height = 1_cm});
    doc.remove(panel);

    EXPECT_THROWS([&] { doc.set(foreign, 2); }, std::out_of_range, "set unknown parameter");
    EXPECT_THROWS([&] { doc.rename(foreign, "y"); }, std::out_of_range, "rename unknown parameter");
    EXPECT_THROWS([&] { doc.remove(foreign); }, std::out_of_range, "remove unknown parameter");
    EXPECT_THROWS([&] { (void)doc.get(foreign); }, std::out_of_range, "get unknown parameter");
    EXPECT((!doc.contains(foreign)), "an unknown parameter is not contained");

    EXPECT_THROWS([&] { (void)doc.get(panel); }, std::out_of_range, "get removed panel");
    EXPECT_THROWS([&] { doc.add(panel, Rect{}); }, std::out_of_range, "add to removed panel");
    EXPECT_THROWS([&] { doc.rename(panel, "again"); }, std::out_of_range, "rename removed panel");
    EXPECT_THROWS([&] { doc.place(panel, {1, 2}); }, std::out_of_range, "place removed panel");
    EXPECT_THROWS([&] { doc.remove(panel); }, std::out_of_range, "remove removed panel");
    EXPECT_THROWS([&] { (void)doc.copy(panel, Panel{}); }, std::out_of_range, "copy removed panel");
    EXPECT_THROWS([&] { (void)doc.operations(panel); }, std::out_of_range, "operations of removed panel");
    EXPECT((!doc.contains(panel)), "a removed panel is not contained");

    EXPECT_THROWS([&] { doc.set(rect, &Rect::width, 2_cm); }, std::out_of_range, "set on removed operation");
    EXPECT_THROWS([&] { doc.set(rect, FieldId{0}, 2_cm); }, std::out_of_range, "set a field of removed operation");
    EXPECT_THROWS([&] { doc.remove(OpId(rect)); }, std::out_of_range, "remove removed operation");
    EXPECT_THROWS([&] { doc.setEnabled(rect, false); }, std::out_of_range, "switch off removed operation");
    EXPECT_THROWS([&] { doc.move(rect, 0); }, std::out_of_range, "move removed operation");
    EXPECT_THROWS([&] { (void)doc.enabled(rect); }, std::out_of_range, "whether removed operation is on");
    EXPECT_THROWS([&] { (void)doc.get(OpId(rect)); }, std::out_of_range, "get removed operation");
    EXPECT_THROWS([&] { (void)doc.panelOf(rect); }, std::out_of_range, "panel of removed operation");
    EXPECT((!doc.contains(OpId(rect))), "a removed operation is not contained");

    const PanelId kept = doc.add(Panel{.name = "kept"});
    const SeamId seam = doc.add(Seam::between({kept, rect.top()}, {kept, rect.bottom()}));
    EXPECT_THROWS([&] { doc.set(seam, Seam::between({panel, rect.top()}, {kept, rect.bottom()})); }, std::out_of_range,
                  "a seam cannot be set to a removed panel");
    doc.remove(seam);
    EXPECT_THROWS([&] { doc.remove(seam); }, std::out_of_range, "remove removed seam");
    EXPECT_THROWS([&] { doc.set(seam, Seam::between({kept, rect.top()}, {kept, rect.bottom()})); }, std::out_of_range, "set removed seam");
    EXPECT_THROWS([&] { (void)doc.get(seam); }, std::out_of_range, "get removed seam");
    EXPECT((!doc.contains(seam)), "a removed seam is not contained");
}

TEST_CASE("a panel follows its first operation that is switched on, if that is an instance") {
    Document doc;
    const PanelId source = doc.add(Panel{.name = "source"});
    doc.add(source, Rect{.width = 1_cm, .height = 1_cm});
    const PanelId panel = doc.add(Panel{.name = "panel"});
    const OpRef<Rect> before = doc.add(panel, Rect{.width = 1_cm, .height = 1_cm});
    const OpRef<Instance> instance = doc.add(panel, Instance{.source = source});

    EXPECT((!doc.instanceOf(panel)), "a shape of its own comes first");
    doc.setEnabled(before, false);
    EXPECT((doc.instanceOf(panel) && doc.instanceOf(panel)->source == source), "with it switched off, the instance comes first");
    doc.setEnabled(instance, false);
    EXPECT((!doc.instanceOf(panel)), "with both switched off, it follows nothing");
}

namespace {

// A front and a back leg, sewn down both sides (one seam start to start, so
// that which way a stretch runs has something to keep).
struct Legs {
    Document doc;
    PanelId front, back;
    OpRef<Rect> frontRect, backRect;
    Legs() {
        front = doc.add(Panel{.name = "front"});
        frontRect = doc.add(front, Rect{.width = 20_cm, .height = 90_cm});
        back = doc.add(Panel{.name = "back"});
        backRect = doc.add(back, Rect{.width = 24_cm, .height = 90_cm});
        doc.add(Seam::between({front, frontRect.right()}, {back, backRect.left()}));
        doc.add(Seam{.a = {SeamStretch::whole({back, backRect.right()})}, .b = {SeamStretch::whole({front, frontRect.left()})}});
    }
    PanelId instance(PanelId source,
                     bool mirrored = true) {
        const PanelId panel = doc.add(Panel{.name = "instance"});
        doc.add(panel, Instance{.source = source, .mirrored = mirrored});
        return panel;
    }
    // Whether a seam joins these two whole edges, in this order: the start of `a` to the end of `b`, or to its start.
    bool sewn(const PanelEdge& a,
              const PanelEdge& b,
              bool startToStart = false) const {
        const Seam wanted{.a = {SeamStretch::whole(a)}, .b = {SeamStretch::whole(b, startToStart)}};
        return std::ranges::any_of(doc.seams(), [&](SeamId id) { return doc.get(id) == wanted; });
    }
};

}  // namespace

TEST_CASE("an instance is sewn as its source once the other side has an instance too, whichever comes first") {
    for (const bool frontFirst : {true, false}) {
        Legs legs;
        const PanelId first = legs.instance(frontFirst ? legs.front : legs.back);
        EXPECT((legs.doc.sewAsSource(first).added.empty() && legs.doc.seams().size() == 2), "alone, there is nothing to sew to");
        const PanelId second = legs.instance(frontFirst ? legs.back : legs.front);
        const std::vector<SeamId> added = legs.doc.sewAsSource(second).added;
        const PanelId front = frontFirst ? first : second;
        const PanelId back = frontFirst ? second : first;
        EXPECT((added.size() == 2 && legs.doc.seams().size() == 4), "with both there, both seams come");
        EXPECT((legs.sewn({front, legs.frontRect.right()}, {back, legs.backRect.left()})), "the same two edges, on the same sides");
        EXPECT((legs.sewn({back, legs.backRect.right()}, {front, legs.frontRect.left()}, true)), "and start to start stays start to start");
        EXPECT((legs.doc.sewAsSource(first).added.empty() && legs.doc.sewAsSource(second).added.empty() && legs.doc.seams().size() == 4),
               "asked again, nothing is added twice");
    }
}

TEST_CASE("a seam within the source is made within the instance") {
    Legs legs;
    const PanelId tube = legs.doc.add(Panel{.name = "tube"});
    const OpRef<Rect> rect = legs.doc.add(tube, Rect{.width = 30_cm, .height = 60_cm});
    legs.doc.add(Seam::between({tube, rect.left()}, {tube, rect.right()}));
    const PanelId other = legs.instance(tube);
    EXPECT((legs.doc.sewAsSource(other).added.size() == 1 && legs.sewn({other, rect.left()}, {other, rect.right()})),
           "the instance is closed as its source is");
    EXPECT((legs.doc.sewAsSource(other).added.empty() && legs.doc.seams().size() == 4), "once");
}

// #70
TEST_CASE("an instance's edge sewn by hand to something else does not get the source's seam as well, and says how many were left") {
    Legs legs;
    const PanelId tube = legs.doc.add(Panel{.name = "tube"});
    const OpRef<Rect> rect = legs.doc.add(tube, Rect{.width = 30_cm, .height = 60_cm});
    legs.doc.add(Seam::between({tube, rect.left()}, {tube, rect.right()}));
    const PanelId other = legs.instance(tube);
    const PanelId gusset = legs.doc.add(Panel{.name = "gusset"});
    const OpRef<Rect> piece = legs.doc.add(gusset, Rect{.width = 5_cm, .height = 60_cm});
    legs.doc.add(Seam::between({other, rect.right()}, {gusset, piece.left()}));
    const std::size_t before = legs.doc.seams().size();
    const SewnAsSource sewn = legs.doc.sewAsSource(other);
    EXPECT((sewn.added.empty() && sewn.left == 1 && legs.doc.seams().size() == before),
           "the edge sewn to the gusset is not sewn twice, and one seam is said to be left");
}

// #72
TEST_CASE("copies are sewn to each other as their originals are, a seam within one too; a seam to a panel not copied is not") {
    Legs legs;
    // A dart's legs, sewn within the front.
    legs.doc.add(Seam{.a = {{legs.front, {legs.frontRect.top(), 0.4}, {legs.frontRect.top(), 0.45}, true}},
                      .b = {{legs.front, {legs.frontRect.top(), 0.55}, {legs.frontRect.top(), 0.5}, false}}});
    const PanelId band = legs.doc.add(Panel{.name = "band"});
    const OpRef<Rect> bandRect = legs.doc.add(band, Rect{.width = 44_cm, .height = 4_cm});
    legs.doc.add(Seam::between({legs.front, legs.frontRect.top()}, {band, bandRect.bottom()}));
    const std::array copies{legs.doc.copy(legs.front, Panel{.name = "front copy"}), legs.doc.copy(legs.back, Panel{.name = "back copy"})};
    const PanelCopy& front = copies[0];
    const PanelCopy& back = copies[1];
    EXPECT((front.source() == legs.front && back.source() == legs.back), "each copy knows what it copies");
    const std::vector<SeamId> added = legs.doc.sewAsOriginals(copies);
    EXPECT((added.size() == 3 && legs.doc.seams().size() == 7), "the two side seams and the dart come, the band's does not");
    EXPECT((legs.sewn({front, front[legs.frontRect].right()}, {back, back[legs.backRect].left()})),
           "the copies' own edges are sewn, as the originals' are");
    EXPECT((legs.sewn({back, back[legs.backRect].right()}, {front, front[legs.frontRect].left()}, true)),
           "start to start stays start to start");
    const Seam& dart = legs.doc.get(added.back());
    EXPECT((dart.a.front().panel == front.panel() && dart.a.front().from == OnEdge{front[legs.frontRect].top(), 0.4} &&
            dart.b.front().to == OnEdge{front[legs.frontRect].top(), 0.5}),
           "the dart's legs are sewn in the copy, at the same places");
    EXPECT((evaluate(legs.doc).ok()), "and every seam can be sewn");
}

TEST_CASE("a seam from the source to its own instance is not copied") {
    Legs legs;
    const PanelId front = legs.instance(legs.front);
    // The centre seam, by hand: the front to its mirror image.
    legs.doc.add(Seam::between({legs.front, legs.frontRect.top()}, {front, legs.frontRect.top()}));
    EXPECT((legs.doc.sewAsSource(front).added.empty()), "the other side has no instance of its own");
    const PanelId back = legs.instance(legs.back);
    EXPECT((legs.doc.sewAsSource(back).added.size() == 2 && legs.doc.seams().size() == 5),
           "the leg seams come, the centre seam stays alone");
    EXPECT((legs.doc.sewAsSource(front).added.empty()), "and nothing more for the first");
}

TEST_CASE("a second pair of instances is sewn to itself, not to the first") {
    Legs legs;
    const PanelId front1 = legs.instance(legs.front);
    const PanelId back1 = legs.instance(legs.back);
    CHECK(legs.doc.sewAsSource(back1).added.size() == 2);
    const PanelId front2 = legs.instance(legs.front);
    EXPECT((legs.doc.sewAsSource(front2).added.empty()), "the one instance of the back is taken");
    const PanelId back2 = legs.instance(legs.back);
    EXPECT((legs.doc.sewAsSource(back2).added.size() == 2), "the second pair is sewn");
    EXPECT((legs.sewn({front2, legs.frontRect.right()}, {back2, legs.backRect.left()}) &&
            legs.sewn({back2, legs.backRect.right()}, {front2, legs.frontRect.left()}, true)),
           "to each other");
    EXPECT((legs.doc.sewAsSource(front1).added.empty() && legs.doc.sewAsSource(back1).added.empty() && legs.doc.seams().size() == 6),
           "and the first pair keeps to itself");
}

TEST_CASE("the newest free instance is the other side of a copied seam") {
    Legs legs;
    const PanelId older = legs.instance(legs.back);
    const PanelId newer = legs.instance(legs.back);
    const PanelId front = legs.instance(legs.front);
    CHECK(legs.doc.sewAsSource(front).added.size() == 2);
    EXPECT((legs.sewn({front, legs.frontRect.right()}, {newer, legs.backRect.left()})), "the newer one");
    EXPECT((legs.doc.sewAsSource(older).added.empty()), "the older finds the front taken");
}

TEST_CASE("a plain instance and a mirrored one are not sewn together by their sources' seams") {
    Legs legs;
    const PanelId front = legs.instance(legs.front, false);
    const PanelId mirrored = legs.instance(legs.back, true);
    EXPECT((legs.doc.sewAsSource(front).added.empty() && legs.doc.sewAsSource(mirrored).added.empty() && legs.doc.seams().size() == 2),
           "one of each kind: nothing");
    const PanelId plain = legs.instance(legs.back, false);
    EXPECT((legs.doc.sewAsSource(plain).added.size() == 2 && legs.sewn({front, legs.frontRect.right()}, {plain, legs.backRect.left()})),
           "two plain ones are sewn");
}

TEST_CASE("an instance of an instance is sewn as the instance it follows") {
    Legs legs;
    const PanelId front = legs.instance(legs.front);
    const PanelId back = legs.instance(legs.back);
    CHECK(legs.doc.sewAsSource(back).added.size() == 2);
    const PanelId frontOfFront = legs.instance(front, false);
    EXPECT((legs.doc.sewAsSource(frontOfFront).added.empty()), "the other side is not there yet");
    const PanelId backOfBack = legs.instance(back, false);
    EXPECT((legs.doc.sewAsSource(backOfBack).added.size() == 2), "the seams of the instances are copied on");
    EXPECT((legs.sewn({frontOfFront, legs.frontRect.right()}, {backOfBack, legs.backRect.left()})), "between the two that follow them");
}

TEST_CASE("a copied seam never goes to the panel the instance follows") {
    Legs legs;
    const PanelId mirrored = legs.instance(legs.front);
    legs.doc.add(Seam::between({mirrored, legs.frontRect.top()}, {legs.front, legs.frontRect.top()}));
    // The mirrored front is itself a mirrored instance of the front, its neighbour here.
    const PanelId further = legs.instance(mirrored);
    EXPECT((legs.doc.sewAsSource(further).added.empty() && legs.doc.seams().size() == 3),
           "there is no other instance of the front to sew to");
}

TEST_CASE("only an instance is sewn as its source") {
    Legs legs;
    EXPECT((!legs.doc.instanceOf(legs.front) && legs.doc.sewAsSource(legs.front).added.empty()), "a panel with its own shape adds nothing");
    const PanelId front = legs.instance(legs.front);
    const PanelId back = legs.instance(legs.back, false);
    REQUIRE(legs.doc.instanceOf(front).has_value());
    EXPECT(
        (legs.doc.instanceOf(front)->source == legs.front && legs.doc.instanceOf(front)->mirrored && !legs.doc.instanceOf(back)->mirrored),
        "it says what it follows, and how");
    legs.doc.setEnabled(legs.doc.operations(back).front(), false);
    EXPECT((!legs.doc.instanceOf(back) && legs.doc.sewAsSource(back).added.empty()), "switched off, it follows nothing");
    legs.doc.remove(back);
    EXPECT_THROWS([&] { legs.doc.sewAsSource(back); }, std::out_of_range, "an unknown panel");
    EXPECT_THROWS([&] { (void)legs.doc.instanceOf(back); }, std::out_of_range, "an unknown panel to read");
}

TEST_CASE("the avatar is part of the document: a copy shares it, and putting on another leaves the copy's") {
    Document doc;
    EXPECT((!doc.avatar()), "a new document has no body");
    const auto first = std::make_shared<const Avatar>(
        Avatar{.name = "first.obj", .surface = {.points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, .triangles = {{0, 1, 2}}}});
    doc.setAvatar(first);
    const Document before = doc;
    EXPECT((before.avatar() == first), "the copy has the same one, not a copy of its points");
    doc.setAvatar(std::make_shared<const Avatar>(Avatar{.name = "second.obj", .surface = {}}));
    EXPECT((before.avatar() == first && doc.avatar()->name == "second.obj"), "as undo needs it");
    doc.setAvatar(nullptr);
    EXPECT((!doc.avatar()), "and it can be taken off");
}

// #250
TEST_CASE("a panel with no fabric chosen is cut from what it follows is cut from, else from the document's first fabric") {
    Document doc;
    EXPECT((doc.fabrics() == std::vector{FabricId{}} && doc.get(FabricId{}) == Fabric{}), "a new document has one fabric");
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId instance = doc.add(Panel{.name = "instance"});
    doc.add(instance, Instance{.source = front});
    const OpRef<Line> line = doc.add(front, Line{.from = rect.topLeft(), .angle = 300_deg});
    const PanelId piece = doc.add(Panel{.name = "piece"});
    doc.add(piece, Offcut{.of = doc.add(front, Cut{.along = line.line(), .keep = Cut::Side::Left})});
    const auto allFrom = [&](FabricId fabric) {
        return doc.fabricOf(front) == fabric && doc.fabricOf(instance) == fabric && doc.fabricOf(piece) == fabric;
    };
    EXPECT(allFrom(FabricId{}), "all are cut from it");

    const FabricId red = doc.add(Fabric{.name = "Red"});
    const FabricId blue = doc.add(Fabric{.name = "Blue"});
    doc.setFabric(front, red);
    EXPECT(allFrom(red), "an instance and a split off piece follow their source");
    doc.setFabric(instance, blue);
    EXPECT((doc.fabricOf(instance) == blue && doc.fabricOf(front) == red), "until they have a fabric of their own");
    const PanelCopy copy = doc.copy(front, doc.get(front));
    EXPECT(doc.fabricOf(copy) == red, "a copy has the fabric it is given");

    doc.remove(red);
    EXPECT((!doc.contains(red) && doc.fabricOf(front) == FabricId{} && doc.fabricOf(instance) == blue),
           "a removed fabric leaves its panels with the first one");
    doc.remove(FabricId{});
    EXPECT((doc.fabricOf(front) == blue), "which may be removed too, and the next is first");
    EXPECT_THROWS([&] { doc.remove(blue); }, std::invalid_argument, "but not the only one");
    EXPECT_THROWS([&] { doc.setFabric(front, red); }, std::out_of_range, "a fabric that is gone cannot be chosen");
}

TEST_CASE(
    "a panel with no grain of its own has that of what it follows, turned the other way where it is mirrored; else it is straight up") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId same = doc.add(Panel{.name = "same"});
    const PanelId mirrored = doc.add(Panel{.name = "mirrored"});
    const PanelId back = doc.add(Panel{.name = "back"});
    doc.add(same, Instance{.source = front});
    doc.add(mirrored, Instance{.source = front, .mirrored = true});
    doc.add(back, Instance{.source = mirrored, .mirrored = true});
    const OpRef<Line> line = doc.add(front, Line{.from = rect.topLeft(), .angle = 300_deg});
    const PanelId piece = doc.add(Panel{.name = "piece"});
    doc.add(piece, Offcut{.of = doc.add(front, Cut{.along = line.line(), .keep = Cut::Side::Left})});
    EXPECT((doc.grainOf(front) == 0.0 && doc.grainOf(mirrored) == 0.0), "straight up");

    doc.setGrain(front, 30.0);
    EXPECT((doc.grainOf(front) == 30.0 && doc.grainOf(same) == 30.0 && doc.grainOf(piece) == 30.0),
           "an instance and a split off piece follow");
    EXPECT((doc.grainOf(mirrored) == -30.0 && doc.grainOf(back) == 30.0), "a mirror turns it the other way, and a second one back");
    doc.setGrain(mirrored, 10.0);
    EXPECT((doc.grainOf(mirrored) == 10.0 && doc.grainOf(back) == -10.0 && doc.grainOf(front) == 30.0), "until it has one of its own");
    EXPECT(doc.grainOf(doc.copy(front, doc.get(front))) == 30.0, "a copy has it too");
    doc.setGrain(mirrored, std::nullopt);
    EXPECT(doc.grainOf(mirrored) == -30.0, "taken away, it follows again");
}

TEST_CASE("a measurement is kept through a body of the same triangles, and is to be placed again on another") {
    Document doc;
    const auto body = [](double wide, std::vector<std::array<std::uint32_t, 3>> triangles) {
        return std::make_shared<const Avatar>(Avatar{
            .name = "body.obj", .surface = {.points = {{0, 0, 0}, {wide, 0, 0}, {0, 1, 0}, {0, 0, 1}}, .triangles = std::move(triangles)}});
    };
    doc.setAvatar(body(1.0, {{0, 1, 2}}));
    const Measurement waist{.name = "waist", .lie = TapeLie::Level, .spots = {SurfaceSpot{0, 0.25, 0.5}}, .length = 68.5};
    const MeasurementId id = doc.add(waist);
    EXPECT((doc.contains(id) && doc.measurements() == std::vector<MeasurementId>{id} && doc.get(id) == waist), "added");

    doc.setAvatar(body(2.0, {{0, 1, 2}}));
    EXPECT(doc.get(id) == waist, "reshaped, with the same triangles: the spot means the same place");
    const Document before = doc;
    doc.setAvatar(body(2.0, {{0, 2, 3}}));
    EXPECT((!doc.get(id).placed() && doc.get(id).length == 68.5 && doc.get(id).name == "waist"),
           "other triangles: to be placed, with its name and last length");
    EXPECT(before.get(id).placed(), "the copy made before has it still, as undo needs");

    Measurement other = waist;
    other.name = "hip";
    doc.set(id, other);
    EXPECT(doc.get(id).name == "hip", "changed");
    doc.setAvatar(nullptr);
    EXPECT(!doc.get(id).placed(), "with the body taken off, too");
    doc.remove(id);
    EXPECT((!doc.contains(id) && doc.measurements().empty()), "removed");
    EXPECT_THROWS([&] { (void)doc.get(id); }, std::out_of_range, "an unknown measurement");
    EXPECT_THROWS([&] { doc.remove(id); }, std::out_of_range, "to remove either");
}

TEST_CASE("a copy of a panel keeps the line length on the copy's own line") {
    Document doc;
    const PanelId original = doc.add(Panel{.name = "original"});
    const OpRef<Rect> rect = doc.add(original, Rect{.width = 20_cm, .height = 30_cm});
    const LineOnEdges across = lineOnEdges(doc, original, {rect.left(), 0.5}, {rect.right(), 0.5});
    const OpRef<SetLineLength> width = doc.add(original, SetLineLength{.line = across.line.line(), .length = 30_cm});
    const PanelCopy copy = doc.copy(original, Panel{.name = "copy"});
    EXPECT((doc.get(copy[width]).line == copy[across.line].line()), "the copied length is of the copy's line");
    doc.set(width, &SetLineLength::length, Expr(40_cm));
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    const InternalLine& mine = result[original].line(across.line.line());
    const InternalLine& theirs = result[copy].line(copy[across.line].line());
    EXPECT_NEAR((length(mine.end - mine.start)), (40.0), "the original follows its own");
    EXPECT_NEAR((length(theirs.end - theirs.start)), (30.0), "the copy its own");
}

TEST_CASE("a seam walked from its other end, or with its sides the other way round, sews the same places together") {
    Document doc;
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 30_cm});
    const Seam seam = Seam::between({front, frontRect.right()}, {back, backRect.left()});
    EXPECT((seam.sewsAs(Seam::between({back, backRect.left()}, {front, frontRect.right()}))),
           "the same two edges, chosen the other way round");
    EXPECT((seam.sewsAs(seam.turned()) && seam.turned().a.front() == SeamStretch::whole({front, frontRect.right()}, false)),
           "walked from the other end");
    Seam twisted = seam;
    twisted.b = {twisted.b.front().turned()};
    EXPECT((!seam.sewsAs(twisted)), "one side turned round is another seam");
}

TEST_CASE("a copy of a panel keeps its creases, on the copy's own line") {
    Document doc;
    const PanelId original = doc.add(Panel{.name = "original"});
    const OpRef<Rect> rect = doc.add(original, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<LineBetween> line = doc.add(
        original, LineBetween{.from = rect.bottomLeft(), .fromOffset = {0_cm, 10_cm}, .to = rect.bottomRight(), .toOffset = {0_cm, 10_cm}});
    const OpRef<Crease> crease = doc.add(original, Crease{.line = line.line(), .angle = 180_deg, .hold = 0.5});
    const PanelCopy copy = doc.copy(original, Panel{.name = "copy"});
    EXPECT((doc.get(copy[crease]).line == copy[line].line()), "the copy creases its own line");
    doc.set(crease, &Crease::angle, Expr(90_deg));
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[original].line(line.line()).fold->angle), (90.0), "the original follows its own angle");
    EXPECT_NEAR((result[copy].line(copy[line].line()).fold->angle), (180.0), "the copy keeps its own");
}

TEST_CASE("a copy of a panel keeps its dart, on the copy's own edge") {
    Document doc;
    const PanelId original = doc.add(Panel{.name = "original"});
    const OpRef<Rect> rect = doc.add(original, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Dart> dart = doc.add(original, Dart{.at = {rect.top(), 9_cm}, .width = 2_cm, .height = 8_cm, .legs = Dart::Legs::Concave});
    const PanelCopy copy = doc.copy(original, Panel{.name = "copy"});
    EXPECT((doc.get(copy[dart]).at.edge == copy[rect].top() && doc.get(copy[dart]).legs == Dart::Legs::Concave),
           "the copy has a dart in its own top, the same kind");
    doc.set(dart, &Dart::height, Expr(5_cm));
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[original].position(dart.tip()).y), (15.0), "the original's is 5 cm deep");
    EXPECT_NEAR((result[copy].position(copy[dart].tip()).y), (12.0), "the copy's still 8 cm");
}

TEST_CASE("a copy of a panel keeps its pleats, on the copy's own edge") {
    Document doc;
    const PanelId original = doc.add(Panel{.name = "original"});
    const OpRef<Rect> rect = doc.add(original, Rect{.width = 24_cm, .height = 20_cm});
    const OpRef<Pleats> pleats = doc.add(original, Pleats{.edge = rect.top(), .count = 2, .depth = 3_cm, .kind = Pleats::Kind::Box});
    const PanelCopy copy = doc.copy(original, Panel{.name = "copy"});
    EXPECT((doc.get(copy[pleats]).edge == copy[rect].top() && doc.get(copy[pleats]).kind == Pleats::Kind::Box),
           "the copy pleats its own top, the same kind");
    doc.set(pleats, &Pleats::count, Expr(1.0));
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT((result[original].pleats.size() == 2 && result[copy].pleats.size() == 4), "each follows its own count");
}
