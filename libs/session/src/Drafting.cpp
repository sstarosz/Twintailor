#include "twintailor/session/Drafting.h"

#include <algorithm>
#include <concepts>

#include "DraftingShared.h"

namespace twintailor::session {

namespace {

// Where a refused gesture's trouble is: what the gesture was on, else what the session knows of the refusal.
Problem refusedAt(const Session& session, const Gesture& gesture, const std::string& notice) {
    Problem problem{.sentence = notice};
    if (const std::optional<Problem> known = session.problem(); known && notice.contains(known->sentence)) {
        problem = *known;
        problem.sentence = notice;
    }
    std::visit(
        [&](const auto& g) {
            if constexpr (requires { g.panel; }) problem.panel = g.panel;
            if constexpr (requires { { g.edge } -> std::convertible_to<EdgeRef>; }) {
                problem.edge = g.edge;
                problem.corner.reset();
            }
            if constexpr (requires { { g.corner } -> std::convertible_to<CornerRef>; }) {
                problem.corner = g.corner;
                problem.edge.reset();
            }
        },
        gesture);
    return problem;
}

} // namespace

Outcome Drafting::handle(Session& session, const Gesture& gesture) {
    Outcome outcome = std::visit(
        [&](const auto& g) {
            if constexpr (requires { g.phase; }) {
                // Each drag is an edit of its own, from its beginning to its end.
                if (g.phase == DragPhase::Begin) dragged_.reset();
                // One whose edit something else ended is over until the mouse is pressed again: the rest of
                // it, said from where it began, would be done on top of what it has done already.
                Outcome done;
                if (!dragged_ || session.editing(*dragged_)) done = on(session, g);
                if (g.phase == DragPhase::End) endDrag(session);
                return done;
            } else {
                return on(session, g);
            }
        },
        gesture);
    if (selection.panel) selection.seams.clear(), selection.edges.clear();  // whatever selected a panel lets go of them
    if (outcome.refused) outcome.problem = refusedAt(session, gesture, outcome.notice);
    return outcome;
}

Outcome Drafting::on(Session& session, const CancelDrag&) {
    // The edit stays in hand though it is over: the rest of the drag finds it ended (handle).
    if (dragged_) session.cancel(*dragged_);
    carried_.reset();
    draggingCorners_ = false;
    draggingHandle_ = false;
    along_.clear();
    return {};
}

Edit Drafting::dragIn(Session& session) {
    if (!dragged_) dragged_ = session.begin();
    return *dragged_;
}

void Drafting::endDrag(Session& session) {
    if (dragged_) session.commit(*dragged_);
    dragged_.reset();
    carried_.reset();
    draggingCorners_ = false;
    draggingHandle_ = false;
}

Edit Drafting::typingIn(Session& session) {
    if (!typed_ || !session.editing(*typed_)) typed_ = session.begin();
    return *typed_;
}

void Drafting::commitTyping(Session& session) {
    if (typed_) session.commit(*typed_);
    typed_.reset();
}

void Drafting::cancelTyping(Session& session) {
    if (typed_) session.cancel(*typed_);
    typed_.reset();
}

const Drafting::Carried* Drafting::carries(const Document& doc, PanelId panel, DragPhase phase) {
    if (!doc.contains(panel)) return nullptr;
    if (phase == DragPhase::Begin) {
        const Panel& placed = doc.get(panel);
        std::vector<PanelId> panels = selection.has(panel) ? selectedInOrder(doc, selection) : std::vector<PanelId>{panel};
        carried_ = Carried{panel, std::move(panels), placed.at, placed.angle};
    }
    if (!carried_ || carried_->grabbed != panel) return nullptr;
    std::erase_if(carried_->panels, [&](PanelId one) { return !doc.contains(one); });
    return &*carried_;
}

void Drafting::forget(const Document& doc) {
    draggingCorners_ = false;
    draggingHandle_ = false;
    carried_.reset();
    selection.corners.clear();
    letGoOfABarePanel();
    for (const PanelId gone : selection.panels())
        if (!doc.contains(gone)) drop(gone);
    std::erase_if(selection.seams, [&](SeamId seam) { return !doc.contains(seam); });
    std::erase_if(selection.edges, [&](const PanelEdge& edge) { return !doc.contains(edge.panel); });
    if (clothSpot && !doc.contains(clothSpot->panel)) clothSpot.reset();
}

} // namespace twintailor::session
