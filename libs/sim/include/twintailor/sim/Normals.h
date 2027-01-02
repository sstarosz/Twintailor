#pragma once
// Which way the cloth faces at each particle, smooth across closed seams: what
// the 3D view shades it with and an exported file keeps.
//
//   std::vector<std::vector<Vec3>> normals = sim::clothNormals(mesh, positions);
//   normals[i][k]      // at particle k of mesh.panels[i], of length 1
//
// A normal points out of the panel's front, the side its triangles run
// counter-clockwise on.

#include <vector>

#include "twintailor/sim/Layout.h"

namespace twintailor {
struct ClothMesh;
}  // namespace twintailor

namespace twintailor::sim {

// For every particle, the faces around it added up, weighted by their area.
// At a fold the faces on its two sides cancel, and the cloth faces out of the
// fold by as much as they do: at a fold right back, straight out of it, so
// that the cloth is shaded round the fold; its front faces into a fold that
// is turned towards the front.
// Particles a closed stitch (see joinedWithin) pairs share theirs, so that
// cloth is shaded across a seam as it is inside a panel; where three seams
// meet, all of them do. Across a reversed seam the other panel's front faces
// the other way, so its share is taken, and given back, turned round. Cloth
// folded along a seam faces out of the fold there on both sides alike, as cloth
// folded inside a panel does. A stitch that holds a pleat down shares nothing,
// nor does a stitch through the layers of a pleat:
// it lays one layer of cloth on another. One with no face around it points up. A panel the
// positions do not fit has an empty list.
std::vector<std::vector<Vec3>> clothNormals(const ClothMesh& mesh,
                                            const Placement& positions);
// The same of panels that are not held in one ClothMesh; Stitch::panelA and panelB index `panels`.
std::vector<std::vector<Vec3>> clothNormals(std::span<const PanelMesh* const> panels,
                                            std::span<const Stitch> stitches,
                                            const std::vector<std::span<const Vec3>>& positions);

}  // namespace twintailor::sim
