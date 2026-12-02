#include "twintailor/core/Evaluate.h"

#include <algorithm>
#include <cmath>
#include <expected>
#include <format>
#include <new>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <utility>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "internal/DocumentAccess.h"
#include "internal/ExprNode.h"
#include "internal/Outline.h"
#include "internal/Shapes.h"

namespace twintailor {

namespace {

// A number, or the reason there isn't one.
using Value = std::expected<double, std::string>;

Value fail(std::string why) { return std::unexpected(std::move(why)); }

// A number that can be worked with and saved: a file holds no infinity.
Value finite(double number) {
    if (!std::isfinite(number)) return fail("the result is too large to be a number");
    return number;
}

// What a formula comes to. `parameter` says what one of its parameters does;
// the first thing without a value is what the whole formula reports. `measured`
// says what one of its measurements comes to.
template <class Parameter, class Measured>
Value compute(const ExprNode& n, const Parameter& parameter, const Measured& measured) {
    using Kind = ExprNode::Kind;
    if (n.kind == Kind::Number) return finite(n.number);
    if (n.kind == Kind::Parameter) return parameter(n.parameter);
    if (n.kind == Kind::Measurement) return measured(n.measurement);

    const Value a = compute(*n.a, parameter, measured);
    if (!a) return a;
    if (n.kind == Kind::Negate) return -*a;
    if (n.kind == Kind::Abs) return std::abs(*a);

    const Value b = compute(*n.b, parameter, measured);
    if (!b) return b;
    switch (n.kind) {
    case Kind::Add: return finite(*a + *b);
    case Kind::Subtract: return finite(*a - *b);
    case Kind::Multiply: return finite(*a * *b);
    case Kind::Divide: return *b == 0.0 ? fail("division by zero") : finite(*a / *b);
    case Kind::Min: return std::min(*a, *b);
    case Kind::Max: return std::max(*a, *b);
    default: return fail("unsupported expression");
    }
}

class Evaluator {
public:
    explicit Evaluator(const Document& doc) : doc_(doc) {
        const auto& entries = DocumentAccess::parameters(doc);
        parameters_.reserve(entries.size());
        for (std::size_t i = 0; i < entries.size(); ++i) parameters_.push_back({entries[i].id, i, State::Pending, 0.0});
        std::ranges::sort(parameters_, {}, idNumber);
        for (const MeasurementId m : doc.measurements()) result_.measurements.push_back({m, doc.get(m).length, false});
        for (const PanelId p : doc.panels()) panels_.push_back({p, State::Pending, {}});
    }

    // A panel's outline as `operation`, one of its own, gets to work on it.
    Pattern before(OpId operation) {
        const PanelId panel = doc_.panelOf(operation);
        // Marked as being built, so that a panel that leads back to itself is found.
        findBy(panels_, panel, &PanelState::panel)->state = State::Running;
        return build(panel, operation);
    }

    Result run() {
        for (const Param p : doc_.parameters()) (void)valueOf(p);  // each keeps its value, or reports why not
        for (const Param p : doc_.parameters())
            if (const ParameterState* s = stateOf(p); s && s->state == State::Done) result_.values.push_back({p, s->value});
        for (const PanelId panel : doc_.panels()) (void)patternOf(panel);  // an instance may have built it already
        placeGuides();
        for (PanelState& s : panels_) result_.panels.push_back({s.panel, std::move(s.pattern), std::move(s.guides), s.box});
        for (const SeamId id : doc_.seams()) {
            const Seam& seam = doc_.get(id);
            SeamResult sewn{id, {}, 0.0, 0.0};
            const Pattern* a = shapeOf(seam.a.panel);
            const Pattern* b = shapeOf(seam.b.panel);
            const auto usable = [](const Pattern* p, const EdgeRef& e) { return p && p->contains(e) && !p->edge(e).seam; };
            if (!usable(a, seam.a.edge) || !usable(b, seam.b.edge)) sewn.problem = "an edge of this seam no longer exists";
            else if (seam.a == seam.b) sewn.problem = "an edge cannot be sewn to itself";
            else {
                sewn.lengthA = a->length(seam.a.edge);
                sewn.lengthB = b->length(seam.b.edge);
            }
            result_.seams.push_back(std::move(sewn));
        }
        return std::move(result_);
    }

private:
    const Pattern* shapeOf(PanelId panel) const {
        const PanelResult* built = findBy(result_.panels, panel, &PanelResult::panel);
        return built ? &built->pattern : nullptr;
    }

