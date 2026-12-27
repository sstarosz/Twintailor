#include "twintailor/session/SeamCommands.h"

#include <algorithm>

#include "Sewn.h"

namespace twintailor::session {

bool sewn(const Document& doc,
          PanelId panel) {
    return std::ranges::any_of(doc.seams(), [&](SeamId id) { return doc.get(id).sews(panel); });
}

namespace {

// The seam of the document, other than `except`, that sews what `seam` sews; none if there is none.
std::optional<SeamId> sameAs(const Document& doc,
                             const Seam& seam,
                             std::optional<SeamId> except = std::nullopt) {
    for (const SeamId id : doc.seams()) {
        const Seam& sewn = doc.get(id);
        if (id == except || !sewn.sewsAs(seam)) {
            continue;
        }
        return id;
    }
    return std::nullopt;
}

std::string alreadySewn(const Document& doc,
                        SeamId there) {
    return doc.get(there).on ? "These edges are already sewn together this way."
                             : "These edges have this seam already, switched off. Switch it on with the button on its card.";
}

}  // namespace

std::expected<AddSeam::Done, std::string> AddSeam::apply(Document& doc,
                                                         const Result&) const {
    if (const std::optional<SeamId> there = sameAs(doc, seam)) {
        return std::unexpected(alreadySewn(doc, *there));
    }
    return Done{doc.add(seam)};  // throws for a panel that is not there
}

std::expected<Nothing, std::string> SetSeam::apply(Document& doc,
                                                   const Result&) const {
    static_cast<void>(doc.get(seam));  // it is there
    if (const std::optional<SeamId> there = sameAs(doc, value, seam)) {
        return std::unexpected(alreadySewn(doc, *there));
    }
    Seam changed = value;
    changed.on = doc.get(seam).on;
    changed.fold = doc.get(seam).fold;
    changed.opens = doc.get(seam).opens;
    changed.hold = doc.get(seam).hold;
    doc.set(seam, std::move(changed));
    return Nothing{};
}

std::expected<Nothing, std::string> SwitchSeam::apply(Document& doc,
                                                      const Result&) const {
    Seam changed = doc.get(seam);
    changed.on = on;
    doc.set(seam, changed);
    return Nothing{};
}

std::expected<Nothing, std::string> FoldSeam::apply(Document& doc,
                                                    const Result&) const {
    FoldSeam given = *this;
    if (pulled) {
        if (given.degrees) {
            given.degrees = std::clamp(*given.degrees, -180.0, 180.0);
        }
        if (given.opens) {
            given.opens = std::clamp(*given.opens, -180.0, 180.0);
        }
        if (given.hold) {
            given.hold = std::clamp(*given.hold, 0.0, 1.0);
        }
    }
    if (given.degrees && !(std::abs(*given.degrees) <= 180.0)) {
        return std::unexpected("A seam folds the cloth at most right back: give it an angle from -180 to 180 degrees.");
    }
    if (given.opens && !(std::abs(*given.opens) <= 180.0)) {
        return std::unexpected("A seam's fold opens by a half turn at most: give it an angle from -180 to 180 degrees.");
    }
    if (const bool fits = !given.hold || (*given.hold >= 0.0 && *given.hold <= 1.0); !fits) {
        return std::unexpected("A seam holds its fold from not at all to firmly: give it a share from 0 to 100 %.");
    }
    Seam changed = doc.get(seam);
    changed.fold = given.degrees.value_or(changed.fold);
    changed.opens = given.opens.value_or(changed.opens);
    changed.hold = given.hold.value_or(changed.hold);
    doc.set(seam, changed);
    return Nothing{};
}

std::expected<Nothing, std::string> RemoveSeam::apply(Document& doc,
                                                      const Result&) const {
    doc.remove(seam);
    return Nothing{};
}

std::expected<SewInstances::Done, std::string> SewInstances::apply(Document& doc,
                                                                   const Result&) const {
    std::vector<PanelId> followers;
    for (const PanelId panel : instances) {
        static_cast<void>(doc.get(panel));  // it is there
        if (doc.instanceOf(panel)) {
            followers.push_back(panel);
        }
    }
    if (followers.empty()) {
        return std::unexpected("None of these panels follows another: only an instance can be sewn as its source is.");
    }
    Done done;
    for (const PanelId panel : followers) {
        const SewnAsSource sewn = doc.sewAsSource(panel);
        done.seams += sewn.added.size();
        done.left += sewn.left;
    }
    if (done.seams > 0 || done.left > 0) {
        return done;
    }

    const bool sourcesSewn = std::ranges::any_of(followers, [&](PanelId panel) { return sewn(doc, doc.instanceOf(panel)->source); });
    if (!sourcesSewn) {
        return std::unexpected(
            "Nothing to sew: the selected instances follow panels without seams. Sew those panels first, then try again.");
    }
    return std::unexpected(
        "Nothing to add: each seam is there already, or the panel on its other side has no free instance of the same kind "
        "(plain or mirrored). Make that instance, or use the Sew tool.");
}

}  // namespace twintailor::session
