#pragma once

#include <cstddef>
#include <optional>
#include <utility>

#include "twintailor/core/Pattern.h"

namespace twintailor::outline {

inline constexpr double tolerance = 1e-7;  // centimetres: nearer than this is the same place

inline Vec2 startOf(const Pattern& pattern,
                    const Edge& edge) {
    return pattern.vertices[edge.start].position;
}
inline Vec2 endOf(const Pattern& pattern,
                  const Edge& edge) {
    return pattern.vertices[edge.end].position;
}

// The point a fraction `t` of the way along an edge: 0 is its start, 1 its end.
Vec2 pointAt(const Pattern& pattern,
             const Edge& edge,
             double t);

// A place on the outline: which edge (its index in pattern.edges) and how far
// along it, from 0 to 1.
struct Place {
    std::size_t edge = 0;
    double along = 0.0;
};

// The place on the outline nearest to a point. Empty for an empty outline.
std::optional<Place> nearest(const Pattern& pattern,
                             Vec2 point);

// An edge's length along its curve, from its start as far as `upTo` (0 to 1) along it.
double lengthOf(const Pattern& pattern,
                const Edge& edge,
                double upTo = 1.0);

// How far along an edge (0 to 1) the place is that lies `fromStart` cm from its start,
// measured along its curve. On a free curve that is not the same share of its length.
double alongAt(const Pattern& pattern,
               const Edge& edge,
               double fromStart);

// An edge cut in two `along` the way along it: both keep its name and its ends,
// and each has its own piece of the curve. The caller joins them at a new corner.
std::pair<Edge, Edge> halves(const Pattern& pattern,
                             const Edge& whole,
                             double along);

// Whether an arc turning through `sweep` degrees comes back to where it began.
bool wholeTurn(double sweep);
// Whether an edge is such an arc: one with no two ends to move apart.
bool wholeTurn(const Edge& edge);

// The arc through a and b that rises `bulge` above the straight line between
// them; positive bulges to the right of the direction a -> b, which is
// outward on a counter-clockwise outline. Empty when bulge is zero.
std::optional<Arc> arcFromBulge(Vec2 a,
                                Vec2 b,
                                double bulge);

// A free curve that rises as much, highest `at` (0.1 to 0.9) of the straight way from a to b. It stays
// between its ends as the arc does, so that a line from side to side of a panel stays in it. Empty when bulge is zero.
std::optional<CubicCurve> cubicFromBulge(Vec2 a,
                                         Vec2 b,
                                         double bulge,
                                         double at);

// The point `t` of the way along a free curve from a to b, and the piece of it from `from` to `to`.
Vec2 pointAt(Vec2 a,
             const CubicCurve& curve,
             Vec2 b,
             double t);
CubicCurve pieceOf(Vec2 a,
                   const CubicCurve& curve,
                   Vec2 b,
                   double from,
                   double to);

// A free curve from a to b as it is when its ends go to newA and newB: as far along the straight way
// between them, and as high above it, as an arc keeps its bulge.
CubicCurve carriedAlong(Vec2 a,
                        const CubicCurve& curve,
                        Vec2 b,
                        Vec2 newA,
                        Vec2 newB);

// The arc from a to b that turns through `sweep` degrees (positive is
// counter-clockwise). Empty when a and b coincide or the sweep is not a
// proper arc (zero, or a whole turn).
std::optional<Arc> arcFromSweep(Vec2 a,
                                Vec2 b,
                                double sweep);

// How long the straight line between an edge's ends must be for the edge to
// be `length` long: the same for a straight edge, shorter for an arc, which
// keeps its angle. Empty for a free curve, which has no such line, and for an
// edge that is a whole turn.
std::optional<double> chordFor(const Edge& edge,
                               double length);

// The first point where a ray leaving `origin` meets the outline again, the ray
// given by its angle or by a direction of length 1.
std::optional<Vec2> firstHit(const Pattern& pattern,
                             Vec2 origin,
                             double angleDegrees);
std::optional<Vec2> firstHit(const Pattern& pattern,
                             Vec2 origin,
                             Vec2 direction);

}  // namespace twintailor::outline
