#include <cmath>
#include <format>

#include "twintailor/core/Find.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Drafting.h"
#include "DraftingShared.h"

namespace twintailor::session {

namespace {

double tenth(double value) { return std::round(value * 10.0) / 10.0; }

} // namespace

Outcome Drafting::on(Session& session, const PlaceGuide& g) const {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.panel)) return outcome;
    const PanelResult* clicked = findBy(session.editor().shapes().panels, g.panel, &PanelResult::panel);
    if (!clicked || !clicked->firstShape) {
        refuse(outcome, "Click a panel that has a shape: a guide is measured from it.");
        return outcome;
    }
    // Where the click is on the panel itself, and how far that is from its top, or its left.
    const Panel& placed = doc.get(g.panel);
    const Vec2 own = turned(g.at - placed.at, -placed.angle);
    const bool level = g.direction == GuideDirection::Level;
    const double distance = tenth(level ? clicked->firstShape->max.y - own.y : own.x - clicked->firstShape->min.x);
    std::vector<PanelId> panels = selection.has(g.panel) ? selection.panels() : std::vector<PanelId>{g.panel};
    const auto made = session.run(AddGuide{.panels = std::move(panels), .distance = Expr(distance), .direction = g.direction, .from = level ? PanelSide::Top : PanelSide::Left});
    if (!taken(made, outcome)) return outcome;
    outcome.guide = made->guide;
    outcome.notice = std::format("{} is {} {}. Drag it to move it, or type its distance in its card.", doc.get(made->guide).name, formatValue(distance, Unit::Length),
                                 level ? "below the top" : "in from the left");
    return outcome;
}

Outcome Drafting::on(Session& session, const DragGuide& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!doc.contains(g.guide) || !doc.contains(g.panel)) return outcome;
    if (g.phase == DragPhase::Begin) {
        draggingGuide_ = asNumber(doc.get(g.guide).distance).has_value();
        if (!draggingGuide_) refuse(outcome, "This guide's distance comes from a formula. Change the formula in its card.");
    }
    if (!draggingGuide_) return outcome;
    taken(session.preview(dragIn(session), MoveGuide{g.guide, g.panel, g.to}), outcome);
    return outcome;
}

} // namespace twintailor::session
