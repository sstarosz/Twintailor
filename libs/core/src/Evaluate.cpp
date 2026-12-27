#include "twintailor/core/Evaluate.h"

#include <cstdint>
#include <algorithm>
#include <cmath>
#include <expected>
#include <format>
#include <functional>
#include <new>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Find.h"
#include "internal/Curves.h"
#include "internal/DocumentAccess.h"
#include "internal/ExprNode.h"
#include "internal/Outline.h"
#include "internal/Shapes.h"

namespace twintailor {

namespace {

// A number, or the reason there isn't one.
using Value = std::expected<double, std::string>;

Value fail(std::string why) { return std::unexpected(std::move(why)); }

// What a unit measures, as a person says it: "a share".
std::string_view kindOf(Unit unit) {
    switch (unit) {
    case Unit::Length: return "a length";
    case Unit::Angle: return "an angle";
    case Unit::Fraction: return "a share";
    case Unit::None: return "a number";
    }
    return "a number";
}

// A number that can be worked with and saved: a file holds no infinity.
Value finite(double number) {
    if (!std::isfinite(number)) {
        return fail("the result is too large to be a number");
    }
    return number;
}

// What a formula comes to. `parameter` says what one of its parameters does;
// the first thing without a value is what the whole formula reports. `measured`
// says what one of its measurements comes to.
template <class Parameter, class Measured>
Value compute(const ExprNode& n,
              const Parameter& parameter,
              const Measured& measured) {
    using Kind = ExprNode::Kind;
    if (n.kind == Kind::Number) {
        return finite(n.number);
    }
    if (n.kind == Kind::Parameter) {
        return parameter(n.parameter);
    }
    if (n.kind == Kind::Measurement) {
        return measured(n.measurement);
    }

    const Value a = compute(*n.a, parameter, measured);
    if (!a) {
        return a;
    }
    if (n.kind == Kind::Negate) {
        return -*a;
    }
    if (n.kind == Kind::Abs) {
        return std::abs(*a);
    }

    const Value b = compute(*n.b, parameter, measured);
    if (!b) {
        return b;
    }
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

// What creases fold right back over itself: left out of what a seam sews, or sewn as the cloth lies flat.
enum class Folds : uint8_t { Away, Flat };

// How far apart (cm) two sides' creases may meet a seam and still be one fold of the garment.
constexpr double foldsMeetWithin = 0.5;

// partsOf, with a say in what the folds do.
std::vector<SewnPart> walked(const Pattern& pattern,
                             const SeamStretch& stretch,
                             Folds folds);

class Evaluator {
public:
    explicit Evaluator(const Document& doc) : m_doc(doc) {
        const auto& entries = DocumentAccess::parameters(doc);
        m_parameters.reserve(entries.size());
        for (std::size_t i = 0; i < entries.size(); ++i) {
            m_parameters.push_back({entries[i].id, i, State::Pending, 0.0});
        }
        std::ranges::sort(m_parameters, {}, idNumber);
        for (const MeasurementId m : doc.measurements()) {
            m_result.measurements.push_back({m, doc.get(m).eased(), false});
        }
        for (const PanelId p : doc.panels()) {
            m_panels.push_back({p, State::Pending, {}});
        }
    }

    // A panel's outline as `operation`, one of its own, gets to work on it.
    Pattern before(OpId operation) {
        const PanelId panel = m_doc.panelOf(operation);
        // Marked as being built, so that a panel that leads back to itself is found.
        findBy(m_panels, panel, &PanelState::panel)->state = State::Running;
        return build(panel, operation);
    }

    Result run() {
        for (const Param p : m_doc.parameters()) {
            (void)valueOf(p);  // each keeps its value, or reports why not
        }
        for (const Param p : m_doc.parameters()) {
            if (const ParameterState* s = stateOf(p); s && s->state == State::Done) {
                m_result.values.push_back({p, s->value});
            }
        }
        for (const PanelId panel : m_doc.panels()) {
            (void)patternOf(panel);  // an instance may have built it already
        }
        for (PanelState& s : m_panels) {
            m_result.panels.push_back({s.panel, std::move(s.pattern)});
        }
        for (const SeamId id : m_doc.seams()) {
            m_result.seams.push_back(sew(id));
        }
        return std::move(m_result);
    }

private:
    SeamResult sew(SeamId id) const {
        const Seam& seam = m_doc.get(id);
        SeamResult sewn{.seam = id};
        // Each side's parts, or none when a stretch's edge is gone.
        const auto partsOfSide = [&](const std::vector<SeamStretch>& side, Folds folds) -> std::optional<std::vector<SewnPart>> {
            std::vector<SewnPart> parts;
            for (std::size_t i = 0; i < side.size(); ++i) {
                const Pattern* pattern = shapeOf(side[i].panel);
                std::vector<SewnPart> own = pattern ? walked(*pattern, side[i], folds) : std::vector<SewnPart>{};
                if (pattern && !pattern->contains(side[i].from.edge) && !pattern->contains(side[i].to.edge) &&
                    onWhatAnotherSews(id, side[i].panel, own)) {
                    own.clear();
                }
                std::vector<SewnPart> here = followed(side[i], std::move(own), folds);
                if (here.empty()) {
                    return std::nullopt;
                }
                for (SewnPart& part : here) {
                    part.stretch = i;
                }
                parts.insert(parts.end(), here.begin(), here.end());
            }
            return parts;
        };
        std::optional<std::vector<SewnPart>> a = partsOfSide(seam.a, Folds::Away);
        std::optional<std::vector<SewnPart>> b = partsOfSide(seam.b, Folds::Away);
        if (!a || !b || a->empty() || b->empty()) {
            sewn.problem = "an edge of this seam no longer exists";
            return sewn;
        }
        // Two sides folded alike lie on each other flat and folded: the side seam of a trouser leg whose hem is turned up.
        const auto creased = [&](const SewnPart& part) {
            return std::ranges::any_of(shapeOf(part.edge.panel)->lines, [](const InternalLine& line) { return line.fold.has_value(); });
        };
        if (std::ranges::any_of(*a, creased) && std::ranges::any_of(*b, creased)) {
            std::optional<std::vector<SewnPart>> flatA = partsOfSide(seam.a, Folds::Flat);
            std::optional<std::vector<SewnPart>> flatB = partsOfSide(seam.b, Folds::Flat);
            if (flatA && flatB && foldedAlike(*flatA, *flatB)) {
                a = std::move(flatA), b = std::move(flatB);
            }
        }
        // A part sewn to a part of itself.
        const auto overlap = [](const SewnPart& p, const SewnPart& q) {
            return p.edge == q.edge &&
                   std::min(std::max(p.from, p.to), std::max(q.from, q.to)) - std::max(std::min(p.from, p.to), std::min(q.from, q.to)) >
                       1e-6;
        };
        if (std::ranges::any_of(
                *a, [&](const SewnPart& p) { return std::ranges::any_of(*b, [&](const SewnPart& q) { return overlap(p, q); }); })) {
            sewn.problem = "an edge cannot be sewn to itself";
            return sewn;
        }
        for (const SewnPart& part : *a) {
            sewn.lengthA += part.length;
        }
        for (const SewnPart& part : *b) {
            sewn.lengthB += part.length;
        }
        sewn.partsA = std::move(*a);
        sewn.partsB = std::move(*b);
        return sewn;
    }

    // Whether a seam other than `id` sews one of `parts`. A stretch whose pieces of an edge are all gone sews what is
    // left of that edge (partsOf), but not what another seam sews already: of two seams on the pieces of one edge,
    // the one with its cloth cut away does not sew the other's twice.
    bool onWhatAnotherSews(SeamId id,
                           PanelId panel,
                           const std::vector<SewnPart>& parts) const {
        return std::ranges::any_of(m_doc.seams(), [&](SeamId other) {
            if (other == id) {
                return false;
            }
            const Seam& seam = m_doc.get(other);
            const auto sews = [&](const SeamStretch& stretch) {
                return stretch.panel == panel && std::ranges::any_of(parts, [&](const SewnPart& part) {
                           return stretch.from.edge == part.edge.edge || stretch.to.edge == part.edge.edge;
                       });
            };
            return std::ranges::any_of(seam.a, sews) || std::ranges::any_of(seam.b, sews);
        });
    }

    // A seam follows its edge across a split: a stretch over a whole edge sews too the parts of it that a split
    // gave to another piece of its panel, or, from a piece, back to the panel it was cut from, when no seam names
    // them. So the seam on a side a split takes whole goes with it to the other piece, the one on an edge a
    // split divides sews both pieces' parts, and with the cut switched off, the panel's whole edge. They are
    // walked as they lie along the edge: the pieces of a panel lie in its flat coordinates.
    std::vector<SewnPart> followed(const SeamStretch& stretch,
                                   std::vector<SewnPart> own,
                                   Folds folds) const {
        // A whole edge, also one that points divide: from the start of one of its pieces to the end of another.
        const EdgeRef& from = stretch.from.edge;
        const EdgeRef& to = stretch.to.edge;
        const bool wholeEdge = from.op == to.op && from.role == to.role && stretch.from.at == (stretch.forwards ? 0.0 : 1.0) &&
                               stretch.to.at == (stretch.forwards ? 1.0 : 0.0);
        if (!wholeEdge || !m_doc.contains(stretch.panel)) {
            return own;
        }
        // The edge both are pieces of: the layers that split the one as well as the other.
        EdgeRef edge = from;
        edge.via.erase(std::ranges::mismatch(edge.via, to.via).in1, edge.via.end());
        // Its own pieces, as a split names them: the edge's name, with the layers that split it added.
        const auto pieceOf = [&](const EdgeRef& piece) {
            return piece.op == edge.op && piece.role == edge.role && piece.via.size() >= edge.via.size() &&
                   std::equal(edge.via.begin(), edge.via.end(), piece.via.begin());
        };
        const auto named = [&](PanelId panel, const EdgeRef& piece) {
            return std::ranges::any_of(m_doc.seams(), [&](SeamId id) {
                const Seam& seam = m_doc.get(id);
                const auto names = [&](const SeamStretch& other) {
                    return other.panel == panel && (other.from.edge == piece || other.to.edge == piece);
                };
                return std::ranges::any_of(seam.a, names) || std::ranges::any_of(seam.b, names);
            });
        };
        // The parts each piece of the edge gives, with where the piece starts.
        struct Piece {
            Vec2 start, end;
            std::vector<SewnPart> parts;
        };
        std::vector<Piece> pieces;
        const PanelId whole = m_doc.wholeOf(stretch.panel);
        for (const PanelId other : m_doc.panels()) {
            const Pattern* pattern = other == stretch.panel ? nullptr : shapeOf(other);
            if (!pattern || m_doc.wholeOf(other) != whole) {
                continue;
            }
            for (const Edge& piece : pattern->edges) {
                if (!piece.seam && pieceOf(piece.name) && !named(other, piece.name)) {
                    if (std::vector<SewnPart> parts = walked(*pattern, SeamStretch::whole({other, piece.name}, stretch.forwards), folds);
                        !parts.empty()) {
                        pieces.push_back(
                            {pattern->vertices[piece.start].position, pattern->vertices[piece.end].position, std::move(parts)});
                    }
                }
            }
        }
        if (pieces.empty()) {
            return own;
        }
        if (!own.empty()) {
            const Pattern& pattern = *shapeOf(stretch.panel);
            const Edge& first = pattern.edge((stretch.forwards ? own.front() : own.back()).edge.edge);
            const Edge& last = pattern.edge((stretch.forwards ? own.back() : own.front()).edge.edge);
            pieces.push_back({pattern.vertices[first.start].position, pattern.vertices[last.end].position, std::move(own)});
        }
        // Along the edge, from its start: the way its pieces run.
        Vec2 way{};
        for (const Piece& piece : pieces) {
            way = way + (piece.end - piece.start);
        }
        std::ranges::sort(pieces, {}, [&](const Piece& piece) { return dot(piece.start, way); });
        if (!stretch.forwards) {
            std::ranges::reverse(pieces);
        }
        std::vector<SewnPart> parts;
        for (Piece& piece : pieces) {
            parts.insert(parts.end(), piece.parts.begin(), piece.parts.end());
        }
        return parts;
    }

    // Whether creases fold the cloth of both sides right back at the same places, to the same side of the garment.
    bool foldedAlike(const std::vector<SewnPart>& a,
                     const std::vector<SewnPart>& b) const {
        struct Fold {
            double at;          // cm from the start of the side
            bool towardsFront;  // of a panel walked forwards round its outline; a panel walked backwards lies the other way round
        };
        const auto lengthOf = [](const std::vector<SewnPart>& side) {
            return std::ranges::fold_left(side | std::views::transform(&SewnPart::length), 0.0, std::plus<>());
        };
        const auto foldsOf = [&](const std::vector<SewnPart>& side) {
            std::vector<Fold> folds;
            double walkedSoFar = 0.0;
            for (const SewnPart& part : side) {
                const Pattern& pattern = *shapeOf(part.edge.panel);
                if (!pattern.pleats.empty()) {
                    return std::vector<Fold>{};  // what a pleat lays over itself is not a crease's to unfold
                }
                std::vector<FoldedBack> here = foldedBack(pattern, pattern.edge(part.edge.edge));
                if (part.backwards()) {
                    std::ranges::reverse(here);
                }
                for (const FoldedBack& fold : here) {
                    const double share = (fold.at - part.from) / (part.to - part.from);
                    if (share > 0.0 && share < 1.0) {
                        folds.push_back({walkedSoFar + share * part.length, (fold.angle > 0.0) != part.backwards()});
                    }
                }
                walkedSoFar += part.length;
            }
            return folds;
        };
        const std::vector<Fold> foldsA = foldsOf(a);
        const std::vector<Fold> foldsB = foldsOf(b);
        const double lengthA = lengthOf(a);
        const double lengthB = lengthOf(b);
        // Where one side is eased onto the other, a hem is as far from the seam's one end on both, a tuck perhaps from the
        // other, or both by share. Which end the seam is drawn from must not matter.
        const auto meet = [&](double onA, double onB) {
            const double fromStart = onA - onB;
            const double fromEnd = fromStart - (lengthA - lengthB);
            const double byShare = (onA / lengthA - onB / lengthB) * std::min(lengthA, lengthB);
            return std::min({std::abs(fromStart), std::abs(fromEnd), std::abs(byShare)}) < foldsMeetWithin;
        };
        // The fronts of a straight seam's sides, walked opposite ways, are one side of the garment.
        return !foldsA.empty() && std::ranges::equal(foldsA, foldsB, [&](const Fold& p, const Fold& q) {
            return meet(p.at, q.at) && p.towardsFront != q.towardsFront;
        });
    }

    const Pattern* shapeOf(PanelId panel) const {
        const PanelResult* built = findBy(m_result.panels, panel, &PanelResult::panel);
        return built ? &built->pattern : nullptr;
    }

    enum class State : uint8_t { Pending, Running, Done, Failed };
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
    };

    // Problems found while rebuilding part of another panel for an offcut are
    // that panel's to report, and it reports them when it is built itself.
    void error(OpId op,
               std::string message) {
        if (m_quiet == 0) {
            m_result.errors.push_back({op, std::move(message)});
        }
    }

    // ---- Measurements ----

    // What a formula that uses the measurement gets; the measurement is marked as used.
    Value measured(MeasurementId m) {
        MeasurementValue* const found = findBy(m_result.measurements, m, &MeasurementValue::measurement);
        if (!found) {
            return fail("refers to a measurement that no longer exists");
        }
        found->used = true;
        return found->length;
    }

    // ---- Parameters ----

    // The parameter's state; nullptr when the document has no such parameter.
    // They are sorted by id: a search through all of them for each would take
    // minutes where there are very many.
    ParameterState* stateOf(Param p) {
        const auto found = std::ranges::lower_bound(m_parameters, p.value, {}, idNumber);
        return found != m_parameters.end() && found->parameter == p ? &*found : nullptr;
    }

    const Parameter& parameterOf(const ParameterState& s) const { return DocumentAccess::parameters(m_doc)[s.place].parameter; }

    Value valueOf(Param p) {
        if (ParameterState* s = stateOf(p); s && s->state == State::Pending) {
            workOut(*s);
        }
        return asItStands(p);
    }

    // What a parameter says to a formula that uses it, once it is not waiting to
    // be worked out.
    Value asItStands(Param p) {
        const ParameterState* s = stateOf(p);
        if (!s) {
            return fail("refers to a parameter that no longer exists");
        }
        if (s->state == State::Done) {
            return s->value;
        }
        const std::string& name = parameterOf(*s).name;
        if (s->state == State::Running) {
            return fail(std::format("circular reference through '{}'", name));
        }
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
                    if (!other || other->state != State::Pending) {
                        return asItStands(p);
                    }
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
                m_result.errors.push_back({s.parameter, v.error()});
            }
        }
    }

