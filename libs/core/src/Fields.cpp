#include "twintailor/core/Fields.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <type_traits>

#include "twintailor/core/Document.h"
#include "twintailor/core/Find.h"
#include "internal/FieldAccess.h"

namespace twintailor {

namespace {

// One overload per operation type: its label, and each formula field in the
// order the window shows them, with the values it accepts. This table is the
// one place those rules are written. Leaving a type out is a compile error.
// `visit(label, field, limits, unit)` is called once per field.
//
// Evaluate.cpp reads the fields' values in this same order.
template <class Visit>
std::string_view describe(Rect& op,
                          Visit visit) {
    visit("Width", op.width, Limits::moreThan(0.0), Unit::Length);
    visit("Height", op.height, Limits::moreThan(0.0), Unit::Length);
    return "Rectangle";
}
template <class Visit>
std::string_view describe(Circle& op,
                          Visit visit) {
    visit("Radius", op.radius, Limits::moreThan(0.0), Unit::Length);
    visit("Sweep", op.sweep, Limits::moreThanUpTo(0.0, 360.0), Unit::Angle);
    return "Circle";
}
template <class Visit>
std::string_view describe(RingSector& op,
                          Visit visit) {
    visit("Inner length", op.innerLength, Limits::moreThan(0.0), Unit::Length);
    visit("Sweep", op.sweep, Limits::moreThanUpTo(0.0, 360.0), Unit::Angle);
    visit("Depth", op.depth, Limits::moreThan(0.0), Unit::Length);
    return "Ring";
}
template <class Visit>
std::string_view describe(Instance&,
                          Visit) {
    return "Instance";
}
template <class Visit>
std::string_view describe(Curve& op,
                          Visit visit) {
    visit("Bulge", op.bulge, Limits::any(), Unit::Length);
    return "Curve";
}
template <class Visit>
std::string_view describe(Bezier& op,
                          Visit visit) {
    visit("Start handle x", op.startHandle.x, Limits::any(), Unit::Length);
    visit("Start handle y", op.startHandle.y, Limits::any(), Unit::Length);
    visit("End handle x", op.endHandle.x, Limits::any(), Unit::Length);
    visit("End handle y", op.endHandle.y, Limits::any(), Unit::Length);
    return "Free curve";
}
template <class Visit>
std::string_view describe(Line& op,
                          Visit visit) {
    visit("Angle", op.angle, Limits::any(), Unit::Angle);
    return "Angled line";
}
template <class Visit>
std::string_view describe(LineBetween& op,
                          Visit visit) {
    visit("Start offset x", op.fromOffset.x, Limits::any(), Unit::Length);
    visit("Start offset y", op.fromOffset.y, Limits::any(), Unit::Length);
    visit("End offset x", op.toOffset.x, Limits::any(), Unit::Length);
    visit("End offset y", op.toOffset.y, Limits::any(), Unit::Length);
    visit("Bulge", op.bulge, Limits::any(), Unit::Length);
    visit("Bulge at", op.bulgeAt, Limits::between(0.1, 0.9), Unit::Fraction);
    return "Line";
}
template <class Visit>
std::string_view describe(Offcut&,
                          Visit) {
    return "Offcut";
}
template <class Visit>
std::string_view describe(Cut&,
                          Visit) {
    return "Cut";
}
template <class Visit>
std::string_view describe(Mirror&,
                          Visit) {
    return "Mirror";
}
template <class Visit>
std::string_view describe(AdjustPoint& op,
                          Visit visit) {
    visit("Move x", op.dx, Limits::any(), Unit::Length);
    visit("Move y", op.dy, Limits::any(), Unit::Length);
    return "Adjust point";
}
// Not at the very ends of the edge: a point there would be a corner already present.
template <class Op, class Visit>
void describePlace(Op& op,
                   Visit& visit) {
    if (op.measured == AddPoint::Measured::Share) {
        visit("Position", op.at.along, Limits::strictlyBetween(0.0, 1.0), Unit::Fraction);
    } else {
        visit(op.measured == AddPoint::Measured::FromStart ? "From the start" : "From the end", op.at.along, Limits::moreThan(0.0),
              Unit::Length);
    }
}
template <class Visit>
std::string_view describe(AddPoint& op,
                          Visit visit) {
    describePlace(op, visit);
    visit("Move x", op.offset.x, Limits::any(), Unit::Length);
    visit("Move y", op.offset.y, Limits::any(), Unit::Length);
    return "Add point";
}
template <class Visit>
std::string_view describe(Scale& op,
                          Visit visit) {
    visit("Scale x", op.x, Limits::moreThan(0.0), Unit::Fraction);
    visit("Scale y", op.y, Limits::moreThan(0.0), Unit::Fraction);
    return "Scale";
}
template <class Visit>
std::string_view describe(SetLength& op,
                          Visit visit) {
    visit("Length", op.length, Limits::moreThan(0.0), Unit::Length);
    return "Set length";
}
template <class Visit>
std::string_view describe(SetLineLength& op,
                          Visit visit) {
    visit("Length", op.length, Limits::moreThan(0.0), Unit::Length);
    return "Set line length";
}
template <class Visit>
std::string_view describe(Pleats& op,
                          Visit visit) {
    visit("Count", op.count, Limits::wholeBetween(1.0, 200.0), Unit::None);
    visit("Depth", op.depth, Limits::moreThan(0.0), Unit::Length);
    visit("Hip line down", op.hipDown, Limits::between(0.0, 1000.0), Unit::Length);
    visit("Hip line width", op.hipWidth, Limits::between(0.0, 10000.0), Unit::Length);
    visit("Stitched down", op.stitchedDown, Limits::between(0.0, 1000.0), Unit::Length);
    visit("Angle", op.angle, Limits::between(0.0, 180.0), Unit::Angle);
    visit("Hold", op.hold, Limits::between(0.0, 1.0), Unit::Fraction);
    visit("Opens", op.opens, Limits::between(-180.0, 180.0), Unit::Angle);
    return "Pleats";
}

template <class Visit>
std::string_view describe(Crease& op,
                          Visit visit) {
    visit("Angle", op.angle, Limits::between(-180.0, 180.0), Unit::Angle);
    visit("Hold", op.hold, Limits::between(0.0, 1.0), Unit::Fraction);
    visit("Opens", op.opens, Limits::between(-180.0, 180.0), Unit::Angle);
    return "Crease";
}

template <class Visit>
std::string_view describe(Dart& op,
                          Visit visit) {
    describePlace(op, visit);
    visit("Width", op.width, Limits::moreThan(0.0), Unit::Length);
    visit("Height", op.height, Limits::moreThan(0.0), Unit::Length);
    visit("Depth", op.depth, Limits::between(-1000.0, 1000.0), Unit::Length);
    visit("Bow", op.bow, Limits::between(0.0, 1000.0), Unit::Length);
    visit("From edge", op.fromEdge, Limits::between(0.0, 1000.0), Unit::Length);
    visit("Tail", op.tail, Limits::between(-1000.0, 1000.0), Unit::Length);
    visit("Lean", op.lean, Limits::between(-80.0, 80.0), Unit::Angle);
    return "Dart";
}

// One overload per operation type again: each reference it holds, in the
// order the window shows them. `visit(label, reference)` is called per slot.
// A copy of a panel follows this list too (remapReferences).
template <class Visit>
void describeReferences(Rect&,
                        Visit) {}
template <class Visit>
void describeReferences(Circle&,
                        Visit) {}
template <class Visit>
void describeReferences(RingSector&,
                        Visit) {}
template <class Visit>
void describeReferences(Instance& op,
                        Visit visit) {
    visit("Source panel", op.source);
}
template <class Visit>
void describeReferences(Curve& op,
                        Visit visit) {
    visit("Edge", op.edge);
}
template <class Visit>
void describeReferences(Bezier& op,
                        Visit visit) {
    visit("Edge", op.edge);
}
template <class Visit>
void describeReferences(Line& op,
                        Visit visit) {
    visit("From corner", op.from);
}
template <class Visit>
void describeReferences(LineBetween& op,
                        Visit visit) {
    visit("Start corner", op.from);
    visit("End corner", op.to);
}
template <class Visit>
void describeReferences(Offcut&,
                        Visit) {}
template <class Visit>
void describeReferences(Cut& op,
                        Visit visit) {
    visit("Along line", op.along);
}
template <class Visit>
void describeReferences(Mirror& op,
                        Visit visit) {
    visit("Across edge", op.across);
}
template <class Visit>
void describeReferences(AdjustPoint& op,
                        Visit visit) {
    visit("Corner", op.corner);
}
template <class Visit>
void describeReferences(AddPoint& op,
                        Visit visit) {
    visit("Edge", op.at.edge);
}
template <class Visit>
void describeReferences(Scale&,
                        Visit) {}
template <class Visit>
void describeReferences(SetLength& op,
                        Visit visit) {
    visit("Edge", op.edge);
}
template <class Visit>
void describeReferences(SetLineLength& op,
                        Visit visit) {
    visit("Line", op.line);
}
template <class Visit>
void describeReferences(Pleats& op,
                        Visit visit) {
    visit("Edge", op.edge);
}
template <class Visit>
void describeReferences(Crease& op,
                        Visit visit) {
    visit("Line", op.line);
}
template <class Visit>
void describeReferences(Dart& op,
                        Visit visit) {
    visit("Edge", op.at.edge);
}

// What each operation type calls the edges and corners it creates, in the
// order of its Edge and Corner enums.
std::string_view edgeRoleName(const OpData& operation,
                              uint16_t role) {
    static constexpr auto rect = std::to_array<std::string_view>({"bottom edge", "right edge", "top edge", "left edge"});
    static constexpr auto ring = std::to_array<std::string_view>({"inner edge", "outer edge", "start side", "end side"});
    static constexpr auto circle = std::to_array<std::string_view>({"arc", "start side", "end side"});
    if (std::holds_alternative<Rect>(operation) && role < rect.size()) {
        return rect[role];
    }
    if (std::holds_alternative<RingSector>(operation) && role < ring.size()) {
        return ring[role];
    }
    if (std::holds_alternative<Circle>(operation) && role < circle.size()) {
        return circle[role];
    }
    if (std::holds_alternative<Cut>(operation)) {
        return "cut edge";
    }
    static constexpr auto dart =
        std::to_array<std::string_view>({"first leg of the dart", "second leg of the dart", "first tail leg of the dart",
                                         "second tail leg of the dart", "way in to the dart", "way out of the dart"});
    if (std::holds_alternative<Dart>(operation) && role < dart.size()) {
        return dart[role];
    }
    return "edge";
}

std::string_view cornerRoleName(const OpData& operation,
                                uint16_t role) {
    static constexpr auto rect =
        std::to_array<std::string_view>({"bottom-left corner", "bottom-right corner", "top-right corner", "top-left corner"});
    static constexpr auto ring =
        std::to_array<std::string_view>({"inner start corner", "inner end corner", "outer start corner", "outer end corner"});
    static constexpr auto circle = std::to_array<std::string_view>({"start corner", "end corner", "centre"});
    static constexpr auto cut = std::to_array<std::string_view>({"cut start corner", "cut end corner"});
    static constexpr auto line = std::to_array<std::string_view>({"line start", "line end"});
    static constexpr auto dart =
        std::to_array<std::string_view>({"start of the dart", "tip of the dart", "end of the dart", "foot of the dart", "tail of the dart",
                                         "tail of the dart", "foot of the dart"});
    if (std::holds_alternative<Dart>(operation) && role < dart.size()) {
        return dart[role];
    }
    if (std::holds_alternative<Rect>(operation) && role < rect.size()) {
        return rect[role];
    }
    if (std::holds_alternative<RingSector>(operation) && role < ring.size()) {
        return ring[role];
    }
    if (std::holds_alternative<Circle>(operation) && role < circle.size()) {
        return circle[role];
    }
    if (std::holds_alternative<Cut>(operation) && role < cut.size()) {
        return cut[role];
    }
    if (std::holds_alternative<AddPoint>(operation)) {
        return "added point";
    }
    if (std::holds_alternative<LineBetween>(operation) && role < line.size()) {
        return line[role];
    }
    return "corner";
}

std::string missing(OpId operation) { return operation == OpId{} ? "nothing chosen" : "something that was removed"; }

// Whether every operation that made a name is still there: its own, and each
// in its `via`.
bool stillMade(OpId operation,
               const std::vector<OpId>& via,
               const Document& doc) {
    return doc.contains(operation) && std::ranges::all_of(via, [&](OpId passed) { return doc.contains(passed); });
}

// What a name's `via` says about it: each mirror it passed through, each cut
// that left it as the far piece of its edge, and each added point it comes
// after. Every one of them must still be there.
std::string viaWords(const std::vector<OpId>& via,
                     const Document& doc) {
    std::string words;
    for (const OpId op : via) {
        const OpData& passed = doc.get(op);
        if (std::holds_alternative<Cut>(passed)) {
            words += "far part of ";
        } else if (std::holds_alternative<AddPoint>(passed)) {
            words += "part after the point of ";
        } else if (std::holds_alternative<Dart>(passed)) {
            words += "part after the dart of ";
        } else {
            words += "mirrored ";
        }
    }
    return words;
}

}  // namespace

Limits Limits::any() { return {-std::numeric_limits<double>::infinity(), false, std::numeric_limits<double>::infinity(), false}; }
Limits Limits::moreThan(double low) { return {low, false, std::numeric_limits<double>::infinity(), false}; }
Limits Limits::moreThanUpTo(double low,
                            double high) {
    return {low, false, high, true};
}
Limits Limits::between(double low,
                       double high) {
    return {low, true, high, true};
}
Limits Limits::strictlyBetween(double low,
                               double high) {
    return {low, false, high, false};
}
Limits Limits::wholeBetween(double low,
                            double high) {
    return {low, true, high, true, true};
}

bool Limits::allows(double value) const {
    if (std::isnan(value)) {
        return false;
    }
    const double slack = 1e-9;  // so that 360 computed as 359.9999999999 or 360.0000000001 still passes
    if (lowIncluded ? value < low - slack : value <= low) {
        return false;
    }
    if (highIncluded ? value > high + slack : value >= high) {
        return false;
    }
    return !whole || std::abs(value - std::round(value)) <= slack;
}

std::string Limits::rule() const {
    const bool hasLow = std::isfinite(low);
    const bool hasHigh = std::isfinite(high);
    std::string text;
    if (hasLow) {
        text = std::format("must be {} {:g}", lowIncluded ? "at least" : "greater than", low);
    }
    if (hasHigh) {
        text += std::format("{} {} {:g}", hasLow ? " and" : "must be", highIncluded ? "at most" : "less than", high);
    }
    if (whole) {
        text = text.empty() ? "must be a whole number" : "must be a whole number, " + text.substr(std::string_view("must be ").size());
    }
    return text;
}

std::vector<ReferenceField> references(const OpData& operation) {
    OpData copy = operation;
    std::vector<ReferenceField> result;
    std::visit(
        [&](auto& op) {
            describeReferences(
                op, [&](std::string_view name, auto& slot) { result.push_back({ReferenceId{result.size()}, name, Reference(slot)}); });
        },
        copy);
    return result;
}

ReferenceChange setReferenceAt(OpData& operation,
                               std::size_t index,
                               const Reference& value) {
    ReferenceChange outcome = ReferenceChange::NoSuchReference;
    std::size_t position = 0;
    std::visit(
        [&](auto& op) {
            describeReferences(op, [&](std::string_view, auto& slot) {
                if (position++ != index) {
                    return;
                }
                if (const auto* typed = std::get_if<std::remove_reference_t<decltype(slot)>>(&value)) {
                    slot = *typed;
                    outcome = ReferenceChange::Done;
                } else {
                    outcome = ReferenceChange::WrongKind;
                }
            });
        },
        operation);
    return outcome;
}

void remapReferences(OpData& operation,
                     const std::vector<std::pair<OpId, OpId>>& mapping) {
    const auto remap = [&](OpId& id) {
        if (const auto* pair = findBy(mapping, id, &std::pair<OpId, OpId>::first)) {
            id = pair->second;
        }
    };
    std::visit(
        [&](auto& op) {
            describeReferences(op, [&](std::string_view, auto& slot) {
                // A panel is named by no operation; an edge, corner or line is.
                if constexpr (requires { slot.op; }) {
                    remap(slot.op);
                }
                if constexpr (requires { slot.via; }) {
                    for (OpId& id : slot.via) {
                        remap(id);
                    }
                }
            });
        },
        operation);
    // The cut of an offcut is no reference the window can change, so it is not in that list.
    if (auto* offcut = std::get_if<Offcut>(&operation)) {
        remap(offcut->of.id);
    }
}

std::string layerName(OpId operation,
                      const Document& doc) {
    const std::vector<OpId> siblings = doc.operations(doc.panelOf(operation));
    const auto place = std::ranges::find(siblings, operation) - siblings.begin();
    const std::string& own = doc.name(operation);
    return std::format("{}. {}", place + 1, own.empty() ? label(doc.get(operation)) : std::string_view(own));
}

std::string edgeName(const EdgeRef& edge,
                     const Document& doc) {
    if (!stillMade(edge.op, edge.via, doc)) {
        return {};
    }
    return std::format("{}{}", viaWords(edge.via, doc), edgeRoleName(doc.get(edge.op), edge.role));
}

std::string shortName(const CornerRef& corner,
                      const Document& doc) {
    if (!stillMade(corner.op, corner.via, doc)) {
        return {};
    }
    std::string_view role = cornerRoleName(doc.get(corner.op), corner.role);
    constexpr std::string_view said = " corner";  // a list of corners need not say that they are
    if (role.ends_with(said)) {
        role.remove_suffix(said.size());
    }
    return std::format("{}{}", viaWords(corner.via, doc), role);
}

std::string nameOf(const Reference& reference,
                   const Document& doc) {
    if (const EdgeRef* edge = std::get_if<EdgeRef>(&reference)) {
        if (!stillMade(edge->op, edge->via, doc)) {
            return missing(edge->op);
        }
        return std::format("{} of {}", edgeName(*edge, doc), layerName(edge->op, doc));
    }
    if (const CornerRef* corner = std::get_if<CornerRef>(&reference)) {
        if (!stillMade(corner->op, corner->via, doc)) {
            return missing(corner->op);
        }
        return std::format("{}{} of {}", viaWords(corner->via, doc), cornerRoleName(doc.get(corner->op), corner->role),
                           layerName(corner->op, doc));
    }
    if (const LineRef* line = std::get_if<LineRef>(&reference)) {
        if (!doc.contains(line->op)) {
            return missing(line->op);
        }
        if (line->fold == 0) {
            return std::format("line of {}", layerName(line->op, doc));
        }
        return std::format("{} of pleat {} of {}", line->fold % 2 == 1 ? "fold" : "inner fold", (line->fold + 1) / 2,
                           layerName(line->op, doc));
    }
    const PanelId panel = std::get<PanelId>(reference);
    if (!doc.contains(panel)) {
        return panel == PanelId{} ? "nothing chosen" : "a panel that was removed";
    }
    return doc.get(panel).name;
}

std::string_view label(const OpData& operation) {
    OpData copy = operation;
    return std::visit([](auto& op) { return describe(op, [](std::string_view, Expr&, Limits, Unit) {}); }, copy);
}

std::vector<Field> fields(const OpData& operation) {
    OpData copy = operation;
    std::vector<Field> result;
    std::visit(
        [&](auto& op) {
            describe(op, [&](std::string_view name, Expr& value, Limits limits, Unit unit) {
                result.push_back({FieldId{result.size()}, name, value, limits, unit});
            });
        },
        copy);
    return result;
}

std::vector<std::pair<Param, std::size_t>> fieldsUsing(const Document& doc) {
    std::vector<std::pair<Param, std::size_t>> uses;
    for (const Param parameter : doc.parameters()) {
        uses.emplace_back(parameter, 0);
    }
    // One walk of every formula: a document's lookups by handle are each a search.
    const auto count = [&](const Expr& value, std::optional<Param> owner) {
        for (auto& [parameter, using_] : uses) {
            if (parameter != owner && refersTo(value, parameter)) {
                ++using_;
            }
        }
    };
    for (const PanelId panel : doc.panels()) {
        for (const OpId op : doc.operations(panel)) {
            for (const Field& field : fields(doc.get(op))) {
                count(field.value, std::nullopt);
            }
        }
    }
    for (const Param parameter : doc.parameters()) {
        count(doc.get(parameter).value, parameter);
    }
    return uses;
}

std::vector<Dimension> dimensions(const OpData& operation,
                                  OpId id) {
    // Field positions follow the order in describe() above.
    if (std::holds_alternative<Rect>(operation)) {
        const OpRef<Rect> rect(id);
        return {{rect.bottom(), FieldId{0}}, {rect.top(), FieldId{0}}, {rect.left(), FieldId{1}}, {rect.right(), FieldId{1}}};
    }
    if (std::holds_alternative<RingSector>(operation)) {
        const OpRef<RingSector> ring(id);
        return {{ring.inner(), FieldId{0}}, {ring.startSide(), FieldId{2}}, {ring.endSide(), FieldId{2}}};
    }
    return {};
}

Expr* fieldAt(OpData& operation,
              std::size_t index) {
    Expr* found = nullptr;
    std::size_t position = 0;
    std::visit(
        [&](auto& op) {
            describe(op, [&](std::string_view, Expr& value, Limits, Unit) {
                if (position++ == index) {
                    found = &value;
                }
            });
        },
        operation);
    return found;
}

}  // namespace twintailor
