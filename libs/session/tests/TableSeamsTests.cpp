// Unit tests of TableSeams.cpp: where the seams lie on the table, and which a
// click or a box takes.

#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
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

} // namespace

TEST_CASE("a seam on the table has its two sewn edges where the panels are, and links between the ends that meet")
{
    Sewn sewn;
    const std::vector<TableSeam> seams = sewn.seams();
    REQUIRE((seams.size() == 2 && seams[0].seam == sewn.sides && seams[0].sides.size() == 2));
    for (const Vec2& point : seams[0].sides[0].along) EXPECT_NEAR(point.x, 20.0, 1e-9);
    for (const Vec2& point : seams[0].sides[1].along) EXPECT_NEAR(point.x, 40.0, 1e-9);
    REQUIRE(seams[0].links.size() == 2);
    const Vec2 wentTo = seams[0].links[0].second;
    Seam twisted = sewn.doc.get(sewn.sides);
    twisted.reversed = !twisted.reversed;
    sewn.doc.set(sewn.sides, twisted);
    EXPECT((!(sewn.seams()[0].links[0].second == wentTo)), "reversed, each end goes to the other end");
}

TEST_CASE("a click takes the seam with the nearest sewn edge, or where none is near, the nearest link")
{
    const Sewn sewn;
    const std::vector<TableSeam> seams = sewn.seams();
    EXPECT((seamAt(seams, {20.4, 5.0}, 1.0) == sewn.sides), "beside the one edge");
    EXPECT((seamAt(seams, {39.5, 5.0}, 1.0) == sewn.sides), "and beside the other");
    EXPECT((seamAt(seams, {50.0, -0.6}, 1.0) == sewn.ends), "another seam's edge");
    EXPECT((!seamAt(seams, {10.0, 5.0}, 1.0)), "inside a panel, away from its seams, nothing");
    EXPECT((!seamAt(seams, {-3.0, 5.0}, 1.0)), "farther than the reach, nothing");
    const auto [from, to] = seams[0].links[0];
    EXPECT((seamAt(seams, (from + to) * 0.5, 0.3) == sewn.sides), "halfway along a link");
    EXPECT((seamAt(seams, {20.0, 8.0}, 5.0) == sewn.sides), "an edge in reach is taken before a link that is nearer");
}

TEST_CASE("a box takes the seams whose sewn edge it holds or crosses, not those it only reaches by a link")
{
    const Sewn sewn;
    const std::vector<TableSeam> seams = sewn.seams();
    EXPECT((seamsIn(seams, {19, -1}, {21, 11}) == std::vector<SeamId>{sewn.sides, sewn.ends}), "around a side: its seam, and the one whose edge ends there");
    EXPECT((seamsIn(seams, {19, 6}, {21, 4}) == std::vector<SeamId>{sewn.sides}), "across the middle of an edge, from any two corners");
    EXPECT((seamsIn(seams, {2, 2}, {18, 8}).empty()), "inside a panel");
    const auto [from, to] = seams[0].links[0];
    const Vec2 halfway = (from + to) * 0.5;
    EXPECT((seamsIn(seams, halfway - Vec2{1, 1}, halfway + Vec2{1, 1}).empty()), "over a link only");
}

TEST_CASE("a broken seam keeps the edge that is there, without links")
{
    Sewn sewn;
    sewn.doc.remove(sewn.second);
    const std::vector<TableSeam> seams = sewn.seams();
    REQUIRE((seams.size() == 2 && seams[0].sides.size() == 1));
    EXPECT((seams[0].sides[0].panel == sewn.a && seams[0].links.empty()), "the first panel's edge alone");
    EXPECT((seamAt(seams, {20.0, 5.0}, 1.0) == sewn.sides), "and it can still be chosen");
}

TEST_CASE("a seam switched off lies on the table as before, says that it is off, and can be chosen")
{
    Sewn sewn;
    Seam off = sewn.doc.get(sewn.sides);
    off.on = false;
    sewn.doc.set(sewn.sides, off);
    const std::vector<TableSeam> seams = sewn.seams();
    EXPECT((!seams[0].on && seams[1].on), "the one is off");
    EXPECT((seams[0].sides.size() == 2 && seams[0].links.size() == 2), "with both edges and its links");
    EXPECT((seamAt(seams, {20.0, 5.0}, 1.0) == sewn.sides), "and a click takes it");
}

TEST_CASE("a seam of several edges has all its edges on the table, and a link where an edge ends on a side that has several")
{
    // A band 40 wide above two panels 20 wide, its bottom sewn along both tops.
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId right = doc.add(Panel{.name = "right", .at = {30, 0}});
    const OpRef<Rect> rightRect = doc.add(right, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId band = doc.add(Panel{.name = "band", .at = {0, 20}});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = 40_cm, .height = 4_cm});
    Seam seam = Seam::between({band, bandRect.bottom()}, {left, leftRect.top()}, true);
    seam.b.front().backwards = true;
    seam.b.push_back(SeamEdge{{right, rightRect.top()}, true});
    const SeamId id = doc.add(seam);

    const std::vector<TableSeam> seams = tableSeams(doc, evaluate(doc));
    REQUIRE((seams.size() == 1 && seams[0].seam == id && seams[0].sides.size() == 3));
    EXPECT((seams[0].sides[0].panel == band && seams[0].sides[1].panel == left && seams[0].sides[2].panel == right), "the band's edge, then the two tops");
    // Two links at the ends, and one where the second top begins, to the place on the band that meets it.
    REQUIRE(seams[0].links.size() == 3);
    const auto linked = [&](Vec2 from, Vec2 to) {
        return std::ranges::any_of(seams[0].links, [&](const auto& link) { return length(link.first - from) < 1e-6 && length(link.second - to) < 1e-6; });
    };
    EXPECT((linked({0, 20}, {0, 10}) && linked({40, 20}, {50, 10})), "the ends meet, start to start since it is twisted");
    EXPECT(linked({20, 20}, {30, 10}), "and where the second top begins is linked to the place on the band where it lands");
    EXPECT((seamAt(seams, {10, 10}, 1.0) == id && seamAt(seams, {25, 10}, 1.0) == std::nullopt), "a click near any of its edges takes it, and between them none");

    doc.remove(right);
    const std::vector<TableSeam> without = tableSeams(doc, evaluate(doc));
    EXPECT(without.empty(), "a panel gone takes the seam");
}
