#pragma once
// Private to the library: what the files of Drafting share.
//
//   if (!taken(session.run(command), outcome)) return outcome;  // the outcome says why not

#include <expected>
#include <string>
#include <utility>
#include <vector>

#include "twintailor/core/Drawing.h"
#include "twintailor/session/Drafting.h"

namespace twintailor::session {

// The outcome of something that cannot be done: why, in words.
inline void refuse(Outcome& outcome, std::string why) {
    outcome.notice = std::move(why);
    outcome.refused = true;
}

// Whether a change was taken; on refusal the outcome says why.
template <class Done>
bool taken(const std::expected<Done, std::string>& done, Outcome& outcome) {
    if (done) return true;
    refuse(outcome, "Not changed: " + done.error());
    return false;
}

// A place on the table as the panel's own coordinates have it.
inline Vec2 inOwn(const Document& doc, PanelId panel, Vec2 onTable) {
    const Panel& shown = doc.get(panel);
    return turned(onTable - shown.at, -shown.angle);
}

// The selected panels in the document's order; only those that are still there.
std::vector<PanelId> selectedInOrder(const Document& doc, const Drafting::Selection& selection);

} // namespace twintailor::session
