#include "twintailor/core/Drawing.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "internal/Curves.h"
#include "internal/Outline.h"

namespace twintailor {

namespace {

// How many straight pieces stand in for an edge.
int piecesFor(const Edge& e, double tolerance) {
    if (e.cubic) return 48;
    if (e.arc && e.arc->radius > tolerance) {
        // The angle a straight piece may span before it strays `tolerance` from the arc.
        const double step = 2.0 * std::acos(1.0 - tolerance / e.arc->radius);
        const double sweep = radians(std::abs(e.arc->sweep));
        // Held to the limit as a number: for an enormous radius the step comes out as nothing, which no int divides by.
        return static_cast<int>(std::clamp(std::ceil(sweep / step), 1.0, 512.0));
    }
    return 1;
}

} // namespace

std::vector<Vec2> edgePoints(const Pattern& pattern, const Edge& edge, double tolerance) {
    const int pieces = piecesFor(edge, tolerance);
    std::vector<Vec2> points;
    for (int i = 0; i <= pieces; ++i) points.push_back(outline::pointAt(pattern, edge, static_cast<double>(i) / pieces));
    return points;
}

std::vector<Vec2> outlinePoints(const Pattern& pattern, double tolerance) {
    std::vector<Vec2> points;
    for (const Edge& e : pattern.edges) {
        const int pieces = piecesFor(e, tolerance);
        for (int i = 0; i < pieces; ++i) points.push_back(outline::pointAt(pattern, e, static_cast<double>(i) / pieces));
    }
    return points;
}

Vec2 pointOnLine(const InternalLine& line, double t) {
    if (t <= 0.0) return line.start;
    if (t >= 1.0) return line.end;
    const std::optional<Arc> arc = outline::arcFromBulge(line.start, line.end, line.bulge);
    if (!arc) return line.start + (line.end - line.start) * t;
    const Vec2 from = line.start - arc->center;
    const double angle = std::atan2(from.y, from.x) + radians(arc->sweep) * t;
    return arc->center + Vec2{std::cos(angle), std::sin(angle)} * arc->radius;
}

std::optional<InternalLine> reaching(const InternalLine& line, bool atEnd, std::span<const Vec2> path, bool onlyOnward) {
    const double chord = length(line.end - line.start);
    if (chord < 1e-9 || path.size() < 2) return std::nullopt;
    const std::optional<Arc> arc = outline::arcFromBulge(line.start, line.end, line.bulge);
    // The line's own curve, from far before its start to far past its end, as points one `t` apart (0 its start, 1 its end).
    std::vector<std::pair<double, Vec2>> carrier;
    if (!arc) {
        const double far = 1e4 / chord;
        carrier = {{-far, line.start + (line.end - line.start) * -far}, {far, line.start + (line.end - line.start) * far}};
    } else {
        const double turn = radians(arc->sweep), first = std::atan2(line.start.y - arc->center.y, line.start.x - arc->center.x);
        const double step = 2.0 * std::acos(1.0 - std::min(0.01, arc->radius / 2.0) / arc->radius);
        const double rounds = 2.0 * std::numbers::pi / std::abs(turn);  // as far as once round the circle each way
        const int pieces = static_cast<int>(std::clamp(std::ceil(4.0 * std::numbers::pi / step), 8.0, 4096.0));
        for (int i = 0; i <= pieces; ++i) {
            const double t = -rounds + (1.0 + 2.0 * rounds) * i / pieces;
            const double angle = first + turn * t;
            carrier.emplace_back(t, arc->center + Vec2{std::cos(angle), std::sin(angle)} * arc->radius);
        }
    }
    const auto at = [&](double t) {
        if (!arc) return line.start + (line.end - line.start) * t;
        const double angle = std::atan2(line.start.y - arc->center.y, line.start.x - arc->center.x) + radians(arc->sweep) * t;
        return arc->center + Vec2{std::cos(angle), std::sin(angle)} * arc->radius;
    };
    const double held = atEnd ? 0.0 : 1.0, moving = atEnd ? 1.0 : 0.0;  // the end that stays, and the one that moves
    std::optional<double> reached;
    std::size_t hitSegment = 0;
    for (std::size_t k = 0; k + 1 < carrier.size(); ++k)
        for (std::size_t i = 0; i + 1 < path.size(); ++i)
            if (const std::optional<double> crossed = outline::crossing(carrier[k].second, carrier[k + 1].second, path[i], path[i + 1])) {
                const double t = carrier[k].first + (carrier[k + 1].first - carrier[k].first) * *crossed;
                // Where the end already is, nothing moves; and the end may not pass the other one.
                if (std::abs(t - moving) < 1e-7 || (t - held) * (moving - held) < 1e-7) continue;
                if (onlyOnward && (t - moving) * (moving - held) < 0.0) continue;
                if (!reached || std::abs(t - moving) < std::abs(*reached - moving)) reached = t, hitSegment = i;
            }
    if (!reached) return std::nullopt;
    if (arc) {
        // The pieces of the circle cut its corners: find the place on the circle itself that is on the path.
        const Vec2 from = path[hitSegment], along = path[hitSegment + 1] - from;
        const auto off = [&](double t) { return cross(at(t) - from, along); };
        double low = *reached - 0.01, high = *reached + 0.01;
        for (int i = 0; i < 60 && off(low) * off(high) > 0.0; ++i) low -= 0.01, high += 0.01;
        if (off(low) * off(high) <= 0.0)
            for (int i = 0; i < 60; ++i) (off(low) * off((low + high) / 2.0) <= 0.0 ? high : low) = (low + high) / 2.0;
        *reached = (low + high) / 2.0;
    }
    InternalLine moved = line;
    (atEnd ? moved.end : moved.start) = at(*reached);
    if (arc) {
        // What is left, or what is made, is part of the same circle.
        const double sweep = arc->sweep * std::abs(*reached - held);
        if (std::abs(sweep) >= 355.0) return std::nullopt;
        moved.bulge = length(moved.end - moved.start) / 2.0 * std::tan(radians(sweep) / 4.0);
    }
    return moved;
}

std::vector<Vec2> linePoints(const InternalLine& line, double tolerance) {
    Edge shape;
    shape.arc = outline::arcFromBulge(line.start, line.end, line.bulge);
    const int pieces = piecesFor(shape, tolerance);
    std::vector<Vec2> points;
    for (int i = 0; i <= pieces; ++i) points.push_back(pointOnLine(line, static_cast<double>(i) / pieces));
    return points;
}

Vec2 midpoint(const Pattern& pattern, const Edge& edge) { return outline::pointAt(pattern, edge, 0.5); }

std::optional<Bounds> bounds(const Pattern& pattern) { return bounds(outlinePoints(pattern)); }

std::optional<OutlinePoint> nearestOnOutline(const Pattern& pattern, Vec2 point) {
    const std::optional<outline::Place> found = outline::nearest(pattern, point);
    if (!found) return std::nullopt;
    const Edge& edge = pattern.edges[found->edge];
    return OutlinePoint{edge.name, found->along, outline::pointAt(pattern, edge, found->along)};
}

double fractionAlong(const Pattern& pattern, const Edge& edge, Vec2 point) {
    const std::vector<Vec2> points = edgePoints(pattern, edge);
    double whole = 0.0, before = 0.0, nearest = -1.0;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const Vec2 a = points[i - 1], along = points[i] - a;
        const double piece = length(along);
        const double t = piece > 0.0 ? std::clamp(dot(point - a, along) / (piece * piece), 0.0, 1.0) : 0.0;
        const double off = length(point - (a + along * t));
        if (nearest < 0.0 || off < nearest) nearest = off, before = whole + piece * t;
        whole += piece;
    }
    return whole > 0.0 ? before / whole : 0.0;
}

