#include "twintailor/core/Drawing.h"
#include "twintailor/core/Units.h"

#include <algorithm>
#include <cmath>

#include "internal/Curves.h"
#include "internal/Outline.h"

namespace twintailor {

namespace {

// How many straight pieces stand in for an edge.
int piecesFor(const Edge& e,
              double tolerance) {
    if (e.cubic) {
        return 48;
    }
    if (e.arc && e.arc->radius > tolerance) {
        // The angle a straight piece may span before it strays `tolerance` from the arc.
        const double step = 2.0 * std::acos(1.0 - tolerance / e.arc->radius);
        const double sweep = radians(std::abs(e.arc->sweep));
        // Held to the limit as a number: for an enormous radius the step comes out as nothing, which no int divides by.
        return static_cast<int>(std::clamp(std::ceil(sweep / step), 1.0, 512.0));
    }
    return 1;
}

constexpr double foldedBackFrom = 160.0_deg;  // a crease turned this far lays the cloth over itself
constexpr double acrossAtMost = 0.2;  // of a straight edge's way along a crease's: a fold this near across it keeps the edge in line

}  // namespace

std::vector<Vec2> edgePoints(const Pattern& pattern,
                             const Edge& edge,
                             double tolerance) {
    const int pieces = piecesFor(edge, tolerance);
    std::vector<Vec2> points;
    for (int i = 0; i <= pieces; ++i) {
        points.push_back(outline::pointAt(pattern, edge, static_cast<double>(i) / pieces));
    }
    return points;
}

std::vector<Vec2> outlinePoints(const Pattern& pattern,
                                double tolerance) {
    std::vector<Vec2> points;
    for (const Edge& e : pattern.edges) {
        const int pieces = piecesFor(e, tolerance);
        for (int i = 0; i < pieces; ++i) {
            points.push_back(outline::pointAt(pattern, e, static_cast<double>(i) / pieces));
        }
    }
    return points;
}

Vec2 pointOnLine(const InternalLine& line,
                 double t) {
    if (t <= 0.0) {
        return line.start;
    }
    if (t >= 1.0) {
        return line.end;
    }
    if (line.cubic) {
        return outline::pointAt(line.start, *line.cubic, line.end, t);
    }
    const std::optional<Arc> arc = outline::arcFromBulge(line.start, line.end, line.bulge);
    if (!arc) {
        return line.start + (line.end - line.start) * t;
    }
    const Vec2 from = line.start - arc->center;
    const double angle = std::atan2(from.y, from.x) + radians(arc->sweep) * t;
    return arc->center + Vec2{std::cos(angle), std::sin(angle)} * arc->radius;
}

Vec2 topOfLine(const InternalLine& line) {
    if (!line.cubic) {
        return pointOnLine(line, 0.5);
    }
    // Where the curve runs along the straight way: with r the part before over the part after, first + 2 (second - first) r - second r^2 = 0.
    const Vec2 along = normalized(line.end - line.start);
    const double first = cross(along, line.cubic->control1 - line.start);
    const double second = cross(along, line.cubic->control2 - line.start);
    const double between = second - first;
    const double root = std::sqrt(std::max(between * between + first * second, 0.0));
    for (const double up : {between + root, between - root}) {
        const double t = std::abs(up + second) > 1e-12 ? up / (up + second) : 0.5;  // r / (1 + r), with r = up / second
        if (t > 0.0 && t < 1.0) {
            return pointOnLine(line, t);
        }
    }
    return pointOnLine(line, 0.5);
}

std::vector<Vec2> linePoints(const InternalLine& line,
                             double tolerance) {
    if (!line.flat.empty()) {
        return line.flat;
    }
    Edge shape;
    if (line.cubic) {
        shape.cubic = line.cubic;
    } else {
        shape.arc = outline::arcFromBulge(line.start, line.end, line.bulge);
    }
    const int pieces = piecesFor(shape, tolerance);
    std::vector<Vec2> points;
    for (int i = 0; i <= pieces; ++i) {
        points.push_back(pointOnLine(line, static_cast<double>(i) / pieces));
    }
    return points;
}

Vec2 midpoint(const Pattern& pattern,
              const Edge& edge) {
    return outline::pointAt(pattern, edge, 0.5);
}

std::optional<Bounds> bounds(const Pattern& pattern) { return bounds(outlinePoints(pattern)); }

std::optional<OutlinePoint> nearestOnOutline(const Pattern& pattern,
                                             Vec2 point) {
    const std::optional<outline::Place> found = outline::nearest(pattern, point);
    if (!found) {
        return std::nullopt;
    }
    const Edge& edge = pattern.edges[found->edge];
    return OutlinePoint{edge.name, found->along, outline::pointAt(pattern, edge, found->along)};
}

double fractionAlong(const Pattern& pattern,
                     const Edge& edge,
                     Vec2 point) {
    const std::vector<Vec2> points = edgePoints(pattern, edge);
    double whole = 0.0;
    double before = 0.0;
    double nearest = -1.0;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const Vec2 a = points[i - 1];
        const Vec2 along = points[i] - a;
        const double piece = length(along);
        const double t = piece > 0.0 ? std::clamp(dot(point - a, along) / (piece * piece), 0.0, 1.0) : 0.0;
        const double off = length(point - (a + along * t));
        if (nearest < 0.0 || off < nearest) {
            nearest = off, before = whole + piece * t;
        }
        whole += piece;
    }
    return whole > 0.0 ? before / whole : 0.0;
}

