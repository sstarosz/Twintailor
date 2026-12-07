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
// in length. Like evaluate(), this recomputes everything and never throws for a
// problem of the pattern; running out of memory comes out as std::bad_alloc.

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"

namespace twintailor::sim {

struct MeshSettings {
    // Roughly how far apart particles are in a panel that has no distance of
    // its own (Panel::particleDistance); smaller is finer and slower.
    double particleDistance = defaultParticleDistance;
};

// The particles along one edge of a panel, from the edge's start to its end.
struct EdgeParticles {
    EdgeRef edge;
    std::vector<uint32_t> points;  // indices into PanelMesh::points
};

// A crease (Crease) as the flat panel has it: its line from `start` to `end`, the cloth turned `angle`
// degrees at its start and `endAngle` at its end (positive towards the front of the panel), evenly
// between, and held as firmly as `hold` says, 0 to 1.
// `across` is true for a straight line that runs from the outline to the outline: the arrangement
// lays the panel folded along it. A line that ends inside, or is curved, is held by the cloth alone.
struct CreaseLine {
    Vec2 start, end;
    double angle = 0.0;
    double endAngle = 0.0;
    double hold = 1.0;
    bool across = false;
    // How far the cloth is turned at the place of the line nearest a point of the flat panel.
    double angleAt(Vec2 flat) const {
        const Vec2 along = end - start;
        const double share = dot(along, along) > 0.0 ? std::clamp(dot(flat - start, along) / dot(along, along), 0.0, 1.0) : 0.0;
        return angle + (endAngle - angle) * share;
    }
    friend bool operator==(const CreaseLine&, const CreaseLine&) = default;
};

// A stretch of a crease: the side of triangles from point `a` to point `b` (indices into
// PanelMesh::points) on crease `crease` of PanelMesh::creases. A crease's line of particles is made of
// such stretches, no triangle across it.
struct Hinge {
    uint32_t a = 0, b = 0;
    uint32_t crease = 0;
    friend bool operator==(const Hinge&, const Hinge&) = default;
};

struct PanelMesh {
    PanelId panel;
    // The panel whose flat coordinates it shares: the one it was cut from (Offcut), at the start of a chain
    // of them; itself, for a panel not cut from another. A piece lies in them where it lay in the whole.
    PanelId whole;
    std::vector<Vec2> points;                         // flat, in the panel's own coordinates, in cm
    std::vector<std::array<uint32_t, 3>> triangles;   // counter-clockwise
    std::vector<EdgeParticles> edges;                 // the outline's edges; not a full ring's closing slit
    std::string problem;                              // why the panel has no triangles, if it has none
    // The spot its arrangement places (Arrangement::anchor), as it was when
    // the mesh was made: a mesh a few frames old is still placed as it was.
    Vec2 anchor;
    // Its pleats as the flat panel has them (Pattern::pleats): a line of particles
    // runs along each of their lines, and in pleats fitted to the hips three rows
    // more across each of their two turns, so that the cloth turns round there; on
    // an edge sewn to another panel the rows end where the pleat's lines do. The
    // arrangement lays each pleat pressed
    // under its face at the pleated edge, its layers `layerGap` apart, opening
    // towards the side across, before the cloth falls.
    std::vector<Pleat> pleats;
    // Its creases (Pattern::lines with a fold): a line of particles runs along each, from where it meets the
    // outline or ends inside, and on an edge sewn to another panel the rows end where it does. The
    // arrangement lays the panel folded along those that run across it, each layer `layerGap` from the last.
    std::vector<CreaseLine> creases;
    std::vector<Hinge> hinges;
    double layerGap = 0.0;  // as far apart as the cloth keeps its layers: what its particles need, for its thickness
    // How thick its cloth is (Fabric::thickness), in cm: the layers of a pleat fitted to the hips lie this far apart.
    double thickness = Fabric{}.thickness;
    // Per point, for pleats the cloth holds (fitted to the hips by a hip line, or opening):
    // the pleat (an index of `pleats`) it lies hidden in, between the pleat's
    // visible fold and where it is laid on. Empty for a point that is not.
    std::vector<std::optional<uint32_t>> pressedIn;
    // Where each point hidden in a pressed pleat is drawn: standing in the fold, on the way from the
    // pleat's visible fold down to where the cloth comes out under it, as far along that way as it lies
    // from the fold in the flat pleat; at its height, between the particles of those two lines round it.
    struct InTheFold {
        uint32_t point = 0;
        std::array<uint32_t, 2> fold{}, out{};  // particles of the visible fold, and of the line the cloth comes out on
        double foldShare = 0.0, outShare = 0.0;  // how far towards the second of each pair
        double deep = 0.0;                       // from the fold (0) to where the cloth comes out (1)
        // Of a pleat that opens: how deep it is, in cm (0 for one fitted by a hip line), and which way from its
        // visible fold to where the cloth comes out: 1 or -1, as the particles of the fold run down the pleat.
        // The cloth shows such a pleat folded in a Z: from the fold back to the inner fold, `depth` before
        // where the cloth comes out and a thickness behind it, and forward again.
        double depth = 0.0;
        double side = 1.0;
    };
    std::vector<InTheFold> inTheFolds;

    // The particles along an edge; nullptr if the panel has no such edge.
    const EdgeParticles* along(const EdgeRef& edge) const;
    double area() const;
    // Whether a triangle is covered: a corner of it lies hidden in a pressed pleat. The
    // cloth does not fold it by itself; the 3D view draws it under the face, sunk, and an
    // exported file has it standing in the fold (standInTheFolds).
    bool covered(const std::array<uint32_t, 3>& triangle) const;
};

// Two particles sewn together.
struct Stitch {
    uint32_t panelA = 0, pointA = 0;  // panelA and panelB index ClothMesh::panels
    uint32_t panelB = 0, pointB = 0;
    SeamId seam;
    bool reversed = false;  // its seam sews start to start: the two panels' fronts face opposite ways across it
};

// cm: a stitch this short has brought its two sides together.
inline constexpr double joinedWithin = 0.5;

struct ClothMesh {
    std::vector<PanelMesh> panels;  // every panel cut from cloth that has an outline, in document order
    std::vector<Stitch> stitches;

    const PanelMesh* find(PanelId panel) const;
};

ClothMesh meshOf(const Document& doc, const Result& shapes, MeshSettings settings = {});

} // namespace twintailor::sim
