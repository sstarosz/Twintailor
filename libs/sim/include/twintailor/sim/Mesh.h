#pragma once
// Panels as triangle meshes, ready to be simulated as cloth.
//
//   Result shapes = evaluate(doc);
//   sim::ClothMesh cloth = sim::meshOf(doc, shapes, {.particleDistance = 2_cm});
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

#include "twintailor/core/Document.h"
#include "twintailor/core/Pattern.h"
#include "twintailor/core/Units.h"

namespace twintailor {
struct Result;
}  // namespace twintailor

namespace twintailor::sim {

struct ClothMesh;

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

// The particles along one edge of a panel, from the edge's start to its end.
struct EdgeParticles {
    EdgeRef edge;
    std::vector<uint32_t> points;  // indices into PanelMesh::points
    EdgeRef whole{};               // the edge it is a part of, where a point, a dart or a cut divides one; else itself
    CornerRef start{}, end{};      // the corners it runs between
    friend bool operator==(const EdgeParticles&,
                           const EdgeParticles&) = default;
};

// A crease (Crease) as the flat panel has it: its line from `start` to `end`, the cloth turned `angle`
// degrees at its start and `endAngle` at its end (positive towards the front of the panel), evenly
// between, and held as firmly as `hold` says, 0 to 1.
// `across` is true for a straight line that runs from the outline to the outline, and for a pleat's
// creases from its hip line to the side across: the arrangement lays the panel folded along it. Another
// line that ends inside, or is curved, is held by the cloth alone.
// `laidShut` is true for a pleat's creases: the arrangement lays them folded right back whatever they
// are pressed to, as the pleat is sewn at its edge, and the cloth opens them as far as they let it.
struct CreaseLine {
    Vec2 start, end;
    double angle = 0.0;
    double endAngle = 0.0;
    double hold = 1.0;
    bool across = false;
    bool laidShut = false;
    // Degrees: a crease turned less than this fades out, as firmly held as its share of it,
    // and at 0 it is no crease there: the cloth bends as it does anywhere else.
    static constexpr double fadesBelow = 30.0;
    // How firmly it holds at a place of the flat panel: `hold`, less where it fades out.
    double holdAt(Vec2 flat) const { return hold * std::min(std::abs(angleAt(flat)) / fadesBelow, 1.0); }
    // How far the cloth is turned at the place of the line nearest a point of the flat panel.
    double angleAt(Vec2 flat) const {
        const Vec2 along = end - start;
        const double share = dot(along, along) > 0.0 ? std::clamp(dot(flat - start, along) / dot(along, along), 0.0, 1.0) : 0.0;
        return angle + (endAngle - angle) * share;
    }
    friend bool operator==(const CreaseLine&,
                           const CreaseLine&) = default;
};

// A stretch of a crease: the side of triangles from point `a` to point `b` (indices into
// PanelMesh::points) on crease `crease` of PanelMesh::creases. A crease's line of particles is made of
// such stretches, no triangle across it.
struct Hinge {
    uint32_t a = 0, b = 0;
    uint32_t crease = 0;
    friend bool operator==(const Hinge&,
                           const Hinge&) = default;
};

constexpr double keptClear =
    0.05_cm;  // cloth keeps this much further from cloth than it is thick, so that a body does not push one layer through the next
// cm: how far apart the middles of two layers lie that touch, each one's thickness given.
constexpr double apartWhenTouching(double one,
                                   double other) {
    return (one + other) / 2.0 + keptClear;
}

struct PanelMesh {
    PanelId panel;
    // The panel whose flat coordinates it shares: the one it was cut from (Offcut), at the start of a chain
    // of them; itself, for a panel not cut from another. A piece lies in them where it lay in the whole.
    PanelId whole{};
    std::vector<Vec2> points;                        // flat, in the panel's own coordinates, in cm
    std::vector<std::array<uint32_t, 3>> triangles;  // counter-clockwise
    std::vector<EdgeParticles> edges{};              // the outline's edges; not a full ring's closing slit
    std::string problem{};                           // why the panel has no triangles, if it has none
    // The spot its arrangement places (Arrangement::anchor), as it was when
    // the mesh was made: a mesh a few frames old is still placed as it was.
    Vec2 anchor{};
    // Its creases (Pattern::lines with a fold, and its pleats' folds): a line of particles runs along each, from where it meets the
    // outline or ends inside, and on an edge sewn to another panel the rows end where it does. The
    // arrangement lays the panel folded along those that run across it, each layer `layerGap` from the last.
    std::vector<CreaseLine> creases{};
    std::vector<Hinge> hinges{};
    double layerGap = 0.0;  // as far apart as the cloth keeps its layers: `apartWhenTouching`
    // Roughly how far apart its particles are, in cm (Panel::particleDistance, or MeshSettings'). Finer cloth
    // takes more sub-steps (Simulator::substeps).
    double particleDistance = defaultParticleDistance;
    // Its fabric's, as Fabric has them.
    double thickness = Fabric{}.thickness;
    double weight = Fabric{}.weight;
    double stiffnessWarp = Fabric{}.stiffnessWarp, stiffnessWeft = Fabric{}.stiffnessWeft;
    double friction = Fabric{}.friction;
    double stretchWarp = Fabric{}.stretchWarp, stretchWeft = Fabric{}.stretchWeft, stretchBias = Fabric{}.stretchBias;
    double damping = Fabric{}.damping;
    double grain = 0.0_deg;  // the way its warp runs (Document::grainOf)

