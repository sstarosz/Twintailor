#include "twintailor/session/Drafting.h"

#include "Drags.h"
#include "DraftingShared.h"
#include "Symmetry.h"

namespace twintailor::session {

bool sewsReversed(double aAlong, double bAlong) { return (aAlong < 0.5) == (bAlong < 0.5); }

Outcome Drafting::on(Session& session, const SewEdges& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.a.panel) || !doc.contains(g.b.panel)) return outcome;
    const Seam seam{.a = g.a, .b = g.b, .reversed = sewsReversed(g.aAlong, g.bAlong)};
    const bool wereSelected = picked(g.a.panel, g.a.edge) && picked(g.b.panel, g.b.edge);
    if (const auto sewn = session.run(AddSeam{seam}); !sewn) refuse(outcome, sewn.error());
    else if (wereSelected) {
        selection.edges.clear();  // the seam is what is there now
        outcome.notice = "Sewn. If the wrong ends meet, press 4, click the seam and twist it on its card.";
    }
    return outcome;
}

void Drafting::draw(Session& session, const AddPanel& command, Outcome& outcome) {
    const auto made = session.run(command);
    if (taken(made, outcome)) selection = {made->panel, {}, {}};
}

Outcome Drafting::on(Session& session, const DrawRect& g) {
    Outcome outcome;
    tool = Tool::Select;
    draw(session, AddPanel{.shape = Rect{.width = Expr(g.width), .height = Expr(g.height)}, .at = g.at}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const DrawCircle& g) {
    Outcome outcome;
    tool = Tool::Select;
    draw(session, AddPanel{.shape = Circle{.radius = Expr(g.radius)}, .at = g.centre}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const PlaceRing& g) {
    Outcome outcome;
    tool = Tool::Select;
    draw(session, AddPanel{.shape = RingSector{.innerLength = 70_cm, .sweep = 180_deg, .depth = 60_cm}, .at = g.centre}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const BendEdge& g) {
    Outcome outcome;
    tool = Tool::Select;  // so the handles can be dragged straight away
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    const bool wasSelected = picked(g.panel, g.edge);
    const EdgeRef drawn = drawnSide(doc, g.panel, g.edge).edge;
    // A free curve already shows its handles.
    const bool bends = !curveOf(doc, g.panel, drawn) && session.editor().shapes()[g.panel].contains(drawn);
    if (bends && !taken(session.run(CurveEdge{g.panel, g.edge}), outcome)) return outcome;
    enter(SelectionMode::Panel);  // the mode that has the handles
    show(session.document(), g.panel);
    if (wasSelected) outcome.notice = "Drag the curve's handles to shape it.";
    return outcome;
}

Outcome Drafting::on(Session& session, const AddPointOn& g) {
    Outcome outcome;
    tool = Tool::Select;                                              // to drag the new corner straight away,
    if (mode_ != SelectionMode::Corner) enter(SelectionMode::Panel);  // in a mode that has corners
    const auto added = session.run(AddCorner{g.panel, {g.at.edge, Expr(g.at.along)}});
    if (!taken(added, outcome)) return outcome;
    show(session.document(), g.panel);
    if (mode_ == SelectionMode::Corner) selection.corners = {{g.panel, added->corner}};
    if (added->splitsSeam)
        outcome.notice = "This edge was sewn: the seam now sews only the part before the new point. Sew the part after it too, if it should be sewn.";
    return outcome;
}

Outcome Drafting::on(Session& session, const DrawLine& g) {
    Outcome outcome;
    show(session.document(), g.panel);
    taken(session.run(AddLine{g.panel, {g.from.edge, Expr(g.from.along)}, {g.to.edge, Expr(g.to.along)}}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const CutAway& g) {
    Outcome outcome;
    show(session.document(), g.panel);
    taken(session.run(CutPanel{g.panel, g.line, g.keep}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const SplitAt& g) {
    Outcome outcome;
    tool = Tool::Select;
    show(session.document(), g.panel);
    taken(session.run(SplitPanel{g.panel, g.line}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const MirrorAcross& g) {
    Outcome outcome;
    tool = Tool::Select;
    const Result& shapes = session.editor().shapes();
    if (!session.document().contains(g.panel) || !shapes[g.panel].contains(g.edge)) return outcome;
    if (const Edge& edge = shapes[g.panel].edge(g.edge); edge.arc || edge.cubic) {
        refuse(outcome, "A mirror needs a straight edge. Choose a straight one.");
        return outcome;
    }
    const bool wasSelected = picked(g.panel, g.edge);
    if (!taken(session.run(AddMirror{g.panel, g.edge}), outcome)) return outcome;
    show(session.document(), g.panel);
    if (wasSelected) outcome.notice = "Mirrored across the edge.";
    return outcome;
}

} // namespace twintailor::session
