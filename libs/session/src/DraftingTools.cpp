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
    if (const auto sewn = session.run(AddSeam{seam}); !sewn) refuse(outcome, sewn.error());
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
    show(doc, g.panel);
    const EdgeRef drawn = drawnSide(doc, g.panel, g.edge).edge;
    if (curveOf(doc, g.panel, drawn) || !session.editor().shapes()[g.panel].contains(drawn)) return outcome;  // a free curve already shows its handles
    taken(session.run(CurveEdge{g.panel, g.edge}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const AddPointOn& g) {
    Outcome outcome;
    tool = Tool::Select;  // to drag the new corner straight away
    show(session.document(), g.panel);
    const auto added = session.run(AddCorner{g.panel, {g.at.edge, Expr(g.at.along)}});
    if (taken(added, outcome) && added->splitsSeam)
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
    show(session.document(), g.panel);
    taken(session.run(AddMirror{g.panel, g.edge}), outcome);
    return outcome;
}

} // namespace twintailor::session
