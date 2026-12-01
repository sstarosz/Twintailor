#include "twintailor/session/Drafting.h"

#include <algorithm>
#include <format>

#include "DraftingShared.h"

namespace twintailor::session {

namespace {

// "2 seams sewn as on front.": what was sewn for as many `panels` as follow, `source` being the first one's.
std::string sewnAsOn(std::size_t seams, std::size_t panels, const std::string& source) {
    return std::format("{} {} sewn as on {}.", seams, seams == 1 ? "seam" : "seams", panels == 1 ? source : "the panels they follow");
}

} // namespace

std::vector<PanelId> Drafting::add(Session& session, const DuplicatePanels& command, Outcome& outcome) {
    const std::expected<DuplicatePanels::Done, std::string> made = session.run(command);
    if (!taken(made, outcome)) return {};
    selection = {made->panels.front(), {}, {made->panels.begin() + 1, made->panels.end()}};
    if (made->seams > 0) outcome.notice = sewnAsOn(made->seams, command.panels.size(), session.document().get(command.panels.front()).name);
    return made->panels;
}

Outcome Drafting::on(Session& session, const AddBeside& g) {
    Outcome outcome;
    if (!session.document().contains(g.source)) return outcome;
    add(session, DuplicatePanels{.panels = {g.source}, .how = g.how}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const DeletePanel& g) {
    Outcome outcome;
    if (!session.document().contains(g.panel)) return outcome;
    if (taken(session.run(DeletePanels{{g.panel}}), outcome)) drop(g.panel);
    return outcome;
}

Outcome Drafting::on(Session& session, const DeleteSelection& g) {
    Outcome outcome;
    const Document& doc = session.document();
    if (!selection.seams.empty()) {
        const Edit all = session.begin();  // however many, one undo step
        for (const SeamId seam : selection.seams)
            if (doc.contains(seam)) taken(session.run(all, RemoveSeam{seam}), outcome);
        session.commit(all);
        selection.seams.clear();
        return outcome;
    }
    if (!selection.edges.empty()) {
        refuse(outcome, "Delete does not remove an edge. To take out a point you added, press 1, click its corner and press Delete.");
        return outcome;
    }
    const std::vector<PanelId> panels = selectedInOrder(doc, selection);
    if (panels.empty()) {
        refuse(outcome, "Nothing is selected. Click a panel, some of its corners or a seam, and press Delete again.");
        return outcome;
    }
    if (g.wholePanels || selection.corners.empty() || !selection.panel || !doc.contains(*selection.panel)) {
        if (taken(session.run(DeletePanels{panels}), outcome))
            for (const PanelId panel : panels) drop(panel);
        return outcome;
    }
    if (const auto done = session.run(DeleteCorners{.panel = *selection.panel, .corners = selection.corners}); !done)
        refuse(outcome, done.error());  // a sentence that says what to do instead
    else {
        selection.corners.clear();
        letGoOfABarePanel();
    }
    return outcome;
}

Outcome Drafting::on(Session& session, const CopySelection&) {
    Outcome outcome;
    const Document& doc = session.document();
    const std::vector<PanelId> panels = selectedInOrder(doc, selection);
    if (panels.empty()) {
        refuse(outcome, "Nothing to copy. Click a panel first, then press Ctrl+C.");
        return outcome;
    }
    copied_ = panels;
    outcome.notice = panels.size() == 1 ? std::format("Copied {}. Press Ctrl+V to paste it where the pointer is.", doc.get(panels.front()).name)
                                        : std::format("Copied {} panels. Press Ctrl+V to paste them where the pointer is.", panels.size());
    return outcome;
}

Outcome Drafting::on(Session& session, const DuplicateSelection& g) {
    Outcome outcome;
    const std::vector<PanelId> panels = selectedInOrder(session.document(), selection);
    if (panels.empty()) {
        refuse(outcome, "Nothing to duplicate. Click a panel first, then press Ctrl+D.");
        return outcome;
    }
    add(session, DuplicatePanels{.panels = panels, .how = g.how}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const PastePanel& g) {
    Outcome outcome;
    if (copied_.empty()) {
        refuse(outcome, "Nothing has been copied. Select a panel and press Ctrl+C first.");
        return outcome;
    }
    // Panels deleted since they were copied are left out.
    const std::size_t copiedBefore = copied_.size();
    std::erase_if(copied_, [&](PanelId panel) { return !session.document().contains(panel); });
    if (copied_.empty()) {
        refuse(outcome, copiedBefore == 1 ? "The panel that was copied is gone. Select a panel and press Ctrl+C again."
                                          : "The panels that were copied are gone. Select a panel and press Ctrl+C again.");
        return outcome;
    }
    add(session, DuplicatePanels{.panels = copied_, .how = Follow::Copy, .at = g.at}, outcome);
    return outcome;
}

Outcome Drafting::on(Session& session, const SewAsSource&) const {
    Outcome outcome;
    const Document& doc = session.document();
    std::vector<PanelId> instances;
    PanelId followed{};  // by the first of them
    for (const PanelId panel : selectedInOrder(doc, selection))
        if (const auto instance = doc.instanceOf(panel)) {
            if (instances.empty()) followed = instance->source;
            instances.push_back(panel);
        }
    if (instances.empty()) {
        refuse(outcome, "Select an instance first: only a panel that follows another can be sewn as that one is.");
        return outcome;
    }

    const auto sewn = session.run(SewInstances{instances});
    if (!sewn) {
        refuse(outcome, sewn.error());
        return outcome;
    }
    outcome.notice = sewnAsOn(sewn->seams, instances.size(), session.document().get(followed).name);
    return outcome;
}

} // namespace twintailor::session
