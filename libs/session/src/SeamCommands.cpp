#include "twintailor/session/SeamCommands.h"

#include <algorithm>

#include "Sewn.h"

namespace twintailor::session {

bool sewn(const Document& doc, PanelId panel) {
    return std::ranges::any_of(doc.seams(), [&](SeamId id) { return doc.get(id).sews(panel); });
}

bool sewn(const Document& doc, const PanelEdge& side) {
    return std::ranges::any_of(doc.seams(), [&](SeamId id) { return doc.get(id).sews(side); });
}

std::expected<AddSeam::Done, std::string> AddSeam::apply(Document& doc, const Result&) const {
    if (seam.a.empty() || seam.b.empty()) return std::unexpected("A seam needs an edge on each side.");
    std::vector<PanelEdge> edges;
    for (const std::vector<SeamEdge>* side : {&seam.a, &seam.b})
        for (const SeamEdge& part : *side) {
            static_cast<void>(doc.get(part.edge.panel));  // it is there
            if (std::ranges::contains(edges, part.edge)) return std::unexpected("An edge can be on a seam once: choose each edge of the two sides once.");
            edges.push_back(part.edge);
        }
    for (const SeamId id : doc.seams()) {
        const Seam& sewn = doc.get(id);
        if ((sewn.a == seam.a && sewn.b == seam.b) || (sewn.a == seam.b && sewn.b == seam.a))
            return std::unexpected(sewn.on ? "These edges are already sewn together."
                                           : "These edges have a seam already, which is switched off. Switch it on with the button on its card.");
        // Where an edge is cut for one seam of several edges, a second seam would cut it differently.
        if ((!seam.simple() || !sewn.simple()) && std::ranges::any_of(edges, [&](const PanelEdge& edge) { return sewn.sews(edge); }))
            return std::unexpected("An edge of a seam of several edges has no other seam. Remove the other seam of the edge first, or sew each pair of edges on its own.");
    }
    return Done{doc.add(seam)};
}

std::expected<Nothing, std::string> SetSeamReversed::apply(Document& doc, const Result&) const {
    Seam changed = doc.get(seam);
    changed.reversed = reversed;
    doc.set(seam, changed);
    return Nothing{};
}

std::expected<Nothing, std::string> SwitchSeam::apply(Document& doc, const Result&) const {
    Seam changed = doc.get(seam);
    changed.on = on;
    doc.set(seam, changed);
    return Nothing{};
}

std::expected<Nothing, std::string> RemoveSeam::apply(Document& doc, const Result&) const {
    doc.remove(seam);
    return Nothing{};
}

std::expected<SewInstances::Done, std::string> SewInstances::apply(Document& doc, const Result&) const {
    std::vector<PanelId> followers;
    for (const PanelId panel : instances) {
        static_cast<void>(doc.get(panel));  // it is there
        if (doc.instanceOf(panel)) followers.push_back(panel);
    }
    if (followers.empty()) return std::unexpected("None of these panels follows another: only an instance can be sewn as its source is.");
    std::size_t added = 0;
    for (const PanelId panel : followers) added += doc.sewAsSource(panel).size();
    if (added > 0) return Done{added};

    const bool sourcesSewn = std::ranges::any_of(followers, [&](PanelId panel) { return sewn(doc, doc.instanceOf(panel)->source); });
    if (!sourcesSewn)
        return std::unexpected("Nothing to sew: the selected instances follow panels without seams. Sew those panels first, then try again.");
    return std::unexpected("Nothing to add: each seam is there already, or the panel on its other side has no free instance of the same kind "
                           "(plain or mirrored). Make that instance, or use the Sew tool.");
}

} // namespace twintailor::session
