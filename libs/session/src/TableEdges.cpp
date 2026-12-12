#include "twintailor/session/TableEdges.h"

#include "OnTable.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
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

namespace {

// The nearest of the things within `reach` of `at`, each with its points on the table.
template <class Thing, class Name>
std::optional<Name> nearestOf(std::span<const Thing> things, Name Thing::* name, Vec2 at, double reach) {
    std::optional<Name> nearest;
    double off = reach;
    for (const Thing& thing : things)
        for (std::size_t i = 1; i < thing.along.size(); ++i)
            if (const double here = distanceToSegment(at, thing.along[i - 1], thing.along[i]); here < off) off = here, nearest = thing.*name;
    return nearest;
}

template <class Thing, class Name>
std::vector<Name> boxed(std::span<const Thing> things, Name Thing::* name, Vec2 corner, Vec2 opposite) {
    std::vector<Name> taken;
    for (const Thing& thing : things)
        if (reaches(thing.along, corner, opposite)) taken.push_back(thing.*name);
    return taken;
}

} // namespace

std::optional<PanelEdge> edgeAt(std::span<const TableEdge> edges, Vec2 at, double reach) { return nearestOf(edges, &TableEdge::side, at, reach); }

std::vector<PanelEdge> edgesIn(std::span<const TableEdge> edges, Vec2 corner, Vec2 opposite) { return boxed(edges, &TableEdge::side, corner, opposite); }

std::vector<TableLine> tableLines(const Document& doc, const Result& shapes) {
    std::vector<TableLine> lines;
    for (const PanelResult& result : shapes.panels) {
        if (!doc.contains(result.panel)) continue;
        const Panel& panel = doc.get(result.panel);
        const auto placed = [&](std::vector<Vec2> along) {
            for (Vec2& point : along) point = turned(point, panel.angle) + panel.at;
            return along;
        };
        for (const InternalLine& line : result.pattern.lines) lines.push_back({{result.panel, line.name}, placed(linePoints(line))});
        for (const Pleat& pleat : result.pattern.pleats) {
            const PleatLines through = linesOf(pleat);
            if (through.inPanel[0]) lines.push_back({{result.panel, pleat.folds[0]}, placed({through.fold.begin(), through.fold.end()})});
            if (through.inPanel[1]) lines.push_back({{result.panel, pleat.folds[1]}, placed({through.inner.begin(), through.inner.end()})});
        }
    }
    return lines;
}

std::optional<PanelLine> lineAt(std::span<const TableLine> lines, Vec2 at, double reach) { return nearestOf(lines, &TableLine::line, at, reach); }

std::vector<PanelLine> linesIn(std::span<const TableLine> lines, Vec2 corner, Vec2 opposite) { return boxed(lines, &TableLine::line, corner, opposite); }

} // namespace twintailor::session
