#pragma once

#include <array>
#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor {

struct CubicCurve;
struct Edge;
struct InternalLine;
struct Pattern;
struct Pleat;

// The outline as a closed polygon, in order, with arcs broken into straight
// pieces no further than `tolerance` from the true curve. The first point is
// not repeated at the end.
std::vector<Vec2> outlinePoints(const Pattern& pattern,
                                double tolerance = 0.01_cm);

// One edge as points from its start to its end, both included.
std::vector<Vec2> edgePoints(const Pattern& pattern,
                             const Edge& edge,
                             double tolerance = 0.01_cm);

// An internal line as points from its start to its end, both included: its two ends
// when it is straight, an arc broken into straight pieces no further than `tolerance`
// from the true curve when it bulges. A line trued across pressed pleats is where it
// lies on the flat panel (InternalLine::flat), its arcs in pieces 0.01 cm close.
std::vector<Vec2> linePoints(const InternalLine& line,
                             double tolerance = 0.01_cm);

// The point `t` of the way along an internal line (0 its start, 1 its end), on the line
// as drawn: on a trued line, that is the line worn, near where it zigzags on the flat
// panel. A handle there bends the line as drawn.
Vec2 pointOnLine(const InternalLine& line,
                 double t);

// The place of an internal line that is furthest from the straight way between its ends,
// where a handle bends it: its middle when it is straight or an arc.
Vec2 topOfLine(const InternalLine& line);

// The point halfway along an edge, on the edge itself.
Vec2 midpoint(const Pattern& pattern,
              const Edge& edge);

// The smallest axis-aligned box around the outline; empty if there is none.
std::optional<Bounds> bounds(const Pattern& pattern);

// The point on the outline nearest to `point`: on which edge, how far along
// it (0 at its start, 1 at its end), and where that is. Empty for an empty
// outline. A view uses it to snap a click to the outline.
struct OutlinePoint {
    EdgeRef edge;
    double along = 0.0;
    Vec2 position{};
};
std::optional<OutlinePoint> nearestOnOutline(const Pattern& pattern,
                                             Vec2 point);

// How far along one edge the point of it nearest to `point` is, by length: 0
// at its start, 1 at its end. A view uses it to tell which end of an edge was
// clicked.
double fractionAlong(const Pattern& pattern,
                     const Edge& edge,
                     Vec2 point);

// The pattern turned `degrees` counter-clockwise about its origin: every
// position moves, names and lengths stay. For placing a panel on the table.
Pattern turned(const Pattern& pattern,
               double degrees);

// A free curve that follows an arc edge as closely as one cubic can (exact
// enough up to about a quarter turn, rough for more). Empty for an edge
// that is not an arc, or whose arc is a whole turn.
std::optional<CubicCurve> cubicFromArc(const Pattern& pattern,
                                       const Edge& edge);

// Whether a point lies inside the outline.
bool encloses(const Pattern& pattern,
              Vec2 point);

// A pleat's three lines across the panel, each from the pleated edge through the
// hip line to the side across: the visible fold, the inner fold halfway, and the
// line the visible fold is laid on. `inPanel` says, in the same order, which of
// them the panel has: a cut through the pleat leaves the others to another panel.
struct PleatLines {
    std::array<Vec2, 3> fold;
    std::array<Vec2, 3> inner;
    std::array<Vec2, 3> laidOn;
    std::array<bool, 3> inPanel{true, true, true};
};
PleatLines linesOf(const Pleat& pleat);

// Where a pleat is stitched down (Pleat::stitchedDown): each straight stretch of its
// visible fold that is sewn, with the stretch of the line it is laid on that it is
// sewn to, as long. From the pleated edge to the hip line or short of it, and from
// the hip line on; none for a pleat that is not stitched. A pleat a split goes
// through is stitched from one piece to the other: each piece says the same
// stretches, and has of the two lines those that `linesOf` says are in it.
struct PleatStitches {
    std::array<Vec2, 2> fold;
    std::array<Vec2, 2> laidOn;
};
std::vector<PleatStitches> stitchesOf(const Pleat& pleat);

// The hip line of pleats fitted to the hips, from one side of the outline to the
// other, and how wide the panel is there with its pleats folded: one for each line
// that pleats are fitted on, none for pleats without a hip line.
struct HipLine {
    Vec2 from;
    Vec2 to;
    double folded = 0.0;  // cm
};
std::vector<HipLine> hipLinesOf(const Pattern& pattern);

// How far a creased line (InternalLine::fold) turns the cloth at the place of it nearest `point`, in
// degrees, the sign as the fold's: `angle` at its upper end (the left one of a level line), `opens`
// degrees less at its lower, evenly between, and never more than 180 nor less than 0. Zero for a
// line with no fold.
double foldAngleAt(const InternalLine& line,
                   Vec2 point);
// The same for a pleat's visible fold (`fold` 0) or its inner fold (1), as Pleat::pressed says:
// its angle at the pleated edge, `opens` degrees less where the fold ends at the side across,
// evenly along the fold between.
double foldAngleAt(const Pleat& pleat,
                   std::size_t fold,
                   Vec2 point);

// A stretch of an edge, as fractions of its length: 0 its start, 1 its end.
struct EdgeSpan {
    double from = 0.0;
    double to = 0.0;
    friend bool operator==(const EdgeSpan&,
                           const EdgeSpan&) = default;
};

// A crease that folds the cloth right back across an edge: where it meets the edge, as a fraction of its length, and
// its angle there.
struct FoldedBack {
    double at = 0.0;
    double angle = 0.0;  // degrees
};

// The creases that fold the cloth of an edge right back (160 degrees or more, held), in the order along it.
std::vector<FoldedBack> foldedBack(const Pattern& pattern,
                                   const Edge& edge);

// The stretches of an edge that pleats fold away, so that they do not show when the
// cloth is worn, in the order along the edge: on the pleated edge, and where the
// pleats' lines end across from it, on an edge of any shape. A piece of a trued
// hem between the lines of one pleat is folded away whole. Creases that fold the
// cloth right back (160 degrees or more, held) across the edge fold away what
// they lay over itself: a knife pleat of two creases a depth apart, twice the depth.
std::vector<EdgeSpan> foldedAway(const Pattern& pattern,
                                 const Edge& edge);

}  // namespace twintailor
