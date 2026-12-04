#pragma once
// Where a panel is, for the library's own use: a point of it on the table, and
// its particles put where an arrangement says (for sim::arranged and for
// carrying a drape over to a new wrap).
//
//   const Vec2 there = onTable(panel, point);
//   const std::vector<Vec3> at = arrangedPanel(was, panelMesh);

#include <vector>

#include "twintailor/sim/Layout.h"

namespace twintailor::sim {

// Where the table has a point of a panel: turned about the panel's origin,
// then moved there.
Vec2 onTable(const Panel& panel, Vec2 own);

// A position for each of the mesh's points: the panel flat about its anchor, its
// pleats folded under their faces, bent by the wrap, rolled, tilted, turned and
// put at the arrangement's place.
std::vector<Vec3> arrangedPanel(const Arrangement& in, const PanelMesh& mesh);

} // namespace twintailor::sim
