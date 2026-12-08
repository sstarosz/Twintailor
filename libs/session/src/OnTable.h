#pragma once
// Private to the library: a panel's edge where the table has it, and whether a
// box on the table reaches a line.
//
//   const std::vector<Vec2> along = onTable(doc.get(panel), shape, shape.edge(name));
//   if (reaches(along, pressed, pointer)) taken.push_back(name);

#include <span>
#include <vector>

#include "twintailor/core/Math.h"

namespace twintailor {
struct Edge;
struct Panel;
struct Pattern;
}  // namespace twintailor

namespace twintailor::session {

// The edge's points from its start to its end, turned and moved as the panel is.
std::vector<Vec2> onTable(const Panel& panel, const Pattern& shape, const Edge& edge);

// Whether a box between two opposite corners holds or crosses the line through these points.
bool reaches(std::span<const Vec2> along, Vec2 corner, Vec2 opposite);

} // namespace twintailor::session
