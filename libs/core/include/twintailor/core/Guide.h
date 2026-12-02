#pragma once
// A construction line: a line across panels, level or upright, at a distance from the
// panel's own top, bottom, left or right as the panel starts, or from another guide, where
// a pattern is drafted. Its distance is a number or a formula, so it moves with a
// parameter and what hangs on it moves too. The document holds it (Document::add) and it
// is on the panels it was made on, so that a front and a back share one hip line. It is
// drawn dashed on the table with its name; it cuts nothing and is not in the cloth.
//
//   const GuideId hip = doc.add(Guide{.name = "hip", .distance = 20_cm, .panels = {front, back}});
//   const GuideId knee = doc.add(Guide{.name = "knee", .from = hip, .distance = leg / 2, .panels = {front, back}});
//
// Level: the distance is down from the top, up from the bottom, or down from another level
// guide. Upright: the distance is right from the left, left from the right, or right from
// another upright guide.

#include <string>
#include <variant>
#include <vector>

#include "twintailor/core/Expr.h"
#include "twintailor/core/Ids.h"

namespace twintailor {

enum class GuideDirection { Level, Upright };

// A side of a panel's box, as the panel starts: its first shape's.
enum class PanelSide { Top, Bottom, Left, Right };

struct Guide {
    std::string name;  // display label
    GuideDirection direction = GuideDirection::Level;
    std::variant<PanelSide, GuideId> from = PanelSide::Top;
    Expr distance;
    std::vector<PanelId> panels{};  // where it is drawn and used
};

} // namespace twintailor
