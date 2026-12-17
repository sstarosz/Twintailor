#pragma once
// The edges as they lie on the table, and the lines inside the panels, and which of them a click or a box
// takes.
//
//   const std::vector<TableEdge> edges = tableEdges(doc, shapes);
//   if (const std::optional<PanelEdge> edge = edgeAt(edges, pointer, reach)) drafting.handle(session, SelectEdges{{*edge}});
//   const std::vector<TableLine> lines = tableLines(doc, shapes);
//   if (const std::optional<PanelLine> line = lineAt(lines, pointer, reach)) drafting.handle(session, SelectEdges{.lines = {*line}});
//   const LitByLayer lit = litBy(doc, shapes, pointedLayer);  // drawn lit on the table

#include <optional>
#include <span>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/session/TableCorners.h"

namespace twintailor {
class Document;
struct Result;
}  // namespace twintailor

namespace twintailor::session {

// An edge of a panel where the table has it, as points from its start to its end.
struct TableEdge {
    PanelEdge side;
    std::vector<Vec2> along;
    friend bool operator==(const TableEdge&, const TableEdge&) = default;
};

// Every edge of the cloth, panel by panel; a whole ring's closing slit is not one.
std::vector<TableEdge> tableEdges(const Document& doc, const Result& shapes);

// The edge a click at `at` takes: the nearest within `reach` cm.
std::optional<PanelEdge> edgeAt(std::span<const TableEdge> edges, Vec2 at, double reach);

// The edges a box between two opposite corners takes: those it holds or crosses.
std::vector<PanelEdge> edgesIn(std::span<const TableEdge> edges, Vec2 corner, Vec2 opposite);

// A line inside a panel where the table has it, as points from its start to its end: one a layer drew, or
// a fold of a pleat, visible or inner, as far as the panel has it.
struct TableLine {
    PanelLine line;
    std::vector<Vec2> along;
    friend bool operator==(const TableLine&, const TableLine&) = default;
};

// Every line inside every panel, panel by panel.
std::vector<TableLine> tableLines(const Document& doc, const Result& shapes);

// The line a click at `at` takes: the nearest within `reach` cm.
std::optional<PanelLine> lineAt(std::span<const TableLine> lines, Vec2 at, double reach);

// The lines a box between two opposite corners takes: those it holds or crosses.
std::vector<PanelLine> linesIn(std::span<const TableLine> lines, Vec2 corner, Vec2 opposite);

// What a layer does, where the table has it, lit while the layer is pointed at in the Attribute Editor: the
// edges, lines and corners of its panel that it made, that came through it (as a mirror's other half does), or
// that it refers to (the corner an Adjust point moves, the edge a Curve bends). A layer that names none of them,
// as Scale, works on the whole panel: every edge of it. Empty for a layer that is unknown.
struct LitByLayer {
    std::vector<TableEdge> edges;
    std::vector<TableLine> lines;
    std::vector<TableCorner> corners;
};
LitByLayer litBy(const Document& doc, const Result& shapes, OpId layer);

} // namespace twintailor::session