    enum class State { Pending, Running, Done, Failed };
    struct ParameterState {
        Param parameter;
        std::size_t place;  // among the document's parameters
        State state;
        double value;
    };
    static uint32_t idNumber(const ParameterState& s) { return s.parameter.value; }
    struct PanelState {
        PanelId panel;
        State state;
        Pattern pattern;
        std::optional<Bounds> box{};  // of its first shape, which its guides are measured from
        std::vector<GuideLine> guides{};
    };

    // Problems found while rebuilding part of another panel for an offcut are
    // that panel's to report, and it reports them when it is built itself.
    void error(OpId op, std::string message) {
        if (quiet_ == 0) result_.errors.push_back({op, std::move(message)});
    }

    // ---- Measurements ----

    // What a formula that uses the measurement gets; the measurement is marked as used.
    Value measured(MeasurementId m) {
        MeasurementValue* const found = findBy(result_.measurements, m, &MeasurementValue::measurement);
        if (!found) return fail("refers to a measurement that no longer exists");
        found->used = true;
        return found->length;
    }

    // ---- Parameters ----

    // The parameter's state; nullptr when the document has no such parameter.
    // They are sorted by id: a search through all of them for each would take
    // minutes where there are very many.
    ParameterState* stateOf(Param p) {
        const auto found = std::ranges::lower_bound(parameters_, p.value, {}, idNumber);
        return found != parameters_.end() && found->parameter == p ? &*found : nullptr;
    }

    const Parameter& parameterOf(const ParameterState& s) const { return DocumentAccess::parameters(doc_)[s.place].parameter; }

    Value valueOf(Param p) {
        if (ParameterState* s = stateOf(p); s && s->state == State::Pending) workOut(*s);
        return asItStands(p);
    }

    // What a parameter says to a formula that uses it, once it is not waiting to
    // be worked out.
    Value asItStands(Param p) {
        const ParameterState* s = stateOf(p);
        if (!s) return fail("refers to a parameter that no longer exists");
        if (s->state == State::Done) return s->value;
        const std::string& name = parameterOf(*s).name;
        if (s->state == State::Running) return fail(std::format("circular reference through '{}'", name));
        return fail(std::format("depends on '{}', which has an error", name));
    }

    // Works out `first`, and before it the parameters its formula needs, from a
    // list of those that wait: worked out each from inside the one that needs it,
    // a long chain of them would run out of stack.
    void workOut(ParameterState& first) {
        std::vector<ParameterState*> waiting{&first};  // the one needed next is last
        while (!waiting.empty()) {
            ParameterState& s = *waiting.back();
            s.state = State::Running;
            ParameterState* needed = nullptr;
            const Value v = compute(
                ExprAccess::node(parameterOf(s).value),
                [&](Param p) -> Value {
                    ParameterState* other = stateOf(p);
                    if (!other || other->state != State::Pending) return asItStands(p);
                    needed = other;
                    return fail({});  // gives this formula up until that one is worked out
                },
                [&](MeasurementId m) { return measured(m); });
            if (needed) {
                waiting.push_back(needed);
                continue;
            }
            waiting.pop_back();
            if (v) {
                s.state = State::Done;
                s.value = *v;
            } else {
                s.state = State::Failed;
                result_.errors.push_back({s.parameter, v.error()});
            }
        }
    }

    // ---- Guides ----

