#pragma once
// Private to the library: a panel's edge where the table has it.
//
//   const std::vector<Vec2> along = onTable(doc.get(panel), shape, shape.edge(name));

#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Pattern.h"

namespace twintailor::session {

// The edge's points from its start to its end, turned and moved as the panel is.
std::vector<Vec2> onTable(const Panel& panel, const Pattern& shape, const Edge& edge);

} // namespace twintailor::session
