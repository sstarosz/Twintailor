#pragma once
// Commands on the corners of panels (Commands.h).
//
//   session.run(MoveCorners{.corners = {{front, corner}, {back, other}}, .by = {1, 0}});

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor {
class Document;
struct Result;
}  // namespace twintailor

namespace twintailor::session {

// A corner of a panel, as PanelEdge is an edge of one: instances share their
// source's corner names, so a corner alone does not say whose it is.
struct PanelCorner {
    PanelId panel;
    CornerRef corner;
    friend bool operator==(const PanelCorner&, const PanelCorner&) = default;
};

// Corners, of one panel or of several, moved by as much on the table. On a
// symmetric panel a mirrored corner moves its original, the mirrored way. An
// instance's corner that moves in the source too only follows it. A corner that
// a formula places stays; if all of them do, the command says why. Each corner
// has an adjustment of its own, and keeps being moved by it while nothing comes
// after it but adjustments of other corners (and layers that are off, and a
// mirror applied last); then it gets a new one.
struct MoveCorners {
    static constexpr std::string_view logName = "MoveCorners";

    std::vector<PanelCorner> corners;
    Vec2 by;  // on the table, in cm

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.grows = Grows::WhereDragged}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Corners removed, of one panel or of several. A corner can only go with the
// operation that made it, and only one added as a point is only that corner; a corner
// of a dart takes the dart, with the seam of its legs. Any other is part of a shape,
// and the command says which operation to change instead.
struct DeleteCorners {
    static constexpr std::string_view logName = "DeleteCorners";

    std::vector<PanelCorner> corners;

    // Why these corners cannot go, and the layer to change instead, where there is one.
    struct Refusal {
        std::string why;
        std::optional<OpId> layer{};
    };
    std::optional<Refusal> refusal(const Document& doc) const;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
