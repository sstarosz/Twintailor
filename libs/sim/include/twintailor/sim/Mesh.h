#pragma once
// Panels as triangle meshes, ready to be simulated as cloth.
//
//   Result shapes = evaluate(doc);
//   ClothMesh cloth = sim::meshOf(doc, shapes, {.particleDistance = 2_cm});
//   cloth.panels[0].points, .triangles     // one mesh per panel, in the panel's own flat coordinates
//   cloth.stitches                         // which points of which panels are sewn together
//
// Every point is a cloth particle. Along a seam both edges get the same
// number of particles, so they pair up one to one even when the edges differ
// in length. A pleat (Pleats) is two creases to the cloth, its visible fold and its
// inner fold, and from the pleated edge as far across as it says it is stitched down: its
// visible fold is sewn to the line it is laid on. A seam along an edge that pleats meet is sewn through the
// layers of each pleat: the two layers of cloth inside it are sewn to the cloth they lie under. Like evaluate(), this recomputes everything and never throws for a
// problem of the pattern; running out of memory comes out as std::bad_alloc.

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "twintailor/core/ClothMesh.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Pattern.h"
#include "twintailor/core/Units.h"

namespace twintailor {
struct Result;
}  // namespace twintailor

namespace twintailor::sim {

struct MeshSettings {
    // Roughly how far apart particles are in a panel that has no distance of
    // its own (Panel::particleDistance); smaller is finer and slower.
    double particleDistance = defaultParticleDistance;
    // Panels that keep the particles they have in the mesh `before`, however what they are sewn to
    // changes: the other edge of the seam takes its particles from theirs. One whose own outline or
    // particle distance is another now is meshed anew.
    const ClothMesh* before = nullptr;
    std::vector<PanelId> kept{};
};

constexpr double keptClear =
    0.05_cm;  // cloth keeps this much further from cloth than it is thick, so that a body does not push one layer through the next
// cm: how far apart the middles of two layers lie that touch, each one's thickness given.
constexpr double apartWhenTouching(double one,
                                   double other) {
    return (one + other) / 2.0 + keptClear;
}

// cm: a stitch this short has brought its two sides together.
inline constexpr double joinedWithin = 0.5;

ClothMesh meshOf(const Document& doc,
                 const Result& shapes,
                 const MeshSettings& settings = {});

}  // namespace twintailor::sim