    // ---- Expressions ----

    Value eval(const Expr& e) {
        return compute(ExprAccess::node(e), [&](Param p) { return valueOf(p); }, [&](MeasurementId m) { return measured(m); });
    }

    // A field that is one parameter alone of the other kind of the two: a share where a length goes, or a
    // length where a share goes. Only these two are told apart, since a parameter is made as one of them;
    // an angle or a number is taken anywhere, and a formula makes what it makes.
    std::optional<std::string> wrongKind(const Field& field) const {
        const std::optional<Param> alone = asParameter(field.value);
        if (!alone || !m_doc.contains(*alone)) {
            return std::nullopt;
        }
        const Parameter& parameter = m_doc.get(*alone);
        const auto lengthOrShare = [](Unit unit) { return unit == Unit::Length || unit == Unit::Fraction; };
        if (parameter.unit == field.unit || !lengthOrShare(parameter.unit) || !lengthOrShare(field.unit)) {
            return std::nullopt;
        }
        return std::format("{} takes {}, and {} is {}: use a parameter that is {}, or a formula", field.label, kindOf(field.unit),
                           parameter.name, kindOf(parameter.unit), kindOf(field.unit));
    }

    // The values of an operation's formula fields, in fields() order, checked
    // against each field's limits. Nothing (with errors on the operation) if
    // any field has no value or breaks its limits.
    std::optional<std::vector<double>> fieldValues(const OpData& data,
                                                   OpId op) {
        std::vector<double> values;
        bool usable = true;
        for (const Field& field : fields(data)) {
            const Value v = eval(field.value);
            if (!v) {
                error(op, std::format("{} {}", field.label, v.error()));
                usable = false;
            } else if (const std::optional<std::string> why = wrongKind(field)) {
                error(op, *why);
                usable = false;
            } else if (!field.limits.allows(*v)) {
                error(op, std::format("{} {}; it is {:g}", field.label, field.limits.rule(), *v));
                usable = false;
            } else {
                values.push_back(*v);
            }
        }
        if (!usable) {
            return std::nullopt;
        }
        return values;
    }

