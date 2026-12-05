#pragma once
// Commands on a panel's layers (Commands.h).
//
//   session.run(SwitchLayer{layer, false});

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/ChangeRules.h"
#include "twintailor/session/Offers.h"

namespace twintailor::session {

// A layer added at the end of a panel's, as the list offers it (Offers.h): it
// hands back the layer, and what it still needs to have chosen (SetReference).
// Until then it shows a problem.
struct AddLayer {
    static constexpr std::string_view logName = "AddLayer";

    PanelId panel;
    Offer offer{};

    using Done = Added;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A layer removed. What used something it made shows a problem.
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

// What a layer uses (an edge, a corner, a line, a panel) set to another.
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

// Which way knife pleats are turned, or that they are box pleats. Refused, with why,
// where pleats of that kind do not fit.
struct SetPleatKind {
    static constexpr std::string_view logName = "SetPleatKind";

    OpRef<Pleats> layer;
    Pleats::Kind kind{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Whether knife pleats end where their last pleat's cloth comes out under its fold, at a side,
// so that a panel sewn there goes on from under the fold. Refused, with why, for box pleats and
// where a side is not square to the pleated edge.
struct SetSidesUnderFolds {
    static constexpr std::string_view logName = "SetSidesUnderFolds";

    OpRef<Pleats> layer;
    bool underFolds = false;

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

// Whether an instance is the mirror image of its source.
struct SetInstanceMirrored {
    static constexpr std::string_view logName = "SetInstanceMirrored";

    OpRef<Instance> layer;
    bool mirrored{};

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
