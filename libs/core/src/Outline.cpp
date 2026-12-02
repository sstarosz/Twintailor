#include "internal/Outline.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <ranges>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Math.h"

namespace twintailor::outline {

namespace {

// The place on the outline nearest to `point`, if the point is on the outline.
std::optional<Place> locate(const Pattern& p, Vec2 point) {
    const std::optional<Place> found = nearest(p, point);
    if (!found || length(point - pointAt(p, p.edges[found->edge], found->along)) >= 1e-5) return std::nullopt;
    return found;
}

// Makes sure there is a vertex at `where` and returns its index. Splitting
// an edge gives both halves the original name; a cut keeps only one of them.
uint32_t splitAt(Pattern& p, Place where, const CornerRef& name) {
    const Edge whole = p.edges[where.edge];
    const Vec2 point = pointAt(p, whole, where.along);
    if (length(point - startOf(p, whole)) < tolerance) return whole.start;
    if (length(point - endOf(p, whole)) < tolerance) return whole.end;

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
std::vector<Edge> chain(const Pattern& p, uint32_t begin, uint32_t finish) {
    std::vector<Edge> edges;
    const std::size_t count = p.edges.size();
    const auto i = static_cast<std::size_t>(std::ranges::find(p.edges, begin, &Edge::start) - p.edges.begin());
    for (std::size_t step = 0; step < count && i < count; ++step) {
        const Edge& e = p.edges[(i + step) % count];
        edges.push_back(e);
        if (e.end == finish) return edges;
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

Vec2 reflect(Vec2 point, Vec2 a, Vec2 unitAlong) {
    const Vec2 v = point - a;
    return a + unitAlong * (2.0 * dot(v, unitAlong)) - v;
}

// Whether a straight edge runs on along the line through `a`, the way `unitAlong` points.
bool runsAlong(const Pattern& p, const Edge& e, Vec2 a, Vec2 unitAlong) {
    if (e.arc || e.cubic) return false;
    const Vec2 from = startOf(p, e), to = endOf(p, e);
    return std::abs(cross(from - a, unitAlong)) < tolerance && std::abs(cross(to - a, unitAlong)) < tolerance && dot(to - from, unitAlong) > 0.0;
}

// An axis that a new mirror reflects onto its own line, as one crossing the new
// axis at a right angle is, goes on into the image.
void reachIntoImage(SymmetryAxis& axis, Vec2 a, Vec2 unitAlong) {
    const Vec2 start = axis.start;
    const Vec2 own = normalized(axis.end - start);
    const std::array<Vec2, 4> ends{start, axis.end, reflect(start, a, unitAlong), reflect(axis.end, a, unitAlong)};
    if (std::ranges::any_of(ends, [&](Vec2 end) { return std::abs(cross(end - start, own)) >= tolerance; })) return;
    const auto [first, last] = std::ranges::minmax(ends, {}, [&](Vec2 end) { return dot(end - start, own); });
    axis.start = first;
    axis.end = last;
}

} // namespace

Problem moveCorners(Pattern& pattern, const std::vector<CornerMove>& moves) {
    const auto moved = [&](uint32_t vertex) {
        return std::ranges::contains(moves, vertex, &CornerMove::vertex);
    };
    for (const Edge& e : pattern.edges)
        if (wholeTurn(e) && (moved(e.start) || moved(e.end)))
            return "the corner belongs to a whole turn of a circle, which has no ends to move; change its radius instead";
    for (const CornerMove& m : moves) pattern.vertices[m.vertex].position = pattern.vertices[m.vertex].position + m.by;
    // A free curve's handle at a corner travels with it.
    for (Edge& e : pattern.edges) {
        if (!e.cubic) continue;
        CubicCurve& handles = *e.cubic;
        for (const CornerMove& m : moves) {
            if (e.start == m.vertex) handles.control1 = handles.control1 + m.by;
            if (e.end == m.vertex) handles.control2 = handles.control2 + m.by;
        }
    }
    // An arc keeps turning through the same angle, between the new ends. Every
    // corner is in place first, so no arc is worked out from a half-moved edge.
    for (Edge& e : pattern.edges) {
        if (!e.arc || (!moved(e.start) && !moved(e.end))) continue;
        const std::optional<Arc> arc = arcFromSweep(pattern.vertices[e.start].position, pattern.vertices[e.end].position, e.arc->sweep);
        if (!arc) return "the corner cannot move there: the curved edge would have no length";
        e.arc = arc;
    }
    return std::nullopt;
}

Problem setLength(Pattern& pattern, std::size_t index, double wanted, SetLength::Keeping keeping) {
    const Edge& edge = pattern.edges[index];
    if (edge.seam) return "this edge is the closing slit of a whole ring, which is not an edge of the cloth and has no length";
    if (edge.cubic) return "a free curve cannot be given a length: shape it with its handles, or set the length of an edge next to it";
    const std::optional<double> chord = chordFor(edge, wanted);
    if (!chord) return "a whole turn of a circle has no ends to move; change its radius instead";
    const Vec2 start = startOf(pattern, edge), end = endOf(pattern, edge);
    const double now = length(end - start);
    if (now < tolerance) return "the edge has no length to stretch: its two corners are in the same place";
    // The corners slide along the line between them. Start and end follow the outline.
    const Vec2 along = normalized(end - start);
    const double growth = *chord - now;
    const double startShare = keeping == SetLength::Keeping::Start ? 0.0 : keeping == SetLength::Keeping::End ? 1.0 : 0.5;
    const double endShare = 1.0 - startShare;
    return moveCorners(pattern, {
        {edge.start, along * (-growth * startShare)},
        {edge.end, along * (growth * endShare)},
    });
}

Problem setLineLength(Pattern& pattern, const LineRef& line, double wanted, SetLength::Keeping keeping) {
    if (!pattern.contains(line)) return "the line to give a length is not there: an earlier layer may have removed it, or it was made after this layer";
    const InternalLine& drawn = pattern.line(line);
    // Each end is a point on a corner of the outline, with no offset from it.
    std::array<std::optional<std::size_t>, 2> corners;
    const std::array<const std::optional<CornerRef>*, 2> ends{&drawn.startCorner, &drawn.endCorner};
    for (std::size_t i = 0; i < 2; ++i) {
        const InnerPoint* point = ends[i]->has_value() ? findBy(pattern.points, **ends[i], &InnerPoint::name) : nullptr;
        if (!point || !point->anchor || length(point->offset) > tolerance) continue;
        const auto found = std::ranges::find(pattern.vertices, *point->anchor, &Vertex::name);
        if (found != pattern.vertices.end()) corners[i] = static_cast<std::size_t>(found - pattern.vertices.begin());
    }
    if (!corners[0] || !corners[1])
        return "this line has an end that is not a corner of the outline, so there is nothing to move. Draw it from a point on one edge to a point on another (Point tool, then Line tool).";
    if (corners[0] == corners[1]) return "the two ends of the line are the same corner";
    const Vec2 start = pattern.vertices[*corners[0]].position, end = pattern.vertices[*corners[1]].position;
    const double now = length(end - start);
    if (now < tolerance) return "the line has no length to stretch: its two ends are in the same place";
    const Vec2 along = normalized(end - start);
    const double growth = wanted - now;
    const double startShare = keeping == SetLength::Keeping::Start ? 0.0 : keeping == SetLength::Keeping::End ? 1.0 : 0.5;
    return moveCorners(pattern, {
        {*corners[0], along * (-growth * startShare)},
        {*corners[1], along * (growth * (1.0 - startShare))},
    });
}

Problem scale(Pattern& pattern, double x, double y) {
    const bool evenly = std::abs(x - y) < 1e-12;
    if (!evenly && std::ranges::any_of(pattern.edges, [](const Edge& e) { return wholeTurn(e); }))
        return "a whole circle can only be scaled evenly: give x and y the same scale, or change its radius instead";
    const std::optional<Bounds> box = bounds(pattern);
    if (!box) return std::nullopt;
    const Vec2 middle = box->middle();
    std::vector<double> sweeps;  // each curved line turns through the same angle between its moved ends
    for (const InternalLine& line : pattern.lines) {
        const std::optional<Arc> arc = arcFromBulge(line.start, line.end, line.bulge);
        sweeps.push_back(arc ? arc->sweep : 0.0);
    }
    forEachPoint(pattern, [&](Vec2& p) { p = {middle.x + (p.x - middle.x) * x, middle.y + (p.y - middle.y) * y}; });
    for (std::size_t i = 0; i < sweeps.size(); ++i)
        if (sweeps[i] != 0.0) pattern.lines[i].bulge = length(pattern.lines[i].end - pattern.lines[i].start) / 2.0 * std::tan(radians(sweeps[i]) / 4.0);
    for (InnerPoint& point : pattern.points) point.offset = {point.offset.x * x, point.offset.y * y};  // the end of a line stays as far from its corner, scaled too
    for (Edge& e : pattern.edges) {
        if (!e.arc) continue;
        if (evenly) {
            e.arc->radius *= x;
            continue;
        }
        // Stretched one way more than the other, an arc stays a circular arc
        // through the same angle, between its moved ends.
        const std::optional<Arc> arc = arcFromSweep(startOf(pattern, e), endOf(pattern, e), e.arc->sweep);
        if (!arc) return "a curved edge would have no length at this scale";
        e.arc = arc;
    }
    return std::nullopt;
}

Problem addPoint(Pattern& pattern, const EdgeRef& edge, double along, const CornerRef& corner, const EdgeRef& after) {
    const auto found = std::ranges::find(pattern.edges, edge, &Edge::name);
    if (found == pattern.edges.end()) return "the edge to add a point to does not exist; an earlier operation may have removed it";
    const auto index = static_cast<std::size_t>(found - pattern.edges.begin());
    const std::size_t corners = pattern.vertices.size();
    splitAt(pattern, Place{index, along}, corner);
    if (pattern.vertices.size() == corners) return "the point would be on a corner that is already there; put it further along the edge";
    pattern.edges[index + 1].name = after;
    return std::nullopt;
}

void followCorners(Pattern& pattern) {
    // In the order they were made: a point may hang on an earlier one.
    for (InnerPoint& point : pattern.points)
        if (point.anchor && pattern.contains(*point.anchor)) point.position = pattern.position(*point.anchor) + point.offset;
    const auto where = [&](const CornerRef& corner, Vec2 now) { return pattern.contains(corner) ? pattern.position(corner) : now; };
    for (InternalLine& line : pattern.lines) {
        if (line.startCorner) line.start = where(*line.startCorner, line.start);
        if (line.endCorner) line.end = where(*line.endCorner, line.end);
    }
}

namespace {

// Where the segments a-b and c-d cross, as how far along a-b: nothing when they are parallel or do not meet.
std::optional<double> crossing(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
    const Vec2 r = b - a, s = d - c;
    const double denominator = r.x * s.y - r.y * s.x;
    if (std::abs(denominator) < 1e-12) return std::nullopt;
    const Vec2 between = c - a;
    const double t = (between.x * s.y - between.y * s.x) / denominator;
    const double u = (between.x * r.y - between.y * r.x) / denominator;
    if (t < 0.0 || t > 1.0 || u < 0.0 || u > 1.0) return std::nullopt;
    return t;
}

} // namespace

namespace {

// Whether a point is inside the outline `loop` of the pattern, or on it.
bool insideOrOn(const Pattern& pattern, const std::vector<Vec2>& loop, Vec2 p) {
    for (std::size_t i = 0; i < loop.size(); ++i)
        if (distanceToSegment(p, loop[i], loop[(i + 1) % loop.size()]) < 1e-5) return true;
    return encloses(pattern, p);
}

} // namespace

bool lineStaysInside(const Pattern& pattern, const InternalLine& line) {
    const std::vector<Vec2> loop = outlinePoints(pattern);
    if (loop.size() < 3) return false;
    return std::ranges::all_of(linePoints(line), [&](Vec2 p) { return insideOrOn(pattern, loop, p); });
}

void keepLinesInside(Pattern& pattern) {
    const std::vector<Vec2> loop = outlinePoints(pattern);
    if (loop.size() < 3) return;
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
        std::vector<double> marks{0.0, 1.0};
        for (std::size_t k = 0; k + 1 < shape.size(); ++k)
            for (std::size_t i = 0; i < loop.size(); ++i)
                if (const std::optional<double> t = crossing(shape[k], shape[k + 1], loop[i], loop[(i + 1) % loop.size()]))
                    marks.push_back((static_cast<double>(k) + *t) / pieces);
        std::ranges::sort(marks);
        // The longest stretch of the line that is inside the outline.
        double from = 0.0, to = 0.0;
        for (std::size_t i = 0; i + 1 < marks.size(); ++i) {
            const double middle = (marks[i] + marks[i + 1]) / 2.0;
            if (marks[i + 1] - marks[i] > 1e-9 && within(pointOnLine(line, middle)) && marks[i + 1] - marks[i] > to - from) from = marks[i], to = marks[i + 1];
        }
        if (to - from < 1e-9) {
            if (line.startCorner) gone.push_back(*line.startCorner);
            if (line.endCorner) gone.push_back(*line.endCorner);
            continue;
        }
        const Vec2 start = pointOnLine(line, from), end = pointOnLine(line, to);
        // What is left of a curved line is part of the same circle.
        if (const std::optional<Arc> arc = arcFromBulge(line.start, line.end, line.bulge); arc && (from > 1e-9 || to < 1.0 - 1e-9))
            line.bulge = length(end - start) / 2.0 * std::tan(radians(arc->sweep * (to - from)) / 4.0);
        // A trimmed end is where the cut left it, no longer where its anchor puts it.
        const auto trimmed = [&](const std::optional<CornerRef>& name, Vec2 now) {
            if (!name) return;
            if (InnerPoint* point = findBy(pattern.points, *name, &InnerPoint::name)) point->position = now, point->anchor.reset(), point->offset = {};
        };
        if (from > 1e-9) trimmed(line.startCorner, start);
        if (to < 1.0 - 1e-9) trimmed(line.endCorner, end);
        line.start = start;
        line.end = end;
        kept.push_back(std::move(line));
    }
    pattern.lines = std::move(kept);
    std::erase_if(pattern.points, [&](const InnerPoint& point) { return std::ranges::contains(gone, point.name); });
}

Problem cut(Pattern& pattern, Vec2 from, Vec2 to, double bulge, bool keepLeft,
            const EdgeRef& cutEdge, const CornerRef& startCorner, const CornerRef& endCorner) {
    const std::optional<Place> fromPlace = locate(pattern, from);
    if (!fromPlace) return "the line no longer starts on the outline";
    const uint32_t start = splitAt(pattern, *fromPlace, startCorner);

    const std::optional<Place> toPlace = locate(pattern, to);
    if (!toPlace) return "the line no longer ends on the outline";
    const uint32_t end = splitAt(pattern, *toPlace, endCorner);

    if (start == end) return "the line is too short to cut along";

    // Walking the outline forward keeps its inside on the left, so the part
    // on the left of start -> end is the walk from end round to start.
    std::vector<Edge> kept = keepLeft ? chain(pattern, end, start) : chain(pattern, start, end);
    if (kept.empty()) return "the outline is not a closed loop";

    // A line that enters and leaves through one edge can leave both ends of
    // that edge on the kept side. The piece met second gets its own name.
    for (std::size_t i = 0; i < kept.size(); ++i)
        for (std::size_t j = i + 1; j < kept.size(); ++j)
            if (kept[i].name == kept[j].name) kept[j].name.via.push_back(cutEdge.op);

    Edge added;
    added.name = cutEdge;
    added.start = keepLeft ? start : end;
    added.end = keepLeft ? end : start;
    // A curved line leaves a curved edge: walked the other way round, the same curve bulges the other way.
    added.arc = arcFromBulge(pattern.vertices[added.start].position, pattern.vertices[added.end].position, keepLeft ? bulge : -bulge);
    if (keepLeft) kept.insert(kept.begin(), added);
    else kept.push_back(added);

    pattern.edges = std::move(kept);
    compact(pattern);
    keepLinesInside(pattern);
    return std::nullopt;
}

Problem mirror(Pattern& pattern, const EdgeRef& axis, OpId mirrorOp) {
    const std::size_t count = pattern.edges.size();
    const auto found = std::ranges::find(pattern.edges, axis, &Edge::name);
    if (found == pattern.edges.end()) return "the edge to mirror across does not exist";
    const auto axisIndex = static_cast<std::size_t>(found - pattern.edges.begin());

    const Edge named = pattern.edges[axisIndex];
    if (named.arc || named.cubic) return "the edge to mirror across must be straight";
    const Vec2 along = endOf(pattern, named) - startOf(pattern, named);
    if (length(along) < tolerance) return "the edge to mirror across has no length";
    const Vec2 unitAlong = normalized(along);

    // The outline is folded along the whole straight side the edge is part of:
    // the pieces before and after it that run on along its line go too, such as
    // the image an earlier mirror made of it. One left would lie inside the
    // joined outline, walked once each way.
    const auto goesOn = [&](std::size_t index) { return runsAlong(pattern, pattern.edges[index % count], startOf(pattern, named), unitAlong); };
    std::size_t first = axisIndex, pieces = 1;
    for (; pieces < count && goesOn(first + count - 1); ++pieces) first = (first + count - 1) % count;
    while (pieces < count && goesOn(first + pieces)) ++pieces;
    const uint32_t from = pattern.edges[first].start, to = pattern.edges[(first + pieces - 1) % count].end;
    const Vec2 a = pattern.vertices[from].position, b = pattern.vertices[to].position;

    // Everything except that side, walked from its end to its start.
    std::vector<Edge> half;
    for (std::size_t step = pieces; step < count; ++step) half.push_back(pattern.edges[(first + step) % count]);
    if (half.empty()) return "there is nothing to mirror";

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
        if (copy.arc) copy.arc->center = reflect(copy.arc->center, a, unitAlong);
        if (copy.cubic) {
            const CubicCurve handles = *copy.cubic;
            copy.cubic = CubicCurve{reflect(handles.control2, a, unitAlong), reflect(handles.control1, a, unitAlong)};
        }
        whole.push_back(std::move(copy));
    }
    pattern.edges = std::move(whole);
    if (pieces > 1) compact(pattern);  // the corners between the pieces of the side are gone
    for (SymmetryAxis& earlier : pattern.axes) reachIntoImage(earlier, a, unitAlong);
    pattern.axes.push_back({mirrorOp, a, b});
    return std::nullopt;
}

void flip(Pattern& pattern) {
    forEachPoint(pattern, [](Vec2& p) { p.x = -p.x; });
    for (InnerPoint& point : pattern.points) point.offset.x = -point.offset.x;
    for (InternalLine& line : pattern.lines) line.bulge = -line.bulge;
    // The outline stays counter-clockwise: it is walked the other way round.
    std::ranges::reverse(pattern.edges);
    for (Edge& e : pattern.edges) {
        std::swap(e.start, e.end);
        if (e.cubic) std::swap(e.cubic->control1, e.cubic->control2);
    }
    pattern.flipped = !pattern.flipped;
}

} // namespace twintailor::outline
