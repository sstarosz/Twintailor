#pragma once
// The guides as they lie on the table: each on every panel it is on, turned and moved as the panel is,
// with the words that go beside it, and which of them a click takes.
//
//   const std::vector<TableGuide> guides = tableGuides(doc, shapes);
//   if (const std::optional<TableGuide> guide = guideAt(guides, pointer, reach)) drafting.handle(session, ...);

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Math.h"

namespace twintailor::session {

struct TableGuide {
    GuideId guide;
    PanelId panel;
    Vec2 start, end;    // on the table
    std::string label;  // its name and how far it is: "knee  25 cm"
    friend bool operator==(const TableGuide&, const TableGuide&) = default;
};

// Every guide on every panel it could be placed on, in the document's order. One that cannot be placed is not there.
std::vector<TableGuide> tableGuides(const Document& doc, const Result& shapes);

// The guide a click at `at` takes, within `reach` cm: the nearest to it. A line is taken along its length, not beyond its ends.
std::optional<TableGuide> guideAt(std::span<const TableGuide> guides, Vec2 at, double reach);

} // namespace twintailor::session