bool encloses(const Pattern& pattern,
              Vec2 point) {
    const std::vector<Vec2> polygon = outlinePoints(pattern);
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Vec2 a = polygon[i];
        const Vec2 b = polygon[j];
        if ((a.y > point.y) != (b.y > point.y) && point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
    }
    return inside;
}

std::optional<CubicCurve> cubicFromArc(const Pattern& pattern,
                                       const Edge& edge) {
    if (!edge.arc || outline::wholeTurn(edge)) {
        return std::nullopt;
    }
    const Arc& arc = *edge.arc;
    const Vec2 start = pattern.vertices[edge.start].position;
    const Vec2 end = pattern.vertices[edge.end].position;
    const double turn = radians(arc.sweep);
    const double direction = turn >= 0.0 ? 1.0 : -1.0;
    const double reach = 4.0 / 3.0 * std::tan(std::abs(turn) / 4.0) * arc.radius;
    // Which way the arc heads at a point of it: along the circle, the way it turns.
    const auto heading = [&](Vec2 at) { return leftOf(unitAt(angleOf(at - arc.center))) * direction; };
    return CubicCurve{start + heading(start) * reach, end - heading(end) * reach};
}

Pattern turned(const Pattern& pattern,
               double degrees) {
    if (degrees == 0.0) {
        return pattern;
    }
    Pattern result = pattern;
    outline::forEachPoint(result, [&](Vec2& p) { p = turned(p, degrees); });
    return result;
}

PleatLines linesOf(const Pleat& pleat) {
    const std::array<Vec2, 3> atStart{pleat.start, pleat.hipStart, pleat.farStart};
    const std::array<Vec2, 3> atEnd{pleat.end, pleat.hipEnd, pleat.farEnd};
    // Halfway between its outer lines: on the arc, for a pleat that fans out.
    const auto halfway = [&](Vec2 a, Vec2 b) {
        if (!pleat.centre || length(a + b - *pleat.centre * 2.0) < outline::tolerance) {
            return (a + b) * 0.5;
        }
        return *pleat.centre + normalized(a + b - *pleat.centre * 2.0) * length(a - *pleat.centre);
    };
    const std::array<Vec2, 3> middle{halfway(pleat.start, pleat.end), halfway(pleat.hipStart, pleat.hipEnd), pleat.farMiddle};
    return pleat.foldAtStart ? PleatLines{atStart, middle, atEnd, pleat.lines}
                             : PleatLines{atEnd, middle, atStart, {pleat.lines[2], pleat.lines[1], pleat.lines[0]}};
}

std::vector<PleatStitches> stitchesOf(const Pleat& pleat) {
    const PleatLines lines = linesOf(pleat);
    std::vector<PleatStitches> stitches;
    const Vec2 edge = pleat.end - pleat.start;
    if ((!lines.inPanel[0] && !lines.inPanel[2]) || pleat.stitchedDown <= 0.0 || length(edge) < outline::tolerance) {
        return stitches;
    }
    constexpr double least = 0.05_cm;  // a shorter stretch is none, and one that ends nearer a line's end goes to it
    // A share of the way to the hip line, and a length under it. Under the hip line the lines run square
    // to the pleated edge, so a length down is a length along.
    const double toTheHip = std::abs(cross(edge, lines.fold[1] - lines.fold[0])) / length(edge);
    if (toTheHip > least) {
        double share = std::min(pleat.stitchedDown / toTheHip, 1.0);
        if ((1.0 - share) * toTheHip < least) {
            share = 1.0;
        }
        if (share * toTheHip >= least) {
            stitches.push_back({{lines.fold[0], lines.fold[0] + (lines.fold[1] - lines.fold[0]) * share},
                                {lines.laidOn[0], lines.laidOn[0] + (lines.laidOn[1] - lines.laidOn[0]) * share}});
        }
    }
    const double foldUnder = length(lines.fold[2] - lines.fold[1]);
    const double laidOnUnder = length(lines.laidOn[2] - lines.laidOn[1]);
    double under = std::min({pleat.stitchedDown - toTheHip, foldUnder, laidOnUnder});
    if (under < least) {
        return stitches;
    }
    if (std::min(foldUnder, laidOnUnder) - under < least) {
        under = std::min(foldUnder, laidOnUnder);
    }
    stitches.push_back({{lines.fold[1], lines.fold[1] + (lines.fold[2] - lines.fold[1]) * (under / foldUnder)},
                        {lines.laidOn[1], lines.laidOn[1] + (lines.laidOn[2] - lines.laidOn[1]) * (under / laidOnUnder)}});
    return stitches;
}