    // ---- Panels ----

    // A panel's finished outline. Panels are built on demand so that an
    // instance can ask for its source; the reason instead when the panel is
    // gone or the request loops back on itself.
    std::expected<const Pattern*, std::string> patternOf(PanelId panel) {
        PanelState* s = findBy(m_panels, panel, &PanelState::panel);
        if (!s) {
            return std::unexpected("the source panel no longer exists");
        }
        if (s->state == State::Running) {
            return std::unexpected("the panel is an instance of itself, directly or through other panels");
        }
        if (s->state == State::Pending) {
            buildWithSources(*s);
        }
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
            next = source ? findBy(m_panels, *source, &PanelState::panel) : nullptr;
        }
        for (PanelState* panel : chain | std::views::reverse) {
            const int quiet = std::exchange(m_quiet, 0);  // this is the panel's own build: report its problems
            Pattern built = build(panel->panel);
            m_quiet = quiet;
            panel->pattern = std::move(built);
            panel->state = State::Done;
        }
    }

    // The source of the panel's first step, if that step is an instance: the
    // outline that building the panel asks for.
    std::optional<PanelId> sourceOf(PanelId panel) const {
        for (const OpId op : m_doc.operations(panel)) {
            if (!m_doc.enabled(op)) {
                continue;
            }
            const OpData& data = m_doc.get(op);
            if (const Mirror* mirror = std::get_if<Mirror>(&data); mirror && mirror->appliedLast) {
                continue;
            }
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
    Pattern build(PanelId panel,
                  std::optional<OpId> stopBefore = std::nullopt) {
        const std::size_t reported = m_result.errors.size();
        Pattern pattern;
        bool first = true;
        std::vector<OpId> waiting;
        // The edges this panel is folded along at the end, for the layers that move corners.
        std::vector<EdgeRef> folds;
        for (const OpId op : m_doc.operations(panel)) {
            if (const Mirror* mirror = std::get_if<Mirror>(&m_doc.get(op)); mirror && mirror->appliedLast && m_doc.enabled(op)) {
                folds.push_back(mirror->across);
            }
        }
        for (OpId op : m_doc.operations(panel)) {
            if (stopBefore && op == *stopBefore) {
                return pattern;
            }
            if (!m_doc.enabled(op)) {
                continue;
            }
            const OpData& data = m_doc.get(op);
            if (const Mirror* mirror = std::get_if<Mirror>(&data); mirror && mirror->appliedLast) {
                waiting.push_back(op);
                continue;
            }
            m_foldedAlong = &folds;  // before each layer: an instance's source, built on the way, has its own
            if (const std::optional<std::vector<double>> values = fieldValues(data, op)) {
                std::visit([&](const auto& typed) { apply(typed, *values, op, first, pattern); }, data);
            }
            m_foldedAlong = nullptr;
            outline::followCorners(pattern);
            first = false;
        }
        for (const OpId op : waiting) {
            apply(std::get<Mirror>(m_doc.get(op)), {}, op, first, pattern);
            first = false;
        }
        // Whether the outline crosses itself is looked at once, at the end. When it does, which is rare, the panel is
        // built again with each layer looked at, so that the layer that made it is refused and named.
        if (!m_layerByLayer && outline::crossesItself(pattern)) {
            m_result.errors.resize(reported);
            m_layerByLayer = true;
            Pattern checked = build(panel);
            m_layerByLayer = false;
            return checked;
        }
        outline::trueTheLines(pattern);
        return pattern;
    }

    // Starting operations create the outline, so they must come first.
    bool starts(bool first,
                const char* what,
                OpId op) {
        if (!first) {
            error(op, std::format("{} must be the first operation of its panel", what));
        }
        return first;
    }

    // Modifying operations need an outline. If the starting operation failed
    // there is none, and that failure is already reported.
    bool modifies(bool first,
                  const char* what,
                  OpId op,
                  const Pattern& pattern) {
        if (first) {
            error(op, std::format("{} needs an outline: add a starting operation before it", what));
        }
        return !first && !pattern.edges.empty();
    }

    // Which of the outline's edges or corners is called `name`. When it has none
    // of that name: nothing, and `what` is reported as not there.
    template <class Item, class Name>
    std::optional<std::size_t> named(const std::vector<Item>& items,
                                     const Name& name,
                                     OpId op,
                                     const char* what) {
        const auto found = std::ranges::find(items, name, &Item::name);
        if (found != items.end()) {
            return static_cast<std::size_t>(found - items.begin());
        }
        error(op, std::format("{} does not exist; an earlier operation may have removed it", what));
        return std::nullopt;
    }

    // Makes `change` on a copy of the outline and keeps the copy only if all of
    // it worked, so that a failed operation leaves nothing half done. The pleats
    // made by earlier operations follow the change, or it is not made.
    template <class Change>
    void attempt(Pattern& pattern,
                 OpId op,
                 const Change& change) {
        Pattern changed = pattern;
        outline::Problem problem = change(changed);
        if (!problem) {
            problem = outline::fitPleats(changed);
        }
        // An outline that crosses itself is no piece of cloth. One that already did is the earlier layer's doing.
        if (!problem && m_layerByLayer && outline::crossesItself(changed) && !outline::crossesItself(pattern)) {
            problem = "the outline would cross itself: change this layer's numbers so that no edge runs over another";
        }
        if (problem) {
            error(op, *problem);
        } else {
            pattern = std::move(changed);
        }
    }

    // ---- Starting operations ----

    // Each apply() gets its operation's field values in fields() order,
    // already checked against their limits.

    void apply(const Rect&,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (starts(first, "a rectangle", op)) {
            pattern = outline::rectangle(op, value[0], value[1]);
        }
    }

    void apply(const Circle&,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (starts(first, "a circle", op)) {
            pattern = outline::circle(op, value[0], value[1]);
        }
    }

    void apply(const RingSector&,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (starts(first, "a ring", op)) {
            pattern = outline::ringSector(op, value[0], value[1], value[2]);
        }
    }

    void apply(const Instance& instance,
               const std::vector<double>&,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!starts(first, "an instance", op)) {
            return;
        }
        const std::expected<const Pattern*, std::string> source = patternOf(instance.source);
        if (!source) {
            error(op, source.error());
            return;
        }
        pattern = **source;
        for (InternalLine& line : pattern.lines) {
            line.flat.clear();  // the layers here work on the drawn lines
        }
        if (instance.mirrored) {
            outline::flip(pattern);
        }
    }

    void apply(const Offcut& offcut,
               const std::vector<double>&,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!starts(first, "an offcut", op)) {
            return;
        }
        const OpId cutId = offcut.of.id;
        const Cut* cut = m_doc.contains(cutId) ? std::get_if<Cut>(&m_doc.get(cutId)) : nullptr;
        if (!cut) {
            error(op, "the cut this piece comes from no longer exists");
            return;
        }
        // The other panel is whole then: a piece of it would be there twice.
        if (!m_doc.enabled(cutId)) {
            error(op, "the cut this piece comes from is switched off; switch it on to have the piece back");
            return;
        }
        if (m_depth >= 16) {
            error(op, "panels are cut from each other in a loop");
            return;
        }
        // Rebuild the other panel up to its cut, then cut the other way.
        ++m_depth;
        ++m_quiet;
        Pattern whole = build(m_doc.panelOf(cutId), cutId);
        --m_quiet;
        --m_depth;
        if (!whole.contains(cut->along)) {
            error(op, "the cut this piece comes from has no line to follow");
            return;
        }
        const InternalLine line = whole.line(cut->along);
        outline::Problem problem =
            outline::cut(whole, line, cut->keep != Cut::Side::Left, offcut.of.edge(), offcut.of.start(), offcut.of.end());
        if (!problem) {
            problem = outline::fitPleats(whole);
        }
        if (problem) {
            error(op, *problem);
        } else {
            pattern = std::move(whole);
        }
    }

    // ---- Modifying operations ----

    // An edge given another curve by `shape`, in place of the one it has.
    template <class Shape>
    void bend(Pattern& pattern,
              OpId op,
              const EdgeRef& name,
              Shape shape) {
        const std::optional<std::size_t> edge = named(pattern.edges, name, op, "the edge to curve");
        if (!edge) {
            return;
        }
        attempt(pattern, op, [&](Pattern& changed) {
            Edge& curved = changed.edges[*edge];
            curved.arc.reset();
            curved.cubic.reset();
            shape(curved, changed.vertices[curved.start].position, changed.vertices[curved.end].position);
            return outline::Problem{};
        });
    }

    void apply(const Curve& curve,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a curve", op, pattern)) {
            return;
        }
        bend(pattern, op, curve.edge,
             [&](Edge& curved, Vec2 start, Vec2 end) { curved.arc = outline::arcFromBulge(start, end, value[0]); });
    }

    void apply(const Bezier& bezier,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a free curve", op, pattern)) {
            return;
        }
        bend(pattern, op, bezier.edge, [&](Edge& curved, Vec2 start, Vec2 end) {
            curved.cubic = CubicCurve{start + Vec2{value[0], value[1]}, end + Vec2{value[2], value[3]}};
        });
    }

    void apply(const Line& line,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a line", op, pattern)) {
            return;
        }
        const std::optional<std::size_t> from = named(pattern.vertices, line.from, op, "the corner the line starts from");
        if (!from) {
            return;
        }
        const Vec2 start = pattern.vertices[*from].position;
        const std::optional<Vec2> end = outline::firstHit(pattern, start, value[0]);
        if (!end) {
            error(op, "the line points away from the panel and never crosses it");
            return;
        }
        pattern.lines.push_back({LineRef{op}, start, *end});
    }

    // Where a corner of the outline, or a point inside it, is now. When there is no such corner: nothing,
    // and `what` is reported as not there.
    std::optional<Vec2> placeOf(const Pattern& pattern,
                                const CornerRef& corner,
                                OpId op,
                                const char* what) {
        if (pattern.contains(corner)) {
            return pattern.position(corner);
        }
        error(op, std::format("{} does not exist; an earlier operation may have removed it", what));
        return std::nullopt;
    }

    void apply(const LineBetween& line,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a line", op, pattern)) {
            return;
        }
        const std::optional<Vec2> from = placeOf(pattern, line.from, op, "the corner the line starts from");
        if (!from) {
            return;
        }
        const std::optional<Vec2> to = placeOf(pattern, line.to, op, "the corner the line ends at");
        if (!to) {
            return;
        }
        const Vec2 startOffset{value[0], value[1]};
        const Vec2 endOffset{value[2], value[3]};
        const Vec2 start = *from + startOffset;
        const Vec2 end = *to + endOffset;
        if (length(end - start) < 1e-6) {
            error(op, "the line starts and ends at the same point");
            return;
        }
        const OpRef<LineBetween> names(op);
        InternalLine drawn{names.line(), start, end, names.start(), names.end(), value[4]};
        if (std::abs(value[5] - 0.5) > 1e-9) {
            drawn.cubic = outline::cubicFromBulge(start, end, value[4], value[5]);
        }
        std::vector<OpId> darts;
        for (const OpId other : m_doc.operations(m_doc.panelOf(op))) {
            if (std::holds_alternative<Dart>(m_doc.get(other))) {
                darts.push_back(other);
            }
        }
        if (!outline::lineStaysInside(pattern, drawn, darts)) {
            error(
                op,
                "the line leaves the panel, past its outline or over a hole in it: bend it less, or move its ends, so that it stays on the cloth");
            return;
        }
        pattern.points.push_back({names.start(), start, line.from, startOffset});
        pattern.points.push_back({names.end(), end, line.to, endOffset});
        pattern.lines.push_back(drawn);
    }

    void apply(const Cut& cut,
               const std::vector<double>&,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a cut", op, pattern)) {
            return;
        }
        if (!pattern.contains(cut.along)) {
            error(op, "the line to cut along does not exist in this panel");
            return;
        }
        const InternalLine line = pattern.line(cut.along);
        const OpRef<Cut> names(op);
        attempt(pattern, op, [&](Pattern& changed) {
            return outline::cut(changed, line, cut.keep == Cut::Side::Left, names.edge(), names.start(), names.end());
        });
    }

    void apply(const Mirror& mirror,
               const std::vector<double>&,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a mirror", op, pattern)) {
            return;
        }
        attempt(pattern, op, [&](Pattern& changed) { return outline::mirror(changed, mirror.across, op); });
    }

    void apply(const AdjustPoint& adjust,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a point adjustment", op, pattern)) {
            return;
        }
        const std::optional<std::size_t> corner = named(pattern.vertices, adjust.corner, op, "the corner to adjust");
        if (!corner) {
            return;
        }
        attempt(pattern, op, [&](Pattern& changed) -> outline::Problem {
            if (outline::Problem leaves = leavesTheMirrorLine(changed, *corner, {value[0], value[1]})) {
                return leaves;
            }
            return outline::moveCorners(changed, {{*corner, {value[0], value[1]}}});
        });
    }

    // Why a corner cannot be moved by `by`, for a line the panel is mirrored across at the end. A corner
    // on the line would leave it: the halves would open or overlap there, or the line would turn. Any
    // other corner would cross the line, which goes on past its edge both ways: the half would lie over
    // its own image. The outline runs counter-clockwise, so the half is on the left of the line.
    outline::Problem leavesTheMirrorLine(const Pattern& pattern,
                                         std::size_t vertex,
                                         Vec2 by) const {
        if (!m_foldedAlong) {
            return std::nullopt;
        }
        for (const EdgeRef& fold : *m_foldedAlong) {
            const std::vector<std::size_t> side = outline::cornersOfSide(pattern, fold);
            if (side.empty()) {
                continue;
            }
            const Vec2 start = pattern.vertices[side.front()].position;
            const Vec2 along = normalized(pattern.vertices[side.back()].position - start);
            if (std::ranges::contains(side, vertex)) {
                if (std::abs(cross(by, along)) > 1e-9) {
                    return "the corner is on the line the panel is mirrored across, and moves only along it: leave the move across the line at 0";
                }
                continue;
            }
            const double was = cross(along, pattern.vertices[vertex].position - start);
            if (was >= -1e-9 && was + cross(along, by) < -1e-9) {
                return "the corner would cross the line the panel is mirrored across: keep it on its own side of the line";
            }
        }
        return std::nullopt;
    }

    void apply(const SetLength& set,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a length", op, pattern)) {
            return;
        }
        const std::optional<std::size_t> edge = named(pattern.edges, set.edge, op, "the edge to give a length");
        if (!edge) {
            return;
        }
        attempt(pattern, op, [&](Pattern& changed) { return outline::setLength(changed, *edge, value[0], set.keeping); });
    }

    void apply(const SetLineLength& set,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a line length", op, pattern)) {
            return;
        }
        attempt(pattern, op, [&](Pattern& changed) { return outline::setLineLength(changed, set.line, value[0], set.keeping); });
    }

    void apply(const AddPoint& point,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a point", op, pattern)) {
            return;
        }
        const OpRef<AddPoint> names(op);
        double along = value[0];
        if (point.measured != AddPoint::Measured::Share && pattern.contains(point.at.edge)) {
            const bool fromStart = point.measured == AddPoint::Measured::FromStart;
            const double length = pattern.length(point.at.edge);
            if (value[0] >= length - 1e-9) {
                error(op, std::format("{:g} cm from the {} is past the edge, which is {:g} cm long", value[0], fromStart ? "start" : "end",
                                      length));
                return;
            }
            along = outline::alongAt(pattern, pattern.edge(point.at.edge), fromStart ? value[0] : length - value[0]);
        }
        attempt(pattern, op, [&](Pattern& changed) {
            outline::Problem problem = outline::addPoint(changed, point.at.edge, along, names.corner(), names.after(point.at.edge));
            if (problem || (value[1] == 0.0 && value[2] == 0.0)) {
                return problem;
            }
            const auto corner =
                static_cast<std::size_t>(std::ranges::find(changed.vertices, names.corner(), &Vertex::name) - changed.vertices.begin());
            if (outline::Problem leaves = leavesTheMirrorLine(changed, corner, {value[1], value[2]})) {
                return leaves;
            }
            return outline::moveCorners(changed, {{corner, {value[1], value[2]}}});
        });
    }

    void apply(const Dart& dart,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a dart", op, pattern)) {
            return;
        }
        if (!named(pattern.edges, dart.at.edge, op, "the edge to put a dart in")) {
            return;
        }
        // Where the middle of the opening is, and how long the edge is, in cm along it.
        const double length = pattern.length(dart.at.edge);
        const double middle = dart.measured == AddPoint::Measured::Share       ? value[0] * length
                              : dart.measured == AddPoint::Measured::FromStart ? value[0]
                                                                               : length - value[0];
        const double width = value[1];
        const double height = value[2];
        const double bowBy = value[4];
        const double bow = dart.legs == Dart::Legs::Straight ? 0.0 : dart.legs == Dart::Legs::Concave ? bowBy : -bowBy;
        const OpRef<Dart> names(op);
        const Edge& edge = pattern.edge(dart.at.edge);
        if (const double fromEdge = value[5], lean = value[7]; fromEdge > 1e-6) {
            // Inside the panel: a diamond, measured from its foot on the edge.
            const double depth = Dart::toTip(height, value[3], true);
            const double tail = Dart::toTail(height, value[6]);
            if (middle < 1e-6 || middle > length - 1e-6) {
                error(
                    op,
                    std::format(
                        "the dart is measured from a place that is not on its edge, which is {:g} cm long; put it between the edge's corners",
                        length));
                return;
            }
            if (depth < 0.1 - 1e-9 || tail < 0.1 - 1e-9) {
                error(
                    op,
                    std::format(
                        "the dart's {} would be {:g} cm from its widest place, less than a millimetre: make Depth or Tail less negative, or the dart higher",
                        depth < 0.1 - 1e-9 ? "tip" : "tail", std::min(depth, tail)));
                return;
            }
            if (const double upright = std::cos(radians(lean)); tail * upright > fromEdge - 0.1 + 1e-9) {
                error(
                    op,
                    std::format(
                        "the tail of the dart, {:g} cm from its widest place, would reach the edge it is {:g} cm from: make it {:g} cm or less, or the dart further from the edge",
                        tail, fromEdge, std::floor(std::max(0.0, fromEdge - 0.1) / upright * 100.0) / 100.0));
                return;
            }
            if (const double most = std::min(Dart::mostConcave(width, depth), Dart::mostConcave(width, tail));
                dart.legs == Dart::Legs::Concave && bowBy > most + 1e-9) {
                error(
                    op,
                    std::format(
                        "concave legs that bow {:g} cm would cross each other before a tip: make the bow {:.2f} cm or less, or the dart wider",
                        bowBy, std::floor(most * 100.0) / 100.0));
                return;
            }
            attempt(pattern, op, [&](Pattern& changed) {
                return outline::dartInside(changed, dart.at.edge, outline::alongAt(pattern, edge, middle), fromEdge, width, depth, tail,
                                           lean, bow,
                                           {names.start(), names.tip(), names.end(), names.foot(), names.tail(), names.tailAgain(),
                                            names.footAgain(), names.firstLeg(), names.secondLeg(), names.firstTailLeg(),
                                            names.secondTailLeg(), names.wayIn(), names.wayOut(), names.after(dart.at.edge)});
            });
            return;
        }
        const double depth = Dart::toTip(height, value[3], false);
        if (depth < 0.1 - 1e-9) {
            error(op,
                  std::format(
                      "the dart's tip would be {:g} cm from its edge, less than a millimetre: make Depth less negative, or the dart higher",
                      depth));
            return;
        }
        const double from = middle - width / 2.0;
        const double to = middle + width / 2.0;
        if (from < 1e-6 || to > length - 1e-6) {
            error(
                op,
                std::format(
                    "the dart, {:g} cm wide, does not fit on its edge there: it has {:g} cm of room; make it narrower, or move it away from the corner",
                    width, std::max(0.0, 2.0 * std::min(middle, length - middle))));
            return;
        }
        if (const double most = Dart::mostConcave(width, depth); dart.legs == Dart::Legs::Concave && bowBy > most + 1e-9) {
            error(
                op,
                std::format(
                    "concave legs that bow {:g} cm would cross each other before the tip: make the bow {:.2f} cm or less, or the dart wider",
                    bowBy, std::floor(most * 100.0) / 100.0));
            return;
        }
        attempt(pattern, op, [&](Pattern& changed) {
            return outline::dart(changed, dart.at.edge, outline::alongAt(pattern, edge, from), outline::alongAt(pattern, edge, to), depth,
                                 bow,
                                 {names.start(), names.tip(), names.end(), names.firstLeg(), names.secondLeg(), names.after(dart.at.edge)});
        });
    }

    void apply(const Pleats& pleats,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "pleats", op, pattern)) {
            return;
        }
        const std::optional<std::size_t> edge = named(pattern.edges, pleats.edge, op, "the edge to pleat");
        if (!edge) {
            return;
        }
        const double count = std::round(value[0]);  // a whole number: its limits say so
        attempt(pattern, op, [&](Pattern& changed) {
            outline::Problem problem =
                outline::pleat(changed, *edge, static_cast<int>(count), value[1], value[2], value[3], pleats.kind, op);
            for (Pleat& pleat : changed.pleats) {
                if (pleat.layer == op) {
                    pleat.stitchedDown = value[4];
                    pleat.pressed = {Fold{-value[5], value[6], value[7]}, Fold{value[5], value[6], value[7]}};
                }
            }
            return problem;
        });
    }

    void apply(const Crease& crease,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a crease", op, pattern)) {
            return;
        }
        if (m_doc.contains(crease.line.op) && std::holds_alternative<Pleats>(m_doc.get(crease.line.op))) {
            // A fold of a pleat: the pleat keeps the way it turns. Its image in a mirror has the same name.
            bool found = false;
            for (Pleat& pleat : pattern.pleats) {
                for (std::size_t k = 0; k < pleat.folds.size(); ++k) {
                    if (pleat.folds[k] == crease.line) {
                        pleat.pressed[k] = Fold{std::copysign(std::abs(value[0]), pleat.pressed[k].angle), value[1], value[2]};
                        pleat.creased[k] = true;
                        found = true;
                    }
                }
            }
            if (!found) {
                error(
                    op,
                    "the pleat this fold belongs to is not there: its Pleats layer has fewer pleats. Give that layer more pleats again, or take this crease away");
            }
            return;
        }
        const auto line = std::ranges::find(pattern.lines, crease.line, &InternalLine::name);
        if (line == pattern.lines.end()) {
            error(op, "the line to fold along does not exist in this panel; choose a line that is still there");
            return;
        }
        line->fold = value[0] == 0.0 ? std::nullopt : std::optional(Fold{value[0], value[1], value[2]});
    }

    void apply(const Scale&,
               const std::vector<double>& value,
               OpId op,
               bool first,
               Pattern& pattern) {
        if (!modifies(first, "a scale", op, pattern)) {
            return;
        }
        attempt(pattern, op, [&](Pattern& changed) { return outline::scale(changed, value[0], value[1]); });
    }

    const Document& m_doc;
    std::vector<ParameterState> m_parameters;
    std::vector<PanelState> m_panels;
    Result m_result;
    int m_quiet = 0;  // above zero: operation problems are not recorded
    const std::vector<EdgeRef>* m_foldedAlong = nullptr;
    bool m_layerByLayer =
        false;  // the panel being built is looked at after each layer for an outline that crosses itself  // while a layer is applied: the edges its panel is mirrored across at the end
    int m_depth = 0;  // how many offcuts deep the current build is
};

}  // namespace

