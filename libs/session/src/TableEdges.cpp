#include "twintailor/session/TableEdges.h"

#include <algorithm>
#include <span>
#include <variant>

#include "OnTable.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Pattern.h"

namespace twintailor::session {

std::vector<TableEdge> tableEdges(const Document& doc,
                                  const Result& shapes) {
    std::vector<TableEdge> edges;
    for (const PanelResult& result : shapes.panels) {
        if (!doc.contains(result.panel)) {
            continue;
        }
        const Panel& panel = doc.get(result.panel);
        for (const Edge& edge : result.pattern.edges) {
            if (!edge.seam) {
                edges.push_back({{result.panel, edge.name}, onTable(panel, result.pattern, edge)});
            }
        }
    }
    return edges;
}

namespace {

// The nearest of the things within `reach` of `at`, each with its points on the table.
template <class Thing,
          class Name>
std::optional<Name> nearestOf(std::span<const Thing> things,
                              Name Thing::* name,
                              Vec2 at,
                              double reach) {
    std::optional<Name> nearest;
    double off = reach;
    for (const Thing& thing : things) {
        for (std::size_t i = 1; i < thing.along.size(); ++i) {
            if (const double here = distanceToSegment(at, thing.along[i - 1], thing.along[i]); here < off) {
                off = here, nearest = thing.*name;
            }
        }
    }
    return nearest;
}

template <class Thing,
          class Name>
std::vector<Name> boxed(std::span<const Thing> things,
                        Name Thing::* name,
                        Vec2 corner,
                        Vec2 opposite) {
    std::vector<Name> taken;
    for (const Thing& thing : things) {
        if (reaches(thing.along, corner, opposite)) {
            taken.push_back(thing.*name);
        }
    }
    return taken;
}

}  // namespace

std::optional<PanelEdge> edgeAt(std::span<const TableEdge> edges,
                                Vec2 at,
                                double reach) {
    return nearestOf(edges, &TableEdge::side, at, reach);
}

std::vector<PanelEdge> edgesIn(std::span<const TableEdge> edges,
                               Vec2 corner,
                               Vec2 opposite) {
    return boxed(edges, &TableEdge::side, corner, opposite);
}

std::vector<TableLine> tableLines(const Document& doc,
                                  const Result& shapes) {
    std::vector<TableLine> lines;
    for (const PanelResult& result : shapes.panels) {
        if (!doc.contains(result.panel)) {
            continue;
        }
        const Panel& panel = doc.get(result.panel);
        const auto placed = [&](std::vector<Vec2> along) {
            for (Vec2& point : along) {
                point = turned(point, panel.angle) + panel.at;
            }
            return along;
        };
        for (const InternalLine& line : result.pattern.lines) {
            lines.push_back({{result.panel, line.name}, placed(linePoints(line))});
        }
        for (const Pleat& pleat : result.pattern.pleats) {
            const PleatLines through = linesOf(pleat);
            if (through.inPanel[0]) {
                lines.push_back({{result.panel, pleat.folds[0]}, placed({through.fold.begin(), through.fold.end()})});
            }
            if (through.inPanel[1]) {
                lines.push_back({{result.panel, pleat.folds[1]}, placed({through.inner.begin(), through.inner.end()})});
            }
        }
    }
    return lines;
}

std::optional<PanelLine> lineAt(std::span<const TableLine> lines,
                                Vec2 at,
                                double reach) {
    return nearestOf(lines, &TableLine::line, at, reach);
}

LitByLayer litBy(const Document& doc,
                 const Result& shapes,
                 OpId layer) {
    if (!doc.contains(layer)) {
        return {};
    }
    const PanelId panel = doc.panelOf(layer);
    const auto isMirror = [&](OpId op) { return doc.contains(op) && std::holds_alternative<Mirror>(doc.get(op)); };
    // What the layer made: its own edges, corners and lines, and, of a mirror, the other half.
    const bool mirror = isMirror(layer);
    const auto made = [&]<class Ref>(const Ref& ref) { return ref.op == layer || (mirror && std::ranges::contains(ref.via, layer)); };
    // What it names: that piece of an edge, or that corner, and its mirror images; not the other pieces of the
    // edge it was split from, whose names differ only in the layers they came through.
    const std::vector<ReferenceField> references = twintailor::references(doc.get(layer));
    const auto named = [&]<class Ref>(const Ref& ref) {
        return std::ranges::any_of(references, [&](const ReferenceField& field) {
            const Ref* to = std::get_if<Ref>(&field.value);
            if (!to || to->op != ref.op || to->role != ref.role || ref.via.size() < to->via.size()) {
                return false;
            }
            if (!std::ranges::equal(to->via, std::span(ref.via).first(to->via.size()))) {
                return false;
            }
            return std::ranges::all_of(std::span(ref.via).subspan(to->via.size()), isMirror);
        });
    };
    const auto namedLine = [&](const LineRef& ref) {
        return std::ranges::any_of(references, [&](const ReferenceField& field) {
            const LineRef* to = std::get_if<LineRef>(&field.value);
            return to && *to == ref;
        });
    };
    const std::vector<TableEdge> edges = tableEdges(doc, shapes);
    const std::vector<TableLine> lines = tableLines(doc, shapes);
    const std::vector<TableCorner> corners = tableCorners(doc, shapes);
    const auto gather = [&](auto edgeLit, auto lineLit, auto cornerLit) {
        LitByLayer lit;
        for (const TableEdge& edge : edges) {
            if (edge.side.panel == panel && edgeLit(edge.side.edge)) {
                lit.edges.push_back(edge);
            }
        }
        for (const TableLine& line : lines) {
            if (line.line.panel == panel && lineLit(line.line.line)) {
                lit.lines.push_back(line);
            }
        }
        for (const TableCorner& corner : corners) {
            if (corner.panel == panel && cornerLit(corner.corner)) {
                lit.corners.push_back(corner);
            }
        }
        return lit;
    };
    const auto empty = [](const LitByLayer& lit) { return lit.edges.empty() && lit.lines.empty() && lit.corners.empty(); };
    // What the layer made, if anything: an Add point its corner only, not the two pieces of the edge it splits.
    LitByLayer lit = gather([&](const EdgeRef& ref) { return made(ref); }, [&](const LineRef& ref) { return ref.op == layer; },
                            [&](const CornerRef& ref) { return made(ref); });
    if (empty(lit)) {
        lit = gather([&](const EdgeRef& ref) { return named(ref); }, namedLine, [&](const CornerRef& ref) { return named(ref); });
    }
    if (empty(lit)) {
        lit = gather([](const EdgeRef&) { return true; }, [](const LineRef&) { return false; }, [](const CornerRef&) { return false; });
    }
    return lit;
}

std::vector<PanelLine> linesIn(std::span<const TableLine> lines,
                               Vec2 corner,
                               Vec2 opposite) {
    return boxed(lines, &TableLine::line, corner, opposite);
}

}  // namespace twintailor::session
