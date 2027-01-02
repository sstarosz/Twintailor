#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor {

struct Vertex {
    CornerRef name;
    Vec2 position;
    bool seam = false;  // an end of a full ring's closing slit, which is not a corner of the cloth: not drawn, not picked
    friend bool operator==(const Vertex&,
                           const Vertex&) = default;
};

// A circular arc from an edge's start vertex to its end vertex.
struct Arc {
    Vec2 center;
    double radius = 0.0;
    double sweep = 0.0_deg;  // positive is counter-clockwise
    friend bool operator==(const Arc&,
                           const Arc&) = default;
};

// A free curve (a cubic Bezier) from an edge's start vertex to its end
// vertex. It leaves the start heading for control1 and arrives at the end
// coming from control2.
struct CubicCurve {
    Vec2 control1;
    Vec2 control2;
    friend bool operator==(const CubicCurve&,
                           const CubicCurve&) = default;
};

// An edge is straight unless it has an arc or a free curve; never both.
struct Edge {
    EdgeRef name;
    uint32_t start = 0;  // indices into Pattern::vertices
    uint32_t end = 0;
    std::optional<Arc> arc{};
    std::optional<CubicCurve> cubic{};
    bool seam = false;  // a join that is not an edge of the cloth (a full ring's closing slit): not drawn, not measured
    friend bool operator==(const Edge&,
                           const Edge&) = default;
};

// An end of a line drawn by LineBetween, as a corner of its own that later lines
// may start from. It lies `offset` from its anchor and goes where the anchor goes;
// a point that has lost its anchor (a line trimmed by a cut) stays where it is.
struct InnerPoint {
    CornerRef name;
    Vec2 position;
    std::optional<CornerRef> anchor{};
    Vec2 offset{};
    friend bool operator==(const InnerPoint&,
                           const InnerPoint&) = default;
};

// How the cloth is pressed along an internal line (Crease): turned `angle` degrees there, positive
// towards the front of the panel and negative towards its back, kept that way as firmly as `hold`
// says, from 0 (not at all) to 1, and `opens` degrees less at the line's lower end than at its upper
// (foldAngleAt in Drawing.h says how far at any place of it).
struct Fold {
    double angle = 0.0;
    double hold = 1.0;
    double opens = 0.0;
    friend bool operator==(const Fold&,
                           const Fold&) = default;
};

// A line drawn inside the outline. One drawn by LineBetween has its two ends
// in startCorner and endCorner (points of the pattern) and goes where they go;
// one drawn by Line stays where it was drawn.
//
// A line that crosses pressed pleats below their hip line is trued, as a hem is:
// start, end and bulge are the line as drawn, which is the line worn with the
// pleats folded, and `flat` is where it lies on the flat panel, zigzagging
// across each pleat so that every layer of it is marked where the face over it
// is. linePoints follows it.
struct InternalLine {
    LineRef name;
    Vec2 start;
    Vec2 end;
    std::optional<CornerRef> startCorner{};
    std::optional<CornerRef> endCorner{};
    double bulge = 0.0;                 // how far it rises to the right of start -> end; zero is straight
    std::optional<CubicCurve> cubic{};  // its shape when it is highest nearer one end; without it, an arc
    std::vector<Vec2> flat{};           // empty, or its points from start to end on the flat panel when trued
    std::optional<Fold> fold{};         // set by a Crease layer: the cloth is pressed along the line
    friend bool operator==(const InternalLine&,
                           const InternalLine&) = default;
};

// The line a Mirror operation reflected across.
struct SymmetryAxis {
    OpId mirror;
    Vec2 start;
    Vec2 end;
    friend bool operator==(const SymmetryAxis&,
                           const SymmetryAxis&) = default;
};

// A knife pleat as the cloth lies flat (a box pleat is two): the stretch of the
// pleated edge from `start` to `end` folds away when it is worn, twice the
// pleat's depth, and its lines run across the panel from there to `hipStart`
// and `hipEnd` on the hip line, and on, square to the edge, to `farStart` and
// `farEnd` where they meet the outline: the side across, or the edge a later
// layer put in their way. With no hip line the hip points are the start and the
// end. The visible fold is the line at `start` when `foldAtStart`, else the one
// at `end`; the inner fold is halfway between, and ends at `farMiddle`; the line
// at the other end is where the visible fold is laid. A line that meets the
// outline before the hip line ends there, its hip and far points at that place.
// The visible fold is sewn to the line it is laid on from the pleated edge as far
// across as `stitchedDown`; 0: nowhere.
//
// A cut leaves every pleat to both pieces, each with the lines on its side
// (`lines`, at the start, halfway and at the end), none for a pleat wholly on the
// other: the pieces fold as the whole did, and sewn together along the cut they
// are the whole.
//
// A pleat on an arc fans out: its lines run along the radii from `centre`, the arc's
// centre, so it is deeper the further from the edge. It has no hip line.
//
// `folds` names its visible fold and its inner fold, and `pressed` says how the cloth
// is pressed along each, as a crease: by its Pleats layer, or by a Crease layer on
// that fold (`creased`). The angle's sign is the way the fold turns; it is `angle` at
// the pleated edge and `opens` less at the side across (foldAngleAt in Drawing.h).
struct Pleat {
    Vec2 start;
    Vec2 end;
    Vec2 hipStart;
    Vec2 hipEnd;
    Vec2 farStart;
    Vec2 farEnd;
    Vec2 farMiddle;
    bool foldAtStart = true;
    OpId layer{};  // the Pleats layer that made it
    std::array<bool, 3> lines{true, true, true};
    double stitchedDown = 0.0;
    std::optional<Vec2> centre{};  // of the arc a pleat that fans out is on
    std::array<LineRef, 2> folds{};
    std::array<Fold, 2> pressed{Fold{-180.0, 1.0, 0.0}, Fold{180.0, 1.0, 0.0}};
    std::array<bool, 2> creased{false, false};
    friend bool operator==(const Pleat&,
                           const Pleat&) = default;
};

struct Pattern {
    std::vector<Vertex> vertices;
    std::vector<Edge> edges;         // closed outline, counter-clockwise, each edge ending where the next starts
    std::vector<InnerPoint> points;  // the ends of lines, in the order they were made
    std::vector<InternalLine> lines;
    std::vector<SymmetryAxis> axes;
    std::vector<Pleat> pleats;  // in the order they were made, each layer's along its edge
    bool flipped = false;       // true when this is a mirrored instance of its source

    bool contains(const EdgeRef& edge) const;
    bool contains(const CornerRef& corner) const;  // a corner of the outline, or a point inside it
    bool contains(LineRef line) const;
    // These throw std::out_of_range if the name is absent.
    const Edge& edge(const EdgeRef& edge) const;
    const InternalLine& line(LineRef line) const;
    // An edge's length along its curve, from its start as far as the share `upTo` of it.
    double length(const EdgeRef& edge,
                  double upTo = 1.0) const;
    Vec2 position(const CornerRef& corner) const;
    friend bool operator==(const Pattern&,
                           const Pattern&) = default;
};

}  // namespace twintailor
