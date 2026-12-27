#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Operations.h"
#include "twintailor/session/TableSeams.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// Two panels 20 wide and 10 high, 20 apart: the first one's right side is sewn
// to the second one's left, and its top to the second one's bottom.
struct Sewn {
    Document doc;
    PanelId a, b;
    OpRef<Rect> first, second;
    SeamId sides, ends;
    Sewn() {
        a = doc.add(Panel{.name = "a"});
        first = doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
        b = doc.add(Panel{.name = "b", .at = {40, 0}});
        second = doc.add(b, Rect{.width = 20_cm, .height = 10_cm});
        sides = doc.add(Seam::between({a, first.right()}, {b, second.left()}));
        ends = doc.add(Seam::between({a, first.top()}, {b, second.bottom()}));
    }
    std::vector<TableSeam> seams() const { return tableSeams(doc, evaluate(doc)); }
};

}  // namespace

TEST_CASE("a seam on the table has its two sewn edges where the panels are, and links between the ends that meet") {
    Sewn sewn;
    const std::vector<TableSeam> seams = sewn.seams();
    REQUIRE((seams.size() == 2 && seams[0].seam == sewn.sides && seams[0].parts.size() == 2));
    for (const Vec2& point : seams[0].parts[0].along) {
        EXPECT_NEAR(point.x, 20.0, 1e-9);
    }
    for (const Vec2& point : seams[0].parts[1].along) {
        EXPECT_NEAR(point.x, 40.0, 1e-9);
    }
    EXPECT((!seams[0].parts[0].sideB && seams[0].parts[1].sideB), "the first side's part, then the second's");
    EXPECT((seams[0].parts[0].along.front().y == 0.0 && seams[0].parts[1].along.front().y == 0.0),
           "each as it is walked: both from the bottom");
    REQUIRE(seams[0].links.size() == 2);
    const Vec2 wentTo = seams[0].links[0].second;
    Seam twisted = sewn.doc.get(sewn.sides);
    twisted.b = {twisted.b.front().turned()};
    sewn.doc.set(sewn.sides, twisted);
    EXPECT((!(sewn.seams()[0].links[0].second == wentTo)), "one side turned round, each end goes to the other end");
}

// #335
TEST_CASE("an uneven seam on the table says how much longer its first side is; an even one says nothing") {
    Sewn sewn;
    EXPECT((sewn.seams()[0].longerBy == 0.0), "two sides 10 cm long are even");
    sewn.doc.set(sewn.second, &Rect::height, 12_cm);
    EXPECT_NEAR(sewn.seams()[0].longerBy, -2.0, 1e-9);
    sewn.doc.set(sewn.second, &Rect::height, Expr(10.04));
    EXPECT((sewn.seams()[0].longerBy == 0.0), "less than half a millimetre is even, as the seam's card says");
}

TEST_CASE(
    "a seam sewn from one place, as a dart's legs from its tip, has no links; a seam beside it has no link to an end of the opening") {
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> body = doc.add(back, Rect{.width = 40_cm, .height = 30_cm});
    const OpRef<Dart> dart = doc.add(back, Dart{.at = {body.top(), Expr(20.0)}});
    const PanelId left = doc.add(Panel{.name = "left", .at = {0, 40}});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 19_cm, .height = 4_cm});
    const PanelId right = doc.add(Panel{.name = "right", .at = {21, 40}});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 19_cm, .height = 4_cm});
    doc.add(Seam::between({back, body.top()}, {left, leftRect.bottom()}));
    doc.add(Seam::between({back, dart.after(body.top())}, {right, rightRect.bottom()}));
    std::vector<TableSeam> seams = tableSeams(doc, evaluate(doc));
    REQUIRE(seams.size() == 2);
    EXPECT((seams[0].links.size() == 2 && seams[1].links.size() == 2), "beside an open dart, each seam has a link at both its ends");

    doc.add(Seam::between({back, dart.firstLeg()}, {back, dart.secondLeg()}));
    seams = tableSeams(doc, evaluate(doc));
    REQUIRE(seams.size() == 3);
    EXPECT((seams[2].fromOnePlace && seams[2].parts.size() == 2 && seams[2].links.empty()),
           "the legs are sewn from one place, the tip: the seam has its two legs and no links");
    EXPECT((!seams[0].fromOnePlace && !seams[1].fromOnePlace), "the seams beside it are not");
    REQUIRE((seams[0].links.size() == 1 && seams[1].links.size() == 1));
    for (const TableSeam& beside : {seams[0], seams[1]}) {
        EXPECT((std::abs(beside.links[0].first.x - 20.0) > 5.0),
               "each keeps the link at the panel's corner, and has none to an end of the opening");
    }
}

