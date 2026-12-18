#pragma once
// Commands that add panels like others and remove panels (Commands.h).
//
//   const auto made = session.run(DuplicatePanels{.panels = {front}, .how = Follow::Instance});

#include <cstddef>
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

// How a panel added next to another relates to it: a copy of its own, or
// something that follows the source (an instance, or its mirror image).
// SplitAtMirror is a mirrored instance that takes over the half the source's
// last mirror made: a front drafted as one mirrored panel becomes two fronts.
enum class Follow { Copy, Instance, MirroredInstance, SplitAtMirror };

// A new panel like each of `panels`. A group keeps its shape (mirrored
// instances are laid out as its mirror image), with the middle of its box at
// `at`, or just right of where it is. Copies are sewn to each other as their
// originals are, a dart's legs too (Document::sewAsOriginals); a seam to a panel
// that is not copied is not. Instances are sewn as their sources are,
// as far as there is something to sew them to (Document::sewAsSource). A
// mirrored instance of a panel at one side of the body also stands in space as
// its mirror image across x = 0, if the source has a place there and its anchor
// is at least a quarter of its width from the middle; everything else stands
// where the table has it. This is the new panel's first place: it does not
// follow the source's later moves.
//
// SplitAtMirror switches the source's last mirror off and lays the mirrored
// instance where the mirrored half was, on the table and in space (across
// x = 0, where a front's middle is); the half stays where it was. What was sewn
// to the mirrored half is sewn to the instance, a stretch over both halves in
// two parts; the line of the mirror is sewn to nothing. A source with no mirror
// applied last is refused.
struct DuplicatePanels {
    static constexpr std::string_view logName = "DuplicatePanels";

    std::vector<PanelId> panels;
    Follow how = Follow::Copy;
    std::optional<Vec2> at{};  // on the table

    struct Done {
        std::vector<PanelId> panels;  // the new ones, in the order of their sources
        std::size_t seams = 0;        // how many they were sewn with
    };
    // A split half is where its whole was: it does not grow away from the seams it gave to the instance.
    constexpr ChangeRules rules() const {
        return {.ifItBreaks = IfItBreaks::Allow, .grows = how == Follow::SplitAtMirror ? Grows::WhereDragged : Grows::AwayFromSeams};
    }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Panels removed with what they hold. Whatever used one (an instance, a seam)
// stays and shows a problem.
struct DeletePanels {
    static constexpr std::string_view logName = "DeletePanels";

    std::vector<PanelId> panels;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
