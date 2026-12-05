#pragma once
// Internal: changing a whole outline. Included only by core/*.cpp.
//
// Every function that returns a Problem either succeeds or says why not, and
// may then leave the pattern half-changed, so callers work on a copy.

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "internal/Curves.h"
#include "twintailor/core/Operations.h"
#include "twintailor/core/Pattern.h"

namespace twintailor::outline {

using Problem = std::optional<std::string>;  // empty: it worked

// Calls `visit` on every position a pattern holds: its corners, the centres of
// its arcs, the handles of its free curves, its lines and its axes. A position
// added to Pattern belongs here, so that it moves with the rest.
template <class Visit>
void forEachPoint(Pattern& pattern, const Visit& visit) {
    for (Vertex& v : pattern.vertices) visit(v.position);
    for (Edge& e : pattern.edges) {
        if (e.arc) visit(e.arc->center);
        if (e.cubic) {
            visit(e.cubic->control1);
            visit(e.cubic->control2);
        }
    }
    for (InnerPoint& point : pattern.points) visit(point.position);
    for (InternalLine& line : pattern.lines) {
        visit(line.start);
        visit(line.end);
        for (Vec2& p : line.flat) visit(p);
        for (Vec2& p : line.bends) visit(p);
    }
    for (SymmetryAxis& axis : pattern.axes) {
        visit(axis.start);
        visit(axis.end);
    }
    for (Pleat& pleat : pattern.pleats) {
        visit(pleat.start);
        visit(pleat.end);
        visit(pleat.hipStart);
        visit(pleat.hipEnd);
        visit(pleat.farStart);
        visit(pleat.farEnd);
        visit(pleat.farMiddle);
    }
}

// Puts the ends of lines drawn between corners on those corners, where they are
// now. A line whose corner is gone stays where it was.
void followCorners(Pattern& pattern);

// Whether a line, with its curve, is inside the outline or on it all along.
bool lineStaysInside(const Pattern& pattern, const InternalLine& line);

// Keeps each internal line, and the points at its ends, only where they are inside the
// outline: a line wholly outside is dropped, one that crosses the outline is cut
// short there. For after the outline changes by a cut.
void keepLinesInside(Pattern& pattern);

// Fits the pleats' lines to the outline as it is after a later layer: each runs
// from the pleated edge to its hip point, or ends where it meets the outline
// before it, and from there square to the edge to the first edge it meets. A hem
// shaped across pressed pleats is trued first: with the pleats folded it is the
// line or arc between its ends, and every layer of a pleat ends on it. Fails
// when a pleat's stretch of edge is no longer on the outline: the layer moved the
// pleated edge, which the pleats cannot follow.
Problem fitPleats(Pattern& pattern);

// Trues each internal line across pressed pleats, as a hem is: one that crosses
// their lines below the hip line gets `flat`, the line on the flat panel whose
// layers, folded, lie on the line as drawn. Every other line's `flat` is emptied.
// For once a panel's layers have all been applied: they work on the drawn line.
void trueTheLines(Pattern& pattern);

// A corner (its index in pattern.vertices) and how far to move it.
struct CornerMove {
    std::size_t vertex = 0;
    Vec2 by;
};

// Moves corners together, and keeps the curves on them in shape: a free
// curve's handle travels with its corner, an arc turns through the same angle
// between its moved ends. Fails for a corner of a whole turn of a circle, and
// where a curved edge would be left with no length.
Problem moveCorners(Pattern& pattern, const std::vector<CornerMove>& moves);

// Gives an edge (its index in pattern.edges) the length `wanted`, by moving its
// corners along the straight line between them, as `keeping` says.
Problem setLength(Pattern& pattern, std::size_t index, double wanted, SetLength::Keeping keeping);

// The same for an internal line whose two ends are corners of the outline: the corners slide along
// the line until the distance between them is `wanted`.
Problem setLineLength(Pattern& pattern, const LineRef& line, double wanted, SetLength::Keeping keeping);

// Makes the outline x times as wide and y times as high, about the middle of
// its box. A whole turn of a circle can only be scaled evenly.
Problem scale(Pattern& pattern, double x, double y);

// Cuts along an internal line whose ends are on the outline, and keeps the part
// on the left of its direction, or on the right. The cut edge is the line's
// shape: where the line bends, it is a piece for each stretch, the first named
// `cutEdge` and each next one passed through its operation once more, as the
// corners between them are. A pleat the cut goes through stays, with the lines
// on the kept side (Pleat::lines); one wholly on the part cut away goes with it.
Problem cut(Pattern& pattern, const InternalLine& line, bool keepLeft, const EdgeRef& cutEdge, const CornerRef& startCorner, const CornerRef& endCorner);

// The line along a pleat `across` its cloth from the visible fold (0) to where
// the cloth comes out under it (1), the inner fold halfway: from the pleated
// edge through the hip line, bending there, and on, square to the edge, to the
// outline. Empty when it meets no outline.
std::optional<InternalLine> alongPleat(const Pattern& pattern, const Pleat& pleat, double across, LineRef name);

// Adds a corner `along` the way along an edge (0 its start, 1 its end),
// splitting it: the first part keeps the edge's name, the second is `after`.
Problem addPoint(Pattern& pattern, const EdgeRef& edge, double along, const CornerRef& corner, const EdgeRef& after);

// Reflects the outline across the straight side that one of its edges is part
// of, and joins the halves.
Problem mirror(Pattern& pattern, const EdgeRef& axis, OpId mirrorOp);

// Flips the whole pattern left-to-right about the vertical axis.
void flip(Pattern& pattern);

// Pleats along a straight edge (its index in pattern.edges), as the Pleats
// operation says: `count` of them spread evenly along it as it is, `depth`
// deep. The cloth of each goes in across the panel, square to the edge, and
// what lies past it moves along the edge; the pleats are added to
// pattern.pleats. Fails where a pleat's line would not run straight across
// the panel to a straight side parallel to the edge.
// A hip line `hipDown` across (0: none) fits them to a width there, `hipWidth`.
// They are marked as made by `layer`.
Problem pleat(Pattern& pattern, std::size_t index, int count, double depth, double hipDown, double hipWidth, Pleats::Kind kind, OpId layer);

} // namespace twintailor::outline