TEST_CASE("a click takes the seam with the nearest sewn edge, or where none is near, the nearest link") {
    const Sewn sewn;
    const std::vector<TableSeam> seams = sewn.seams();
    EXPECT((seamAt(seams, {20.4, 5.0}, 1.0, Links::Drawn) == sewn.sides), "beside the one edge");
    EXPECT((seamAt(seams, {39.5, 5.0}, 1.0, Links::Drawn) == sewn.sides), "and beside the other");
    EXPECT((seamAt(seams, {50.0, -0.6}, 1.0, Links::Drawn) == sewn.ends), "another seam's edge");
    EXPECT((!seamAt(seams, {10.0, 5.0}, 1.0, Links::Drawn)), "inside a panel, away from its seams, nothing");
    EXPECT((!seamAt(seams, {-3.0, 5.0}, 1.0, Links::Drawn)), "farther than the reach, nothing");
    const auto [from, to] = seams[0].links[0];
    EXPECT((seamAt(seams, (from + to) * 0.5, 0.3, Links::Drawn) == sewn.sides), "halfway along a link");
    EXPECT((!seamAt(seams, (from + to) * 0.5, 0.3, Links::NotDrawn)),
           "but not where the links are not drawn: a line that is not there takes nothing");
    EXPECT((seamAt(seams, {20.0, 8.0}, 5.0, Links::Drawn) == sewn.sides), "an edge in reach is taken before a link that is nearer");
}

TEST_CASE("a box takes the seams whose sewn edge it holds or crosses, not those it only reaches by a link") {
    const Sewn sewn;
    const std::vector<TableSeam> seams = sewn.seams();
    EXPECT((seamsIn(seams, {19, -1}, {21, 11}) == std::vector<SeamId>{sewn.sides, sewn.ends}),
           "around a side: its seam, and the one whose edge ends there");
    EXPECT((seamsIn(seams, {19, 6}, {21, 4}) == std::vector<SeamId>{sewn.sides}), "across the middle of an edge, from any two corners");
    EXPECT((seamsIn(seams, {2, 2}, {18, 8}).empty()), "inside a panel");
    const auto [from, to] = seams[0].links[0];
    const Vec2 halfway = (from + to) * 0.5;
    EXPECT((seamsIn(seams, halfway - Vec2{1, 1}, halfway + Vec2{1, 1}).empty()), "over a link only");
}

TEST_CASE("a broken seam keeps the edge that is there, without links") {
    Sewn sewn;
    sewn.doc.remove(sewn.second);
    const std::vector<TableSeam> seams = sewn.seams();
    REQUIRE((seams.size() == 2 && seams[0].parts.size() == 1));
    EXPECT((seams[0].parts[0].panel == sewn.a && seams[0].links.empty() && seams[0].stitches.empty()),
           "the first panel's edge alone, with no links or stitch lines");
    EXPECT((seamAt(seams, {20.0, 5.0}, 1.0, Links::Drawn) == sewn.sides), "and it can still be chosen");
}

TEST_CASE("a seam that folds the cloth says on the table how far") {
    Sewn sewn;
    Seam folded = sewn.doc.get(sewn.sides);
    folded.fold = -180.0;
    sewn.doc.set(sewn.sides, folded);
    const std::vector<TableSeam> seams = sewn.seams();
    EXPECT((seams[0].fold == -180.0 && seams[1].fold == 0.0), "the one folds right back, the other not at all");
}

