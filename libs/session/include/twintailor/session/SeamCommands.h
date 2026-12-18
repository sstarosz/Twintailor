#pragma once
// Commands that sew (Commands.h).
//
//   session.run(AddSeam{Seam::between({front, rect.right()}, {back, other.left()})});

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor {
struct Result;
}  // namespace twintailor

namespace twintailor::session {

// Stretches sewn to stretches. Refused if a seam sews them so already, either
// side first, whether it is on or off.
struct AddSeam {
    static constexpr std::string_view logName = "AddSeam";

    Seam seam;

    struct Done {
        SeamId seam;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A seam changed as a whole: what it sews and which way, as one undo step (a
// stretch turned round, an end moved, a side given another edge). Whether it is
// on and how far it folds the cloth stay. Refused if another seam sews the same already.
struct SetSeam {
    static constexpr std::string_view logName = "SetSeam";

    SeamId seam;
    Seam value;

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

// How a seam folds the cloth, each number that is given: how far (Seam::fold), in degrees, 180 right back
// towards the front, -180 towards the back, 0 not at all; how many degrees less at its lower end
// (Seam::opens); and how firmly (Seam::hold), from 0 to 1. Refused past a half turn, or past 0 and 1; a
// number that was pulled stops at the limit instead.
struct FoldSeam {
    static constexpr std::string_view logName = "FoldSeam";

    SeamId seam;
    std::optional<double> degrees{};
    std::optional<double> opens{};
    std::optional<double> hold{};
    bool pulled = false;  // as SetField::pulled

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
// after its instance (Document::sewAsSource). Panels that follow none are left,
// and so is an instance's edge sewn to something else already (Done::left).
// Refused, saying why, if there is nothing to add and nothing was left out.
struct SewInstances {
    static constexpr std::string_view logName = "SewInstances";

    std::vector<PanelId> instances;

    struct Done {
        std::size_t seams = 0;  // how many were added
        std::size_t left = 0;   // how many were not, as the instance's edge is sewn to something else
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
