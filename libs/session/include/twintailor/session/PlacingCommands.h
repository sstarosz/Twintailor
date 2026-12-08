#pragma once
// Commands that move, turn and scale panels, on the table and in space (Commands.h).
//
//   session.run(TurnPanels{{front, back}, 90.0});

#include <expected>
#include <optional>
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

// Panels moved on the table, each by as much. Their places in space stay.
struct MovePanels {
    static constexpr std::string_view logName = "MovePanels";

    std::vector<PanelId> panels;
    Vec2 by;  // in cm

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Panels turned on the table by as many degrees, about their middle
// (middleOfPanels).
struct TurnPanels {
    static constexpr std::string_view logName = "TurnPanels";

    std::vector<PanelId> panels;
    double degrees;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Panels made as many times as big, along each one's own x and y: 1 is as it
// is. What changes depends on the panel:
//   - a Scale layer at its end, if one is there and holds plain numbers (a layer
//     the user added stays the one that is changed);
//   - else the lengths of its starting shape, if that is a Rect, a Circle or a
//     RingSector whose lengths are plain numbers (so no layer is added);
//   - else a new Scale layer at the end (a formula that sets a length is never
//     overwritten, and an Instance has no lengths of its own).
// A Scale layer set by a formula refuses the command and says where to change it.
// Whichever way, the middle of a single panel's own box stays where it was on
// the table (the panel's place moves to keep it there) and in space (its anchor
// moves by as much as that middle moved in the panel's own coordinates).
// Several panels are scaled evenly (x and y the same): on the table about the
// middle of the group (middleOfPanels), each panel's middle moving away from it
// by as much; in space each about its own place.
struct ScalePanels {
    static constexpr std::string_view logName = "ScalePanels";

    std::vector<PanelId> panels;
    double x = 1.0, y = 1.0;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.grows = Grows::WhereDragged}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A panel carried through space, by as much in cm. One without a place of its
// own starts from where the table has it. Its shape stays.
struct MovePanelInSpace {
    static constexpr std::string_view logName = "MovePanelInSpace";

    PanelId panel;
    Vec3 by;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A panel turned in space: about which axis, how many degrees
// (counter-clockwise looking down the axis), about an axis through `about`,
// else through its anchor. It starts as MovePanelInSpace does.
struct TurnPanelInSpace {
    static constexpr std::string_view logName = "TurnPanelInSpace";

    PanelId panel;
    Vec3 axis;
    double degrees{};
    std::optional<Vec3> about{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A panel's place in space given up, so that it gets one again from where the
// table has it now (sim::firstPlace). Its anchor is kept.
struct PlaceFromTable {
    static constexpr std::string_view logName = "PlaceFromTable";

    PanelId panel;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.touches = Touches::PlacementOnly}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
