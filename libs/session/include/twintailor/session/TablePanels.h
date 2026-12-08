#pragma once
// The panels as they lie on the table: whether a box takes one. A box takes what
// it touches, panels here as the edges (TableEdges) and seams (TableSeams).
//
//   if (boxTouches(shapeOnTable, pressed, pointer)) touched.push_back(panel);

#include "twintailor/core/Math.h"

namespace twintailor {
struct Pattern;
}  // namespace twintailor

namespace twintailor::session {

// Whether a box between two opposite corners touches a panel whose outline is
// where the table has it: the box holds or crosses the outline, or lies inside it.
bool boxTouches(const Pattern& placed, Vec2 corner, Vec2 opposite);

} // namespace twintailor::session