std::vector<HipLine> hipLinesOf(const Pattern& pattern) {
    std::vector<HipLine> lines;
    const std::vector<Vec2> outline = outlinePoints(pattern);
    std::vector<Vec2> done;  // a point and the way of each line found, two by two
    for (const Pleat& pleat : pattern.pleats) {
        const double wide = length(pleat.end - pleat.start);
        if (wide < outline::tolerance) {
            continue;
        }
        const Vec2 along = normalized(pleat.end - pleat.start);
        if (std::abs(cross(along, pleat.hipStart - pleat.start)) < outline::tolerance) {
            continue;  // no hip line: it lies on the edge
        }
        bool seen = false;
        for (std::size_t k = 0; k + 1 < done.size(); k += 2) {
            seen = seen || (std::abs(cross(done[k + 1], along)) < 1e-6 &&
                            std::abs(cross(done[k + 1], pleat.hipStart - done[k])) < outline::tolerance);
        }
        if (seen) {
            continue;
        }
        done.insert(done.end(), {pleat.hipStart, along});
        // Where the line crosses the outline, as distances along it from the pleat's hip point.
        double low = 1e300;
        double high = -1e300;
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const Vec2 a = outline[i];
            const Vec2 b = outline[(i + 1) % outline.size()];
            const double sideA = cross(along, a - pleat.hipStart);
            const double sideB = cross(along, b - pleat.hipStart);
            if ((sideA > 0.0) == (sideB > 0.0) || std::abs(sideA - sideB) < 1e-12) {
                continue;
            }
            const Vec2 at = a + (b - a) * (sideA / (sideA - sideB));
            low = std::min(low, dot(at - pleat.hipStart, along));
            high = std::max(high, dot(at - pleat.hipStart, along));
        }
        if (low > high) {
            continue;
        }
        HipLine line{pleat.hipStart + along * low, pleat.hipStart + along * high, high - low};
        for (const Pleat& other : pattern.pleats) {
            if (std::abs(cross(along, other.hipStart - pleat.hipStart)) < outline::tolerance &&
                std::abs(cross(along, other.hipEnd - pleat.hipStart)) < outline::tolerance) {
                // Only what the panel has of it: a pleat cut through is partly another panel's.
                const double a = dot(other.hipStart - pleat.hipStart, along);
                const double b = dot(other.hipEnd - pleat.hipStart, along);
                line.folded -= std::max(0.0, std::min(std::max(a, b), high) - std::max(std::min(a, b), low));
            }
        }
        lines.push_back(line);
    }
    return lines;
}

double foldAngleAt(const InternalLine& line,
                   Vec2 point) {
    if (!line.fold) {
        return 0.0;
    }
    const bool startIsUpper =
        line.start.y > line.end.y + outline::tolerance || (line.start.y > line.end.y - outline::tolerance && line.start.x <= line.end.x);
    const Vec2 upper = startIsUpper ? line.start : line.end;
    const Vec2 down = (startIsUpper ? line.end : line.start) - upper;
    const double share = dot(down, down) > 0.0 ? std::clamp(dot(point - upper, down) / dot(down, down), 0.0, 1.0) : 0.0;
    return std::copysign(std::clamp(std::abs(line.fold->angle) - line.fold->opens * share, 0.0, 180.0), line.fold->angle);
}