const SeamResult& Result::operator[](SeamId seam) const {
    return orThrow(findBy(seams, seam, &SeamResult::seam), "twintailor::Result: unknown seam");
}

bool Result::failed(Param parameter) const { return std::ranges::contains(errors, decltype(Error::where)(parameter), &Error::where); }

bool Result::failed(OpId operation) const { return std::ranges::contains(errors, decltype(Error::where)(operation), &Error::where); }

double Result::operator[](Param parameter) const {
    return orThrow(findBy(values, parameter, &ParameterValue::parameter), "twintailor::Result: parameter has no value").value;
}

const Pattern& Result::operator[](PanelId panel) const {
    return orThrow(findBy(panels, panel, &PanelResult::panel), "twintailor::Result: unknown panel").pattern;
}

std::vector<SewnPart> partsOf(const Pattern& pattern,
                              const SeamStretch& stretch) {
    return walked(pattern, stretch, Folds::Away);
}

namespace {

std::vector<SewnPart> walked(const Pattern& pattern,
                             const SeamStretch& stretch,
                             Folds folds) {
    const auto indexOf = [&](const EdgeRef& edge) {
        return static_cast<std::size_t>(std::ranges::find(pattern.edges, edge, &Edge::name) - pattern.edges.begin());
    };
    const std::size_t count = pattern.edges.size();
    std::size_t first = indexOf(stretch.from.edge);
    std::size_t last = indexOf(stretch.to.edge);
    double from = std::clamp(stretch.from.at, 0.0, 1.0);
    double to = std::clamp(stretch.to.at, 0.0, 1.0);
    // A stretch whose end is on a piece of an edge that is gone, such as the piece a cut took away after a corner
    // split the edge, sews what is left of that edge: the pieces of one edge are named after it, with the layers
    // that split it added. That end moves to the far end of the pieces left, the first met walking from the other
    // end towards it.
    const auto pieceOf = [](const EdgeRef& piece, const EdgeRef& edge) {
        const std::size_t shared = std::min(piece.via.size(), edge.via.size());
        return piece.op == edge.op && piece.role == edge.role &&
               std::equal(piece.via.begin(), piece.via.begin() + static_cast<std::ptrdiff_t>(shared), edge.via.begin());
    };
    const auto step = [&](std::size_t i, bool walking) { return walking == stretch.forwards ? (i + 1) % count : (i + count - 1) % count; };
    const auto farthestPiece = [&](std::size_t i, const EdgeRef& edge, bool walking) {
        std::size_t found = count;
        for (std::size_t n = 0; n < count; ++n, i = step(i, walking)) {
            if (pieceOf(pattern.edges[i].name, edge)) {
                found = i;
            } else if (found != count) {
                break;
            }
        }
        return found;
    };
    if (first == count && count > 0) {
        const auto any = std::ranges::find_if(pattern.edges, [&](const Edge& e) { return pieceOf(e.name, stretch.from.edge); });
        const std::size_t start = last != count ? last : static_cast<std::size_t>(any - pattern.edges.begin());
        if (start != count) {
            first = farthestPiece(start, stretch.from.edge, false), from = stretch.forwards ? 0.0 : 1.0;
        }
    }
    if (last == count && first != count) {
        last = farthestPiece(first, stretch.to.edge, true), to = stretch.forwards ? 1.0 : 0.0;
    }
    if (first == count || last == count || pattern.edges[first].seam || pattern.edges[last].seam) {
        return {};
    }
    std::vector<SewnPart> parts;
    // Where the outline goes in by a slit and out again by the next (round a dart inside the panel), the stretch
    // goes on along the edge: what lies between the two slits is not on its way.
    bool roundAHole = false;
    // What pleats fold away is not sewn: the parts on either side of it meet one place of the other side.
    const auto add = [&](std::size_t i, double start, double end) {
        const Edge& edge = pattern.edges[i];
        if (edge.seam) {
            roundAHole = !roundAHole;
        }
        if (edge.seam || roundAHole) {
            return;
        }
        const double edgeLength = pattern.length(edge.name);
        const auto part = [&](double begins, double ends) {
            return SewnPart{{stretch.panel, edge.name}, begins, ends, std::abs(ends - begins) * edgeLength};
        };
        const std::vector<EdgeSpan> away = folds == Folds::Away ? foldedAway(pattern, edge) : std::vector<EdgeSpan>{};
        if (away.empty()) {
            parts.push_back(part(start, end));
            return;
        }
        std::vector<SewnPart> shown;
        double reached = std::min(start, end);
        const double highest = std::max(start, end);
        for (const EdgeSpan& span : away) {
            if (span.to <= reached || span.from >= highest) {
                continue;
            }
            if (span.from > reached) {
                shown.push_back(part(reached, span.from));
            }
            reached = std::max(reached, span.to);
        }
        if (highest > reached) {
            shown.push_back(part(reached, highest));
        }
        if (shown.empty()) {
            shown.push_back(part(start, start));  // all of it folded away: sewn at one place
        }
        if (end < start) {
            std::ranges::reverse(shown);
            for (SewnPart& piece : shown) {
                std::swap(piece.from, piece.to);
            }
        }
        parts.insert(parts.end(), shown.begin(), shown.end());
    };
    // Within one edge, the way it is walked.
    if (first == last && (stretch.forwards ? from <= to : from >= to)) {
        add(first, from, to);
    } else if (stretch.forwards) {
        add(first, from, 1.0);
        for (std::size_t i = (first + 1) % count; i != last; i = (i + 1) % count) {
            add(i, 0.0, 1.0);
        }
        add(last, 0.0, to);
    } else {
        add(first, from, 0.0);
        for (std::size_t i = (first + count - 1) % count; i != last; i = (i + count - 1) % count) {
            add(i, 1.0, 0.0);
        }
        add(last, 1.0, to);
    }
    if (std::ranges::any_of(parts, [](const SewnPart& part) { return part.length > 1e-9; })) {
        std::erase_if(parts, [](const SewnPart& part) { return part.length <= 1e-9; });
    }
    return parts;
}

}  // namespace

