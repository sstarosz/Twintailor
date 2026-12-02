#pragma once
// For tests: a line drawn between two places on edges, as the Line tool does it.
//
//   const OpRef<LineBetween> across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});

#include <optional>
#include <utility>

#include "twintailor/core/Document.h"

namespace twintailor {

// What lineOnEdges made: the line, and the points added at its two ends. It is the line where an
// OpRef<LineBetween> is wanted.
struct LineOnEdges {
    OpRef<LineBetween> line;
    OpRef<AddPoint> first, second;
    operator OpRef<LineBetween>() const { return line; }
};

// A corner is made at each place (an AddPoint), then the line joins them. Two places on
// one edge: the one further along gets its corner first, so that it does not move the other.
inline LineOnEdges lineOnEdges(Document& doc, PanelId panel, EdgePoint from, EdgePoint to) {
    const auto pointAt = [&](const EdgePoint& at) { return doc.add(panel, AddPoint{.at = at}); };
    const std::optional<double> a = asNumber(from.along), b = asNumber(to.along);
    OpRef<AddPoint> start, end;
    if (from.edge == to.edge && a && b && *a < *b) {
        end = pointAt(to);
        from.along = Expr(*a / *b);
        start = pointAt(from);
    } else if (from.edge == to.edge && a && b) {
        start = pointAt(from);
        to.along = Expr(*b / *a);
        end = pointAt(to);
    } else {
        start = pointAt(from);
        end = pointAt(to);
    }
    return {doc.add(panel, LineBetween{.from = start.corner(), .to = end.corner()}), start, end};
}

} // namespace twintailor
