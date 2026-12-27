#include "twintailor/session/PanelCommands.h"

#include <cmath>
#include <ranges>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Pattern.h"
#include "twintailor/sim/Layout.h"
#include "Names.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// "front copy", or "front copy 2" if that is taken.
std::string firstFreeName(const Document& doc,
                          const std::string& wanted) {
    const auto taken = [&](const std::string& name) { return panelNamed(doc, name); };
    return taken(wanted) ? firstFreeNumbered(wanted + " ", 2, taken) : wanted;
}

// The angle on the table of a panel that follows `source`: a copy and an instance are turned as the source is, a
// mirrored instance the mirrored way, as its outline is the source's flipped about x = 0.
double angleOfOneLike(const Document& doc,
                      PanelId source,
                      Follow how) {
    const double angle = doc.get(source).angle;
    return how == Follow::MirroredInstance && angle != 0.0 ? -angle : angle;
}

// The box a panel that follows `source` takes up about its own origin, turned as it is on the table.
std::optional<Bounds> boxOfOneLike(const Document& doc,
                                   const Result& shapes,
                                   PanelId source,
                                   Follow how) {
    const std::optional<Bounds> box = bounds(turned(shapes[source], doc.get(source).angle));
    if (!box || how != Follow::MirroredInstance) {
        return box;
    }
    return Bounds{{-box->max.x, box->min.y}, {-box->min.x, box->max.y}};
}

// Where one panel that follows `source` goes: just right of it, with room to
// spare. A mirrored panel's own left edge is the source's right one.
Vec2 besideSource(const Document& doc,
                  const Result& shapes,
                  PanelId source,
                  Follow how) {
    const Panel& from = doc.get(source);
    double x = from.at.x + 30_cm;
    if (const std::optional<Bounds> box = boxOfOneLike(doc, shapes, source, how)) {
        const std::optional<Bounds> placed = bounds(turned(shapes[source], from.angle));
        x = from.at.x + (placed ? placed->max.x : box->max.x) + 12_cm - box->min.x;
    }
    return {x, from.at.y};
}

// Where each of several new panels goes, or one with a place of its own: the
// group keeps its shape, with the middle of its box at `at`, or just right of
// where it is. Mirrored instances are laid out as the mirror image of the
// group, so that each stands to the others as its source does, flipped.
std::vector<Vec2> groupPlaces(const Document& doc,
                              const Result& shapes,
                              const std::vector<PanelId>& sources,
                              const std::optional<Vec2>& at,
                              Follow how) {
    // The group as the sources lie on the table; mirrored instances lie as its mirror image.
    const auto onTable = [&](PanelId source) {
        const Vec2 from = doc.get(source).at;
        const Bounds own = boxOfOneLike(doc, shapes, source, Follow::Copy).value_or(Bounds{});
        return Bounds{from + own.min, from + own.max};
    };
    Bounds group = onTable(sources.front());
    for (const PanelId source : sources) {
        const Bounds one = onTable(source);
        group.include(one.min);
        group.include(one.max);
    }
    const Vec2 by = at ? *at - group.middle() : Vec2{group.max.x - group.min.x + 12_cm, 0.0};
    std::vector<Vec2> places;
    for (const PanelId source : sources) {
        const Panel& from = doc.get(source);
        // A mirrored instance's origin mirrors its source's, about the middle of the group.
        const double x = how == Follow::MirroredInstance ? group.min.x + group.max.x - from.at.x : from.at.x;
        places.push_back(Vec2{x, from.at.y} + by);
    }
    return places;
}

// Where a mirrored instance of `source` first stands in space: as its source,
// mirrored across the body's middle (a second leg beside the first). None, so
// that it stands where the table has it, as any new panel, if the source has no
// place of its own, or its anchor is less than a quarter of its width, as it
// is bent, from the middle: its mirror image would start inside it.
std::optional<Arrangement> mirrorImageInSpace(const Document& doc,
                                              const Result& shapes,
                                              PanelId source) {
    Arrangement from = doc.get(source).arrangement;
    const Pattern& outline = shapes[source];
    const std::optional<Bounds> box = bounds(outline);
    if (!from.placed || !box) {
        return std::nullopt;
    }
    const double flat = box->max.x - box->min.x;
    const double bent = std::abs(from.wrap) * std::numbers::pi / 180.0;
    const double width = bent > 1e-6 ? 2.0 * flat / bent * std::sin(std::min(bent, std::numbers::pi) / 2.0) : flat;
    if (std::abs(from.at.x) < width / 4.0) {
        return std::nullopt;
    }
    // Said, though it may be the middle of the box: the instance's anchor is the image of this spot.
    from.anchor = sim::anchorOf(from, outline);
    return sim::mirrored(from);
}

