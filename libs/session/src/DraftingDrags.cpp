#include "twintailor/session/Drafting.h"

#include <algorithm>
#include <cmath>

#include "twintailor/session/Locks.h"
#include "Drags.h"
#include "DraftingShared.h"

namespace twintailor::session {

Along axisOf(Vec2 by) { return std::abs(by.x) >= std::abs(by.y) ? Along::X : Along::Y; }

Outcome Drafting::on(Session& session, const RotatePanel& g) {
    Outcome outcome;
    if (const Carried* carried = carries(session.document(), g.panel, g.phase))
        taken(session.preview(dragIn(session), TurnPanels{carried->panels, g.angle - carried->angle}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const ScalePanel& g) {
    Outcome outcome;
    const Carried* const carried = carries(session.document(), g.panel, g.phase);
    if (!carried) return outcome;
    if (g.x == 1.0 && g.y == 1.0) {
        // A drag that is where it began has changed nothing: no layer and no undo step.
        if (dragged_) session.cancel(*dragged_);
        dragged_.reset();
    } else {
        taken(session.preview(dragIn(session), ScalePanels{carried->panels, g.x, g.y}), outcome);
    }
    return outcome;
}

// Carrying or turning a panel in space only places it: its shape stays, and a draped panel takes its drape along.
Outcome Drafting::on(Session& session, const MoveInSpace& g) {
    Outcome outcome;
    if (carries(session.document(), g.panel, g.phase)) taken(session.preview(dragIn(session), MovePanelInSpace{g.panel, g.by}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const TurnInSpace& g) {
    Outcome outcome;
    if (carries(session.document(), g.panel, g.phase))
        taken(session.preview(dragIn(session), TurnPanelInSpace{g.panel, g.axis, g.degrees, g.about}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const MovePanel& g) {
    Outcome outcome;
    // A move says where the panel is to be, so one that was not seen to begin can start here.
    if (const Carried* carried = carries(session.document(), g.panel, carrying(g.panel) ? g.phase : DragPhase::Begin))
        taken(session.preview(dragIn(session), MovePanels{carried->panels, g.at - carried->at}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const MoveCorner& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    // Dragging a selected corner moves the whole selection; dragging any
    // other corner selects just that one.
    const PanelCorner held{g.panel, g.corner};
    if (g.phase == DragPhase::Begin) {
        std::vector<PanelCorner> chosen = selection.corners;
        show(doc, g.panel);  // may let the corners go
        if (!std::ranges::contains(chosen, held)) chosen = {held};
        selection.corners = std::move(chosen);
    }
    const std::vector<PanelCorner> grabbed = std::ranges::contains(selection.corners, held) ? selection.corners : std::vector<PanelCorner>{held};

    if (g.phase == DragPhase::Begin) {
        const auto movable = movableCorners(session.document(), session.editor().shapes(), grabbed, Vec2{});
        draggingCorners_ = movable.has_value();
        if (!movable) outcome.notice = movable.error();  // a formula places them
    }
    if (!draggingCorners_) return outcome;
    // Held to one axis, the other coordinate is not moved at all, whatever the pointer does.
    const Vec2 by{g.along == Along::Y ? 0.0 : g.by.x, g.along == Along::X ? 0.0 : g.by.y};
    // Refused, for instance, for the only point of a whole circle.
    taken(session.preview(dragIn(session), MoveCorners{.corners = grabbed, .by = by}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const MoveHandle& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    if (g.phase == DragPhase::Begin) {
        const std::string why = handleLock(doc, g.panel, g.edge, g.endHandle);
        draggingHandle_ = why.empty();
        outcome.notice = why;
    }
    if (!draggingHandle_) return outcome;
    taken(session.preview(dragIn(session), MoveCurveHandle{g.panel, g.edge, g.endHandle, g.by}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const MoveLineBend& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    if (g.phase == DragPhase::Begin) {
        // Whether it can be bent at all: drawn by the Line tool, and not by a formula.
        const LineBetween* between = doc.contains(g.line.op) ? std::get_if<LineBetween>(&doc.get(g.line.op)) : nullptr;
        const bool formula = between && !asNumber(between->bulge);
        draggingHandle_ = between && !formula;
        if (!between) outcome.notice = "This line was drawn by another layer, so it stays straight.";
        if (formula) outcome.notice = "Locked: this line's bulge comes from a formula. Change the formula in its layer.";
    }
    if (!draggingHandle_) return outcome;
    taken(session.preview(dragIn(session), BendLine{g.panel, g.line, inOwn(doc, g.panel, g.to)}), outcome);
    return outcome;
}

} // namespace twintailor::session