    // Where each guide lies on each panel it is on, measured from the panel's first shape, and what is
    // wrong with one that cannot be placed.
    void placeGuides() {
        const std::vector<GuideId> all = doc_.guides();
        for (const GuideId id : all) result_.guides.push_back({id, {}});
        for (PanelState& panel : panels_) {
            if (!panel.box || panel.pattern.edges.empty()) continue;
            Bounds span = *panel.box;
            if (const std::optional<Bounds> whole = bounds(panel.pattern)) {
                span.include(whole->min);
                span.include(whole->max);
            }
            constexpr double beyond = 2.0;  // cm
            span = {{span.min.x - beyond, span.min.y - beyond}, {span.max.x + beyond, span.max.y + beyond}};
            std::vector<GuidePlace> places(all.size());
            for (std::size_t i = 0; i < all.size(); ++i) {
                if (!std::ranges::contains(doc_.get(all[i]).panels, panel.panel)) continue;
                const Value at = guideAt(all, i, places, panel);
                if (!at) {
                    GuideResult& says = result_.guides[i];
                    if (says.problem.empty()) says.problem = at.error();
                    continue;
                }
                const Guide& guide = doc_.get(all[i]);
                const bool level = guide.direction == GuideDirection::Level;
                panel.guides.push_back({all[i], guide.direction, *at, level ? Vec2{span.min.x, *at} : Vec2{*at, span.min.y}, level ? Vec2{span.max.x, *at} : Vec2{*at, span.max.y}});
            }
        }
    }

    struct GuidePlace {
        State state = State::Pending;
        Value at = fail({});
    };

    // Where guide number `i` lies on `panel`, hanging on its anchor.
    Value guideAt(const std::vector<GuideId>& all, std::size_t i, std::vector<GuidePlace>& places, const PanelState& panel) {
        GuidePlace& place = places[i];
        if (place.state == State::Running) return fail("guides hang on each other in a loop");
        if (place.state != State::Pending) return place.at;
        place.state = State::Running;
        place.at = hung(all, i, places, panel);
        place.state = State::Done;
        return place.at;
    }

    Value hung(const std::vector<GuideId>& all, std::size_t i, std::vector<GuidePlace>& places, const PanelState& panel) {
        const Guide& guide = doc_.get(all[i]);
        const bool level = guide.direction == GuideDirection::Level;
        const Value distance = eval(guide.distance);
        if (!distance) return fail(std::format("its distance has no value: {}", distance.error()));
        const Bounds& box = *panel.box;
        if (const PanelSide* side = std::get_if<PanelSide>(&guide.from)) {
            const bool acrossIt = *side == PanelSide::Top || *side == PanelSide::Bottom;
            if (acrossIt != level)
                return fail(level ? "a level guide hangs from the top or the bottom of a panel, or from another level guide"
                                  : "an upright guide hangs from the left or the right of a panel, or from another upright guide");
            switch (*side) {
            case PanelSide::Top: return box.max.y - *distance;
            case PanelSide::Bottom: return box.min.y + *distance;
            case PanelSide::Left: return box.min.x + *distance;
            case PanelSide::Right: return box.max.x - *distance;
            }
        }
        const GuideId anchor = std::get<GuideId>(guide.from);
        const auto found = std::ranges::find(all, anchor);
        if (found == all.end()) return fail("it hangs on a guide that was removed");
        const Guide& other = doc_.get(anchor);
        if (other.direction != guide.direction) return fail(std::format("it hangs on '{}', which runs the other way", other.name));
        if (!std::ranges::contains(other.panels, panel.panel))
            return fail(std::format("it hangs on '{}', which is not on '{}'", other.name, doc_.get(panel.panel).name));
        const Value from = guideAt(all, static_cast<std::size_t>(found - all.begin()), places, panel);
        if (!from) return from;
        return level ? *from - *distance : *from + *distance;
    }

    // ---- Expressions ----

