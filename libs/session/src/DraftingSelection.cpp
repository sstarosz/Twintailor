#include "twintailor/session/Drafting.h"

#include <algorithm>

#include "twintailor/core/Find.h"
#include "DraftingShared.h"

namespace twintailor::session {

// The selected panels in the document's order; only those that are still there.
std::vector<PanelId> selectedInOrder(const Document& doc, const Drafting::Selection& selection) {
    std::vector<PanelId> panels;
    for (const PanelId panel : doc.panels())
        if (selection.has(panel)) panels.push_back(panel);
    return panels;
}

namespace {

// One corner, edge or seam picked joins those chosen, or with Toggle leaves them if it was one.
template <class Thing>
void take(std::vector<Thing>& chosen, const Thing& one, Pick how) {
    if (!std::ranges::contains(chosen, one)) chosen.push_back(one);
    else if (how == Pick::Toggle) std::erase(chosen, one);
}

// Whether the panel is there and has that edge.
bool there(const Result& shapes, const PanelEdge& side) {
    const PanelResult* panel = findBy(shapes.panels, side.panel, &PanelResult::panel);
    return panel && panel->pattern.contains(side.edge);
}

} // namespace

std::vector<PanelId> Drafting::Selection::panels() const {
    std::vector<PanelId> all;
    if (panel) all.push_back(*panel);
    for (const PanelId other : others)
        if (!std::ranges::contains(all, other)) all.push_back(other);
    return all;
}

bool Drafting::Selection::has(PanelId candidate) const {
    return panel == candidate || std::ranges::contains(others, candidate);
}

void Drafting::join(PanelId panel) {
    if (selection.panel == panel) return;
    std::erase(selection.others, panel);
    if (selection.panel) selection.others.push_back(*selection.panel);
    selection.corners.clear();
    selection.panel = panel;
}

void Drafting::drop(PanelId panel) {
    std::erase(selection.others, panel);
    if (selection.panel != panel) return;
    selection.corners.clear();
    selection.panel.reset();
    if (!selection.others.empty()) {
        selection.panel = selection.others.back();
        selection.others.pop_back();
    }
}

void Drafting::show(const Document& doc, PanelId panel) {
    if (selection.panel == panel || !doc.contains(panel)) return;
    if (selection.has(panel)) join(panel);
    else selection = {.panel = panel, .corners = {}, .others = {}};
}

Outcome Drafting::on(Session& session, const SelectPanel& g) {
    if (g.how == Pick::Replace) {
        if (g.panel != selection.panel) selection.corners.clear();
        selection.panel = g.panel;
        selection.others.clear();
        selection.seams.clear();
        selection.edges.clear();
    } else if (g.panel && session.document().contains(*g.panel)) {
        if (g.how == Pick::Toggle && selection.has(*g.panel)) drop(*g.panel);
        else join(*g.panel);
    }
    return {};
}

Outcome Drafting::on(Session& session, const SelectPanels& g) {
    const Document& doc = session.document();
    if (g.how == Pick::Replace) {
        selection.panel.reset();
        selection.others.clear();
        selection.corners.clear();
        selection.seams.clear();
        selection.edges.clear();
    }
    for (const PanelId panel : g.panels) {
        if (!doc.contains(panel)) continue;
        if (g.how == Pick::Toggle && selection.has(panel)) drop(panel);
        else join(panel);
    }
    return {};
}

Outcome Drafting::on(Session& session, const SelectEdges& g) {
    if (g.how == Pick::Replace) selection = {};
    for (const PanelEdge& edge : g.edges) {
        if (!there(session.editor().shapes(), edge)) continue;
        selection = {.panel = {}, .corners = {}, .others = {}, .edges = std::move(selection.edges)};
        take(selection.edges, edge, g.how);
    }
    return {};
}

bool Drafting::picked(PanelId panel, const EdgeRef& edge) const {
    return std::ranges::contains(selection.edges, PanelEdge{panel, edge});
}

std::optional<Gesture> Drafting::onSelectedEdges(const Result& shapes) const {
    std::vector<PanelEdge> edges;
    for (const PanelEdge& edge : selection.edges)
        if (there(shapes, edge)) edges.push_back(edge);
    if (tool == Tool::Sew && edges.size() == 2 && firstSide_.empty()) return SewEdges{edges[0], edges[1]};
    if (tool == Tool::Sew && !edges.empty()) return SewSides{std::move(edges)};
    if (edges.size() != 1) return std::nullopt;
    const auto [panel, edge] = edges.front();
    if (tool == Tool::Curve) return BendEdge{panel, edge};
    if (tool == Tool::Length) return EditLength{panel, edge, true};
    if (tool == Tool::Mirror) return MirrorAcross{panel, edge};
    if (tool == Tool::Measure) return NameLength{panel, edge};
    return std::nullopt;
}

Outcome Drafting::on(Session& session, const SelectSeams& g) {
    if (g.how == Pick::Replace) selection = {};
    for (const SeamId seam : g.seams) {
        if (!session.document().contains(seam)) continue;
        selection = {.panel = {}, .corners = {}, .others = {}, .seams = std::move(selection.seams)};
        take(selection.seams, seam, g.how);
    }
    return {};
}

void Drafting::enter(SelectionMode chosen) {
    mode_ = chosen;
    if (chosen != SelectionMode::Edge) firstSide_.clear();  // its edges are let go
    if (chosen != SelectionMode::Edge) selection.edges.clear();
    if (chosen != SelectionMode::Seam) selection.seams.clear();
    if (chosen == SelectionMode::Panel) {
        // It shows the corners of one panel only.
        std::erase_if(selection.corners, [&](const PanelCorner& corner) { return selection.panel != corner.panel; });
        return;
    }
    if (chosen == SelectionMode::Corner) {
        selection.others.clear();
        letGoOfABarePanel();
    } else {
        selection = {.panel = {}, .corners = {}, .others = {}, .seams = std::move(selection.seams), .edges = std::move(selection.edges)};
    }
}

// Left selected, such a panel would be removed by the next Delete, which is meant for corners.
void Drafting::letGoOfABarePanel() {
    if (mode_ == SelectionMode::Corner && selection.corners.empty()) selection = {};
}

void Drafting::use(Tool chosen) {
    tool = chosen;
    if (chosen != Tool::Sew) firstSide_.clear();  // another tool drops the first side that was chosen
    placing_.reset();  // another tool, or the tool chosen anew, drops what was to be placed
    along_.clear();    // and the spots clicked for a tape
    if (gizmoOf(chosen) && mode_ != SelectionMode::Panel) enter(SelectionMode::Panel);
}

Outcome Drafting::on(Session&, const ChooseMode& g) {
    enter(g.mode);
    if (g.mode != SelectionMode::Panel) tool = Tool::Select;
    return {};
}

Outcome Drafting::on(Session& session, const SelectCorners& g) {
    const Document& doc = session.document();
    std::vector<PanelCorner> chosen;
    if (g.how != Pick::Replace) chosen = selection.corners;
    std::optional<PanelId> picked;  // of the last corner picked
    for (const PanelCorner& corner : g.corners) {
        if (!doc.contains(corner.panel)) continue;
        take(chosen, corner, g.how);
        picked = corner.panel;
    }
    if (picked) {
        // The panel mode shows the corners of one panel only.
        if (mode_ != SelectionMode::Corner) std::erase_if(chosen, [&](const PanelCorner& one) { return !(one.panel == *picked); });
        // Shown: the panel of the corner picked last, or if that was taken out, of one still selected.
        if (!chosen.empty() && !std::ranges::contains(chosen, *picked, &PanelCorner::panel)) picked = chosen.back().panel;
        show(doc, *picked);
    }
    selection.corners = std::move(chosen);
    letGoOfABarePanel();
    return {};
}

} // namespace twintailor::session
