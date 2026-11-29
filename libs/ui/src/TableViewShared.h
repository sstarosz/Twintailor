#pragma once
// Private to the library: what the files of TableView share.
//
//   if (distance(screen, table.toScreen(corner)) < reach) ...

#include <QPointF>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

#include "twintailor/core/Drawing.h"
#include "twintailor/ui/TableView.h"

namespace twintailor::ui {

inline constexpr double reach = 10.0;   // how close, in pixels, the pointer must be to take hold of something

inline double distance(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

inline double roundTo(double value, double step) { return std::round(value / step) * step; }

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
    for (InternalLine& line : pattern.lines) line.start = moved(line.start), line.end = moved(line.end);
    for (SymmetryAxis& axis : pattern.axes) axis.start = moved(axis.start), axis.end = moved(axis.end);
    return pattern;
}

// Which ends of two sewn edges meet, each edge as points from its start to its
// end: the start of one goes to the end of the other, unless it is reversed.
inline std::array<std::pair<Vec2, Vec2>, 2> linksBetween(const std::vector<Vec2>& a, const std::vector<Vec2>& b, bool reversed) {
    return {std::pair{a.front(), reversed ? b.front() : b.back()}, std::pair{a.back(), reversed ? b.back() : b.front()}};
}

} // namespace twintailor::ui
