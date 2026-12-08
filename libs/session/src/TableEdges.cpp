#include "twintailor/session/TableEdges.h"

#include "OnTable.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Pattern.h"

namespace twintailor::session {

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

std::optional<PanelEdge> edgeAt(std::span<const TableEdge> edges, Vec2 at, double reach) {
    std::optional<PanelEdge> nearest;
    double off = reach;
    for (const TableEdge& edge : edges)
        for (std::size_t i = 1; i < edge.along.size(); ++i)
            if (const double here = distanceToSegment(at, edge.along[i - 1], edge.along[i]); here < off) off = here, nearest = edge.side;
    return nearest;
}

std::vector<PanelEdge> edgesIn(std::span<const TableEdge> edges, Vec2 corner, Vec2 opposite) {
    std::vector<PanelEdge> taken;
    for (const TableEdge& edge : edges)
        if (reaches(edge.along, corner, opposite)) taken.push_back(edge.side);
    return taken;
}

} // namespace twintailor::session
