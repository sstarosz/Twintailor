#pragma once
// Where a panel is, for the library's own use: a point of it on the table, its
// particles put where an arrangement says (for sim::arranged and for carrying a
// drape over to a new wrap), and where a point lies with the creases folded.
//
//   const Vec2 there = onTable(panel, point);
//   const std::vector<Vec3> at = arrangedPanel(was, panelMesh);
//   const Vec3 laid = laidAlongCreases(panelMesh.creases, panelMesh.anchor, point, panelMesh.layerGap);

#include <optional>
#include <span>
#include <vector>

#include "twintailor/sim/Mesh.h"

namespace twintailor::sim {

// Where the table has a point of a panel: turned about the panel's origin,
// then moved there.
Vec2 onTable(const Panel& panel,
             Vec2 own);

// A position for each of the mesh's points: the panel flat about its anchor, folded along the creases
// that run across it, bent by the wrap, rolled, tilted, turned and put at the arrangement's place.
std::vector<Vec3> arrangedPanel(const Arrangement& in,
                                const PanelMesh& given);

// Creases that fan out: the lines a panel is laid folded along all run through one point outside the
// cloth, the `apex`, as the folds of pleats on a ring run through its centre. `middle` is the angle about
// the apex of the middle of the panel, which lies across from where a ring is open. Such a panel may go
// more than half way round its apex, so that a crease's line, drawn on, passes through cloth it does not
// fold.
struct Fan {
    Vec2 apex;
    double middle = 0.0;
};
// A panel's fan; none when its creases across do not all run through one point, or are just one. A panel
// with none is a fan when it is a piece of a ring: the ring's centre is its apex.
std::optional<Fan> fanOf(const PanelMesh& flat);

// A flat point of a panel with creases as the panel is laid with them folded: the cloth on the far side of
// each crease that runs across the panel, as seen from `root` (the panel's anchor), turned about it by its
// angle, positive towards the front, and lifted off the cloth it lies on by half a layer `gap` at each
// fold, so that the layers lie apart. A point on a crease lies on its fold. `at.z` is out of the panel's
// front. A panel with no crease that runs across it is as it is flat. With a `fan`, a crease lies between
// the root and the point when it does going round the apex.
Vec3 laidAlongCreases(std::span<const CreaseLine> creases,
                      Vec2 root,
                      Vec2 flat,
                      double gap,
                      const std::optional<Fan>& fan = std::nullopt);

// All of a panel's points laid with these creases folded: where they lie, and how high above the back. With
// `flatOnItself`, for creases turned right back, above the cloth under each.
struct Folded {
    std::vector<Vec2> at;
    std::vector<double> height;
};
Folded foldedAlong(const PanelMesh& flat,
                   std::span<const CreaseLine> creases,
                   const std::optional<Fan>& fan,
                   bool flatOnItself);

}  // namespace twintailor::sim
