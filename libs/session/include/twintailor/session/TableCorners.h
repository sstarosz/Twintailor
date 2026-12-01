#pragma once
// The corners as they lie on the table, and which of them a click or a box takes.
//
//   const std::vector<TableCorner> corners = tableCorners(doc, shapes);
//   if (const std::optional<TableCorner> one = cornerAt(corners, pointer, reach)) drafting.handle(session, SelectCorners{one->panel, {one->corner}, Pick::Replace});

#include <optional>
#include <span>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Math.h"

namespace twintailor::session {

// A corner of a panel where the table has it.
struct TableCorner {
    PanelId panel;
    CornerRef corner;
    Vec2 at;
    friend bool operator==(const TableCorner&, const TableCorner&) = default;
};

// Every corner, panel by panel.
std::vector<TableCorner> tableCorners(const Document& doc, const Result& shapes);

// The corner a click at `at` takes: the nearest within `reach` cm. Of corners at
// one place, as where panels touch, the one of the `chosen` panel.
std::optional<TableCorner> cornerAt(std::span<const TableCorner> corners, Vec2 at, double reach, std::optional<PanelId> chosen = {});

// The corners a box between two opposite corners takes, all of one panel, since
// corners are selected on one at a time: the `chosen` panel if it has any inside,
// else the one with the most.
std::vector<TableCorner> cornersIn(std::span<const TableCorner> corners, Vec2 corner, Vec2 opposite, std::optional<PanelId> chosen = {});

} // namespace twintailor::session
