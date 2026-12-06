#pragma once
// Why a change was refused, and where it is: what a window shows beside the thing it is about (a card's
// field, an edge or corner on the table, a field in the Attribute Editor) as well as in the status line.
// The editor keeps the problem of the last change it refused until the next change, undo or redo.
//
//   if (const std::optional<Problem> problem = session.problem()) {
//       say(problem->sentence);
//       if (problem->edge) table.showProblem(*problem);  // beside problem->edge
//   }

#include <optional>
#include <string>

#include "twintailor/core/Ids.h"

namespace twintailor::session {

struct Problem {
    std::string sentence;  // whole sentences, with what to do next: what run() gave back
    // What it is about, as far as it is known: the layer that has the problem, the number of it that mends
    // it, and the edge or corner that layer works on.
    std::optional<PanelId> panel{};
    std::optional<OpId> layer{};
    std::optional<FieldId> field{};
    std::optional<EdgeRef> edge{};
    std::optional<CornerRef> corner{};
};

} // namespace twintailor::session