double foldAngleAt(const Pleat& pleat,
                   std::size_t fold,
                   Vec2 point) {
    const PleatLines lines = linesOf(pleat);
    const std::array<Vec2, 3>& line = fold == 0 ? lines.fold : lines.inner;
    // How far along the fold, from the pleated edge through the hip line: on the stretch the point is nearest to.
    const double above = length(line[1] - line[0]);
    const double below = length(line[2] - line[1]);
    const auto on = [&](Vec2 from, Vec2 to) {
        const Vec2 way = to - from;
        return dot(way, way) > 0.0 ? std::clamp(dot(point - from, way) / dot(way, way), 0.0, 1.0) : 0.0;
    };
    const double onAbove = on(line[0], line[1]);
    const double onBelow = on(line[1], line[2]);
    const bool isBelow = above < outline::tolerance || length(point - (line[1] + (line[2] - line[1]) * onBelow)) <
                                                           length(point - (line[0] + (line[1] - line[0]) * onAbove));
    const double whole = above + below;
    const double share = whole > 0.0 ? (isBelow ? above + below * onBelow : above * onAbove) / whole : 0.0;
    const Fold& pressed = pleat.pressed[fold];
    return std::copysign(std::clamp(std::abs(pressed.angle) - pressed.opens * share, 0.0, 180.0), pressed.angle);
}

namespace {

// Whether a point lies on an edge, its ends included, whatever its shape.
bool liesOn(const Pattern& pattern,
            const Edge& edge,
            Vec2 p) {
    if (length(p - pattern.vertices[edge.start].position) < 1e-5 || length(p - pattern.vertices[edge.end].position) < 1e-5) {
        return true;
    }
    const std::optional<OutlinePoint> found = nearestOnOutline(pattern, p);
    return found && found->edge == edge.name && length(found->position - p) < 1e-5;
}

}  // namespace

std::vector<FoldedBack> foldedBack(const Pattern& pattern,
                                   const Edge& edge) {
    if (edge.seam) {
        return {};
    }
    const Vec2 a = pattern.vertices[edge.start].position;
    const Vec2 b = pattern.vertices[edge.end].position;
    const bool straight = !edge.arc && !edge.cubic;
    if (length(b - a) < outline::tolerance && !edge.arc) {
        return {};
    }
    std::vector<FoldedBack> folds;
    for (const InternalLine& line : pattern.lines) {
        if (!line.fold || line.fold->hold <= 0.0 || length(line.end - line.start) < outline::tolerance) {
            continue;
        }
        const Vec2 way = normalized(line.end - line.start);
        if (straight && std::abs(dot(way, normalized(b - a))) > acrossAtMost) {
            continue;  // a slanted fold turns the edge off its line
        }
        for (const Vec2 end : {line.start, line.end}) {
            // As far as the cloth is turned where the crease meets the edge: open enough there, it lays nothing over itself.
            const double angle = foldAngleAt(line, end);
            const double at = liesOn(pattern, edge, end) && std::abs(angle) >= foldedBackFrom ? fractionAlong(pattern, edge, end) : 0.0;
            if (at > 1e-9 && at < 1.0 - 1e-9) {
                folds.push_back({at, angle});
            }
        }
    }
    std::ranges::sort(folds, {}, &FoldedBack::at);
    return folds;
}

