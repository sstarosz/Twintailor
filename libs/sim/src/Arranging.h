#pragma once
// Where a panel is, for the library's own use: a point of it on the table, its
// particles put where an arrangement says (for sim::arranged and for carrying a
// drape over to a new wrap), and where a point lies with the creases folded.
//
//   const Vec2 there = onTable(panel, point);
//   const std::vector<Vec3> at = arrangedPanel(was, panelMesh);
//   const Vec3 laid = laidAlongCreases(panelMesh.creases, panelMesh.anchor, point, panelMesh.layerGap);

#include <span>
#include <vector>

#include "twintailor/sim/Body.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim {

// Where the table has a point of a panel: turned about the panel's origin,
// then moved there.
Vec2 onTable(const Panel& panel, Vec2 own);

// A position for each of the mesh's points: the panel flat about its anchor, folded along the creases
// that run across it, bent by the wrap, rolled, tilted, turned and put at the arrangement's place.
// A wrapped panel whose folds are all pressed right back has each height opened as far as it takes to go
// round `body` there; with no body it is laid shut.
std::vector<Vec3> arrangedPanel(const Arrangement& in, const PanelMesh& flat, const Body& body = {});

// A flat point of a panel with creases as the panel is laid with them folded: the cloth on the far side of
// each crease that runs across the panel, as seen from `root` (the panel's anchor), turned about it by its
// angle, positive towards the front, and lifted off the cloth it lies on by half a layer `gap` at each
// fold, so that the layers lie apart. A point on a crease lies on its fold. `at.z` is out of the panel's
// front. A panel with no crease that runs across it is as it is flat.
Vec3 laidAlongCreases(std::span<const CreaseLine> creases, Vec2 root, Vec2 flat, double gap);

} // namespace twintailor::sim