    Value eval(const Expr& e) {
        return compute(
            ExprAccess::node(e), [&](Param p) { return valueOf(p); }, [&](MeasurementId m) { return measured(m); });
    }

    // The values of an operation's formula fields, in fields() order, checked
    // against each field's limits. Nothing (with errors on the operation) if
    // any field has no value or breaks its limits.
    std::optional<std::vector<double>> fieldValues(const OpData& data, OpId op) {
        std::vector<double> values;
        bool usable = true;
        for (const Field& field : fields(data)) {
            const Value v = eval(field.value);
            if (!v) {
                error(op, std::format("{} {}", field.label, v.error()));
                usable = false;
            } else if (!field.limits.allows(*v)) {
                error(op, std::format("{} {}; it is {:g}", field.label, field.limits.rule(), *v));
                usable = false;
            } else {
                values.push_back(*v);
            }
        }
        if (!usable) return std::nullopt;
        return values;
    }

    // ---- Panels ----

    // A panel's finished outline. Panels are built on demand so that an
    // instance can ask for its source; the reason instead when the panel is
    // gone or the request loops back on itself.
    std::expected<const Pattern*, std::string> patternOf(PanelId panel) {
        PanelState* s = findBy(panels_, panel, &PanelState::panel);
        if (!s) return std::unexpected("the source panel no longer exists");
        if (s->state == State::Running) return std::unexpected("the panel is an instance of itself, directly or through other panels");
        if (s->state == State::Pending) buildWithSources(*s);
        return &s->pattern;
    }

    // Builds a panel, and before it those it is an instance of, directly or
    // through others, the farthest first: built each from inside the one that
    // follows it, a long chain of them would run out of stack.
    void buildWithSources(PanelState& wanted) {
        std::vector<PanelState*> chain;
        for (PanelState* next = &wanted; next && next->state == State::Pending;) {
            next->state = State::Running;
            chain.push_back(next);
            const std::optional<PanelId> source = sourceOf(next->panel);
            next = source ? findBy(panels_, *source, &PanelState::panel) : nullptr;
        }
        for (PanelState* panel : chain | std::views::reverse) {
            const int quiet = std::exchange(quiet_, 0);  // this is the panel's own build: report its problems
            Pattern built = build(panel->panel, std::nullopt, &panel->box);
            quiet_ = quiet;
            panel->pattern = std::move(built);
            panel->state = State::Done;
        }
    }

    // The source of the panel's first step, if that step is an instance: the
    // outline that building the panel asks for.
    std::optional<PanelId> sourceOf(PanelId panel) const {
        for (const OpId op : doc_.operations(panel)) {
            if (!doc_.enabled(op)) continue;
            const OpData& data = doc_.get(op);
            if (const Mirror* mirror = std::get_if<Mirror>(&data); mirror && mirror->appliedLast) continue;
            const Instance* instance = std::get_if<Instance>(&data);
            return instance ? std::optional(instance->source) : std::nullopt;
        }
        return std::nullopt;
    }

    // Runs a panel's operations top to bottom. A failed operation is reported
    // and skipped, so the panel keeps the result of the last good one.
    // Operations that are switched off are skipped. Mirrors marked
    // "applied last" wait until every other operation has run.
    //
    // With `stopBefore`, only the operations above that one are run, and no
    // waiting mirror: the result is what that operation gets to work on.
    Pattern build(PanelId panel, std::optional<OpId> stopBefore = std::nullopt, std::optional<Bounds>* firstShape = nullptr) {
        Pattern pattern;
        bool first = true;
        std::vector<OpId> waiting;
        for (OpId op : doc_.operations(panel)) {
            if (stopBefore && op == *stopBefore) return pattern;
            if (!doc_.enabled(op)) continue;
            const OpData& data = doc_.get(op);
            if (const Mirror* mirror = std::get_if<Mirror>(&data); mirror && mirror->appliedLast) {
                waiting.push_back(op);
                continue;
            }
            if (const std::optional<std::vector<double>> values = fieldValues(data, op))
                std::visit([&](const auto& typed) { apply(typed, *values, op, first, pattern); }, data);
            if (first && firstShape && !pattern.edges.empty()) *firstShape = bounds(pattern);
            first = false;
        }
        for (const OpId op : waiting) {
            apply(std::get<Mirror>(doc_.get(op)), {}, op, first, pattern);
            first = false;
        }
        return pattern;
    }