bool encloses(const Pattern& pattern, Vec2 point) {
    const std::vector<Vec2> polygon = outlinePoints(pattern);
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Vec2 a = polygon[i], b = polygon[j];
        if ((a.y > point.y) != (b.y > point.y) && point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

std::optional<CubicCurve> cubicFromArc(const Pattern& pattern, const Edge& edge) {
    if (!edge.arc || outline::wholeTurn(edge)) return std::nullopt;
    const Arc& arc = *edge.arc;
    const Vec2 start = pattern.vertices[edge.start].position, end = pattern.vertices[edge.end].position;
    const double turn = radians(arc.sweep);
    const double direction = turn >= 0.0 ? 1.0 : -1.0;
    const double reach = 4.0 / 3.0 * std::tan(std::abs(turn) / 4.0) * arc.radius;
    // Which way the arc heads at a point of it: along the circle, the way it turns.
    const auto heading = [&](Vec2 at) { return leftOf(unitAt(angleOf(at - arc.center))) * direction; };
    return CubicCurve{start + heading(start) * reach, end - heading(end) * reach};
}

Pattern turned(const Pattern& pattern, double degrees) {
    if (degrees == 0.0) return pattern;
    Pattern result = pattern;
    outline::forEachPoint(result, [&](Vec2& p) { p = turned(p, degrees); });
    return result;
}

} // namespace twintailor
