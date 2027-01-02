#include "internal/Outline.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <limits>
#include <ranges>
#include <span>
#include <vector>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"
#include "internal/Curves.h"

namespace twintailor::outline {

namespace {

// The place on the outline nearest to `point`, if the point is on the outline.
std::optional<Place> locate(const Pattern& p,
                            Vec2 point) {
    const std::optional<Place> found = nearest(p, point);
    if (!found || length(point - pointAt(p, p.edges[found->edge], found->along)) >= 1e-5) {
        return std::nullopt;
    }
    return found;
}

// Makes sure there is a vertex at `where` and returns its index. Splitting
// an edge gives both halves the original name; a cut keeps only one of them.
uint32_t splitAt(Pattern& p,
                 Place where,
                 const CornerRef& name) {
    const Edge whole = p.edges[where.edge];
    const Vec2 point = pointAt(p, whole, where.along);
    if (length(point - startOf(p, whole)) < tolerance) {
        return whole.start;
    }
    if (length(point - endOf(p, whole)) < tolerance) {
        return whole.end;
    }

    auto [first, second] = halves(p, whole, where.along);
    const auto vertex = static_cast<uint32_t>(p.vertices.size());
    p.vertices.push_back({name, point});
    first.end = vertex;
    second.start = vertex;
    p.edges[where.edge] = first;
    p.edges.insert(p.edges.begin() + static_cast<std::ptrdiff_t>(where.edge) + 1, second);
    return vertex;
}

// The edges walked from vertex `begin` forward around the outline to `finish`.
std::vector<Edge> chain(const Pattern& p,
                        uint32_t begin,
                        uint32_t finish) {
    std::vector<Edge> edges;
    const std::size_t count = p.edges.size();
    const auto i = static_cast<std::size_t>(std::ranges::find(p.edges, begin, &Edge::start) - p.edges.begin());
    for (std::size_t step = 0; step < count && i < count; ++step) {
        const Edge& e = p.edges[(i + step) % count];
        edges.push_back(e);
        if (e.end == finish) {
            return edges;
        }
    }
    return {};
}

// Drops vertices no edge uses and renumbers the rest.
void compact(Pattern& p) {
    const uint32_t unused = std::numeric_limits<uint32_t>::max();
    std::vector<uint32_t> renumbered(p.vertices.size(), unused);
    std::vector<Vertex> kept;
    const auto keep = [&](uint32_t& index) {
        if (renumbered[index] == unused) {
            renumbered[index] = static_cast<uint32_t>(kept.size());
            kept.push_back(p.vertices[index]);
        }
        index = renumbered[index];
    };
    for (Edge& e : p.edges) {
        keep(e.start);
        keep(e.end);
    }
    p.vertices = std::move(kept);
}

Vec2 reflect(Vec2 point,
             Vec2 a,
             Vec2 unitAlong) {
    const Vec2 v = point - a;
    return a + unitAlong * (2.0 * dot(v, unitAlong)) - v;
}

// Whether a straight edge runs on along the line through `a`, the way `unitAlong` points.
bool runsAlong(const Pattern& p,
               const Edge& e,
               Vec2 a,
               Vec2 unitAlong) {
    if (e.arc || e.cubic) {
        return false;
    }
    const Vec2 from = startOf(p, e);
    const Vec2 to = endOf(p, e);
    return std::abs(cross(from - a, unitAlong)) < tolerance && std::abs(cross(to - a, unitAlong)) < tolerance &&
           dot(to - from, unitAlong) > 0.0;
}

// An axis that a new mirror reflects onto its own line, as one crossing the new
// axis at a right angle is, goes on into the image.
void reachIntoImage(SymmetryAxis& axis,
                    Vec2 a,
                    Vec2 unitAlong) {
    const Vec2 start = axis.start;
    const Vec2 own = normalized(axis.end - start);
    const std::array<Vec2, 4> ends{start, axis.end, reflect(start, a, unitAlong), reflect(axis.end, a, unitAlong)};
    if (std::ranges::any_of(ends, [&](Vec2 end) { return std::abs(cross(end - start, own)) >= tolerance; })) {
        return;
    }
    const auto [first, last] = std::ranges::minmax_element(ends, {}, [&](Vec2 end) { return dot(end - start, own); });
    axis.start = *first;
    axis.end = *last;
}

}  // namespace

Problem moveCorners(Pattern& pattern,
                    const std::vector<CornerMove>& moves) {
    const auto moved = [&](uint32_t vertex) { return std::ranges::contains(moves, vertex, &CornerMove::vertex); };
    for (const Edge& e : pattern.edges) {
        if (wholeTurn(e) && (moved(e.start) || moved(e.end))) {
            return "the corner belongs to a whole turn of a circle, which has no ends to move; change its radius instead";
        }
    }
    for (const CornerMove& m : moves) {
        pattern.vertices[m.vertex].position = pattern.vertices[m.vertex].position + m.by;
    }
    // A free curve's handle at a corner travels with it.
    for (Edge& e : pattern.edges) {
        if (!e.cubic) {
            continue;
        }
        CubicCurve& handles = *e.cubic;
        for (const CornerMove& m : moves) {
            if (e.start == m.vertex) {
                handles.control1 = handles.control1 + m.by;
            }
            if (e.end == m.vertex) {
                handles.control2 = handles.control2 + m.by;
            }
        }
    }
    // An arc keeps turning through the same angle, between the new ends. Every
    // corner is in place first, so no arc is worked out from a half-moved edge.
    for (Edge& e : pattern.edges) {
        if (!e.arc || (!moved(e.start) && !moved(e.end))) {
            continue;
        }
        const std::optional<Arc> arc = arcFromSweep(pattern.vertices[e.start].position, pattern.vertices[e.end].position, e.arc->sweep);
        if (!arc) {
            return "the corner cannot move there: the curved edge would have no length";
        }
        e.arc = arc;
    }
    return std::nullopt;
}

namespace {

// A free curve given a length: its corners slide along the line between them, carrying their handles, until the
// curve is `wanted` long. Its length has no closed form, so the slide is found by halving. Moving the two ends
// apart makes the curve longer and longer, while bringing them together makes it shorter only down to a least
// length, about as long as its handles reach: the slide that is found is the one nearest to where the ends are.
Problem setCurveLength(Pattern& pattern,
                       std::size_t index,
                       double wanted,
                       double startShare) {
    const Edge edge = pattern.edges[index];
    const Vec2 start = startOf(pattern, edge);
    const Vec2 end = endOf(pattern, edge);
    const double now = length(end - start);
    if (now < tolerance) {
        return "the edge has no length to stretch: its two corners are in the same place";
    }
    const Vec2 along = normalized(end - start);
    const auto moves = [&](double growth) {
        return std::vector<CornerMove>{{edge.start, along * (-growth * startShare)}, {edge.end, along * (growth * (1.0 - startShare))}};
    };
    const auto lengthWith = [&](double growth) {
        Pattern trial = pattern;
        if (moveCorners(trial, moves(growth))) {
            return std::numeric_limits<double>::infinity();
        }
        return lengthOf(trial, trial.edges[index]);
    };
    constexpr int halvings = 80;
    // The slide that makes the curve shortest between a and b, where its length falls and then rises.
    const auto shortestBetween = [&](double a, double b) {
        for (int i = 0; i < halvings; ++i) {
            const double third = (b - a) / 3.0;
            if (lengthWith(a + third) < lengthWith(b - third)) {
                b -= third;
            } else {
                a += third;
            }
        }
        return (a + b) / 2.0;
    };
    // Between a and b the length only rises or only falls, and `wanted` lies between its ends.
    const auto reaching = [&](double a, double b) {
        const bool shortAtA = lengthWith(a) < wanted;
        for (int i = 0; i < halvings; ++i) {
            const double middle = (a + b) / 2.0;
            if ((lengthWith(middle) < wanted) == shortAtA) {
                a = middle;
            } else {
                b = middle;
            }
        }
        return (a + b) / 2.0;
    };
    const double closest = -now * (1.0 - 1e-6);  // the ends as near as they can come without meeting
    double farthest = std::max(now, wanted);
    for (int i = 0; i < 60 && lengthWith(farthest) < wanted; ++i) {
        farthest *= 2.0;
    }
    const double was = lengthWith(0.0);
    const double step = now * 1e-6;
    double growth = 0.0;
    if (wanted > was) {
        // Longer: on from here if the length rises this way, else from the slide where it is least.
        growth = reaching(lengthWith(step) >= was ? 0.0 : shortestBetween(0.0, farthest), farthest);
    } else if (wanted < was) {
        const bool fallsCloser = lengthWith(-step) < was;
        const double least = fallsCloser ? shortestBetween(closest, 0.0) : shortestBetween(0.0, farthest);
        if (lengthWith(least) > wanted + tolerance) {
            return std::format(
                "this free curve cannot be shorter than {:.1f} cm with its handles as they are: shorten its handles first, or give it more length",
                lengthWith(least));
        }
        growth = reaching(least, 0.0);
    }
    return moveCorners(pattern, moves(growth));
}

}  // namespace

Problem setLength(Pattern& pattern,
                  std::size_t index,
                  double wanted,
                  SetLength::Keeping keeping) {
    const Edge& edge = pattern.edges[index];
    if (edge.seam) {
        return "this edge is the closing slit of a whole ring, which is not an edge of the cloth and has no length";
    }
    const double startShare = keeping == SetLength::Keeping::Start ? 0.0 : keeping == SetLength::Keeping::End ? 1.0 : 0.5;
    if (edge.cubic) {
        return setCurveLength(pattern, index, wanted, startShare);
    }
    const std::optional<double> chord = chordFor(edge, wanted);
    if (!chord) {
        return "a whole turn of a circle has no ends to move; change its radius instead";
    }
    const Vec2 start = startOf(pattern, edge);
    const Vec2 end = endOf(pattern, edge);
    const double now = length(end - start);
    if (now < tolerance) {
        return "the edge has no length to stretch: its two corners are in the same place";
    }
    // The corners slide along the line between them. Start and end follow the outline.
    const Vec2 along = normalized(end - start);
    const double growth = *chord - now;
    return moveCorners(pattern, {
                                    {edge.start, along * (-growth * startShare)},
                                    {edge.end, along * (growth * (1.0 - startShare))},
                                });
}

Problem setLineLength(Pattern& pattern,
                      const LineRef& line,
                      double wanted,
                      SetLength::Keeping keeping) {
    if (!pattern.contains(line)) {
        return "the line to give a length is not there: an earlier layer may have removed it, or it was made after this layer";
    }
    const InternalLine& drawn = pattern.line(line);
    // Each end is a point on a corner of the outline, with no offset from it.
    std::array<std::optional<std::size_t>, 2> corners;
    const std::array<const std::optional<CornerRef>*, 2> ends{&drawn.startCorner, &drawn.endCorner};
    for (std::size_t i = 0; i < 2; ++i) {
        const std::optional<CornerRef>& end = *ends[i];
        const InnerPoint* point = end ? findBy(pattern.points, *end, &InnerPoint::name) : nullptr;
        if (!point || !point->anchor || length(point->offset) > tolerance) {
            continue;
        }
        const auto found = std::ranges::find(pattern.vertices, *point->anchor, &Vertex::name);
        if (found != pattern.vertices.end()) {
            corners[i] = static_cast<std::size_t>(found - pattern.vertices.begin());
        }
    }
    const auto [first, second] = corners;
    if (!first || !second) {
        return "this line has an end that is not a corner of the outline, so there is nothing to move. Draw it from a point on one edge to a point on another (Point tool, then Line tool).";
    }
    if (*first == *second) {
        return "the two ends of the line are the same corner";
    }
    const Vec2 start = pattern.vertices[*first].position;
    const Vec2 end = pattern.vertices[*second].position;
    const double now = length(end - start);
    if (now < tolerance) {
        return "the line has no length to stretch: its two ends are in the same place";
    }
    const Vec2 along = normalized(end - start);
    const double growth = wanted - now;
    const double startShare = keeping == SetLength::Keeping::Start ? 0.0 : keeping == SetLength::Keeping::End ? 1.0 : 0.5;
    return moveCorners(pattern, {
                                    {*first, along * (-growth * startShare)},
                                    {*second, along * (growth * (1.0 - startShare))},
                                });
}

namespace {

// How far the top of a line is to the right of the straight way from its start to its end.
double riseOf(const InternalLine& line) { return -cross(normalized(line.end - line.start), topOfLine(line) - line.start); }

}  // namespace

Problem scale(Pattern& pattern,
              double x,
              double y) {
    const bool evenly = std::abs(x - y) < 1e-12;
    if (!evenly && std::ranges::any_of(pattern.edges, [](const Edge& e) { return wholeTurn(e); })) {
        return "a whole circle can only be scaled evenly: give x and y the same scale, or change its radius instead";
    }
    const std::optional<Bounds> box = bounds(pattern);
    if (!box) {
        return std::nullopt;
    }
    const Vec2 middle = box->middle();
    std::vector<double> sweeps;  // each curved line turns through the same angle between its moved ends
    for (const InternalLine& line : pattern.lines) {
        const std::optional<Arc> arc = line.cubic ? std::nullopt : arcFromBulge(line.start, line.end, line.bulge);
        sweeps.push_back(arc ? arc->sweep : 0.0);
    }
    forEachPoint(pattern, [&](Vec2& p) { p = {middle.x + (p.x - middle.x) * x, middle.y + (p.y - middle.y) * y}; });
    for (InternalLine& line : pattern.lines) {
        if (line.cubic) {
            line.bulge = riseOf(line);
        }
    }
    for (std::size_t i = 0; i < sweeps.size(); ++i) {
        if (sweeps[i] != 0.0) {
            pattern.lines[i].bulge = length(pattern.lines[i].end - pattern.lines[i].start) / 2.0 * std::tan(radians(sweeps[i]) / 4.0);
        }
    }
    for (InnerPoint& point : pattern.points) {
        point.offset = {point.offset.x * x, point.offset.y * y};  // the end of a line stays as far from its corner, scaled too
    }
    for (Edge& e : pattern.edges) {
        if (!e.arc) {
            continue;
        }
        if (evenly) {
            e.arc->radius *= x;
            continue;
        }
        // Stretched one way more than the other, an arc stays a circular arc
        // through the same angle, between its moved ends.
        const std::optional<Arc> arc = arcFromSweep(startOf(pattern, e), endOf(pattern, e), e.arc->sweep);
        if (!arc) {
            return "a curved edge would have no length at this scale";
        }
        e.arc = arc;
    }
    return std::nullopt;
}

Problem addPoint(Pattern& pattern,
                 const EdgeRef& edge,
                 double along,
                 const CornerRef& corner,
                 const EdgeRef& after) {
    const auto found = std::ranges::find(pattern.edges, edge, &Edge::name);
    if (found == pattern.edges.end()) {
        return "the edge to add a point to does not exist; an earlier operation may have removed it";
    }
    const auto index = static_cast<std::size_t>(found - pattern.edges.begin());
    const std::size_t corners = pattern.vertices.size();
    splitAt(pattern, Place{index, along}, corner);
    if (pattern.vertices.size() == corners) {
        return "the point would be on a corner that is already there; put it further along the edge";
    }
    pattern.edges[index + 1].name = after;
    return std::nullopt;
}

Problem dart(Pattern& pattern,
             const EdgeRef& edge,
             double from,
             double to,
             double depth,
             double bulge,
             const DartNames& names) {
    const auto found = std::ranges::find(pattern.edges, edge, &Edge::name);
    if (found == pattern.edges.end()) {
        return "the edge to put a dart in does not exist; an earlier operation may have removed it";
    }
    const auto index = static_cast<std::size_t>(found - pattern.edges.begin());
    const std::size_t corners = pattern.vertices.size();
    const uint32_t start = splitAt(pattern, Place{index, from}, names.start);
    // What is left after the first corner is a piece of its own: the second is as far along that.
    const uint32_t end =
        pattern.vertices.size() == corners ? start : splitAt(pattern, Place{index + 1, (to - from) / (1.0 - from)}, names.end);
    if (pattern.vertices.size() != corners + 2) {
        return "the dart would start or end on a corner that is already there; put it further along the edge, or make it narrower";
    }

    const Vec2 a = pattern.vertices[start].position;
    const Vec2 b = pattern.vertices[end].position;
    if (length(b - a) < tolerance) {
        return "the dart has no width; make it wider";
    }
    // The outline runs counter-clockwise: the cloth is on the left of the edge.
    const Vec2 tip = (a + b) * 0.5 + leftOf(normalized(b - a)) * depth;
    if (!encloses(pattern, tip)) {
        return "the tip of the dart would be outside the panel; make the dart less deep";
    }
    const auto tipIndex = static_cast<uint32_t>(pattern.vertices.size());
    pattern.vertices.push_back({names.tip, tip});

    Edge first{.name = names.firstLeg, .start = start, .end = tipIndex};
    Edge second{.name = names.secondLeg, .start = tipIndex, .end = end};
    if (std::abs(bulge) > tolerance) {
        first.arc = arcFromBulge(a, tip, bulge);
        second.arc = arcFromBulge(tip, b, bulge);
    }
    pattern.edges[index + 1] = first;  // the opening, between the two corners
    pattern.edges[index + 2].name = names.after;
    pattern.edges.insert(pattern.edges.begin() + static_cast<std::ptrdiff_t>(index) + 2, second);
    return std::nullopt;
}

Problem dartInside(Pattern& pattern,
                   const EdgeRef& edge,
                   double at,
                   double fromEdge,
                   double width,
                   double depth,
                   double tail,
                   double lean,
                   double bulge,
                   const InnerDartNames& names) {
    const auto found = std::ranges::find(pattern.edges, edge, &Edge::name);
    if (found == pattern.edges.end()) {
        return "the edge to measure a dart from does not exist; an earlier operation may have removed it";
    }
    const auto index = static_cast<std::size_t>(found - pattern.edges.begin());
    // Which way the edge runs at the foot, from a little before it to a little after.
    const double near = 1e-4;
    const Vec2 along = pointAt(pattern, *found, std::min(at + near, 1.0)) - pointAt(pattern, *found, std::max(at - near, 0.0));
    if (length(along) < 1e-12) {
        return "the edge to measure a dart from has no length";
    }
    const Vec2 ahead = normalized(along);
    const Vec2 in = leftOf(ahead);  // the outline runs counter-clockwise: the cloth is on the left
    const Vec2 on = pointAt(pattern, *found, at);
    const Vec2 widest = on + in * fromEdge;
    // Its middle line, from the tail to the tip, and its widest place across that.
    const Vec2 way = in * std::cos(radians(lean)) + ahead * std::sin(radians(lean));
    const Vec2 across = ahead * std::cos(radians(lean)) - in * std::sin(radians(lean));
    const Vec2 start = widest - across * (width / 2.0);
    const Vec2 end = widest + across * (width / 2.0);
    const Vec2 tip = widest + way * depth;
    const Vec2 back = widest - way * tail;
    for (const Vec2 corner : {start, end, tip, back}) {
        if (!encloses(pattern, corner)) {
            return "the dart would reach out of the panel; make it smaller, or move it further in";
        }
    }

    const std::size_t corners = pattern.vertices.size();
    const uint32_t foot = splitAt(pattern, Place{index, at}, names.foot);
    if (pattern.vertices.size() == corners) {
        return "the dart would be measured from a corner that is already there; put it further along the edge";
    }
    const auto first = static_cast<uint32_t>(pattern.vertices.size());
    pattern.vertices.insert(
        pattern.vertices.end(),
        {{names.tail, back}, {names.start, start}, {names.tip, tip}, {names.end, end}, {names.tailAgain, back}, {names.footAgain, on}});
    const uint32_t tailAt = first;
    const uint32_t startAt = first + 1;
    const uint32_t tipAt = first + 2;
    const uint32_t endAt = first + 3;
    const uint32_t tailAgain = first + 4;
    const uint32_t footAgain = first + 5;
    std::array<Edge, 6> round{Edge{.name = names.wayIn, .start = foot, .end = tailAt, .seam = true},
                              Edge{.name = names.firstTailLeg, .start = tailAt, .end = startAt},
                              Edge{.name = names.firstLeg, .start = startAt, .end = tipAt},
                              Edge{.name = names.secondLeg, .start = tipAt, .end = endAt},
                              Edge{.name = names.secondTailLeg, .start = endAt, .end = tailAgain},
                              Edge{.name = names.wayOut, .start = tailAgain, .end = footAgain, .seam = true}};
    if (std::abs(bulge) > tolerance) {
        for (std::size_t leg = 1; leg <= 4; ++leg) {
            round[leg].arc = arcFromBulge(pattern.vertices[round[leg].start].position, pattern.vertices[round[leg].end].position, bulge);
        }
    }
    pattern.edges[index + 1].start = footAgain;
    pattern.edges[index + 1].name = names.after;
    pattern.edges.insert(pattern.edges.begin() + static_cast<std::ptrdiff_t>(index) + 1, round.begin(), round.end());
    return std::nullopt;
}

void followCorners(Pattern& pattern) {
    // In the order they were made: a point may hang on an earlier one.
    for (InnerPoint& point : pattern.points) {
        if (point.anchor && pattern.contains(*point.anchor)) {
            point.position = pattern.position(*point.anchor) + point.offset;
        }
    }
    const auto where = [&](const CornerRef& corner, Vec2 now) { return pattern.contains(corner) ? pattern.position(corner) : now; };
    for (InternalLine& line : pattern.lines) {
        const Vec2 start = line.startCorner ? where(*line.startCorner, line.start) : line.start;
        const Vec2 end = line.endCorner ? where(*line.endCorner, line.end) : line.end;
        if (line.cubic) {
            line.cubic = carriedAlong(line.start, *line.cubic, line.end, start, end);
        }
        line.start = start;
        line.end = end;
    }
}

namespace {

// Where the segments a-b and c-d cross, as how far along a-b: nothing when they are parallel or do not meet.
std::optional<double> crossing(Vec2 a,
                               Vec2 b,
                               Vec2 c,
                               Vec2 d) {
    const Vec2 r = b - a;
    const Vec2 s = d - c;
    const double denominator = r.x * s.y - r.y * s.x;
    if (std::abs(denominator) < 1e-12) {
        return std::nullopt;
    }
    const Vec2 between = c - a;
    const double t = (between.x * s.y - between.y * s.x) / denominator;
    const double u = (between.x * r.y - between.y * r.x) / denominator;
    if (t < 0.0 || t > 1.0 || u < 0.0 || u > 1.0) {
        return std::nullopt;
    }
    return t;
}

}  // namespace

bool crossesItself(const Pattern& pattern) {
    const std::vector<Vec2> points = outlinePoints(pattern, 0.05_cm);
    const std::size_t count = points.size();
    if (count < 4) {
        return false;
    }
    // Two pieces cross when each one's ends lie on either side of the other: pieces that only touch, at an end or
    // along a slit that runs in and back out (a dart's), do not.
    constexpr double touching = 1e-7;
    const auto side = [](Vec2 a, Vec2 b, Vec2 c) { return cross(b - a, c - a); };
    const auto across = [&](double one, double other) {
        return (one > touching && other < -touching) || (one < -touching && other > touching);
    };
    struct Piece {
        std::size_t index;
        double left, right;
    };
    std::vector<Piece> pieces(count);
    for (std::size_t i = 0; i < count; ++i) {
        const Vec2 a = points[i];
        const Vec2 b = points[(i + 1) % count];
        pieces[i] = {i, std::min(a.x, b.x), std::max(a.x, b.x)};
    }
    // Swept from left to right: only pieces whose spans across x overlap are compared.
    std::ranges::sort(pieces, {}, &Piece::left);
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = i + 1; j < count && pieces[j].left <= pieces[i].right; ++j) {
            const std::size_t first = pieces[i].index;
            const std::size_t second = pieces[j].index;
            const std::size_t gap = first > second ? first - second : second - first;
            if (gap == 1 || gap == count - 1) {
                continue;  // neighbours share an end
            }
            const Vec2 a = points[first];
            const Vec2 b = points[(first + 1) % count];
            const Vec2 c = points[second];
            const Vec2 d = points[(second + 1) % count];
            if (across(side(a, b, c), side(a, b, d)) && across(side(c, d, a), side(c, d, b))) {
                return true;
            }
        }
    }
    return false;
}

