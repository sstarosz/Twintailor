#include "twintailor/session/Drafting.h"

#include <format>

#include "twintailor/core/Find.h"
#include "twintailor/core/Text.h"
#include "OnTable.h"
#include "Drags.h"
#include "DraftingShared.h"
#include "Symmetry.h"

namespace twintailor::session {

bool sewsReversed(double aAlong, double bAlong) { return (aAlong < 0.5) == (bAlong < 0.5); }

Outcome Drafting::on(Session& session, const SewEdges& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.a.panel) || !doc.contains(g.b.panel)) return outcome;
    const Seam seam = Seam::between(g.a, g.b, sewsReversed(g.aAlong, g.bAlong));
    const bool wereSelected = picked(g.a.panel, g.a.edge) && picked(g.b.panel, g.b.edge);
    if (const auto sewn = session.run(AddSeam{seam}); !sewn) refuse(outcome, sewn.error());
    else if (wereSelected) {
        selection.edges.clear();  // the seam is what is there now
        outcome.notice = "Sewn. If the wrong ends meet, press 4, click the seam and twist it on its card.";
    }
    return outcome;
}

namespace {

// An edge where the table has it, from its start to its end; none if it is not there.
std::optional<std::pair<Vec2, Vec2>> endsOnTable(const Session& session, const PanelEdge& side) {
    const Result& shapes = session.editor().shapes();
    const PanelResult* result = findBy(shapes.panels, side.panel, &PanelResult::panel);
    if (!result || !session.document().contains(side.panel) || !result->pattern.contains(side.edge)) return std::nullopt;
    const std::vector<Vec2> along = onTable(session.document().get(side.panel), result->pattern, result->pattern.edge(side.edge));
    if (along.size() < 2) return std::nullopt;
    return std::pair{along.front(), along.back()};
}

// The way a side runs on the table: an edge by itself runs from its start to its end; several, from the middle
// of the first to the middle of the last, in the order they were chosen.
Vec2 runOf(const std::vector<std::pair<Vec2, Vec2>>& ends) {
    const auto middle = [](const std::pair<Vec2, Vec2>& e) { return (e.first + e.second) * 0.5; };
    const Vec2 run = ends.size() == 1 ? ends.front().second - ends.front().first : middle(ends.back()) - middle(ends.front());
    return length(run) < 1e-9 ? Vec2{1.0, 0.0} : run;
}

} // namespace

Outcome Drafting::on(Session& session, const SewSides& g) {
    Outcome outcome;
    tool = Tool::Select;  // the next edges are chosen with the mouse
    std::erase_if(firstSide_, [&](const PanelEdge& edge) { return !endsOnTable(session, edge); });
    if (firstSide_.empty()) {
        // The first side: these edges, as chosen.
        firstSide_ = g.edges;
        std::erase_if(firstSide_, [&](const PanelEdge& edge) { return !endsOnTable(session, edge); });
        if (firstSide_.empty()) return outcome;
        outcome.notice = std::format("{} as the first side. Now Shift-click the edges of the other side, in the order along the seam, and press S again. Esc starts again.",
                                     firstSide_.size() == 1 ? "This edge is" : std::format("These {} edges are", firstSide_.size()));
        return outcome;
    }
    std::vector<PanelEdge> second;
    for (const PanelEdge& edge : g.edges)
        if (!std::ranges::contains(firstSide_, edge) && endsOnTable(session, edge)) second.push_back(edge);
    if (second.empty()) {
        refuse(outcome, "Shift-click the edges of the other side, which are not of the first, and press S again. Esc starts again.");
        return outcome;
    }
    // Each edge is walked as the side runs on the table; the sides are sewn start to end unless they run the same way.
    const auto walked = [&](const std::vector<PanelEdge>& side, Vec2& run) {
        std::vector<std::pair<Vec2, Vec2>> ends;
        ends.reserve(side.size());
        for (const PanelEdge& edge : side) ends.push_back(*endsOnTable(session, edge));
        run = runOf(ends);
        std::vector<SeamEdge> edges;
        edges.reserve(side.size());
        for (std::size_t i = 0; i < side.size(); ++i) edges.push_back({side[i], side.size() > 1 && dot(ends[i].second - ends[i].first, run) < 0.0});
        return edges;
    };
    Vec2 runA, runB;
    Seam seam;
    seam.a = walked(firstSide_, runA);
    seam.b = walked(second, runB);
    seam.reversed = dot(runA, runB) > 0.0;
    const std::size_t first = firstSide_.size();
    if (const auto sewn = session.run(AddSeam{std::move(seam)}); !sewn) {
        refuse(outcome, sewn.error());
        return outcome;
    }
    firstSide_.clear();
    selection.edges.clear();  // the seam is what is there now
    outcome.notice = std::format("Sewn: {} {} to {} {}. If the wrong ends meet, press 4, click the seam and twist it on its card.", first, first == 1 ? "edge" : "edges",
                                 second.size(), second.size() == 1 ? "edge" : "edges");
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
    if (added->splitsSeam)
        outcome.notice = "This edge was sewn: the seam now sews only the part before the new point. Sew the part after it too, if it should be sewn.";
    return outcome;
}

Outcome Drafting::on(Session& session, const DrawLine& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    show(doc, g.panel);
    const auto drawn = session.run(AddLine{g.panel, lineEnd(doc, g.panel, g.from), lineEnd(doc, g.panel, g.to)});
    if (taken(drawn, outcome) && drawn->splitsSeam)
        outcome.notice = "An end of the line is on an edge that was sewn: the seam now sews only the part before the new corner. Sew the part after it too, if it should be sewn.";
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