    // Starting operations create the outline, so they must come first.
    bool starts(bool first, const char* what, OpId op) {
        if (!first) error(op, std::format("{} must be the first operation of its panel", what));
        return first;
    }

    // Modifying operations need an outline. If the starting operation failed
    // there is none, and that failure is already reported.
    bool modifies(bool first, const char* what, OpId op, const Pattern& pattern) {
        if (first) error(op, std::format("{} needs an outline: add a starting operation before it", what));
        return !first && !pattern.edges.empty();
    }

    // The edge or corner called `name`, one of the outline's. When it has none
    // of that name: nullptr, and `what` is reported as not there.
    template <class Item, class Name>
    Item* named(std::vector<Item>& items, const Name& name, OpId op, const char* what) {
        Item* found = findBy(items, name, &Item::name);
        if (!found) error(op, std::format("{} does not exist; an earlier operation may have removed it", what));
        return found;
    }

    // Makes `change` on a copy of the outline and keeps the copy only if all of
    // it worked, so that a failed operation leaves nothing half done.
    template <class Change>
    void attempt(Pattern& pattern, OpId op, const Change& change) {
        Pattern changed = pattern;
        if (const outline::Problem problem = change(changed)) error(op, *problem);
        else pattern = std::move(changed);
    }

    // ---- Starting operations ----

    // Each apply() gets its operation's field values in fields() order,
    // already checked against their limits.

    void apply(const Rect&, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (starts(first, "a rectangle", op)) pattern = outline::rectangle(op, value[0], value[1]);
    }

    void apply(const Circle&, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (starts(first, "a circle", op)) pattern = outline::circle(op, value[0], value[1]);
    }

    void apply(const RingSector&, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (starts(first, "a ring sector", op)) pattern = outline::ringSector(op, value[0], value[1], value[2]);
    }

    void apply(const Instance& instance, const std::vector<double>&, OpId op, bool first, Pattern& pattern) {
        if (!starts(first, "an instance", op)) return;
        const std::expected<const Pattern*, std::string> source = patternOf(instance.source);
        if (!source) {
            error(op, source.error());
            return;
        }
        pattern = **source;
        if (instance.mirrored) outline::flip(pattern);
    }

    void apply(const Offcut& offcut, const std::vector<double>&, OpId op, bool first, Pattern& pattern) {
        if (!starts(first, "an offcut", op)) return;
        const OpId cutId = offcut.of.id;
        const Cut* cut = doc_.contains(cutId) ? std::get_if<Cut>(&doc_.get(cutId)) : nullptr;
        if (!cut) {
            error(op, "the cut this piece comes from no longer exists");
            return;
        }
        // The other panel is whole then: a piece of it would be there twice.
        if (!doc_.enabled(cutId)) {
            error(op, "the cut this piece comes from is switched off; switch it on to have the piece back");
            return;
        }
        if (depth_ >= 16) {
            error(op, "panels are cut from each other in a loop");
            return;
        }
        // Rebuild the other panel up to its cut, then cut the other way.
        ++depth_;
        ++quiet_;
        Pattern whole = build(doc_.panelOf(cutId), cutId);
        --quiet_;
        --depth_;
        if (!whole.contains(cut->along)) {
            error(op, "the cut this piece comes from has no line to follow");
            return;
        }
        const InternalLine line = whole.line(cut->along);
        const outline::Problem problem = outline::cut(whole, line.start, line.end, cut->keep != Cut::Side::Left,
                                                      offcut.of.edge(), offcut.of.start(), offcut.of.end());
        if (problem) error(op, *problem);
        else pattern = std::move(whole);
    }

