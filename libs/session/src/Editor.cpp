#include "twintailor/session/Editor.h"

#include <algorithm>
#include <exception>
#include <format>
#include <new>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "twintailor/sim/Layout.h"
#include "Sewn.h"

namespace twintailor::session {

namespace {

constexpr const char* noMemory = "There is not enough memory for this change, so nothing was changed. Close other programs and try again.";

// Panels that have an outline and no place in space yet get one. Pieces only
// used as a base are never in space.
void placeNewPanels(Document& doc,
                    const Result& shapes) {
    for (const PanelResult& shape : shapes.panels) {
        if (!doc.contains(shape.panel)) {
            continue;
        }
        const Panel& panel = doc.get(shape.panel);
        if (panel.arrangement.placed || panel.construction) {
            continue;
        }
        const Arrangement place = sim::firstPlace(panel, shape.pattern);
        if (place.placed) {
            doc.arrange(shape.panel, place);
        }
    }
}

// Moves each reshaped panel's anchor, and its place on the table, with the
// sewn edges that kept their length (Grows::AwayFromSeams, and the sewn panels
// of Grows::InPlaceUnlessSewn).
void keepSeamsInPlace(Document& doc,
                      const Result& before,
                      const Result& after,
                      Grows grows) {
    for (const PanelResult& now : after.panels) {
        if (!doc.contains(now.panel) || now.pattern.vertices.empty()) {
            continue;
        }
        if (grows == Grows::InPlaceUnlessSewn && !sewn(doc, now.panel)) {
            continue;
        }
        const Panel& panel = doc.get(now.panel);
        const PanelResult* was = findBy(before.panels, now.panel, &PanelResult::panel);
        if (!was || was->pattern.vertices.empty()) {
            continue;
        }
        const Vec2 from = sim::anchorOf(panel.arrangement, was->pattern);
        const Vec2 to = sim::anchorAfterChange(doc, now.panel, was->pattern, now.pattern, from);
        // Its outline did not move under it; one with no anchor said is anchored at the middle of its box,
        // which moves when the box changes about sewn edges that stay, as when a cut is switched off.
        if (to == from && (panel.arrangement.anchor || sim::anchorOf({}, now.pattern) == to)) {
            continue;
        }
        // On the table: the spot that stays is drawn where it was.
        const Vec2 at = panel.at - turned(to - from, panel.angle);
        if (panel.arrangement.placed) {
            Arrangement moved = panel.arrangement;
            moved.anchor = to;
            doc.arrange(now.panel, moved);
        }
        doc.place(now.panel, at);
    }
}

// A problem and where it is, in words.
std::string inWords(const Error& error,
                    const Document& changed) {
    if (const Param* parameter = std::get_if<Param>(&error.where)) {
        return changed.contains(*parameter) ? std::format("{} {}", changed.get(*parameter).name, error.message) : error.message;
    }
    const OpId operation = std::get<OpId>(error.where);
    if (!changed.contains(operation)) {
        return error.message;
    }
    return std::format("in {}, {}: {}", changed.get(changed.panelOf(operation)).name, layerName(operation, changed), error.message);
}

// Whether the place of a problem worked before the change: a parameter without a problem, or a panel
// with an outline and without one. A panel that had no outline, or a problem already, did not: mending
// it may bring out what else is wrong with it.
bool worked(const Error& error,
            const Document& changed,
            const Document& from,
            const Result& before) {
    if (const Param* parameter = std::get_if<Param>(&error.where)) {
        return from.contains(*parameter) && !before.failed(*parameter);
    }
    const OpId operation = std::get<OpId>(error.where);
    if (!changed.contains(operation)) {
        return false;
    }
    const PanelId panel = changed.panelOf(operation);
    const PanelResult* was = findBy(before.panels, panel, &PanelResult::panel);
    if (!was || was->pattern.edges.empty()) {
        return false;
    }
    return std::ranges::none_of(from.operations(panel), [&](OpId one) { return before.failed(one); });
}

// Why a change is refused, in words; empty if it is not. It is when something that worked has a problem
// after it, or when there are more problems than before.
std::optional<std::string> refusal(const Result& after,
                                   const Document& changed,
                                   const Result& before,
                                   const Document& from) {
    for (const Error& error : after.errors) {
        if (worked(error, changed, from, before)) {
            return inWords(error, changed);
        }
    }
    if (after.errors.size() <= before.errors.size()) {
        return std::nullopt;
    }
    for (const Error& error : after.errors) {
        const bool known =
            std::ranges::any_of(before.errors, [&](const Error& old) { return old.where == error.where && old.message == error.message; });
        if (!known) {
            return inWords(error, changed);
        }
    }
    return "it would cause a problem";
}

// A layer the change adds that does not work itself is not added, whatever else the change may break: a line
// across a hole, a cut that keeps nothing. What it breaks further on is the honest result of adding it.
std::optional<std::string> newLayerFails(const Result& after,
                                         const Document& changed,
                                         const Document& from) {
    for (const Error& error : after.errors) {
        if (const OpId* layer = std::get_if<OpId>(&error.where); layer && changed.contains(*layer) && !from.contains(*layer)) {
            return inWords(error, changed);
        }
    }
    return std::nullopt;
}

// Why a change is refused that gives an exact copy a layer of its own: it is changed only in its source.
std::optional<std::string> exactCopyGrows(const Document& changed,
                                          const Document& from) {
    for (const PanelId panel : changed.panels()) {
        if (!from.contains(panel)) {
            continue;
        }
        const std::vector<OpId> layers = changed.operations(panel);
        const Instance* instance = layers.empty() ? nullptr : std::get_if<Instance>(&changed.get(layers.front()));
        if (!instance || !instance->exact) {
            continue;
        }
        const std::vector<OpId> before = from.operations(panel);
        if (std::ranges::all_of(layers, [&](OpId layer) { return std::ranges::contains(before, layer); })) {
            continue;
        }
        const std::string source = changed.contains(instance->source) ? changed.get(instance->source).name : std::string("its source");
        return std::format("{} is an exact copy of {}. Change {}, or untick Exact copy in its Instance layer to draft it further.",
                           changed.get(panel).name, source, source);
    }
    return std::nullopt;
}

// The outlines of a document that is to be the one edited; without the memory
// for them, std::bad_alloc, as for anything else there is no memory for.
std::shared_ptr<const Result> outlinesOf(const Document& doc) {
    auto shapes = std::make_shared<const Result>(evaluate(doc));
    if (shapes->outOfMemory) {
        throw std::bad_alloc();
    }
    return shapes;
}

// A measurement that a formula used is gone from `next`, or is another length.
bool usedMeasurementChanged(const Result& before,
                            const Document& next) {
    return std::ranges::any_of(before.measurements, [&](const MeasurementValue& was) {
        return was.used && (!next.contains(was.measurement) || next.get(was.measurement).eased() != was.length);
    });
}

}  // namespace

Editor::Editor(Document document)
    : m_document(std::move(document)),
      m_shapes(std::make_shared<const Result>(evaluate(m_document))) {
    placeNewPanels(m_document, *m_shapes);
}

// A document moves between the history and the editor without fail.
static_assert(std::is_nothrow_move_constructible_v<Document> && std::is_nothrow_move_assignable_v<Document>);

void Editor::makeRoom(std::vector<Kept>& steps) {
    if (steps.size() == steps.capacity()) {
        steps.reserve(std::max<std::size_t>(16, 2 * steps.capacity()));
    }
}

// Room for a step is made first: it is the last thing that can fail, and until here nothing has changed.
void Editor::takeStep(Document&& left) {
    makeRoom(m_undo);
    m_undo.push_back({std::move(left), m_step, m_content});
    m_step = ++m_lastStep;
}

std::expected<void, std::string> Editor::make(const Document& from,
                                              const std::shared_ptr<const Result>& before,
                                              const Verb& verb,
                                              ChangeRules rules,
                                              bool newStep) try {
    Document next = from;
    try {
        if (std::expected<void, std::string> done = verb(next, *before); !done) {
            return done;
        }
    } catch (const std::bad_alloc&) {
        throw;
    } catch (const std::exception& problem) {
        return std::unexpected(std::string(problem.what()));
    }
    if (std::optional<std::string> why = exactCopyGrows(next, from)) {
        return std::unexpected(std::move(*why));
    }
    std::shared_ptr<const Result> shapes = before;
    if (rules.touches == Touches::Shapes || (rules.touches == Touches::Measurements && usedMeasurementChanged(*before, next))) {
        shapes = std::make_shared<const Result>(evaluate(next));
        if (shapes->outOfMemory) {
            return std::unexpected(noMemory);  // whatever the rules: there are no outlines
        }
        std::optional<std::string> why;
        if (rules.ifItBreaks == IfItBreaks::Refuse) {
            why = refusal(*shapes, next, *before, from);
        } else if (rules.ifItBreaks == IfItBreaks::Allow) {
            why = newLayerFails(*shapes, next, from);
        }
        if (why) {
            return std::unexpected(std::move(*why));
        }
        if (rules.grows != Grows::WhereDragged) {
            keepSeamsInPlace(next, *before, *shapes, rules.grows);
        }
    }
    placeNewPanels(next, *shapes);
    if (newStep) {
        takeStep(std::move(m_document));  // the last that can fail
    }
    m_document = std::move(next);
    if (shapes != m_shapes) {
        m_shapes = std::move(shapes);
        ++m_shapesVersion;
        ++m_meshVersion;
    } else if (rules.touches == Touches::MeshOnly) {
        ++m_meshVersion;
    }
    m_content = ++m_lastContent;
    m_redo.clear();
    ++m_version;
    return {};
} catch (const std::bad_alloc&) {
    return std::unexpected(noMemory);
}

namespace {

constexpr const char* editIsOver = "Something else was done in the meantime. Begin again.";

// A change that cannot say why it fails, as a verb.
auto whole(const std::function<void(Document&)>& verb) {
    return [&verb](Document& doc, const Result&) -> std::expected<void, std::string> {
        verb(doc);
        return {};
    };
}

}  // namespace

std::expected<void, std::string> Editor::alone(const Verb& verb,
                                               ChangeRules rules) {
    m_open.reset();
    return make(m_document, m_shapes, verb, rules, true);
}

std::expected<void, std::string> Editor::added(Edit edit,
                                               const Verb& verb,
                                               ChangeRules rules) {
    Open* const open = openOf(edit);
    if (!open) {
        return std::unexpected(editIsOver);
    }
    std::expected<void, std::string> made = make(m_document, m_shapes, verb, rules, !open->stepTaken);
    if (!made) {
        return made;
    }
    open->stepTaken = true;
    open->previewFrom.reset();  // the next preview starts from here
    return made;
}

std::expected<void, std::string> Editor::shown(Edit edit,
                                               const Verb& verb,
                                               ChangeRules rules) {
    Open* const open = openOf(edit);
    if (!open) {
        return std::unexpected(editIsOver);
    }
    if (!open->previewFrom) {
        open->previewFrom = PreviewFrom{m_document, m_shapes};
    }
    const PreviewFrom& from = *open->previewFrom;
    std::expected<void, std::string> made = make(from.document, from.shapes, verb, rules, !open->stepTaken);
    if (made) {
        open->stepTaken = true;
    }
    return made;
}

std::expected<void, std::string> Editor::change(const std::function<void(Document&)>& verb,
                                                ChangeRules rules) {
    return alone(whole(verb), rules);
}

std::expected<void, std::string> Editor::change(Edit edit,
                                                const std::function<void(Document&)>& verb,
                                                ChangeRules rules) {
    return added(edit, whole(verb), rules);
}

Edit Editor::begin() {
    m_open = Open{Edit{++m_lastEdit}};
    return m_open->edit;
}

void Editor::addStep(Edit edit) {
    Open* const open = openOf(edit);
    if (!open || open->stepTaken) {
        return;
    }
    takeStep(Document(m_document));
    open->stepTaken = true;
    m_redo.clear();
    ++m_version;
}

void Editor::commit(Edit edit) {
    if (editing(edit)) {
        m_open.reset();
    }
}

bool Editor::cancel(Edit edit) {
    const Open* const open = openOf(edit);
    if (!open) {
        return false;
    }
    const bool taken = open->stepTaken;
    m_open.reset();
    if (!taken) {
        return false;
    }
    undo();  // an edit has one step
    m_redo.clear();
    return true;
}

bool Editor::reaches(std::uint64_t step) const {
    const auto isIt = [&](const Kept& kept) { return kept.step == step; };
    return step == m_step || std::ranges::any_of(m_undo, isIt) || std::ranges::any_of(m_redo, isIt);
}

bool Editor::undo() { return goTo(m_undo, m_redo); }

bool Editor::redo() { return goTo(m_redo, m_undo); }

bool Editor::goTo(std::vector<Kept>& from,
                  std::vector<Kept>& to) {
    m_open.reset();
    if (from.empty()) {
        return false;
    }
    // All that can fail comes first: until it is done, nothing has changed.
    std::shared_ptr<const Result> shapes = outlinesOf(from.back().document);
    makeRoom(to);
    Kept& next = from.back();
    to.push_back(
        {std::exchange(m_document, std::move(next.document)), std::exchange(m_step, next.step), std::exchange(m_content, next.content)});
    from.pop_back();
    m_shapes = std::move(shapes);
    ++m_shapesVersion;
    ++m_meshVersion;
    ++m_version;
    return true;
}

void Editor::replace(Document document) {
    std::shared_ptr<const Result> shapes = outlinesOf(document);
    placeNewPanels(document, *shapes);
    m_open.reset();
    m_document = std::move(document);
    m_undo.clear();
    m_redo.clear();
    m_step = ++m_lastStep;
    m_content = m_saved = ++m_lastContent;
    m_shapes = std::move(shapes);
    ++m_shapesVersion;
    ++m_meshVersion;
    ++m_version;
}

}  // namespace twintailor::session
