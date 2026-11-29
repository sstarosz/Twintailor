#pragma once
// Private to the library: what a drag of corners and handles comes to, and other
// questions that the commands and Drafting share.
//
//   const auto moving = movableCorners(doc, shapes, panel, corners, {1.0, 0.0});
//   if (!moving) say(moving.error());  // a formula places them

#include <expected>
#include <optional>
#include <string>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Math.h"

namespace twintailor::session {

struct MovingCorner {
    CornerRef corner;  // the drawn original that moves
    Vec2 by;           // in the panel's own coordinates
};

// The corners that move when `corners` are dragged by `own` (in the panel's own
// coordinates): their drawn originals, each once, without those a formula
// places. With none left, why (empty if there was no such corner).
std::expected<std::vector<MovingCorner>, std::string> movableCorners(const Document& doc, const Result& shapes, PanelId panel,
                                                                     const std::vector<CornerRef>& corners, Vec2 own);

// The free-curve operation in `panel` whose handles shape `edge`, if one is
// switched on. A curve that comes from another panel (through an instance) or
// from the other side of a mirror has none here.
std::optional<OpRef<Bezier>> curveOf(const Document& doc, PanelId panel, const EdgeRef& edge);

// Whether the document has a panel of this name.
bool panelNamed(const Document& doc, const std::string& name);

} // namespace twintailor::session
