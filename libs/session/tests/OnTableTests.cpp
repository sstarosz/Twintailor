// Unit tests of OnTable.cpp: a panel's edge where the table has it, and whether
// a box on the table reaches a line.

#include <array>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "OnTable.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Operations.h"

using namespace twintailor;
using namespace twintailor::session;

TEST_CASE("an edge lies on the table turned and moved as its panel is")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "turned", .at = {10.0, 5.0}, .angle = 90.0});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    const Result shapes = evaluate(doc);
    const std::vector<Vec2> along = onTable(doc.get(panel), shapes[panel], shapes[panel].edge(rect.bottom()));
    REQUIRE(along.size() >= 2);
    EXPECT_NEAR(along.front().x, 10.0, "it starts where the panel is");
    EXPECT_NEAR(along.front().y, 5.0, "it starts where the panel is");
    EXPECT_NEAR(along.back().x, 10.0, "turned a quarter, the bottom runs up the table");
    EXPECT_NEAR(along.back().y, 25.0, "as far as it is long");
}

TEST_CASE("a box reaches a line it holds or crosses, whichever corners it is given by")
{
    const std::array<Vec2, 2> line{{{0.0, 0.0}, {10.0, 0.0}}};
    EXPECT(reaches(line, {-1.0, -1.0}, {11.0, 1.0}), "a box that holds it");
    EXPECT(reaches(line, {4.0, -1.0}, {6.0, 1.0}), "one that crosses it with neither end inside");
    EXPECT(reaches(line, {6.0, 1.0}, {4.0, -1.0}), "given by the other corners");
    EXPECT(!reaches(line, {4.0, 1.0}, {6.0, 2.0}), "one above it");
    EXPECT(!reaches(line, {11.0, -1.0}, {12.0, 1.0}), "one past its end");
}