    // ---- Modifying operations ----

    void apply(const Curve& curve, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a curve", op, pattern)) return;
        Edge* edge = named(pattern.edges, curve.edge, op, "the edge to curve");
        if (!edge) return;
        edge->cubic.reset();
        edge->arc = outline::arcFromBulge(pattern.vertices[edge->start].position, pattern.vertices[edge->end].position, value[0]);
    }

    void apply(const Bezier& bezier, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a free curve", op, pattern)) return;
        Edge* edge = named(pattern.edges, bezier.edge, op, "the edge to curve");
        if (!edge) return;
        const Vec2 start = pattern.vertices[edge->start].position;
        const Vec2 end = pattern.vertices[edge->end].position;
        edge->arc.reset();
        edge->cubic = CubicCurve{start + Vec2{value[0], value[1]}, end + Vec2{value[2], value[3]}};
    }

    void apply(const Line& line, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a line", op, pattern)) return;
        const Vertex* from = named(pattern.vertices, line.from, op, "the corner the line starts from");
        if (!from) return;
        const Vec2 start = from->position;
        const std::optional<Vec2> end = outline::firstHit(pattern, start, value[0]);
        if (!end) {
            error(op, "the line points away from the panel and never crosses it");
            return;
        }
        pattern.lines.push_back({LineRef{op}, start, *end});
    }

    void apply(const LineBetween& line, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a line", op, pattern)) return;
        const char* const attached = "an edge the line is attached to";
        const Edge* from = named(pattern.edges, line.from.edge, op, attached);
        if (!from) return;
        const Edge* to = named(pattern.edges, line.to.edge, op, attached);
        if (!to) return;
        const Vec2 start = outline::pointAt(pattern, *from, value[0]);
        const Vec2 end = outline::pointAt(pattern, *to, value[1]);
        if (length(end - start) < 1e-6) {
            error(op, "the line starts and ends at the same point");
            return;
        }
        pattern.lines.push_back({LineRef{op}, start, end});
    }

    void apply(const Cut& cut, const std::vector<double>&, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a cut", op, pattern)) return;
        if (!pattern.contains(cut.along)) {
            error(op, "the line to cut along does not exist in this panel");
            return;
        }
        const InternalLine line = pattern.line(cut.along);
        const OpRef<Cut> names(op);
        attempt(pattern, op, [&](Pattern& changed) {
            return outline::cut(changed, line.start, line.end, cut.keep == Cut::Side::Left, names.edge(), names.start(), names.end());
        });
    }

    void apply(const Mirror& mirror, const std::vector<double>&, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a mirror", op, pattern)) return;
        attempt(pattern, op, [&](Pattern& changed) { return outline::mirror(changed, mirror.across, op); });
    }

    void apply(const AdjustPoint& adjust, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a point adjustment", op, pattern)) return;
        const Vertex* corner = named(pattern.vertices, adjust.corner, op, "the corner to adjust");
        if (!corner) return;
        const auto vertex = static_cast<std::size_t>(corner - pattern.vertices.data());
        attempt(pattern, op, [&](Pattern& changed) { return outline::moveCorners(changed, {{vertex, {value[0], value[1]}}}); });
    }

    void apply(const SetLength& set, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a length", op, pattern)) return;
        const Edge* edge = named(pattern.edges, set.edge, op, "the edge to give a length");
        if (!edge) return;
        const auto index = static_cast<std::size_t>(edge - pattern.edges.data());
        attempt(pattern, op, [&](Pattern& changed) { return outline::setLength(changed, index, value[0], set.keeping); });
    }

    void apply(const AddPoint& point, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a point", op, pattern)) return;
        const OpRef<AddPoint> names(op);
        attempt(pattern, op, [&](Pattern& changed) {
            return outline::addPoint(changed, point.at.edge, value[0], names.corner(), names.after(point.at.edge));
        });
    }

