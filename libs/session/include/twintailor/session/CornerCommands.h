#pragma once
// Commands on the corners of a panel (Commands.h).
//
//   session.run(MoveCorners{.panel = front, .corners = {corner}, .by = {1, 0}});

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Math.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor::session {

// Corners of a panel moved by as much, on the table. On a symmetric panel a
// mirrored corner moves its original, the mirrored way. A corner that a
// formula places stays; if all of them do, the command says why. Each corner
// has an adjustment of its own, and keeps being moved by it while nothing comes
// after it but adjustments of other corners (and layers that are off, and a
// mirror applied last); then it gets a new one.
struct MoveCorners {
    static constexpr std::string_view logName = "MoveCorners";

    PanelId panel;
    std::vector<CornerRef> corners;
    Vec2 by;  // on the table, in cm

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.grows = Grows::WhereDragged}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Corners removed from a panel. A corner can only go with the operation that
// made it, and only one added as a point is only that corner: any other is part
// of a shape, and the command says which operation to change instead.
struct DeleteCorners {
    static constexpr std::string_view logName = "DeleteCorners";

    PanelId panel;
    std::vector<CornerRef> corners;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
