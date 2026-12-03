#pragma once
// Commands that sew (Commands.h).
//
//   session.run(AddSeam{Seam::between({front, rect.right()}, {back, other.left()})});

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor::session {

// Edges sewn to edges. Refused if they are sewn together already, either way
// round, by a seam that is on or off; if an edge is on it twice; and if it has
// several edges on a side and one of them has another seam.
struct AddSeam {
    static constexpr std::string_view logName = "AddSeam";

    Seam seam;

    struct Done {
        SeamId seam;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Whether a seam sews start to start (Seam::reversed), which twists the two
// pieces against each other.
struct SetSeamReversed {
    static constexpr std::string_view logName = "SetSeamReversed";

    SeamId seam;
    bool reversed{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A seam switched on or off (Seam::on).
struct SwitchSeam {
    static constexpr std::string_view logName = "SwitchSeam";

    SeamId seam;
    bool on{};

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

struct RemoveSeam {
    static constexpr std::string_view logName = "RemoveSeam";

    SeamId seam;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Instances sewn as the panels they follow are sewn, for seams made on a source
// after its instance (Document::sewAsSource). Panels that follow none are left.
// Refused, saying why, if there is nothing to add.
struct SewInstances {
    static constexpr std::string_view logName = "SewInstances";

    std::vector<PanelId> instances;

    struct Done {
        std::size_t seams = 0;  // how many were added
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
