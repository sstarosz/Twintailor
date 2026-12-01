#include "twintailor/session/TableEdges.h"

#include <algorithm>

#include "twintailor/core/Drawing.h"
#include "OnTable.h"

namespace twintailor::session {

std::vector<Vec2> onTable(const Panel& panel, const Pattern& shape, const Edge& edge) {
    std::vector<Vec2> along = edgePoints(shape, edge);
    for (Vec2& point : along) point = turned(point, panel.angle) + panel.at;
    return along;
}

std::vector<TableEdge> tableEdges(const Document& doc, const Result& shapes) {
    std::vector<TableEdge> edges;
    for (const PanelResult& result : shapes.panels) {
        if (!doc.contains(result.panel)) continue;
        const Panel& panel = doc.get(result.panel);
        for (const Edge& edge : result.pattern.edges)
            if (!edge.seam) edges.push_back({{result.panel, edge.name}, onTable(panel, result.pattern, edge)});
    }
    return edges;
}

std::optional<SeamSide> edgeAt(std::span<const TableEdge> edges, Vec2 at, double reach) {
    std::optional<SeamSide> nearest;
    double off = reach;
    for (const TableEdge& edge : edges)
        for (std::size_t i = 1; i < edge.along.size(); ++i)
            if (const double here = distanceToSegment(at, edge.along[i - 1], edge.along[i]); here < off) off = here, nearest = edge.side;
    return nearest;
}

std::vector<SeamSide> edgesIn(std::span<const TableEdge> edges, Vec2 corner, Vec2 opposite) {
    const Bounds box{{std::min(corner.x, opposite.x), std::min(corner.y, opposite.y)}, {std::max(corner.x, opposite.x), std::max(corner.y, opposite.y)}};
    const auto inside = [&](Vec2 point) { return point.x >= box.min.x && point.x <= box.max.x && point.y >= box.min.y && point.y <= box.max.y; };
    std::vector<SeamSide> taken;
    for (const TableEdge& edge : edges)
        if (!edge.along.empty() && std::ranges::all_of(edge.along, inside)) taken.push_back(edge.side);
    return taken;
}

} // namespace twintailor::session