std::optional<double> valueOf(const Expr& expr,
                              const Result& result) {
    const Value value = compute(
        ExprAccess::node(expr),
        [&](Param parameter) -> Value {
            if (const ParameterValue* v = findBy(result.values, parameter, &ParameterValue::parameter)) {
                return v->value;
            }
            return fail("refers to a parameter that has no value");
        },
        [&](MeasurementId measurement) -> Value {
            if (const MeasurementValue* v = findBy(result.measurements, measurement, &MeasurementValue::measurement)) {
                return v->length;
            }
            return fail("refers to a measurement that no longer exists");
        });
    return value ? std::optional<double>(*value) : std::nullopt;
}

std::size_t bake(Document& doc,
                 PanelId panel) {
    const Result result = evaluate(doc);
    std::size_t replaced = 0;
    for (const OpId op : doc.operations(panel)) {
        for (const Field& field : fields(doc.get(op))) {
            if (asNumber(field.value)) {
                continue;
            }
            if (const std::optional<double> value = valueOf(field.value, result)) {
                doc.set(op, field.id, Expr(*value));
                ++replaced;
            }
        }
    }
    return replaced;
}

Pattern outlineBefore(const Document& doc,
                      OpId operation) {
    if (!doc.contains(operation)) {
        return {};
    }
    return Evaluator(doc).before(operation);
}

Result evaluateUpTo(const Document& doc,
                    OpId last) {
    if (!doc.contains(last)) {
        return evaluate(doc);
    }
    Document shortened = doc;
    bool past = false;
    for (const OpId op : doc.operations(doc.panelOf(last))) {
        const Mirror* mirror = std::get_if<Mirror>(&doc.get(op));
        if (past && !(mirror && mirror->appliedLast)) {
            shortened.setEnabled(op, false);
        }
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

}  // namespace twintailor
