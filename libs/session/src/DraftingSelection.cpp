#include "twintailor/session/Drafting.h"

#include <algorithm>

#include "DraftingShared.h"

namespace twintailor::session {

// The selected panels in the document's order; only those that are still there.
std::vector<PanelId> selectedInOrder(const Document& doc, const Drafting::Selection& selection) {
    std::vector<PanelId> panels;
    for (const PanelId panel : doc.panels())
        if (selection.has(panel)) panels.push_back(panel);
    return panels;
}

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
    else selection = {.panel = panel, .corners = {}, .others = {}, .seams = {}};
}

Outcome Drafting::on(Session& session, const SelectPanel& g) {
    if (g.how == Pick::Replace) {
        if (g.panel != selection.panel) selection.corners.clear();
        selection.panel = g.panel;
        selection.others.clear();
        selection.seams.clear();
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
    }
    for (const PanelId panel : g.panels) {
        if (!doc.contains(panel)) continue;
        if (g.how == Pick::Toggle && selection.has(panel)) drop(panel);
        else join(panel);
    }
    return {};
}

Outcome Drafting::on(Session& session, const SelectSeams& g) {
    if (g.how == Pick::Replace) selection = {};
    for (const SeamId seam : g.seams) {
        if (!session.document().contains(seam)) continue;
        selection = {.panel = {}, .corners = {}, .others = {}, .seams = std::move(selection.seams)};
        if (!std::ranges::contains(selection.seams, seam)) selection.seams.push_back(seam);
        else if (g.how == Pick::Toggle) std::erase(selection.seams, seam);
    }
    return {};
}

void Drafting::enter(SelectionMode chosen) {
    mode_ = chosen;
    if (chosen == SelectionMode::Panel) selection.seams.clear();
    else selection = {.panel = {}, .corners = {}, .others = {}, .seams = std::move(selection.seams)};
}

void Drafting::use(Tool chosen) {
    tool = chosen;
    if (gizmoOf(chosen) && mode_ != SelectionMode::Panel) enter(SelectionMode::Panel);
}

Outcome Drafting::on(Session&, const ChooseMode& g) {
    enter(g.mode);
    if (g.mode == SelectionMode::Seam) tool = Tool::Select;
    return {};
}

Outcome Drafting::on(Session& session, const SelectCorners& g) {
    if (!session.document().contains(g.panel)) return {};
    show(session.document(), g.panel);
    std::vector<CornerRef>& chosen = selection.corners;
    if (g.how == Pick::Replace) {
        chosen = g.corners;
        return {};
    }
    for (const CornerRef& c : g.corners) {
        if (!std::ranges::contains(chosen, c)) chosen.push_back(c);
        else if (g.how == Pick::Toggle) std::erase(chosen, c);
    }
    return {};
}

} // namespace twintailor::session
