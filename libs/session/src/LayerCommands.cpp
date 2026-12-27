#include "twintailor/session/LayerCommands.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "Drags.h"
#include "Offering.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/DrawingCommands.h"

namespace twintailor::session {

std::expected<Added, std::string> AddLayer::apply(Document& doc,
                                                  const Result&) const {
    static_cast<void>(doc.get(panel));  // it is there
    return addOffered(doc, panel, offer);
}

std::expected<Nothing, std::string> RemoveLayer::apply(Document& doc,
                                                       const Result& before) const {
    const bool dart = std::holds_alternative<Dart>(doc.get(layer));
    doc.remove(layer);
    if (dart) {
        unsewDart(doc, before, layer);
    }
    return Nothing{};
}

std::expected<Nothing, std::string> RenameLayer::apply(Document& doc,
                                                       const Result&) const {
    constexpr std::string_view spaces = " \t";
    const std::size_t first = name.find_first_not_of(spaces);
    std::string trimmed = first == std::string::npos ? std::string{} : name.substr(first, name.find_last_not_of(spaces) - first + 1);
    constexpr std::size_t longest = 60;
    if (trimmed.size() > longest) {
        return std::unexpected(std::format("A layer's name is at most {} letters. Type a shorter one.", longest));
    }
    doc.rename(layer, std::move(trimmed));
    return Nothing{};
}

std::expected<Nothing, std::string> SwitchLayer::apply(Document& doc,
                                                       const Result& before) const {
    const bool changes = doc.enabled(layer) != on;
    doc.setEnabled(layer, on);
    // A dart's seams are switched with it: off, the seam of its legs sews nothing and the seams over its edge
    // sew the whole edge; on, they are as when it was put.
    if (changes && std::holds_alternative<Dart>(doc.get(layer))) {
        if (on) {
            sewDart(doc, before, OpRef<Dart>(layer));
        } else {
            unsewDart(doc, before, layer);
        }
    }
    return Nothing{};
}

std::expected<Nothing, std::string> MoveLayer::apply(Document& doc,
                                                     const Result&) const {
    const std::vector<OpId> layers = doc.operations(doc.panelOf(layer));
    const auto from = static_cast<std::size_t>(std::ranges::find(layers, layer) - layers.begin());
    if (from == 0 || to == 0) {
        return std::unexpected("the starting shape stays first, and nothing goes before it");
    }
    if (to >= layers.size()) {
        return std::unexpected("there is no such place among the layers");
    }
    if (to == from) {
        return std::unexpected("the layer is there already");
    }
    doc.move(layer, to);
    return Nothing{};
}

std::expected<Nothing, std::string> SetReference::apply(Document& doc,
                                                        const Result&) const {
    // A Set length from the list has no edge yet. The first one chosen starts at its own length, so that
    // choosing it leaves the outline as it was; a length typed before is kept.
    const SetLength* set = std::get_if<SetLength>(&doc.get(layer));
    const bool first = set != nullptr && set->edge == EdgeRef{} && asNumber(set->length) == unchosenLength;
    // A free curve from the list has no edge either, and handles on its corners, hidden under them. The first edge
    // chosen gives it the handles the Curve tool gives, where they can be seen; handles typed before are kept.
    const Bezier* curve = std::get_if<Bezier>(&doc.get(layer));
    const auto zero = [](const Expr& e) { return asNumber(e) == 0.0; };
    const bool hidden = curve != nullptr && curve->edge == EdgeRef{} && zero(curve->startHandle.x) && zero(curve->startHandle.y) &&
                        zero(curve->endHandle.x) && zero(curve->endHandle.y);
    doc.set(layer, reference, value);
    const EdgeRef* edge = std::get_if<EdgeRef>(&value);
    if (!edge || !(first || hidden)) {
        return Nothing{};
    }
    const Pattern before = outlineBefore(doc, layer);
    if (!before.contains(*edge)) {
        return Nothing{};
    }
    if (first) {
        doc.set(OpRef<SetLength>(layer), &SetLength::length, Expr(before.length(*edge)));
    }
    if (hidden) {
        if (const auto handles = startingHandles(before, before.edge(*edge))) {
            const auto [start, end] = *handles;
            doc.set(OpRef<Bezier>(layer), &Bezier::startHandle, Offset{Expr(start.x), Expr(start.y)});
            doc.set(OpRef<Bezier>(layer), &Bezier::endHandle, Offset{Expr(end.x), Expr(end.y)});
        }
    }
    return Nothing{};
}

std::expected<Nothing, std::string> SetCutSide::apply(Document& doc,
                                                      const Result&) const {
    doc.set(layer, &Cut::keep, keep);
    return Nothing{};
}

std::expected<Nothing, std::string> SetPointMeasure::apply(Document& doc,
                                                           const Result&) const {
    const AddPoint point = doc.get(layer);
    if (point.measured == measured) {
        return Nothing{};
    }
    const std::optional<double> place = asNumber(point.at.along);
    if (!place) {
        return std::unexpected("This point's place is a formula. Type a number for it first, then choose how it is measured.");
    }
    const Pattern outline = outlineBefore(doc, layer.id);
    if (outline.contains(point.at.edge)) {
        const EdgeRef& edge = point.at.edge;
        const double whole = outline.length(edge);
        // How far along the curve the point is from the edge's start.
        const double fromStart = point.measured == AddPoint::Measured::Share       ? outline.length(edge, *place)
                                 : point.measured == AddPoint::Measured::FromStart ? *place
                                                                                   : whole - *place;
        double counted = measured == AddPoint::Measured::FromStart ? fromStart : whole - fromStart;
        if (measured == AddPoint::Measured::Share) {
            // The share that has so much of the edge before it: on a free curve not the same share of its length.
            double low = 0.0;
            double high = 1.0;
            for (int halving = 0; halving < 40; ++halving) {
                const double middle = (low + high) / 2.0;
                (outline.length(edge, middle) < fromStart ? low : high) = middle;
            }
            counted = (low + high) / 2.0;
        }
        doc.set(layer, &AddPoint::at, EdgePoint{edge, Expr(counted)});
    }
    doc.set(layer, &AddPoint::measured, measured);
    return Nothing{};
}

std::expected<Nothing, std::string> SetPleatKind::apply(Document& doc,
                                                        const Result&) const {
    doc.set(layer, &Pleats::kind, kind);
    return Nothing{};
}

std::expected<Nothing, std::string> SetDartLegs::apply(Document& doc,
                                                       const Result&) const {
    doc.set(layer, &Dart::legs, legs);
    const Dart& dart = doc.get(layer);
    const std::optional<double> width = asNumber(dart.width);
    const std::optional<double> height = asNumber(dart.height);
    const std::optional<double> depth = asNumber(dart.depth);
    const std::optional<double> bow = asNumber(dart.bow);
    const std::optional<double> fromEdge = asNumber(dart.fromEdge);
    const std::optional<double> tail = asNumber(dart.tail);
    if (legs == Dart::Legs::Concave && width && height && depth && bow) {
        // A dart inside the panel has two tips: the legs to neither may cross.
        const bool inside = fromEdge && *fromEdge > 0.0;
        double most = Dart::mostConcave(*width, Dart::toTip(*height, *depth, inside));
        if (inside && tail) {
            most = std::min(most, Dart::mostConcave(*width, Dart::toTail(*height, *tail)));
        }
        if (most = std::floor(most * 100.0) / 100.0; *bow > most) {
            doc.set(layer, &Dart::bow, Expr(most));
        }
    }
    return Nothing{};
}

std::expected<Nothing, std::string> SetMirrorLast::apply(Document& doc,
                                                         const Result&) const {
    doc.set(layer, &Mirror::appliedLast, last);
    return Nothing{};
}

std::expected<Nothing, std::string> SetInstance::apply(Document& doc,
                                                       const Result&) const {
    doc.set(layer, &Instance::mirrored, mirrored);
    doc.set(layer, &Instance::exact, exact);
    return Nothing{};
}

std::expected<BakePanel::Done, std::string> BakePanel::apply(Document& doc,
                                                             const Result&) const {
    static_cast<void>(doc.get(panel));  // it is there
    const std::size_t replaced = bake(doc, panel);
    if (replaced == 0) {
        return std::unexpected("Nothing to change: the panel has no formulas.");
    }
    return Done{replaced};
}

}  // namespace twintailor::session