// A place on the outline that a split moves to the panel's mirrored instance or keeps.
struct OnSide {
    PanelId panel;
    OnEdge at;
};

// Where a place on `panel`'s outline goes when the panel is split at `mirror`: a
// place on the mirrored half is the same place on `instance`, whose edges are
// the half's names flipped, as the mirror's images are.
OnSide splitAt(OnEdge at,
               PanelId panel,
               OpId mirror,
               PanelId instance) {
    if (at.edge.via.empty() || at.edge.via.back() != mirror) {
        return {panel, std::move(at)};
    }
    at.edge.via.pop_back();
    return {instance, std::move(at)};
}

// A stretch of `panel` split at `mirror`, in the parts it has on each side, walked
// along the whole outline it had (`whole`).
std::vector<SeamStretch> splitAt(const SeamStretch& stretch,
                                 const Pattern& whole,
                                 PanelId panel,
                                 OpId mirror,
                                 PanelId instance) {
    const auto onImage = [&](const EdgeRef& edge) { return !edge.via.empty() && edge.via.back() == mirror; };
    const auto index = [&](const EdgeRef& edge) -> std::optional<std::size_t> {
        const auto found = std::ranges::find(whole.edges, edge, &Edge::name);
        return found == whole.edges.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - whole.edges.begin()));
    };
    const std::optional<std::size_t> first = index(stretch.from.edge);
    const std::optional<std::size_t> last = index(stretch.to.edge);
    const auto part = [&](OnEdge from, OnEdge to) {
        const OnSide start = splitAt(std::move(from), panel, mirror, instance);
        const OnSide end = splitAt(std::move(to), panel, mirror, instance);
        return SeamStretch{start.panel, start.at, end.at, stretch.forwards};
    };
    // An edge that is gone (the seam is broken) is kept as it is named.
    if (!first || !last) {
        return {part(stretch.from, stretch.to)};
    }
    const std::size_t count = whole.edges.size();
    const bool along = *first == *last && (stretch.forwards ? stretch.to.at >= stretch.from.at : stretch.to.at <= stretch.from.at);
    std::vector<SeamStretch> parts;
    OnEdge from = stretch.from;
    std::size_t at = *first;
    for (std::size_t step = 0; !along && step < count && (step == 0 || at != *last); ++step) {
        const std::size_t next = stretch.forwards ? (at + 1) % count : (at + count - 1) % count;
        if (onImage(whole.edges[at].name) != onImage(whole.edges[next].name)) {
            // The stretch crosses the mirror's line: one part ends where the half does, the next starts there.
            parts.push_back(part(from, OnEdge{whole.edges[at].name, stretch.forwards ? 1.0 : 0.0}));
            from = OnEdge{whole.edges[next].name, stretch.forwards ? 0.0 : 1.0};
        }
        at = next;
    }
    parts.push_back(part(from, stretch.to));
    return parts;
}

// Where a mirrored instance of `panel` lies on the table as the mirrored half did,
// with the half's outline as it is and the mirror's line `axis` in its coordinates.
// The instance's outline is the half's flipped about x = 0, so the half's reflection
// across the line is that flip turned, and moved.
std::pair<Vec2, double> placeOfImage(const Panel& panel,
                                     const SymmetryAxis& axis) {
    const Vec2 along = axis.end - axis.start;
    const double turn = 2.0 * degrees(std::atan2(along.y, along.x)) - 180.0;
    const Vec2 flippedStart{-axis.start.x, axis.start.y};
    const Vec2 by = axis.start - turned(flippedStart, turn);
    double angle = std::remainder(panel.angle + turn, 360.0);
    if (std::abs(angle) < 1e-9) {
        angle = 0.0;
    }
    if (angle < -180.0 + 1e-9) {
        angle += 360.0;
    }
    return {panel.at + turned(by, panel.angle), angle};
}

