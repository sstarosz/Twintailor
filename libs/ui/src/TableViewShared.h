#pragma once
// Private to the library: what the files of TableView share.
//
//   if (distance(screen, table.toScreen(corner)) < reach) ...

#include <QPointF>
#include <QPolygonF>
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "twintailor/core/Drawing.h"
#include "twintailor/ui/TableView.h"

namespace twintailor::ui {

inline constexpr double reach = 10.0;   // how close, in pixels, the pointer must be to take hold of something

inline double distance(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

inline double roundTo(double value, double step) { return std::round(value / step) * step; }

// A place on a line on the screen, and the way the line goes there, as a unit step.
struct AlongLine {
    QPointF at;
    QPointF ahead;
};
// The place a share of the way along a line on the screen, by length (0 its start, 1 its end).
AlongLine placeAlong(const QPolygonF& line, double share);
// Where a seam's part shows which way it runs: a notch across it a fifth of the way from where it starts. None on
// a part under 12 pixels on the screen.
std::optional<AlongLine> notchOf(const QPolygonF& line);

// The side of a line, on the screen, that a label goes on: the one that is up, or for a line that runs
// up the screen, the right one. `across` is the line's direction on the screen.
inline QPointF lineSideways(QPointF across) {
    const double size = std::hypot(across.x(), across.y());
    if (size < 1e-6) return {0, -1};
    QPointF side(across.y() / size, -across.x() / size);
    if (side.y() > 1e-9 || (std::abs(side.y()) <= 1e-9 && side.x() < 0.0)) side = -side;
    return side;
}

// Where a table point is, as a unit step away from the edge's panel: the right of the edge as it runs,
// since outlines go counter-clockwise.
inline QPointF stepAway(const TableView& view, const Pattern& pattern, const Edge& edge) {
    const Vec2 a = pattern.vertices[edge.start].position, b = pattern.vertices[edge.end].position;
    const double chord = std::max(std::hypot(b.x - a.x, b.y - a.y), 1e-9);
    const Vec2 middle = midpoint(pattern, edge);
    const QPointF from = view.toScreen(middle);
    const QPointF out = view.toScreen({middle.x + (b.y - a.y) / chord, middle.y - (b.x - a.x) / chord}) - from;
    return out / std::max(std::hypot(out.x(), out.y()), 1e-9);
}

// A panel's pattern turned and moved to where the table has it.
inline Pattern placedOnTable(const Pattern& own, double angle, Vec2 place) {
    Pattern pattern = turned(own, angle);
    const auto moved = [&](Vec2 v) { return v + place; };
    for (Vertex& v : pattern.vertices) v.position = moved(v.position);
    for (Edge& e : pattern.edges) {
        if (e.arc) e.arc->center = moved(e.arc->center);
        if (e.cubic) e.cubic->control1 = moved(e.cubic->control1), e.cubic->control2 = moved(e.cubic->control2);
    }
    for (InnerPoint& point : pattern.points) point.position = moved(point.position);
    for (InternalLine& line : pattern.lines) {
        line.start = moved(line.start), line.end = moved(line.end);
        for (Vec2& p : line.flat) p = moved(p);
        for (Vec2& p : line.bends) p = moved(p);
    }
    for (SymmetryAxis& axis : pattern.axes) axis.start = moved(axis.start), axis.end = moved(axis.end);
    for (Pleat& pleat : pattern.pleats)
        pleat.start = moved(pleat.start), pleat.end = moved(pleat.end), pleat.hipStart = moved(pleat.hipStart), pleat.hipEnd = moved(pleat.hipEnd), pleat.farStart = moved(pleat.farStart), pleat.farEnd = moved(pleat.farEnd), pleat.farMiddle = moved(pleat.farMiddle);
    return pattern;
}

} // namespace twintailor::ui
