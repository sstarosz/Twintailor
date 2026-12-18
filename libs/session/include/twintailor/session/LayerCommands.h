#pragma once
// Commands on a panel's layers (Commands.h).
//
//   session.run(SwitchLayer{layer, false});

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Operations.h"
#include "twintailor/session/ChangeRules.h"
#include "twintailor/session/Offers.h"

namespace twintailor {
class Document;
struct Result;
}  // namespace twintailor

namespace twintailor::session {

// A layer added at the end of a panel's, as the list offers it (Offers.h): it
// hands back the layer, and what it still needs to have chosen (SetReference).
// Until then it shows a problem.
struct AddLayer {
    static constexpr std::string_view logName = "AddLayer";

    PanelId panel;
    Offer offer{};

    using Done = Added;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Unfinished}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A layer removed. What used something it made shows a problem; a dart goes with the seam
// that sews its legs to each other.
struct RemoveLayer {
    static constexpr std::string_view logName = "RemoveLayer";

    OpId layer;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A layer switched on or off: one that is off stays, and is skipped.
struct SwitchLayer {
    static constexpr std::string_view logName = "SwitchLayer";

    OpId layer;
    bool on{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A layer named for what it is for ("neck point"), shown on its card and where it is used: "Point of
// 3. neck point". Spaces around it are dropped; nothing typed gives it back its kind's name.
struct RenameLayer {
    static constexpr std::string_view logName = "RenameLayer";

    OpId layer;
    std::string name;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A layer moved to place `to` among its panel's layers, the oldest being 0. The
// starting shape stays first.
struct MoveLayer {
    static constexpr std::string_view logName = "MoveLayer";

    OpId layer;
    std::size_t to{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// What a layer uses (an edge, a corner, a line, a panel) set to another. The first edge chosen for a
// Set length from the list gives it that edge's own length; for a free curve from the list, handles
// where they can be seen, as the Curve tool gives.
struct SetReference {
    static constexpr std::string_view logName = "SetReference";

    OpId layer;
    ReferenceId reference;  // from references(doc.get(layer))
    Reference value;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Which side of its line a cut keeps.
struct SetCutSide {
    static constexpr std::string_view logName = "SetCutSide";

    OpRef<Cut> layer;
    Cut::Side keep{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// How a Point layer's place on its edge is measured: in cm from the edge's start or its end, or as a
// share of it. The point stays where it is: its place is counted over. Refused, with why, where a
// formula gives the place: there is no number to count over.
struct SetPointMeasure {
    static constexpr std::string_view logName = "SetPointMeasure";

    OpRef<AddPoint> layer;
    AddPoint::Measured measured{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Which way knife pleats are turned, or that they are box pleats or inverted ones. Refused, with why,
// where pleats of that kind do not fit.
struct SetPleatKind {
    static constexpr std::string_view logName = "SetPleatKind";

    OpRef<Pleats> layer;
    Pleats::Kind kind{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Whether a dart's legs are straight, concave or convex. Made concave, a bow that is a plain number and
// more than legs of this dart can bow without crossing is made the most they can, to a hundredth of a cm.
struct SetDartLegs {
    static constexpr std::string_view logName = "SetDartLegs";

    OpRef<Dart> layer;
    Dart::Legs legs{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Whether a mirror is applied after every other layer of its panel.
struct SetMirrorLast {
    static constexpr std::string_view logName = "SetMirrorLast";

    OpRef<Mirror> layer;
    bool last{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Whether an instance is the mirror image of its source, and whether it is an exact copy of it.
struct SetInstance {
    static constexpr std::string_view logName = "SetInstance";

    OpRef<Instance> layer;
    bool mirrored{};
    bool exact{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Every formula of a panel's layers replaced by the number it comes to. Refused,
// saying so, when there is none.
struct BakePanel {
    static constexpr std::string_view logName = "BakePanel";

    PanelId panel;

    struct Done {
        std::size_t replaced = 0;
    };
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
