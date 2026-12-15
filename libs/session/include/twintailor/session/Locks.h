#pragma once
// What may be dragged on the table. Anything driven by a formula is locked:
// it is changed through its formula, not by dragging.
//
//   if (std::string why = cornerLock(doc, shapes, panel, corner); !why.empty()) say(why);
//   const std::vector<std::string> locks = cornerLocks(doc, shapes, panel);  // one for each corner drawn
//   if (std::optional<std::string> why = bulgeLock(doc, panel, edge)) ...  // the edge has a bulge to drag

#include <optional>
#include <string>
#include <vector>

#include "twintailor/core/Ids.h"

namespace twintailor {
class Document;
struct Result;
}  // namespace twintailor

namespace twintailor::session {

// Why a corner can't be dragged; empty if it can. `shapes` are the outlines as
// they are now: they tell which corners are the ends of an edge whose length a
// formula sets, and whether that formula is the one in force.
std::string cornerLock(const Document& doc, const Result& shapes, PanelId panel, const CornerRef& corner);

// The same for every corner of the panel's outline, in the order of `shapes[panel].vertices`: what
// is asked of the whole panel is asked once, not once for each corner.
std::vector<std::string> cornerLocks(const Document& doc, const Result& shapes, PanelId panel);

// Why a free curve's handle can't be dragged; empty if it can.
std::string handleLock(const Document& doc, PanelId panel, const EdgeRef& edge, bool endHandle);

// Why the circle in the middle of an edge an arc layer bends can't be dragged; empty if it can. None
// when no arc layer of this panel bends it, and it has no such circle.
std::optional<std::string> bulgeLock(const Document& doc, PanelId panel, const EdgeRef& edge);

} // namespace twintailor::session
