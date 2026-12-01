// Unit tests of TablePanels.cpp: which panels a box takes.

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/TablePanels.h"

using namespace twintailor;
using namespace twintailor::session;

// #278
TEST_CASE("a box takes a panel it holds, crosses or lies in, not one it only comes near")
{
    Document doc;
    const PanelId round = doc.add(Panel{.name = "round"});
    doc.add(round, Circle{.radius = 10_cm});
    const Result shapes = evaluate(doc);
    const Pattern& circle = shapes[round];
    EXPECT(boxTouches(circle, {-12, -12}, {12, 12}), "all of it in the box");
    EXPECT(boxTouches(circle, {14, 1}, {9, -1}), "across its outline, from any two corners");
    EXPECT(boxTouches(circle, {-1, -1}, {1, 1}), "a box inside it");
    EXPECT(!boxTouches(circle, {8, 8}, {12, 12}), "a corner of the square around a circle is not the circle");
    EXPECT(!boxTouches(circle, {12, -1}, {14, 1}), "beside it");
}