    void apply(const Scale&, const std::vector<double>& value, OpId op, bool first, Pattern& pattern) {
        if (!modifies(first, "a scale", op, pattern)) return;
        attempt(pattern, op, [&](Pattern& changed) { return outline::scale(changed, value[0], value[1]); });
    }

    const Document& doc_;
    std::vector<ParameterState> parameters_;
    std::vector<PanelState> panels_;
    Result result_;
    int quiet_ = 0;  // above zero: operation problems are not recorded
    int depth_ = 0;  // how many offcuts deep the current build is
};

} // namespace

const std::vector<GuideLine>& Result::guidesOn(PanelId panel) const {
    return orThrow(findBy(panels, panel, &PanelResult::panel), "twintailor::Result: unknown panel").guides;
}

const std::string& Result::problem(GuideId guide) const {
    return orThrow(findBy(guides, guide, &GuideResult::guide), "twintailor::Result: unknown guide").problem;
}

const SeamResult& Result::operator[](SeamId seam) const {
    return orThrow(findBy(seams, seam, &SeamResult::seam), "twintailor::Result: unknown seam");
}

bool Result::failed(Param parameter) const {
    return std::ranges::contains(errors, decltype(Error::where)(parameter), &Error::where);
}

bool Result::failed(OpId operation) const {
    return std::ranges::contains(errors, decltype(Error::where)(operation), &Error::where);
}

double Result::operator[](Param parameter) const {
    return orThrow(findBy(values, parameter, &ParameterValue::parameter), "twintailor::Result: parameter has no value").value;
}

const Pattern& Result::operator[](PanelId panel) const {
    return orThrow(findBy(panels, panel, &PanelResult::panel), "twintailor::Result: unknown panel").pattern;
}

std::optional<double> valueOf(const Expr& expr, const Result& result) {
    const Value value = compute(
        ExprAccess::node(expr),
        [&](Param parameter) -> Value {
            if (const ParameterValue* v = findBy(result.values, parameter, &ParameterValue::parameter)) return v->value;
            return fail("refers to a parameter that has no value");
        },
        [&](MeasurementId measurement) -> Value {
            if (const MeasurementValue* v = findBy(result.measurements, measurement, &MeasurementValue::measurement)) return v->length;
            return fail("refers to a measurement that no longer exists");
        });
    return value ? std::optional<double>(*value) : std::nullopt;
}

std::size_t bake(Document& doc, PanelId panel) {
    const Result result = evaluate(doc);
    std::size_t replaced = 0;
    for (const OpId op : doc.operations(panel))
        for (const Field& field : fields(doc.get(op))) {
            if (asNumber(field.value)) continue;
            if (const std::optional<double> value = valueOf(field.value, result)) {
                doc.set(op, field.id, Expr(*value));
                ++replaced;
            }
        }
    return replaced;
}

Pattern outlineBefore(const Document& doc, OpId operation) {
    if (!doc.contains(operation)) return {};
    return Evaluator(doc).before(operation);
}

Result evaluateUpTo(const Document& doc, OpId last) {
    if (!doc.contains(last)) return evaluate(doc);
    Document shortened = doc;
    bool past = false;
    for (const OpId op : doc.operations(doc.panelOf(last))) {
        const Mirror* mirror = std::get_if<Mirror>(&doc.get(op));
        if (past && !(mirror && mirror->appliedLast)) shortened.setEnabled(op, false);
        past = past || op == last;
    }
    return evaluate(shortened);
}

Result evaluate(const Document& doc) {
    try {
        return Evaluator(doc).run();
    } catch (const std::bad_alloc&) {
        Result failed;
        failed.outOfMemory = true;
        failed.errors.push_back({Param{}, "out of memory"});
        return failed;
    } catch (const std::exception& e) {
        Result failed;
        failed.errors.push_back({Param{}, std::format("internal error: {}", e.what())});
        return failed;
    }
}

} // namespace twintailor