std::vector<EdgeSpan> foldedAway(const Pattern& pattern,
                                 const Edge& edge) {
    if (edge.seam) {
        return {};
    }
    const Vec2 a = pattern.vertices[edge.start].position;
    const Vec2 b = pattern.vertices[edge.end].position;
    if (length(b - a) < outline::tolerance && !edge.arc) {
        return {};
    }
    const auto onIt = [&](Vec2 p) { return liesOn(pattern, edge, p); };
    const bool straight = !edge.arc && !edge.cubic;
    std::vector<EdgeSpan> spans;
    for (const Pleat& pleat : pattern.pleats) {
        double wide = length(pleat.end - pleat.start);
        if (wide < outline::tolerance) {
            continue;
        }
        const Vec2 along = normalized(pleat.end - pleat.start);
        if (pleat.centre) {
            // A pleat that fans out folds away what lies between its outer lines, on the pleated arc and on
            // the side across, each wider than the last; an edge a cut left wholly between them, whole.
            const double turn = cross(pleat.start - *pleat.centre, pleat.end - *pleat.centre);
            const auto between = [&](Vec2 p) {
                return cross(pleat.start - *pleat.centre, p - *pleat.centre) * turn > 0.0 &&
                       cross(p - *pleat.centre, pleat.end - *pleat.centre) * turn > 0.0;
            };
            for (const auto& [from, to] : {std::pair{pleat.start, pleat.end}, std::pair{pleat.farStart, pleat.farEnd}}) {
                if (length(to - from) < outline::tolerance) {
                    continue;
                }
                if (onIt(from) && onIt(to)) {
                    const double atStart = fractionAlong(pattern, edge, from);
                    const double atEnd = fractionAlong(pattern, edge, to);
                    if (std::abs(atEnd - atStart) > 1e-9) {
                        spans.push_back({std::min(atStart, atEnd), std::max(atStart, atEnd)});
                    }
                    break;
                }
            }
            if (between(a) && between(b) && (onIt(pleat.farStart) || onIt(pleat.farEnd) || onIt(pleat.farMiddle))) {
                spans.push_back({0.0, 1.0});
            }
            continue;
        }
        // Where a later layer shaped the side across, as a curved or slanted hem, the stretch between
        // where the pleat's outer lines end on it.
        // A piece of a trued hem lies wholly between them.
        if (!straight || std::abs(cross(normalized(b - a), along)) > 1e-6) {
            // A side runs down the panel, as a cut through a pleat does; a hem runs across the pleats.
            if (std::abs(dot(b - a, along)) < std::abs(cross(b - a, along))) {
                continue;
            }
            const double farWide = dot(pleat.farEnd - pleat.farStart, along);
            const auto between = [&](Vec2 p) {
                return dot(p - pleat.farStart, along) > -1e-5 && dot(p - pleat.farStart, along) < farWide + 1e-5;
            };
            if (onIt(pleat.farStart) && onIt(pleat.farEnd)) {
                const double atStart = fractionAlong(pattern, edge, pleat.farStart);
                const double atEnd = fractionAlong(pattern, edge, pleat.farEnd);
                if (std::abs(atEnd - atStart) > 1e-9) {
                    spans.push_back({std::min(atStart, atEnd), std::max(atStart, atEnd)});
                }
            } else if (farWide > outline::tolerance && between(a) && between(b) &&
                       (onIt(pleat.farStart) || onIt(pleat.farEnd) || onIt(pleat.farMiddle))) {
                spans.push_back({0.0, 1.0});
            }
            continue;
        }
        // The edge lies along the pleat, on the pleated edge's line or on the side across, where the
        // pleat is as deep as at the hip line.
        const double height = cross(along, a - pleat.start);
        const auto level = [&](Vec2 p) { return std::abs(height - cross(along, p - pleat.start)) < 1e-5; };
        const bool onTheEdge = level(pleat.start);
        const bool across = level(pleat.farStart) && level(pleat.farEnd);
        if (!onTheEdge && !across) {
            continue;
        }
        const Vec2 origin = onTheEdge ? pleat.start : pleat.farStart;
        const double atA = dot(a - origin, along);
        const double atB = dot(b - origin, along);
        if (!onTheEdge) {
            wide = length(pleat.farEnd - pleat.farStart);
        }
        if (std::abs(atB - atA) < outline::tolerance) {
            continue;
        }
        double from = (0.0 - atA) / (atB - atA);
        double to = (wide - atA) / (atB - atA);
        if (from > to) {
            std::swap(from, to);
        }
        from = std::max(from, 0.0);
        to = std::min(to, 1.0);
        if (to - from > 1e-9) {
            spans.push_back({from, to});
        }
    }
    // Creases that fold the cloth right back, across the edge, do as pleats do: what they lay over itself
    // is not sewn, and the cloth on either side of it meets one place of what the edge is sewn to.
    std::vector<double> turns;  // where they meet the edge, as fractions of it
    for (const FoldedBack& fold : foldedBack(pattern, edge)) {
        turns.push_back(fold.at);
    }
    // Walk along the edge. Past each turn the cloth runs the other way; the stretch from where it first runs
    // back to where it has come as far again is laid over itself.
    double u = 0.0;
    double reached = 0.0;
    double at = 0.0;
    double awayFrom = -1.0;
    bool forwards = true;
    turns.push_back(1.0);
    for (const double turn : turns) {
        const double run = turn - at;
        if (forwards) {
            if (u + run <= reached) {
                u += run;
            } else {
                if (awayFrom >= 0.0) {
                    spans.push_back({awayFrom, at + (reached - u)});
                }
                awayFrom = -1.0;
                u += run;
                reached = u;
            }
        } else {
            if (awayFrom < 0.0) {
                awayFrom = at;
            }
            u -= run;
        }
        at = turn;
        forwards = !forwards;
    }
    if (awayFrom >= 0.0) {
        spans.push_back({awayFrom, 1.0});
    }
    std::erase_if(spans, [](const EdgeSpan& span) { return span.to - span.from <= 1e-9; });
    std::ranges::sort(spans, {}, &EdgeSpan::from);
    return spans;
}

}  // namespace twintailor