namespace {}  // namespace

namespace {

// Whether a point is inside the outline `loop` of the pattern, or on it.
bool insideOrOn(const Pattern& pattern,
                const std::vector<Vec2>& loop,
                Vec2 p) {
    for (std::size_t i = 0; i < loop.size(); ++i) {
        if (distanceToSegment(p, loop[i], loop[(i + 1) % loop.size()]) < 1e-5) {
            return true;
        }
    }
    return encloses(pattern, p);
}

}  // namespace

namespace {

// Whether a place is in the opening of one of these darts: inside the smallest convex shape round its corners.
bool inADart(const Pattern& pattern,
             std::span<const OpId> darts,
             Vec2 p) {
    for (const OpId id : darts) {
        const OpRef<Dart> dart(id);
        std::vector<Vec2> corners;
        for (const CornerRef& corner : {dart.start(), dart.tip(), dart.end(), dart.tail(), dart.foot()}) {
            if (pattern.contains(corner)) {
                corners.push_back(pattern.position(corner));
            }
        }
        if (corners.size() < 3) {
            continue;
        }
        // The hull, counter-clockwise (Andrew's monotone chain), then the place on the left of every side.
        std::ranges::sort(corners, [](Vec2 a, Vec2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
        std::vector<Vec2> hull;
        for (int pass = 0; pass < 2; ++pass) {
            const std::size_t floor = hull.size();
            for (const Vec2 c : corners) {
                while (hull.size() >= floor + 2 && cross(hull.back() - hull[hull.size() - 2], c - hull[hull.size() - 2]) <= 0.0) {
                    hull.pop_back();
                }
                hull.push_back(c);
            }
            hull.pop_back();
            std::ranges::reverse(corners);
        }
        if (hull.size() >= 3 && std::ranges::all_of(std::views::iota(std::size_t{0}, hull.size()), [&](std::size_t i) {
                return cross(hull[(i + 1) % hull.size()] - hull[i], p - hull[i]) >= -1e-9;
            })) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool lineStaysInside(const Pattern& pattern,
                     const InternalLine& line,
                     std::span<const OpId> darts) {
    const std::vector<Vec2> loop = outlinePoints(pattern);
    if (loop.size() < 3) {
        return false;
    }
    const auto within = [&](Vec2 p) { return insideOrOn(pattern, loop, p) || inADart(pattern, darts, p); };
    const std::vector<Vec2> shape = linePoints(line);
    if (!std::ranges::all_of(shape, within)) {
        return false;
    }
    // Its ends and bends can all be in the cloth while the line goes over a hole between them, as across a
    // ring's middle: each piece between two places where it meets the outline is in the cloth at its middle.
    for (std::size_t k = 0; k + 1 < shape.size(); ++k) {
        std::vector<double> marks{0.0, 1.0};
        for (std::size_t i = 0; i < loop.size(); ++i) {
            if (const std::optional<double> t = crossing(shape[k], shape[k + 1], loop[i], loop[(i + 1) % loop.size()])) {
                marks.push_back(*t);
            }
        }
        std::ranges::sort(marks);
        for (std::size_t i = 0; i + 1 < marks.size(); ++i) {
            if (marks[i + 1] - marks[i] > 1e-6 && !within(shape[k] + (shape[k + 1] - shape[k]) * ((marks[i] + marks[i + 1]) / 2.0))) {
                return false;
            }
        }
    }
    return true;
}

void keepLinesInside(Pattern& pattern) {
    const std::vector<Vec2> loop = outlinePoints(pattern);
    if (loop.size() < 3) {
        return;
    }
    const auto within = [&](Vec2 p) { return insideOrOn(pattern, loop, p); };

    std::vector<CornerRef> gone;
    std::vector<InternalLine> kept;
    for (InternalLine line : pattern.lines) {
        // Where along the line (0 to 1) it meets the outline; a curved line is met in each of its pieces.
        const std::vector<Vec2> shape = linePoints(line);
        // A line wholly inside, or lying on the new edge (the one the cut was made along), is as it was.
        if (std::ranges::all_of(shape, within)) {
            kept.push_back(std::move(line));
            continue;
        }
        const auto pieces = static_cast<double>(shape.size() - 1);
        // Where the curve itself, not the straight piece that stands in for it, crosses the side a-b: found by
        // halving the piece, so that the end it gets is on the outline and can be cut from.
        const auto onTheCurve = [&](double piece, double across, Vec2 a, Vec2 b) {
            const auto side = [&](double t) { return cross(b - a, pointOnLine(line, t) - a); };
            double low = piece / pieces;
            double high = (piece + 1.0) / pieces;
            const bool lowIsNegative = side(low) < 0.0;
            const bool highIsNegative = side(high) < 0.0;
            if (shape.size() == 2 || lowIsNegative == highIsNegative) {
                return (piece + across) / pieces;
            }
            for (int step = 0; step < 50; ++step) {
                const double middle = (low + high) / 2.0;
                ((side(middle) < 0.0) == lowIsNegative ? low : high) = middle;
            }
            return (low + high) / 2.0;
        };
        std::vector<double> marks{0.0, 1.0};
        for (std::size_t k = 0; k + 1 < shape.size(); ++k) {
            for (std::size_t i = 0; i < loop.size(); ++i) {
                if (const std::optional<double> t = crossing(shape[k], shape[k + 1], loop[i], loop[(i + 1) % loop.size()])) {
                    marks.push_back(onTheCurve(static_cast<double>(k), *t, loop[i], loop[(i + 1) % loop.size()]));
                }
            }
        }
        std::ranges::sort(marks);
        // The longest stretch of the line that is inside the outline.
        double from = 0.0;
        double to = 0.0;
        for (std::size_t i = 0; i + 1 < marks.size(); ++i) {
            const double middle = (marks[i] + marks[i + 1]) / 2.0;
            if (marks[i + 1] - marks[i] > 1e-9 && within(pointOnLine(line, middle)) && marks[i + 1] - marks[i] > to - from) {
                from = marks[i], to = marks[i + 1];
            }
        }
        if (to - from < 1e-9) {
            if (line.startCorner) {
                gone.push_back(*line.startCorner);
            }
            if (line.endCorner) {
                gone.push_back(*line.endCorner);
            }
            continue;
        }
        const Vec2 start = pointOnLine(line, from);
        const Vec2 end = pointOnLine(line, to);
        // What is left of a curved line is part of the same curve, or of the same circle.
        if (line.cubic) {
            line.cubic = pieceOf(line.start, *line.cubic, line.end, from, to);
        } else if (const std::optional<Arc> arc = arcFromBulge(line.start, line.end, line.bulge); arc && (from > 1e-9 || to < 1.0 - 1e-9)) {
            line.bulge = length(end - start) / 2.0 * std::tan(radians(arc->sweep * (to - from)) / 4.0);
        }
        // A trimmed end is where the cut left it, no longer where its anchor puts it.
        const auto trimmed = [&](const std::optional<CornerRef>& name, Vec2 now) {
            if (!name) {
                return;
            }
            if (InnerPoint* point = findBy(pattern.points, *name, &InnerPoint::name)) {
                point->position = now, point->anchor.reset(), point->offset = {};
            }
        };
        if (from > 1e-9) {
            trimmed(line.startCorner, start);
        }
        if (to < 1.0 - 1e-9) {
            trimmed(line.endCorner, end);
        }
        line.start = start;
        line.end = end;
        if (line.cubic) {
            line.bulge = riseOf(line);
        }
        kept.push_back(std::move(line));
    }
    pattern.lines = std::move(kept);
    std::erase_if(pattern.points, [&](const InnerPoint& point) { return std::ranges::contains(gone, point.name); });
}

namespace {

// The way along a pleat's edge and into the panel, and whether it is pressed: fitted to a hip line, it
// lies shut all the way down, its lines square to the edge below the hip line.
struct PleatWays {
    Vec2 along, inward;
    bool pressed = false;
};

PleatWays waysOf(const Pleat& pleat) {
    const Vec2 along = normalized(pleat.end - pleat.start);
    const double hipDown = dot(leftOf(along), pleat.hipStart - pleat.start);
    return {along, leftOf(along) * (hipDown < 0.0 ? -1.0 : 1.0), std::abs(hipDown) > tolerance};
}

// Where a point lies with the pressed pleats folded shut, moved along their edge: each pleat's cloth goes
// back under the face before its visible fold and out again, and what lies past a pleat moves back by its
// width. Empty for a point above a pressed pleat's hip line, where its lines slant.
std::optional<Vec2> pressedAt(const Pattern& pattern,
                              Vec2 point) {
    for (const Pleat& pleat : pattern.pleats | std::views::reverse) {
        const PleatWays ways = waysOf(pleat);
        if (!ways.pressed) {
            continue;
        }
        if (dot(point - pleat.hipStart, ways.inward) < -tolerance) {
            return std::nullopt;
        }
        const double wide = dot(pleat.hipEnd - pleat.hipStart, ways.along);
        const double u = dot(point - pleat.hipStart, ways.along);
        if (wide < tolerance || u <= 0.0) {
            continue;
        }
        const double depth = wide / 2.0;
        const double worn = u >= wide ? u - wide : pleat.foldAtStart ? (u < depth ? -u : u - wide) : (u < depth ? u : wide - u);
        point = point - ways.along * (u - worn);
    }
    return point;
}

// A shape that crosses pressed pleats' lines below the hip line, as a pattern maker trues it with the pleats
// folded: as it lies folded, the straight line or the arc between its two ends, and every layer of each pleat
// cut to it. A layer hidden under the face then ends where the face over it ends, and on the flat panel the
// shape zigzags across each pleat: `flat` from its start through the place it meets each pleat's line to its
// end, each piece an arc rising `bulges` over it (0 straight).
struct Trued {
    std::vector<Vec2> flat;
    std::vector<double> bulges;
};

// The shape, given as points from its start to its end and drawn straight or as an arc rising `bulge`
// between them, trued. Empty when it is left as it is: it crosses no pressed pleat's line below its hip line,
// it crosses one above it, an end or a crossing lies where the pleats cannot be folded, or it is so already.
std::optional<Trued> trued(const Pattern& pattern,
                           const std::vector<Vec2>& shape,
                           std::optional<double> bulge) {
    constexpr double reach = 1e4_cm;  // further than any panel is wide
    struct Crossing {
        double at = 0.0;  // how far along the shape, 0 to 1
        Vec2 point, inward, along, hip;
    };
    std::vector<Crossing> crossings;
    for (const Pleat& pleat : pattern.pleats) {
        const PleatWays ways = waysOf(pleat);
        if (!ways.pressed) {
            continue;
        }
        for (const auto& [top, hip] :
             {std::pair{pleat.start, pleat.hipStart}, std::pair{(pleat.start + pleat.end) * 0.5, (pleat.hipStart + pleat.hipEnd) * 0.5},
              std::pair{pleat.end, pleat.hipEnd}}) {
            for (std::size_t k = 0; k + 1 < shape.size(); ++k) {
                if (crossing(shape[k], shape[k + 1], top, hip)) {
                    return std::nullopt;
                }
                if (const std::optional<double> t = crossing(shape[k], shape[k + 1], hip, hip + ways.inward * reach)) {
                    crossings.push_back({(static_cast<double>(k) + *t) / static_cast<double>(shape.size() - 1),
                                         shape[k] + (shape[k + 1] - shape[k]) * *t, ways.inward, ways.along, hip});
                }
            }
        }
    }
    std::erase_if(crossings,
                  [&](const Crossing& c) { return length(c.point - shape.front()) < 1e-6 || length(c.point - shape.back()) < 1e-6; });
    std::ranges::sort(crossings, {}, &Crossing::at);
    // A line met where two pieces of the shape join, or the lines of two pleats side by side, once.
    const auto same = std::ranges::unique(crossings, [](const Crossing& a, const Crossing& b) { return length(a.point - b.point) < 1e-6; });
    crossings.erase(same.begin(), same.end());
    if (crossings.empty()) {
        return std::nullopt;
    }

    // The shape as it lies folded: from its folded start to its folded end, straight or an arc as high.
    const Vec2 start = shape.front();
    const Vec2 end = shape.back();
    const std::optional<Vec2> startWorn = pressedAt(pattern, start);
    const std::optional<Vec2> endWorn = pressedAt(pattern, end);
    if (!startWorn || !endWorn) {
        return std::nullopt;
    }
    const std::optional<Arc> arc = bulge ? arcFromBulge(*startWorn, *endWorn, *bulge) : std::nullopt;
    if (bulge && !arc) {
        return std::nullopt;
    }
    // Each line it crosses, folded, meets that at the point the pleat's layers are cut to there.
    Trued result{{start}, {}};
    std::vector<Vec2> worn{*startWorn};
    bool moves = false;
    for (const Crossing& c : crossings) {
        const std::optional<Vec2> at = pressedAt(pattern, c.point);
        if (!at) {
            return std::nullopt;
        }
        std::optional<double> by;
        if (arc) {
            const Vec2 off = *at - arc->center;
            const double half = dot(c.inward, off);
            const double rest = dot(off, off) - arc->radius * arc->radius;
            if (half * half - rest >= 0.0) {
                const double root = std::sqrt(half * half - rest);
                by = std::abs(-half - root) < std::abs(-half + root) ? -half - root : -half + root;
            }
        } else if (const Vec2 way = *endWorn - *startWorn; std::abs(cross(way, c.inward)) > 1e-12) {
            by = cross(*at - *startWorn, way) / cross(way, c.inward);
        }
        const Vec2 cut = c.point + c.inward * by.value_or(0.0);
        if (!by || dot(cut - c.hip, c.inward) < -tolerance) {
            return std::nullopt;
        }
        moves = moves || std::abs(*by) > 1e-6;
        result.flat.push_back(cut);
        worn.push_back(*at + c.inward * *by);
    }
    if (!moves) {
        return std::nullopt;
    }
    result.flat.push_back(end);
    worn.push_back(*endWorn);
    // A piece of the arc as high as the folded arc is over it: bulging the other way where the cloth is
    // folded back, which reflects it.
    for (std::size_t i = 0; i + 1 < result.flat.size(); ++i) {
        if (!arc) {
            result.bulges.push_back(0.0);
            continue;
        }
        const Vec2 a = worn[i] - arc->center;
        const Vec2 b = worn[i + 1] - arc->center;
        const double sweep = std::atan2(cross(a, b), dot(a, b));
        const bool reflected =
            dot(result.flat[i + 1] - result.flat[i], crossings.front().along) * dot(worn[i + 1] - worn[i], crossings.front().along) < 0.0;
        const double rise = length(result.flat[i + 1] - result.flat[i]) / 2.0 * std::tan(sweep / 4.0);
        result.bulges.push_back(reflected ? -rise : rise);
    }
    return result;
}

bool anyPressed(const Pattern& pattern) {
    return std::ranges::any_of(pattern.pleats, [](const Pleat& pleat) { return waysOf(pleat).pressed; });
}

// Trues the hem across pressed pleats (trued): an edge that crosses their lines below the hip line becomes
// pieces, joined at new corners named after the edge, the first keeping its name. An edge that is so
// already, a free curve, and an edge that crosses a pleat above its hip line are left as they are.
void trueTheHem(Pattern& pattern) {
    if (!anyPressed(pattern)) {
        return;
    }
    std::vector<Edge> edges;
    for (const Edge& edge : pattern.edges) {
        const std::optional<Trued> shape = edge.cubic || edge.seam
                                               ? std::nullopt
                                               : trued(pattern, edgePoints(pattern, edge),
                                                       edge.arc ? std::optional(length(endOf(pattern, edge) - startOf(pattern, edge)) /
                                                                                2.0 * std::tan(radians(edge.arc->sweep) / 4.0))
                                                                : std::nullopt);
        if (!shape) {
            edges.push_back(edge);
            continue;
        }
        const std::vector<Vec2>& flat = shape->flat;
        uint32_t from = edge.start;
        for (std::size_t i = 0; i + 1 < flat.size(); ++i) {
            Edge piece = edge;
            piece.arc.reset();
            for (std::size_t n = 0; n < i; ++n) {
                piece.name.via.push_back(edge.name.op);
            }
            piece.start = from;
            if (i + 2 == flat.size()) {
                piece.end = edge.end;
            } else {
                CornerRef corner{edge.name.op, edge.name.role, edge.name.via};
                for (std::size_t n = 0; n <= i; ++n) {
                    corner.via.push_back(edge.name.op);
                }
                piece.end = static_cast<uint32_t>(pattern.vertices.size());
                pattern.vertices.push_back({std::move(corner), flat[i + 1]});
            }
            if (edge.arc) {
                piece.arc = arcFromBulge(flat[i], flat[i + 1], shape->bulges[i]);
            }
            from = piece.end;
            edges.push_back(std::move(piece));
        }
    }
    pattern.edges = std::move(edges);
}

}  // namespace

void trueTheLines(Pattern& pattern) {
    const bool pressed = anyPressed(pattern);
    for (InternalLine& line : pattern.lines) {
        line.flat.clear();
        if (!pressed || line.cubic) {
            continue;  // a free curve stays as it is drawn, as a hem that is one does
        }
        const std::optional<Trued> shape = trued(pattern, linePoints(line), line.bulge != 0.0 ? std::optional(line.bulge) : std::nullopt);
        if (!shape) {
            continue;
        }
        for (std::size_t i = 0; i + 1 < shape->flat.size(); ++i) {
            const std::vector<Vec2> piece =
                linePoints(InternalLine{.name = line.name, .start = shape->flat[i], .end = shape->flat[i + 1], .bulge = shape->bulges[i]});
            line.flat.insert(line.flat.end(), piece.begin() + (i == 0 ? 0 : 1), piece.end());
        }
    }
}

namespace {

// The way a pleat's line runs from its top on the pleated edge: square to the edge, or along the radius for a
// pleat that fans out. Into the panel for pleats as they were made; a mirror's image has it the other way.
Vec2 downFrom(const Pleat& pleat,
              Vec2 top) {
    return pleat.centre ? normalized(top - *pleat.centre) : leftOf(normalized(pleat.end - pleat.start));
}

}  // namespace

Problem fitPleats(Pattern& pattern) {
    for (const Pleat& pleat : pattern.pleats) {
        if ((pleat.lines[0] && !locate(pattern, pleat.start)) || (pleat.lines[2] && !locate(pattern, pleat.end)) ||
            (pleat.lines[1] && !locate(pattern, linesOf(pleat).inner[0]))) {
            return "this moves the edge the pleats are on, which they cannot follow: make the change before the pleats, with this layer above the Pleats layer";
        }
    }
    trueTheHem(pattern);
    // The first place a ray leaving `from` meets the outline, past `from` itself.
    const auto firstMet = [&](Vec2 from, Vec2 way) { return firstHit(pattern, from, normalized(way)); };
    for (Pleat& pleat : pattern.pleats) {
        const PleatLines whole = linesOf(pleat);
        const std::array<Vec2, 3> tops{pleat.start, whole.inner[0], pleat.end};
        // Into the panel from the top of one of its lines the panel has; one on a cut through the pleat is on the outline.
        double inward = 1.0;
        for (std::size_t k = 0; k < 3; ++k) {
            if (!pleat.lines[k]) {
                continue;
            }
            if (encloses(pattern, tops[k] + downFrom(pleat, tops[k]) * 1e-3)) {
                break;
            }
            if (encloses(pattern, tops[k] - downFrom(pleat, tops[k]) * 1e-3)) {
                inward = -1.0;
                break;
            }
        }
        const auto fit = [&](Vec2 from, Vec2& hip, Vec2& far) {
            if (const std::optional<Vec2> met = length(hip - from) > tolerance ? firstMet(from, hip - from) : std::nullopt;
                met && length(*met - from) < length(hip - from) - tolerance) {
                hip = far = *met;
                return;
            }
            // A hip point on the outline, where a hem was cut at the hip line, is where the line ends; a line a cut
            // runs along lies on the outline all the way.
            const std::optional<Vec2> met = firstMet(hip, downFrom(pleat, from) * inward);
            far = met && (encloses(pattern, (hip + *met) * 0.5) || locate(pattern, (hip + *met) * 0.5)) ? *met : hip;
        };
        // A line another panel has, past a cut through the pleat, stays as it was.
        Vec2 middleHip = whole.inner[1];
        if (pleat.lines[1]) {
            fit(tops[1], middleHip, pleat.farMiddle);
        }
        if (pleat.lines[0]) {
            fit(pleat.start, pleat.hipStart, pleat.farStart);
        }
        if (pleat.lines[2]) {
            fit(pleat.end, pleat.hipEnd, pleat.farEnd);
        }
    }
    return std::nullopt;
}

namespace {

constexpr double leastArea = 0.01;  // square cm: less is a line, not cloth

// The area a loop of edges closes, its curves followed; above 0 counter-clockwise.
double areaInside(const Pattern& pattern,
                  const std::vector<Edge>& loop) {
    double twice = 0.0;
    for (const Edge& edge : loop) {
        const std::vector<Vec2> along = edgePoints(pattern, edge);
        for (std::size_t i = 1; i < along.size(); ++i) {
            twice += cross(along[i - 1], along[i]);
        }
    }
    return twice / 2.0;
}

}  // namespace

Problem cut(Pattern& pattern,
            const InternalLine& line,
            bool keepLeft,
            const EdgeRef& cutEdge,
            const CornerRef& startCorner,
            const CornerRef& endCorner) {
    const std::optional<Place> fromPlace = locate(pattern, line.start);
    if (!fromPlace) {
        return "the line no longer starts on the outline";
    }
    const uint32_t start = splitAt(pattern, *fromPlace, startCorner);

    const std::optional<Place> toPlace = locate(pattern, line.end);
    if (!toPlace) {
        return "the line no longer ends on the outline";
    }
    const uint32_t end = splitAt(pattern, *toPlace, endCorner);

    if (start == end) {
        return "the line is too short to cut along";
    }

    // Walking the outline forward keeps its inside on the left, so the part
    // on the left of start -> end is the walk from end round to start.
    std::vector<Edge> kept = keepLeft ? chain(pattern, end, start) : chain(pattern, start, end);
    if (kept.empty()) {
        return "the outline is not a closed loop";
    }

    // A line that enters and leaves through one edge can leave both ends of
    // that edge on the kept side. The piece met second gets its own name.
    for (std::size_t i = 0; i < kept.size(); ++i) {
        for (std::size_t j = i + 1; j < kept.size(); ++j) {
            if (kept[i].name == kept[j].name) {
                kept[j].name.via.push_back(cutEdge.op);
            }
        }
    }

    Edge added;
    added.name = cutEdge;
    added.start = keepLeft ? start : end;
    added.end = keepLeft ? end : start;
    // A curved line leaves a curved edge: walked the other way round, the same curve bulges the other way.
    if (line.cubic) {
        added.cubic = keepLeft ? *line.cubic : CubicCurve{line.cubic->control2, line.cubic->control1};
    } else {
        added.arc =
            arcFromBulge(pattern.vertices[added.start].position, pattern.vertices[added.end].position, keepLeft ? line.bulge : -line.bulge);
    }
    // A hole in the panel (a dart inside it) is what the outline walks round between going in by a slit and
    // coming out by the next. A cut through one would leave neither piece its dart whole.
    const std::vector<Vec2> along = edgePoints(pattern, added);
    bool roundAHole = false;
    for (const Edge& edge : pattern.edges) {
        if (edge.seam) {
            roundAHole = !roundAHole;
        }
        if (edge.seam || !roundAHole) {
            continue;
        }
        const std::vector<Vec2> side = edgePoints(pattern, edge);
        for (std::size_t i = 1; i < along.size(); ++i) {
            for (std::size_t j = 1; j < side.size(); ++j) {
                if (crossing(along[i - 1], along[i], side[j - 1], side[j])) {
                    return "the cut would go through a dart inside the panel; move the line clear of the dart, or the dart clear of the line";
                }
            }
        }
    }
    if (keepLeft) {
        kept.insert(kept.begin(), added);
    } else {
        kept.push_back(added);
    }

    // A line that already is the outline (the same cut again, keeping the other side) leaves an outline that
    // goes along it and back: no cloth.
    if (kept.size() < 2 || std::abs(areaInside(pattern, kept)) < leastArea) {
        return "nothing of the panel is on the side this cut keeps; keep the other side, or move the line into the cloth";
    }

    pattern.edges = std::move(kept);
    compact(pattern);
    keepLinesInside(pattern);
    // Each pleat keeps the lines on the kept side, none if its cloth is all on the part cut away: it still
    // folds the panel as it did, so that the pieces of a panel cut apart fold as one. A line is looked at
    // halfway to its hip point, or a little way in where it has none.
    const std::vector<Vec2> loop = outlinePoints(pattern);
    for (Pleat& pleat : pattern.pleats) {
        const auto onKeptSide = [&](Vec2 top, Vec2 hip) {
            return insideOrOn(pattern, loop, length(hip - top) > tolerance ? (top + hip) * 0.5 : top + downFrom(pleat, top) * 1e-3);
        };
        const PleatLines whole = linesOf(pleat);
        pleat.lines = {pleat.lines[0] && onKeptSide(pleat.start, pleat.hipStart),
                       pleat.lines[1] && onKeptSide(whole.inner[0], whole.inner[1]), pleat.lines[2] && onKeptSide(pleat.end, pleat.hipEnd)};
    }
    return std::nullopt;
}

namespace {

// The whole straight side an edge is part of: the pieces before and after it that run on along its
// line. The index of its first edge and how many edges it has.
struct Side {
    std::size_t first = 0;
    std::size_t pieces = 1;
};
Side sideOf(const Pattern& pattern,
            std::size_t index) {
    const std::size_t count = pattern.edges.size();
    const Edge& named = pattern.edges[index];
    const Vec2 unitAlong = normalized(endOf(pattern, named) - startOf(pattern, named));
    const auto goesOn = [&](std::size_t at) { return runsAlong(pattern, pattern.edges[at % count], startOf(pattern, named), unitAlong); };
    Side side{index, 1};
    for (; side.pieces < count && goesOn(side.first + count - 1); ++side.pieces) {
        side.first = (side.first + count - 1) % count;
    }
    while (side.pieces < count && goesOn(side.first + side.pieces)) {
        ++side.pieces;
    }
    return side;
}

}  // namespace

std::vector<std::size_t> cornersOfSide(const Pattern& pattern,
                                       const EdgeRef& edge) {
    const auto found = std::ranges::find(pattern.edges, edge, &Edge::name);
    if (found == pattern.edges.end() || found->arc || found->cubic ||
        length(endOf(pattern, *found) - startOf(pattern, *found)) < tolerance) {
        return {};
    }
    const Side side = sideOf(pattern, static_cast<std::size_t>(found - pattern.edges.begin()));
    std::vector<std::size_t> corners{pattern.edges[side.first].start};
    for (std::size_t step = 0; step < side.pieces; ++step) {
        corners.push_back(pattern.edges[(side.first + step) % pattern.edges.size()].end);
    }
    return corners;
}

Problem mirror(Pattern& pattern,
               const EdgeRef& axis,
               OpId mirrorOp) {
    const std::size_t count = pattern.edges.size();
    const auto found = std::ranges::find(pattern.edges, axis, &Edge::name);
    if (found == pattern.edges.end()) {
        return "the edge to mirror across does not exist";
    }
    const auto axisIndex = static_cast<std::size_t>(found - pattern.edges.begin());

    const Edge named = pattern.edges[axisIndex];
    if (named.arc || named.cubic) {
        return "the edge to mirror across must be straight";
    }
    const Vec2 along = endOf(pattern, named) - startOf(pattern, named);
    if (length(along) < tolerance) {
        return "the edge to mirror across has no length";
    }
    const Vec2 unitAlong = normalized(along);

    // The outline is folded along the whole straight side the edge is part of:
    // the pieces before and after it that run on along its line go too, such as
    // the image an earlier mirror made of it. One left would lie inside the
    // joined outline, walked once each way.
    const auto [first, pieces] = sideOf(pattern, axisIndex);
    const uint32_t from = pattern.edges[first].start;
    const uint32_t to = pattern.edges[(first + pieces - 1) % count].end;
    const Vec2 a = pattern.vertices[from].position;
    const Vec2 b = pattern.vertices[to].position;

    // Everything except that side, walked from its end to its start.
    std::vector<Edge> half;
    for (std::size_t step = pieces; step < count; ++step) {
        half.push_back(pattern.edges[(first + step) % count]);
    }
    if (half.empty()) {
        return "there is nothing to mirror";
    }

    const uint32_t none = std::numeric_limits<uint32_t>::max();
    std::vector<uint32_t> image(pattern.vertices.size(), none);
    image[from] = from;  // points on the axis are their own image
    image[to] = to;
    const auto imageOf = [&](uint32_t vertex) {
        if (image[vertex] == none) {
            Vertex copy = pattern.vertices[vertex];
            copy.name.via.push_back(mirrorOp);
            copy.position = reflect(copy.position, a, unitAlong);
            image[vertex] = static_cast<uint32_t>(pattern.vertices.size());
            pattern.vertices.push_back(std::move(copy));
        }
        return image[vertex];
    };

    // The mirrored half is walked backwards so the joined outline stays
    // counter-clockwise. Reflecting and reversing an arc leaves its sweep as
    // is; a free curve's two control points swap places.
    std::vector<Edge> whole = half;
    for (const Edge& original : half | std::views::reverse) {
        Edge copy = original;
        copy.name.via.push_back(mirrorOp);
        copy.start = imageOf(original.end);
        copy.end = imageOf(original.start);
        if (copy.arc) {
            copy.arc->center = reflect(copy.arc->center, a, unitAlong);
        }
        if (copy.cubic) {
            const CubicCurve handles = *copy.cubic;
            copy.cubic = CubicCurve{reflect(handles.control2, a, unitAlong), reflect(handles.control1, a, unitAlong)};
        }
        whole.push_back(std::move(copy));
    }
    pattern.edges = std::move(whole);
    if (pieces > 1) {
        compact(pattern);  // the corners between the pieces of the side are gone
    }
    // The drawn half's pleats are pleated on its image too, laid the mirrored way.
    const std::size_t drawn = pattern.pleats.size();
    for (std::size_t i = 0; i < drawn; ++i) {
        Pleat reflected = pattern.pleats[i];
        for (Vec2* p : {&reflected.start, &reflected.end, &reflected.hipStart, &reflected.hipEnd, &reflected.farStart, &reflected.farEnd,
                        &reflected.farMiddle}) {
            *p = reflect(*p, a, unitAlong);
        }
        if (reflected.centre) {
            reflected.centre = reflect(*reflected.centre, a, unitAlong);
        }
        pattern.pleats.push_back(reflected);
    }
    for (SymmetryAxis& earlier : pattern.axes) {
        reachIntoImage(earlier, a, unitAlong);
    }
    pattern.axes.push_back({mirrorOp, a, b});
    return std::nullopt;
}

Problem pleat(Pattern& pattern,
              std::size_t index,
              int count,
              double depth,
              double hipDown,
              double hipWidth,
              Pleats::Kind kind,
              OpId layer) {
    const Edge pleated = pattern.edges[index];
    if (pleated.seam) {
        return "this edge is the closing slit of a whole ring, which is not an edge of the cloth: pleat another edge";
    }
    if (pleated.cubic) {
        return "pleats go on a straight edge or on an arc: take the free curve off this edge, or pleat another";
    }
    // Pleats on an arc fan out along its radii. The outline is counter-clockwise, so an arc that runs clockwise
    // has the panel on its far side from the centre, as the inner edge of a ring has.
    const std::optional<Arc> fan = pleated.arc;
    if (fan && fan->sweep > 0.0) {
        return "pleats on a curved edge fan out from it, so the edge must curve into its panel, as the inner edge of a ring does: pleat that edge, or a straight one";
    }
    const Vec2 start = startOf(pattern, pleated);
    const Vec2 end = endOf(pattern, pleated);
    const double width = fan ? fan->radius * radians(-fan->sweep) : length(end - start);
    if (width < tolerance) {
        return "the edge has no length to pleat";
    }
    if (fan && hipDown > tolerance) {
        return "pleats on a curved edge fan out by themselves and have no hip line: set Hip line down to 0";
    }
    const Vec2 along = fan ? Vec2{} : normalized(end - start);
    const Vec2 inward = leftOf(along);  // a counter-clockwise outline has its inside on the left
    // A place on the arc, as far along it from its start, and as far from the centre as `radius`.
    double fanFrom = fan ? angleOf(start - fan->center) : 0.0;  // where the arc starts, as an angle about its centre
    const auto onTheFan = [&](double at, double radius) { return fan->center + unitAt(fanFrom - at / fan->radius) * radius; };

    const bool inverted = kind == Pleats::Kind::InvertedBox;
    const bool box = kind == Pleats::Kind::Box || inverted;
    // Where each knife pleat's cloth goes in, along the edge as it is; a box pleat is two.
    struct Insert {
        double at = 0.0;
        bool foldAtStart = true;
    };
    // Spread evenly along a width that shows when they are folded, each `deep`.
    const auto spread = [&](double shows, double deep) {
        std::vector<Insert> inserts;
        const double room = shows / count;
        for (int i = 0; i < count; ++i) {
            const double place = room * (i + 0.5);
            if (box) {
                // A box's two folds are laid away from it, over the cloth beside it; an inverted box's towards
                // it, so the cloth beside it lies over them.
                inserts.push_back({place - deep, inverted});
                inserts.push_back({place + deep, !inverted});
            } else {
                inserts.push_back({place, kind == Pleats::Kind::TowardsEnd});
            }
        }
        return inserts;
    };
    const std::vector<Insert> inserts = spread(width, depth);
    // At the hip line the panel is as wide as the cloth less what its pleats hide there.
    const auto folds = static_cast<double>(inserts.size());
    const double cloth = width + 2.0 * depth * folds;
    const bool hip = hipDown > tolerance;
    const double hipDepth = hip ? (cloth - hipWidth) / (2.0 * folds) : depth;
    // The cloth needs room for particles between a pleat's lines: folds closer than that would make it
    // fine enough to take minutes to drape.
    constexpr double leastDepth = 0.5;
    constexpr double leastShowing = 1.0_cm;
    // A problem the depth can mend says which depths pass every check here, with the other numbers as
    // they are, rounded inwards to a millimetre: finding them by trying is slow, and for box pleats with
    // a hip line they can be a millimetre or two apart.
    const auto depthsThatFit = [&]() -> std::string {
        double least = leastDepth;
        double most = std::numeric_limits<double>::infinity();
        if (box) {
            most = (width / count - leastShowing) / 2.0;  // a box's two folds and the cloth between boxes
        }
        if (inverted) {
            most = std::min(most, width / count / 4.0);  // the cloth in front covers the folds of both its sides
        }
        if (hip) {
            const double lost = (hipWidth - width) / (2.0 * folds);  // how much shallower each is at the hip line
            least = std::max(least, lost + (box ? leastShowing / 2.0 : 0.01));
            if (box) {
                most = std::min(most, lost + (hipWidth / count - leastShowing) / 2.0);
            }
            if (inverted) {
                most = std::min(most, lost + hipWidth / count / 4.0);
            }
        }
        least = std::ceil(least * 10.0 - 1e-9) / 10.0;
        most = std::floor(most * 10.0 + 1e-9) / 10.0;
        if (least > most) {
            return "no depth fits so many pleats here: make them fewer";
        }
        if (std::isinf(most)) {
            return std::format("make them at least {:g} cm deep", least);
        }
        if (least == most) {
            return std::format("make them {:g} cm deep", least);
        }
        return std::format("make them {:g} to {:g} cm deep", least, most);
    };
    if (box && 2.0 * depth >= width / count) {
        return "the boxes are wider than the room each pleat has: " + depthsThatFit();
    }
    // The cloth in front of two inverted boxes has the folds of both under it, each as deep as its pleat.
    if (inverted && 4.0 * depth > width / count + tolerance) {
        return "the folds of two neighbours would lie on each other under the cloth between them: " + depthsThatFit();
    }
    if (hip && hipWidth <= tolerance) {
        return "give the width at the hip line, as wide as the panel is to be there with its pleats folded";
    }
    if (hip && hipDepth <= tolerance) {
        return std::format("the width at the hip line is more than the cloth: make it less than {:g} cm, or {}", cloth, depthsThatFit());
    }
    if (hip && box && 2.0 * hipDepth >= hipWidth / count) {
        return "at the hip line the boxes are wider than the room each pleat has: make the width at the hip larger, or " + depthsThatFit();
    }
    if (hip && inverted && 4.0 * hipDepth > hipWidth / count + tolerance) {
        return "at the hip line the folds of two neighbours would lie on each other: make the width at the hip larger, or " +
               depthsThatFit();
    }
    const std::vector<Insert> atTheHip = hip ? spread(hipWidth, hipDepth) : inserts;
    if (depth < leastDepth - tolerance) {
        return std::format("a pleat is at least {:g} cm deep: {}", leastDepth, depthsThatFit());
    }
    const auto narrowest = [](const std::vector<Insert>& row) {
        double least = 1e300;
        for (std::size_t k = 1; k < row.size(); ++k) {
            least = std::min(least, row[k].at - row[k - 1].at);
        }
        return least;
    };
    if (const double shows = narrowest(inserts); shows < leastShowing - tolerance) {
        return std::format("only {:.2g} cm of cloth shows between two folds, and at least {:g} cm must: {}", shows, leastShowing,
                           box ? depthsThatFit() : "make the pleats fewer");
    }
    if (const double shows = narrowest(atTheHip); hip && shows < leastShowing - tolerance) {
        return std::format(
            "at the hip line only {:.2g} cm of cloth shows between two folds, and at least {:g} cm must: make the width at the hip larger, or {}",
            shows, leastShowing, box ? depthsThatFit() : "the pleats fewer");
    }

    // Each pleat's line runs across the panel to a straight side parallel to the edge, and no other edge
    // crosses it: then what lies past it can move along the edge and the outline stays as it was, only wider.
    if (const double round = fan ? -fan->sweep + degrees(2.0 * depth * folds / fan->radius) : 0.0; round > 359.0) {
        return std::format(
            "the cloth of the pleats does not fit round the ring: it would go {:.0f} degrees round, and a ring has 360. Make the pleats fewer or shallower, or the ring's sweep smaller",
            round);
    }
    std::vector<double> across(inserts.size());
    for (std::size_t k = 0; k < inserts.size(); ++k) {
        const Vec2 place = fan ? onTheFan(inserts[k].at, fan->radius) : start + along * inserts[k].at;
        std::optional<double> reach;
        std::optional<std::size_t> far;
        for (std::size_t e = 0; e < pattern.edges.size(); ++e) {
            if (e == index) {
                continue;
            }
            const Edge& edge = pattern.edges[e];
            const std::vector<Vec2> shape = edgePoints(pattern, edge);
            if (fan) {
                // The line runs out along the radius, to an arc about the same centre.
                const Vec2 out = normalized(place - fan->center);
                bool crosses = false;
                std::optional<Vec2> last;  // the last of its points that is off the line: one may lie on it
                for (const Vec2 point : shape) {
                    const double side = cross(out, point - place);
                    if (std::abs(side) < tolerance) {
                        continue;
                    }
                    if (last) {
                        const double before = cross(out, *last - place);
                        crosses = crosses || ((before > 0.0) != (side > 0.0) &&
                                              dot(*last + (point - *last) * (before / (before - side)) - place, out) > tolerance);
                    }
                    last = point;
                }
                if (!crosses) {
                    continue;
                }
                if (!edge.arc || length(edge.arc->center - fan->center) > tolerance || far) {
                    return "a pleat's line on a curved edge must run across the panel to an arc about the same centre, crossing no other edge: pleat the inner edge of a ring";
                }
                far = e;
                reach = edge.arc->radius - fan->radius;
                continue;
            }
            const auto [low, high] = std::ranges::minmax(shape | std::views::transform([&](Vec2 p) { return dot(p - place, along); }));
            if (low > -tolerance || high < tolerance) {
                continue;  // on one side of the line, or ends on it
            }
            const Vec2 from = startOf(pattern, edge);
            const Vec2 to = endOf(pattern, edge);
            const bool parallel = !edge.arc && !edge.cubic && std::abs(cross(normalized(to - from), along)) < 1e-9;
            const double distance = dot(from - place, inward);
            if (!parallel || distance < tolerance || far) {
                return "a pleat's line must run across the panel to a straight side parallel to the pleated edge, crossing no other edge: pleat a rectangle's top, or a side across from a straight one";
            }
            far = e;
            reach = distance;
        }
        if (!reach) {
            return "a pleat's line does not reach across the panel";
        }
        across[k] = *reach;
        if (hip && hipDown >= *reach - tolerance) {
            return "the hip line is further across than the panel reaches: put it nearer the pleated edge";
        }
    }

    // The cloth goes in from the last pleat to the first, so that each place is still where the edge had it.
    for (std::size_t k = inserts.size(); k-- > 0;) {
        const Vec2 place = start + along * inserts[k].at;
        const Vec2 shift = along * (2.0 * depth);
        // On an arc what lies past the place turns about the centre, clockwise as the arc runs: past it as far
        // round as the arc's end, and half of what the ring leaves open beyond that.
        const double turn = fan ? -2.0 * depth / fan->radius : 0.0;
        const double placed = fan ? fanFrom - inserts[k].at / fan->radius : 0.0;
        const std::optional<Arc>& arc = pattern.edges[index].arc;
        const double swept = arc ? radians(-arc->sweep) : 0.0;  // with the cloth put in so far
        const double beyond = swept - (fan ? inserts[k].at / fan->radius : 0.0) + (2.0 * pi - swept) / 2.0;
        const auto past = [&](Vec2 p) {
            if (!fan) {
                return dot(p - place, along) > tolerance;
            }
            const double round = std::fmod(std::fmod(placed - angleOf(p - fan->center), 2.0 * pi) + 2.0 * pi, 2.0 * pi);
            return round * length(p - fan->center) > tolerance && round < beyond;
        };
        const auto carried = [&](Vec2 p) { return fan ? fan->center + turned(p - fan->center, degrees(turn)) : p + shift; };
        std::vector<bool> moved(pattern.vertices.size(), false);
        for (std::size_t v = 0; v < pattern.vertices.size(); ++v) {
            if (past(pattern.vertices[v].position)) {
                pattern.vertices[v].position = carried(pattern.vertices[v].position);
                moved[v] = true;
            }
        }
        for (Edge& e : pattern.edges) {
            if (e.arc && moved[e.start] && moved[e.end]) {
                e.arc->center = carried(e.arc->center);
                // The pleated arc and the one across from it go further round by the cloth put in.
            } else if (e.arc && fan && moved[e.start] != moved[e.end]) {
                e.arc->sweep += degrees(turn) * (moved[e.end] ? 1.0 : -1.0);
            }
            if (e.cubic && moved[e.start]) {
                e.cubic->control1 = carried(e.cubic->control1);
            }
            if (e.cubic && moved[e.end]) {
                e.cubic->control2 = carried(e.cubic->control2);
            }
        }
        const auto carry = [&](Vec2& p) {
            if (past(p)) {
                p = carried(p);
            }
        };
        for (InnerPoint& point : pattern.points) {
            carry(point.position);
        }
        for (InternalLine& line : pattern.lines) {
            if (line.cubic) {
                if (past(line.start)) {
                    line.cubic->control1 = carried(line.cubic->control1);
                }
                if (past(line.end)) {
                    line.cubic->control2 = carried(line.cubic->control2);
                }
            }
            carry(line.start);
            carry(line.end);
        }
        for (SymmetryAxis& axis : pattern.axes) {
            carry(axis.start);
            carry(axis.end);
        }
        for (Pleat& earlier : pattern.pleats) {
            carry(earlier.start);
            carry(earlier.end);
            carry(earlier.hipStart);
            carry(earlier.hipEnd);
            carry(earlier.farStart);
            carry(earlier.farEnd);
            carry(earlier.farMiddle);
        }
    }

    // A ring stays hanging as it did: it goes further round by half the cloth either way.
    if (fan) {
        const double back = depth * folds / fan->radius;
        forEachPoint(pattern, [&](Vec2& p) { p = fan->center + turned(p - fan->center, degrees(back)); });
        fanFrom += back;
    }
    for (std::size_t k = 0; k < inserts.size(); ++k) {
        const auto before = static_cast<double>(k);  // pleats before this one, each hiding its cloth
        const auto number = static_cast<uint16_t>(k + 1);
        const OpRef<Pleats> names(layer);
        if (fan) {
            const double first = inserts[k].at + 2.0 * depth * before;
            const double last = first + 2.0 * depth;
            const double hem = fan->radius + across[k];
            Pleat pleat{onTheFan(first, fan->radius),        onTheFan(last, fan->radius), onTheFan(first, fan->radius),
                        onTheFan(last, fan->radius),         onTheFan(first, hem),        onTheFan(last, hem),
                        onTheFan((first + last) / 2.0, hem), inserts[k].foldAtStart,      layer};
            pleat.centre = fan->center;
            pleat.folds = {names.fold(number), names.innerFold(number)};
            pattern.pleats.push_back(pleat);
            continue;
        }
        const Vec2 from = start + along * (inserts[k].at + 2.0 * depth * before);
        const Vec2 to = from + along * (2.0 * depth);
        const Vec2 hipFrom = start + along * (atTheHip[k].at + 2.0 * hipDepth * before) + inward * (hip ? hipDown : 0.0);
        const Vec2 hipTo = hipFrom + along * (2.0 * hipDepth);
        const double below = across[k] - (hip ? hipDown : 0.0);  // from the hip line to the side across
        pattern.pleats.push_back({from, to, hipFrom, hipTo, hipFrom + inward * below, hipTo + inward * below,
                                  (hipFrom + hipTo) * 0.5 + inward * below, inserts[k].foldAtStart, layer});
        pattern.pleats.back().folds = {names.fold(number), names.innerFold(number)};
    }
    return std::nullopt;
}

void flip(Pattern& pattern) {
    forEachPoint(pattern, [](Vec2& p) { p.x = -p.x; });
    for (InnerPoint& point : pattern.points) {
        point.offset.x = -point.offset.x;
    }
    for (InternalLine& line : pattern.lines) {
        line.bulge = -line.bulge;
    }
    // The outline stays counter-clockwise: it is walked the other way round.
    std::ranges::reverse(pattern.edges);
    for (Edge& e : pattern.edges) {
        std::swap(e.start, e.end);
        if (e.cubic) {
            std::swap(e.cubic->control1, e.cubic->control2);
        }
    }
    pattern.flipped = !pattern.flipped;
}

}  // namespace twintailor::outline