TEST_CASE("a seam switched off lies on the table as before, says that it is off, and can be chosen") {
    Sewn sewn;
    Seam off = sewn.doc.get(sewn.sides);
    off.on = false;
    sewn.doc.set(sewn.sides, off);
    const std::vector<TableSeam> seams = sewn.seams();
    EXPECT((!seams[0].on && seams[1].on), "the one is off");
    EXPECT((seams[0].parts.size() == 2 && seams[0].links.size() == 2), "with both edges and its links");
    EXPECT((seamAt(seams, {20.0, 5.0}, 1.0, Links::Drawn) == sewn.sides), "and a click takes it");
}

TEST_CASE(
    "a seam of one edge to two lies along its parts, with a link where the two meet and stitch lines that do not cross; on panels apart, a link at the end of each edge and at the start of the next; a part of an edge lies only where it is sewn") {
    Document doc;
    const PanelId band = doc.add(Panel{.name = "band", .at = {0, 20}});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 40_cm, .height = 4_cm});
    const PanelId front = doc.add(Panel{.name = "front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId back = doc.add(Panel{.name = "back", .at = {20, 0}});
    const OpRef<Rect> backRect = doc.add(back, Rect{.width = 20_cm, .height = 10_cm});
    doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                 .b = {SeamStretch::whole({front, frontRect.top()}, false), SeamStretch::whole({back, backRect.top()}, false)}});
    std::vector<TableSeam> seams = tableSeams(doc, evaluate(doc));
    REQUIRE((seams.size() == 1 && seams[0].parts.size() == 3 && seams[0].links.size() == 3));
    EXPECT((seams[0].parts[1].panel == front && seams[0].parts[2].panel == back), "the band, then the front, then the back");
    const auto [onBand, onTops] = seams[0].links[2];
    EXPECT((std::abs(onBand.x - 20.0) < 1e-9 && std::abs(onBand.y - 20.0) < 1e-9 && std::abs(onTops.x - 20.0) < 1e-9),
           "the band's middle goes to where front and back meet");
    EXPECT((seams[0].parts[1].stretch == 0 && seams[0].parts[2].stretch == 1), "each part knows its stretch, to number it");
    REQUIRE(seams[0].stitches.size() == 19);
    for (std::size_t k = 0; k < seams[0].stitches.size(); ++k) {
        const auto [from, to] = seams[0].stitches[k];
        EXPECT((std::abs(from.x - 2.0 * static_cast<double>(k + 1)) < 1e-9 && std::abs(to.x - from.x) < 1e-9 && from.y == 20.0 &&
                to.y == 10.0),
               "a stitch line every 2 cm, straight across: the stitch lines walk both sides the same way and do not cross");
    }

    // The back moved away from the front: where the front ends and where the back starts are two places on the table.
    doc.place(back, {30, 0});
    seams = tableSeams(doc, evaluate(doc));
    REQUIRE(seams[0].links.size() == 4);
    const auto [toFrontEnd, frontEnd] = seams[0].links[2];
    const auto [toBackStart, backStart] = seams[0].links[3];
    EXPECT((std::abs(frontEnd.x - 20.0) < 1e-9 && std::abs(backStart.x - 30.0) < 1e-9),
           "a link at the end of each edge and at the start of the next");
    EXPECT((std::abs(toFrontEnd.x - 20.0) < 1e-9 && std::abs(toBackStart.x - 20.0) < 1e-9), "both to the band's middle");

    doc.set(doc.seams().front(), Seam{.a = {{band, {bandRect.bottom(), 0.25}, {bandRect.bottom(), 0.75}, true}},
                                      .b = {SeamStretch::whole({front, frontRect.top()}, false)}});
    seams = tableSeams(doc, evaluate(doc));
    REQUIRE((seams[0].parts.size() == 2 && seams[0].parts[0].along.size() == 2));
    EXPECT((std::abs(seams[0].parts[0].along.front().x - 10.0) < 1e-9 && std::abs(seams[0].parts[0].along.back().x - 30.0) < 1e-9),
           "from 10 cm to 30 cm along the band");
}
