#include "twintailor/session/Drafting.h"

#include <algorithm>
#include <format>

#include "twintailor/core/Text.h"
#include "Drags.h"
#include "DraftingShared.h"
#include "Symmetry.h"

namespace twintailor::session {

Outcome Drafting::on(Session& session, const SewEdges& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.a.panel) || !doc.contains(g.b.panel)) return outcome;
    const bool wereSelected = picked(g.a.panel, g.a.edge) && picked(g.b.panel, g.b.edge);
    if (const auto sewn = session.run(AddSeam{Seam::between(g.a, g.b)}); !sewn) refuse(outcome, sewn.error());
    else if (wereSelected) {
        selection.edges.clear();  // the seam is what is there now
        outcome.notice = "Sewn: the start of one edge to the end of the other. If the wrong ends meet, press 4, click the seam and press the twist button on its card.";
    }
    return outcome;
}

Outcome Drafting::on(Session& session, const Sew& g) {
    Outcome outcome;
    const Document& doc = session.document();
    const auto there = [&](const SeamStretch& stretch) { return doc.contains(stretch.panel); };
    if (g.a.empty() || g.b.empty() || !std::ranges::all_of(g.a, there) || !std::ranges::all_of(g.b, there)) return outcome;
    const Seam seam{.a = g.a, .b = g.b};
    if (g.replacing && doc.contains(*g.replacing)) {
        if (taken(session.run(SetSeam{*g.replacing, seam}), outcome)) selection = {std::nullopt, {}, {}, {*g.replacing}};  // still being looked at
    } else {
        taken(session.run(AddSeam{seam}), outcome);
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

Outcome Drafting::on(Session& session, const BendLineAt& g) {
    Outcome outcome;
    tool = Tool::Select;  // so the handle can be dragged straight away
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    // A curved line shows its handle already.
    const Pattern& shape = session.editor().shapes()[g.panel];
    const bool straight = shape.contains(g.line) && std::abs(shape.line(g.line).bulge) < 1e-9;
    if (straight) {
        // The usual gentle bend, or less where that would take the line out of the panel.
        std::expected<Nothing, std::string> bent = std::unexpected("");
        for (const double gently : {1.0, 0.5, 0.25}) {
            bent = session.run(BendLine{g.panel, g.line, std::nullopt, gently});
            if (bent) break;
        }
        if (!taken(bent, outcome)) return outcome;
    }
    enter(SelectionMode::Panel);  // the mode that has the handles
    show(session.document(), g.panel);
    if (!straight) outcome.notice = "Drag the handle in the middle of the line to shape it.";
    return outcome;
}

namespace {

// The place a click meant, for the commands.
LineEnd lineEnd(const Document& doc, PanelId panel, const ClickedPlace& place) {
    if (const CornerRef* corner = std::get_if<CornerRef>(&place)) return *corner;
    if (const OutlinePoint* point = std::get_if<OutlinePoint>(&place)) return EdgePoint{point->edge, Expr(point->along)};
    return inOwn(doc, panel, std::get<Vec2>(place));
}

} // namespace

Outcome Drafting::on(Session& session, const AddPointOn& g) {
    Outcome outcome;
    tool = Tool::Select;                                              // to drag the new corner straight away,
    if (mode_ != SelectionMode::Corner) enter(SelectionMode::Panel);  // in a mode that has corners
    const auto added = session.run(AddCorner{g.panel, {g.at.edge, Expr(g.at.along)}});
    if (!taken(added, outcome)) return outcome;
    show(session.document(), g.panel);
    if (mode_ == SelectionMode::Corner) selection.corners = {{g.panel, added->corner}};
    return outcome;
}

Outcome Drafting::on(Session& session, const DrawLine& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    show(doc, g.panel);
    taken(session.run(AddLine{g.panel, lineEnd(doc, g.panel, g.from), lineEnd(doc, g.panel, g.to)}), outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const DrawPleatLine& g) {
    Outcome outcome;
    if (!session.document().contains(g.panel)) return outcome;
    show(session.document(), g.panel);
    if (taken(session.run(AddPleatLine{g.panel, g.pleats, g.pleat, g.across}), outcome))
        outcome.notice = "Split along the line to sew a piece of another cloth into the pleat.";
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

Outcome Drafting::on(Session& session, const PleatEdge& g) {
    Outcome outcome;
    tool = Tool::Select;
    const auto added = session.run(typingIn(session), AddPleats{g.panel, g.edge});
    if (!taken(added, outcome)) return outcome;
    show(session.document(), g.panel);
    outcome.notice = "Type how many pleats and how deep, and choose which way they turn; for a skirt, how far down the hips are and how wide it is there. "
                     "Enter keeps them, Esc takes them back.";
    outcome.setPleats = Outcome::PleatsField{added->pleats, PanelEdge{g.panel, g.edge}, FieldId{0}, FieldId{1}, FieldId{2}, FieldId{3}};
    return outcome;
}

Outcome Drafting::on(Session& session, const NameLength& g) {
    Outcome outcome;
    tool = Tool::Select;
    const std::expected<NameEdgeLength::Done, std::string> named = session.run(typingIn(session), NameEdgeLength{g.panel, g.edge});
    if (!taken(named, outcome)) return outcome;
    const std::string& name = session.document().get(named->parameter).name;
    outcome.notice = std::format("This length is {} now. Double-click it on the table, or change {} in Parameters: both change the edge.", name, name);
    outcome.nameLength = Outcome::NameField{named->parameter, PanelEdge{g.panel, g.edge}, name};
    return outcome;
}

Outcome Drafting::on(Session& session, const MeasureAt& g) {
    Outcome outcome;
    const bool along = g.lie == TapeLie::Along;
    if (!g.spot) {
        outcome.notice = along ? "Click the body where the tape begins, then where it ends. Ctrl-click adds a spot on the way."
                               : "Click the body to measure round it. Shift-click measures straight across an arm or a leg.";
        return outcome;
    }
    const Document& doc = session.document();
    if (placing_ && !doc.contains(*placing_)) placing_.reset();
    std::vector<SurfaceSpot> spots{*g.spot};
    if (along) {
        along_.push_back(*g.spot);
        if (along_.size() < 2 || (g.more && along_.size() < mostSpotsOfAMeasurement)) {
            outcome.notice = std::format("{} spot{} so far. Click where the tape ends; Ctrl-click to go through another spot first. Escape starts again.", along_.size(),
                                         along_.size() == 1 ? "" : "s");
            return outcome;
        }
        spots = std::move(along_);
        along_.clear();
    }
    std::optional<MeasurementId> done = placing_;
    if (placing_) {
        if (!taken(session.run(PlaceMeasurement{*placing_, spots, g.lie}), outcome)) return outcome;
        placing_.reset();
    } else {
        const auto added = session.run(AddMeasurement{spots, g.lie});
        if (!taken(added, outcome)) return outcome;
        done = added->measurement;
    }
    const Measurement& measured = session.document().get(*done);
    outcome.notice = along ? std::format("{}: {} along the skin through {} spots.", measured.name, formatValue(measured.length, Unit::Length), measured.spots.size())
                           : std::format("{}: {} round, {}.", measured.name, formatValue(measured.length, Unit::Length), measured.lie == TapeLie::Level ? "level" : "across");
    return outcome;
}

Outcome Drafting::on(Session& session, const PlaceAgain& g) {
    Outcome outcome;
    if (!session.document().contains(g.measurement)) return outcome;
    const Measurement& measured = session.document().get(g.measurement);
    use(measured.lie == TapeLie::Along ? Tool::MeasureAlong : Tool::Measure);
    placing_ = g.measurement;
    outcome.notice = measured.lie == TapeLie::Along
                         ? std::format("Click the body where {} begins, then where it ends. Ctrl-click adds a spot on the way.", measured.name)
                         : std::format("Click the body where {} is measured. Shift-click measures straight across a limb.", measured.name);
    return outcome;
}

} // namespace twintailor::session
