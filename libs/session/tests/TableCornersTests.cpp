// Unit tests of TableCorners.cpp: where the corners lie on the table, and which
// a click or a box takes.

#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Operations.h"
#include "twintailor/session/TableCorners.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// Two panels 20 wide and 10 high that touch: the first one at the table's origin, the second at x = 20.
struct Touching {
    Document doc;
    PanelId a, b;
    OpRef<Rect> first, second;
    Touching() {
        a = doc.add(Panel{.name = "a"});
        first = doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
        b = doc.add(Panel{.name = "b", .at = {20, 0}});
        second = doc.add(b, Rect{.width = 20_cm, .height = 10_cm});
    }
    std::vector<TableCorner> corners() const { return tableCorners(doc, evaluate(doc)); }
};

} // namespace

TEST_CASE("every corner of every panel lies on the table where its panel is, turned as it is")
{
    Touching two;
    two.doc.turn(two.b, 90.0);
    const std::vector<TableCorner> corners = two.corners();
    REQUIRE(corners.size() == 8);
    const auto found = std::ranges::find_if(corners, [&](const TableCorner& c) { return c.panel == two.b && c.corner == two.second.topRight(); });
    REQUIRE(found != corners.end());
    EXPECT_NEAR(found->at.x, 10.0, 1e-9);
    EXPECT_NEAR(found->at.y, 20.0, 1e-9);
}

TEST_CASE("a click takes the nearest corner within reach; of two at one place, the chosen panel's")
{
    const Touching two;
    const std::vector<TableCorner> corners = two.corners();
    const std::optional<TableCorner> far = cornerAt(corners, {40.3, 9.8}, 1.0);
    EXPECT((far && far->panel == two.b && far->corner == two.second.topRight()), "of whichever panel");
    EXPECT((!cornerAt(corners, {10.0, 0.0}, 1.0)), "halfway along an edge there is none");
    const std::optional<TableCorner> shared = cornerAt(corners, {20.0, 0.0}, 1.0, two.b);
    EXPECT((shared && shared->panel == two.b), "where two panels' corners meet, the chosen panel's");
    const std::optional<TableCorner> other = cornerAt(corners, {20.0, 0.0}, 1.0, two.a);
    EXPECT((other && other->panel == two.a), "whichever that is");
}

// #277
TEST_CASE("a box takes the corners inside it, of whichever panels")
{
    const Touching two;
    const std::vector<TableCorner> corners = two.corners();
    EXPECT(cornersIn(corners, {-1, 11}, {1, -1}).size() == 2, "a box over one side, from any two corners of it");
    const std::vector<TableCorner> both = cornersIn(corners, {19, -1}, {41, 11});
    EXPECT((both.size() == 6 && both.front().panel == two.a && both.back().panel == two.b), "where the panels meet, the corners of both");
    EXPECT(cornersIn(corners, {5, 2}, {15, 8}).empty(), "nothing inside");
}

TEST_CASE("the ends of a whole ring's slit are not offered as corners; a half ring has its four")
{
    Document doc;
    doc.add(doc.add(Panel{.name = "whole"}), RingSector{.innerLength = 70_cm, .sweep = 360_deg, .depth = 20_cm});
    const PanelId half = doc.add(Panel{.name = "half", .at = {200, 0}});
    doc.add(half, RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 20_cm});
    const std::vector<TableCorner> corners = tableCorners(doc, evaluate(doc));
    EXPECT((corners.size() == 4 && std::ranges::all_of(corners, [&](const TableCorner& c) { return c.panel == half; })), "only the half ring's");
}
