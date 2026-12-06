#include "twintailor/session/Editor.h"

#include <algorithm>
#include <exception>
#include <format>
#include <new>
#include <type_traits>
#include <utility>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "twintailor/sim/Layout.h"
#include "Sewn.h"

namespace twintailor::session {

namespace {

constexpr const char* noMemory = "There is not enough memory for this change, so nothing was changed. Close other programs and try again.";

// Panels that have an outline and no place in space yet get one. Pieces only
// used as a base are never in space.
void placeNewPanels(Document& doc, const Result& shapes) {
    for (const PanelResult& shape : shapes.panels) {
        if (!doc.contains(shape.panel)) continue;
        const Panel& panel = doc.get(shape.panel);
        if (panel.arrangement.placed || panel.construction) continue;
        const Arrangement place = sim::firstPlace(panel, shape.pattern);
        if (place.placed) doc.arrange(shape.panel, place);
    }
}

// Moves each reshaped panel's anchor, and its place on the table, with the
// sewn edges that kept their length (Grows::AwayFromSeams, and the sewn panels
// of Grows::InPlaceUnlessSewn).
void keepSeamsInPlace(Document& doc, const Result& before, const Result& after, Grows grows) {
    for (const PanelResult& now : after.panels) {
        if (!doc.contains(now.panel) || now.pattern.vertices.empty()) continue;
        if (grows == Grows::InPlaceUnlessSewn && !sewn(doc, now.panel)) continue;
        const Panel& panel = doc.get(now.panel);
        const PanelResult* was = findBy(before.panels, now.panel, &PanelResult::panel);
        if (!was || was->pattern.vertices.empty()) continue;
        const Vec2 from = sim::anchorOf(panel.arrangement, was->pattern);
        const Vec2 to = sim::anchorAfterChange(doc, now.panel, was->pattern, now.pattern, from);
        // Its outline did not move under it; one with no anchor said is anchored at the middle of its box,
        // which moves when the box changes about sewn edges that stay, as when a cut is switched off.
        if (to == from && (panel.arrangement.anchor || sim::anchorOf({}, now.pattern) == to)) continue;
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
std::string inWords(const Error& error, const Document& changed) {
    if (const Param* parameter = std::get_if<Param>(&error.where))
        return changed.contains(*parameter) ? std::format("{} {}", changed.get(*parameter).name, error.message) : error.message;
    const OpId operation = std::get<OpId>(error.where);
    if (!changed.contains(operation)) return error.message;
    return std::format("in {}, {}: {}", changed.get(changed.panelOf(operation)).name, layerName(operation, changed), error.message);
}

// Whether the place of a problem worked before the change: a parameter without a problem, or a panel
// with an outline and without one. A panel that had no outline, or a problem already, did not: mending
// it may bring out what else is wrong with it.
bool worked(const Error& error, const Document& changed, const Document& from, const Result& before) {
    if (const Param* parameter = std::get_if<Param>(&error.where)) return from.contains(*parameter) && !before.failed(*parameter);
    const OpId operation = std::get<OpId>(error.where);
    if (!changed.contains(operation)) return false;
    const PanelId panel = changed.panelOf(operation);
    const PanelResult* was = findBy(before.panels, panel, &PanelResult::panel);
    if (!was || was->pattern.edges.empty()) return false;
    return std::ranges::none_of(from.operations(panel), [&](OpId one) { return before.failed(one); });
}

// Why a change is refused, in words; empty if it is not. It is when something that worked has a problem
// after it, or when there are more problems than before.
// The problem of a layer says which of its numbers mends it and which edge or corner it works on, so that a
// window can show the words beside them.
Problem problemOf(const Error& error, const Document& changed) {
    Problem problem{.sentence = inWords(error, changed)};
    const OpId* const layer = std::get_if<OpId>(&error.where);
    if (!layer || !changed.contains(*layer)) return problem;
    problem.panel = changed.panelOf(*layer);
    problem.layer = *layer;
    problem.field = error.field;
    for (const ReferenceField& slot : references(changed.get(*layer))) {
        if (const EdgeRef* edge = std::get_if<EdgeRef>(&slot.value)) problem.edge = *edge;
        else if (const CornerRef* corner = std::get_if<CornerRef>(&slot.value)) problem.corner = *corner;
        if (problem.edge || problem.corner) break;
    }
    return problem;
}

std::optional<Problem> refusal(const Result& after, const Document& changed, const Result& before, const Document& from) {
    for (const Error& error : after.errors)
        if (worked(error, changed, from, before)) return problemOf(error, changed);
    if (after.errors.size() <= before.errors.size()) return std::nullopt;
    for (const Error& error : after.errors) {
        const bool known = std::ranges::any_of(before.errors, [&](const Error& old) { return old.where == error.where && old.message == error.message; });
        if (!known) return problemOf(error, changed);
    }
    return Problem{.sentence = "it would cause a problem"};
}

// The outlines of a document that is to be the one edited; without the memory
// for them, std::bad_alloc, as for anything else there is no memory for.
std::shared_ptr<const Result> outlinesOf(const Document& doc) {
    auto shapes = std::make_shared<const Result>(evaluate(doc));
    if (shapes->outOfMemory) throw std::bad_alloc();
    return shapes;
}

// A measurement that a formula used is gone from `next`, or is another length.
bool usedMeasurementChanged(const Result& before, const Document& next) {
    return std::ranges::any_of(before.measurements, [&](const MeasurementValue& was) {
        return was.used && (!next.contains(was.measurement) || next.get(was.measurement).eased() != was.length);
    });
}

} // namespace

Editor::Editor(Document document) : document_(std::move(document)), shapes_(std::make_shared<const Result>(evaluate(document_))) {
    placeNewPanels(document_, *shapes_);
}

// A document moves between the history and the editor without fail.
static_assert(std::is_nothrow_move_constructible_v<Document> && std::is_nothrow_move_assignable_v<Document>);

void Editor::makeRoom(std::vector<Kept>& steps) {
    if (steps.size() == steps.capacity()) steps.reserve(std::max<std::size_t>(16, 2 * steps.capacity()));
}

// Room for a step is made first: it is the last thing that can fail, and until here nothing has changed.
void Editor::takeStep(Document&& left) {
    makeRoom(undo_);
    undo_.push_back({std::move(left), step_, content_});
    step_ = ++lastStep_;
}

std::expected<void, std::string> Editor::make(const Document& from, const std::shared_ptr<const Result>& before, const Verb& verb,
                                              ChangeRules rules, bool newStep) try {
    Document next = from;
    // Said where it is known, until the next change.
    const auto refused = [this](Problem problem) {
        std::string sentence = problem.sentence;
        problem_ = std::move(problem);
        problemAt_ = version_;
        return std::unexpected(std::move(sentence));
    };
    try {
        if (std::expected<void, std::string> done = verb(next, *before); !done) return refused(Problem{.sentence = std::move(done.error())});
    } catch (const std::bad_alloc&) {
        throw;
    } catch (const std::exception& problem) {
        return refused(Problem{.sentence = problem.what()});
    }
    std::shared_ptr<const Result> shapes = before;
    if (rules.touches == Touches::Shapes || (rules.touches == Touches::Measurements && usedMeasurementChanged(*before, next))) {
        shapes = std::make_shared<const Result>(evaluate(next));
        if (shapes->outOfMemory) return refused(Problem{.sentence = noMemory});  // whatever the rules: there are no outlines
        if (rules.ifItBreaks == IfItBreaks::Refuse)
            if (std::optional<Problem> why = refusal(*shapes, next, *before, from)) return refused(std::move(*why));
        if (rules.grows != Grows::WhereDragged) keepSeamsInPlace(next, *before, *shapes, rules.grows);
    }
    placeNewPanels(next, *shapes);
    if (newStep) takeStep(std::move(document_));  // the last that can fail
    document_ = std::move(next);
    if (shapes != shapes_) {
        shapes_ = std::move(shapes);
        ++shapesVersion_;
    }
    content_ = ++lastContent_;
    redo_.clear();
    ++version_;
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

} // namespace

std::expected<void, std::string> Editor::alone(const Verb& verb, ChangeRules rules) {
    open_.reset();
    return make(document_, shapes_, verb, rules, true);
}

std::expected<void, std::string> Editor::added(Edit edit, const Verb& verb, ChangeRules rules) {
    Open* const open = openOf(edit);
    if (!open) return std::unexpected(editIsOver);
    std::expected<void, std::string> made = make(document_, shapes_, verb, rules, !open->stepTaken);
    if (!made) return made;
    open->stepTaken = true;
    open->previewFrom.reset();  // the next preview starts from here
    return made;
}

std::expected<void, std::string> Editor::shown(Edit edit, const Verb& verb, ChangeRules rules) {
    Open* const open = openOf(edit);
    if (!open) return std::unexpected(editIsOver);
    if (!open->previewFrom) open->previewFrom = PreviewFrom{document_, shapes_};
    const PreviewFrom& from = *open->previewFrom;
    std::expected<void, std::string> made = make(from.document, from.shapes, verb, rules, !open->stepTaken);
    if (made) open->stepTaken = true;
    return made;
}

std::expected<void, std::string> Editor::change(const std::function<void(Document&)>& verb, ChangeRules rules) {
    return alone(whole(verb), rules);
}

std::expected<void, std::string> Editor::change(Edit edit, const std::function<void(Document&)>& verb, ChangeRules rules) {
    return added(edit, whole(verb), rules);
}

Edit Editor::begin() {
    open_ = Open{Edit{++lastEdit_}};
    return open_->edit;
}

void Editor::addStep(Edit edit) {
    Open* const open = openOf(edit);
    if (!open || open->stepTaken) return;
    takeStep(Document(document_));
    open->stepTaken = true;
    redo_.clear();
    ++version_;
}

void Editor::commit(Edit edit) {
    if (editing(edit)) open_.reset();
}

bool Editor::cancel(Edit edit) {
    const Open* const open = openOf(edit);
    if (!open) return false;
    const bool taken = open->stepTaken;
    open_.reset();
    if (!taken) return false;
    undo();  // an edit has one step
    redo_.clear();
    return true;
}

bool Editor::reaches(std::uint64_t step) const {
    const auto isIt = [&](const Kept& kept) { return kept.step == step; };
    return step == step_ || std::ranges::any_of(undo_, isIt) || std::ranges::any_of(redo_, isIt);
}

bool Editor::undo() { return goTo(undo_, redo_); }

bool Editor::redo() { return goTo(redo_, undo_); }

bool Editor::goTo(std::vector<Kept>& from, std::vector<Kept>& to) {
    open_.reset();
    if (from.empty()) return false;
    // All that can fail comes first: until it is done, nothing has changed.
    std::shared_ptr<const Result> shapes = outlinesOf(from.back().document);
    makeRoom(to);
    Kept& next = from.back();
    to.push_back({std::exchange(document_, std::move(next.document)), std::exchange(step_, next.step), std::exchange(content_, next.content)});
    from.pop_back();
    shapes_ = std::move(shapes);
    ++shapesVersion_;
    ++version_;
    return true;
}

void Editor::replace(Document document) {
    std::shared_ptr<const Result> shapes = outlinesOf(document);
    placeNewPanels(document, *shapes);
    open_.reset();
    document_ = std::move(document);
    undo_.clear();
    redo_.clear();
    step_ = ++lastStep_;
    content_ = saved_ = ++lastContent_;
    shapes_ = std::move(shapes);
    ++shapesVersion_;
    ++version_;
}

} // namespace twintailor::session