// The source's last mirror switched off, and a mirrored instance in place of the half it made.
std::expected<PanelId, std::string> splitAtMirror(Document& doc,
                                                  const Result& before,
                                                  PanelId source,
                                                  const std::string& name) {
    const std::vector<OpId> mirrors = mirrorsOf(doc, source);
    if (mirrors.empty()) {
        return std::unexpected(doc.get(source).name + " has no mirror to split at: it is not mirrored, or its mirror is not applied last");
    }
    const OpId mirror = mirrors.back();
    const Pattern& whole = before[source];
    const SymmetryAxis* axis = findBy(whole.axes, mirror, &SymmetryAxis::mirror);
    if (!axis) {
        return std::unexpected(doc.get(source).name + " cannot be split at its mirror, which has a problem: correct the mirror first");
    }
    const Panel was = doc.get(source);
    const auto [at, angle] = placeOfImage(was, *axis);
    const PanelId instance = doc.add(Panel{.name = name, .at = at, .wearOrder = was.wearOrder});
    doc.turn(instance, angle);
    doc.add(instance, Instance{.source = source, .mirrored = true});
    doc.setEnabled(mirror, false);
    if (was.arrangement.placed) {
        // The half stays where it was in space: its anchor is said, as the middle of the whole would move.
        Arrangement half = was.arrangement;
        half.anchor = sim::anchorOf(was.arrangement, whole);
        doc.arrange(source, half);
        doc.arrange(instance, sim::mirrored(half));
    }
    for (const SeamId id : doc.seams()) {
        Seam seam = doc.get(id);
        bool moved = false;
        for (std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
            std::vector<SeamStretch> split;
            for (const SeamStretch& stretch : *side) {
                if (stretch.panel != source) {
                    split.push_back(stretch);
                    continue;
                }
                const std::vector<SeamStretch> parts = splitAt(stretch, whole, source, mirror, instance);
                moved |= parts.size() != 1 || parts.front() != stretch;
                split.insert(split.end(), parts.begin(), parts.end());
            }
            *side = std::move(split);
        }
        if (moved) {
            doc.set(id, std::move(seam));
        }
    }
    return instance;
}

}  // namespace

std::expected<DuplicatePanels::Done, std::string> DuplicatePanels::apply(Document& doc,
                                                                         const Result& before) const {
    if (panels.empty()) {
        return std::unexpected("there is no panel to make another of");
    }
    for (const PanelId source : panels) {
        static_cast<void>(doc.get(source));  // each is there, before anything is added
    }
    // The places are worked out from the document as it was.
    const std::vector<Vec2> places = panels.size() == 1 && !at ? std::vector<Vec2>{besideSource(doc, before, panels.front(), how)}
                                                               : groupPlaces(doc, before, panels, at, how);
    const std::string suffix = how == Follow::Copy ? " copy" : how == Follow::Instance ? " instance" : " mirrored";
    Done done;
    std::vector<PanelCopy> copies;
    for (std::size_t i = 0; i < panels.size(); ++i) {
        const PanelId source = panels[i];
        const std::string name = firstFreeName(doc, doc.get(source).name + suffix);
        if (how == Follow::SplitAtMirror) {
            const std::expected<PanelId, std::string> half = splitAtMirror(doc, before, source, name);
            if (!half) {
                return std::unexpected(half.error());
            }
            done.panels.push_back(*half);
        } else if (how == Follow::Copy) {
            // As its source in all but its name and where it is. In space it has no place yet: it would stand inside the source.
            Panel like = doc.get(source);
            like.name = name;
            like.at = places[i];
            like.arrangement = {};
            copies.push_back(doc.copy(source, std::move(like)));
            done.panels.push_back(copies.back());
        } else {
            // Worn as its source is: a jacket's other front is a jacket's too.
            const PanelId panel = doc.add(
                Panel{.name = name, .at = places[i], .angle = angleOfOneLike(doc, source, how), .wearOrder = doc.get(source).wearOrder});
            doc.add(panel, Instance{.source = source, .mirrored = how == Follow::MirroredInstance});
            if (how == Follow::MirroredInstance) {
                if (const std::optional<Arrangement> image = mirrorImageInSpace(doc, before, source)) {
                    doc.arrange(panel, *image);
                }
            }
            done.panels.push_back(panel);
        }
    }
    // Only when they are all there can they be sewn to each other: copies as their originals are, instances as
    // their sources are. A split's instance has the seams of its half already.
    if (how == Follow::Copy) {
        done.seams = doc.sewAsOriginals(copies).size();
    } else if (how != Follow::SplitAtMirror) {
        for (const PanelId panel : done.panels) {
            done.seams += doc.sewAsSource(panel).added.size();
        }
    }
    return done;
}

std::expected<Nothing, std::string> DeletePanels::apply(Document& doc,
                                                        const Result&) const {
    if (panels.empty()) {
        return std::unexpected("there is no panel to delete");
    }
    for (const PanelId panel : panels) {
        doc.remove(panel);
    }
    return Nothing{};
}

}  // namespace twintailor::session