    // How many thicknesses of its cloth the radius is that a fold held by nothing would turn with.
    static constexpr double roundestFold = 5.0;
    // The radius, in cm, that a crease's fold turns with where nothing presses it flat; 0 for one pressed
    // sharp. A crease held all the way is pressed sharp; one held less is rounder, and thick cloth folds
    // rounder than thin: the cloth turns over a band beside the line, not along the line alone.
    double roundOf(const CreaseLine& line) const {
        const double radius = thickness * roundestFold * (1.0 - line.hold);
        return line.hold > 0.0 && radius > layerGap / 2.0 ? radius : 0.0;
    }

    // The particles along an edge; nullptr if the panel has no such edge.
    const EdgeParticles* along(const EdgeRef& edge) const;
    double area() const;
    friend bool operator==(const PanelMesh&,
                           const PanelMesh&) = default;
};

// Two particles sewn together.
struct Stitch {
    uint32_t panelA = 0, pointA = 0;  // panelA and panelB index ClothMesh::panels
    uint32_t panelB = 0, pointB = 0;
    SeamId seam;            // no seam's for a stitch that holds a pleat down
    bool reversed = false;  // its seam sews start to start: the two panels' fronts face opposite ways across it
    // cm: how far behind the back of the cloth at A the particle B is held, where a seam is sewn through the
    // layers of a pleat: a layer lies `apartWhenTouching` under the cloth that shows, the next twice that. 0: the two meet.
    // Negative: that far in front of the cloth at A, as a pleat's fold that is stitched down lies on the
    // cloth under it, the pleat's two layers thick.
    double under = 0.0;
    // Degrees the cloth is turned at its seam here, positive towards the front: Seam::fold at the seam's
    // upper end, Seam::opens less at its lower end. And how firmly that is kept: Seam::hold, less where the
    // fold fades out (CreaseLine::fadesBelow). A seam with no fold turns nothing and holds all (0 and 1): the
    // cloth bends across it as beside it. A fold that has opened to nothing turns nothing and holds nothing (0 and
    // 0): there the cloth resists folding across the seam as it does inside a panel.
    double fold = 0.0;
    double hold = 1.0;
    // cm that the cloth at B lies in from the edge at A, under the cloth there, as a skirt's top lies inside
    // its waistband: the edge of a pleated piece laps under what it is sewn to. 0: edge to edge.
    double lap = 0.0;
    friend bool operator==(const Stitch&,
                           const Stitch&) = default;
};

// cm: a stitch this short has brought its two sides together.
inline constexpr double joinedWithin = 0.5;

struct ClothMesh {
    std::vector<PanelMesh> panels;  // every panel cut from cloth that has an outline, in document order
    std::vector<Stitch> stitches;

    const PanelMesh* find(PanelId panel) const;
    friend bool operator==(const ClothMesh&,
                           const ClothMesh&) = default;
};

ClothMesh meshOf(const Document& doc,
                 const Result& shapes,
                 const MeshSettings& settings = {});

}  // namespace twintailor::sim
