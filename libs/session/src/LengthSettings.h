#pragma once

#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"

namespace twintailor {
class Document;
struct Result;
}  // namespace twintailor

namespace twintailor::session {

// The field that is an edge's length: a SetLength's, or a setting of the
// operation that made the edge (a rectangle's width).
struct LengthSetting {
    OpId operation;
    FieldId field;
};

// What sets the length of `edge` of `panel` now, if anything does. A SetLength
// of the edge wins, the last one of them; else a setting of the shape itself.
// Only a setting that still gives the edge its length counts: when a later
// step (a cut, a dragged corner) changed the edge, nothing sets it.
std::optional<LengthSetting> lengthSetBy(const Document& doc,
                                         const Result& shapes,
                                         PanelId panel,
                                         const EdgeRef& edge);

// The same for the distance between the ends of a line: a SetLineLength of it that still gives the
// line that length, the last one of them.
std::optional<LengthSetting> lineLengthSetBy(const Document& doc,
                                             const Result& shapes,
                                             PanelId panel,
                                             const LineRef& line);

// The layers that give the drawn edge `drawn` a length of its own, but those that are off.
std::vector<OpId> ownLengthsOf(const Document& doc,
                               PanelId panel,
                               const EdgeRef& drawn);

}  // namespace twintailor::session
