#pragma once
// Commands on construction lines (Commands.h, core/Guide.h): one undo step each. A guide that cannot
// be placed is shown with why, not refused, so none of them is refused for that.
//
//   const auto made = session.run(AddGuide{.panels = {front, back}, .distance = Expr(20_cm)});
//   session.run(SetGuide{made->guide, Guide{.name = "hip", .distance = Expr(22_cm), .panels = {front, back}}});

#include <expected>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor::session {

// A new guide on these panels, named "guide1" and on if no name is given. Level hangs from the
// top of each panel, upright from its left, unless it hangs on another guide.
struct AddGuide {
    static constexpr std::string_view logName = "AddGuide";

    std::vector<PanelId> panels;
    Expr distance;
    GuideDirection direction = GuideDirection::Level;
    std::variant<PanelSide, GuideId> from = PanelSide::Top;
    std::string name{};

    struct Done {
        GuideId guide;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A guide changed whole: moved (its distance), renamed, hung on something else, or put on other panels.
// A name must be one that no other guide has.
struct SetGuide {
    static constexpr std::string_view logName = "SetGuide";

    GuideId guide;
    Guide value;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A guide taken by its line on one panel and dragged to where the pointer is on the table: its
// distance becomes whatever puts the line there, to a tenth of a centimetre. Refused where a formula
// gives the distance, and where the guide is not on that panel.
struct MoveGuide {
    static constexpr std::string_view logName = "MoveGuide";

    GuideId guide;
    PanelId panel;
    Vec2 to;  // on the table

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A guide removed. What hung on it is shown as hanging on nothing.
struct RemoveGuide {
    static constexpr std::string_view logName = "RemoveGuide";

    GuideId guide;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
