#pragma once
// An edit, and what a command says of how it may change the document (Commands.h).
//
//   static constexpr ChangeRules rules() { return {.grows = Grows::WhereDragged}; }

#include <cstdint>

namespace twintailor::session {

// An edit that was begun (Session::begin): what is run in it is one undo step.
struct Edit {
    std::uint64_t number = 0;
    friend bool operator==(const Edit&, const Edit&) = default;
};

// What a change may do to the document's problems.
enum class IfItBreaks {
    Refuse,  // a change that breaks something that works, or adds a problem, is not made
    Allow,   // made anyway: adding or removing things, where a problem is the honest result
};

// What a change touches. Moving a panel on the table or in space, or putting on
// another avatar, changes no outline, so the outlines are not evaluated again.
enum class Touches { Shapes, PlacementOnly };

// Which way a panel grows when a change reshapes it.
enum class Grows {
    // Its sewn edges stay where they are, on the table and in space: a field or
    // a formula made a skirt longer, and it grows at the hem.
    AwayFromSeams,
    // Exactly as dragged: the panel's own coordinates stay put, on the table
    // and in space, so the corner under the mouse follows the mouse.
    WhereDragged,
    // For a length typed on the table: a panel without seams stays as
    // WhereDragged, so the end of the edge that is kept stays where it is on the
    // screen; a sewn panel grows away from its seams.
    InPlaceUnlessSewn,
};

struct ChangeRules {
    IfItBreaks ifItBreaks = IfItBreaks::Refuse;
    Touches touches = Touches::Shapes;
    Grows grows = Grows::AwayFromSeams;
};

// What a command hands back when there is nothing to tell.
struct Nothing {};

} // namespace twintailor::session
