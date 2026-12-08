#pragma once
// The edges as they lie on the table, and which of them a click or a box takes.
//
//   const std::vector<TableEdge> edges = tableEdges(doc, shapes);
//   if (const std::optional<PanelEdge> edge = edgeAt(edges, pointer, reach)) drafting.handle(session, SelectEdges{{*edge}});

#include <optional>
#include <span>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"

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

} // namespace twintailor::session
