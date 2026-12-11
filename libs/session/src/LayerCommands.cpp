#include "twintailor/session/LayerCommands.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <variant>

#include "Offering.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Evaluate.h"

namespace twintailor::session {

std::expected<Added, std::string> AddLayer::apply(Document& doc, const Result&) const {
    static_cast<void>(doc.get(panel));  // it is there
    return addOffered(doc, panel, offer);
}

namespace {

// Where a place on an edge is in the panel's own coordinates, by its share of the edge's length.
Vec2 placeOn(const Pattern& pattern, const OnEdge& place) {
    const std::vector<Vec2> points = edgePoints(pattern, pattern.edge(place.edge));
    double total = 0.0;
    for (std::size_t i = 1; i < points.size(); ++i) total += length(points[i] - points[i - 1]);
    double left = std::clamp(place.at, 0.0, 1.0) * total;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const double piece = length(points[i] - points[i - 1]);
        if (piece >= left && piece > 0.0) return points[i - 1] + (points[i] - points[i - 1]) * (left / piece);
        left -= piece;
    }
    return points.back();
}

// A layer that divided an edge (a dart, a point) gave the part after it a name of its own. With the layer gone,
// the seams' ends on that part go back onto the edge as it is without the layer, at the same place, so that a
// seam over the edge stays sewn. `before` has the panels with the layer, the document is without it.
void putSeamEndsBackOnTheEdge(Document& doc, const Result& before, OpId layer) {
    const Result after = evaluate(doc);
    for (const SeamId id : doc.seams()) {
        Seam seam = doc.get(id);
        bool moved = false;
        for (std::vector<SeamStretch>* side : {&seam.a, &seam.b})
            for (SeamStretch& stretch : *side) {
                const PanelResult* was = findBy(before.panels, stretch.panel, &PanelResult::panel);
                const PanelResult* now = findBy(after.panels, stretch.panel, &PanelResult::panel);
                if (!was || !now) continue;
                for (OnEdge* end : {&stretch.from, &stretch.to}) {
                    if (now->pattern.contains(end->edge) || !was->pattern.contains(end->edge)) continue;
                    const Vec2 at = placeOn(was->pattern, *end);
                    // The edge it was a part of, by its name without the layer; else whatever edge is there.
                    EdgeRef whole = end->edge;
                    std::erase(whole.via, layer);
                    if (now->pattern.contains(whole)) *end = OnEdge{whole, std::round(fractionAlong(now->pattern, now->pattern.edge(whole), at) * 1e6) / 1e6};
                    else if (const std::optional<OutlinePoint> nearest = nearestOnOutline(now->pattern, at)) *end = OnEdge{nearest->edge, std::round(nearest->along * 1e6) / 1e6};
                    else continue;
                    moved = true;
                }
            }
        if (moved) doc.set(id, seam);
    }
}

} // namespace

std::expected<Nothing, std::string> RemoveLayer::apply(Document& doc, const Result& before) const {
    // A dart goes with the seam that sews its legs to each other: the seam has nothing else to sew.
    if (std::holds_alternative<Dart>(doc.get(layer)))
        for (const SeamId id : doc.seams()) {
            const Seam& seam = doc.get(id);
            const auto ofTheDart = [&](const SeamStretch& stretch) { return stretch.from.edge.op == layer && stretch.to.edge.op == layer; };
            if (std::ranges::all_of(seam.a, ofTheDart) && std::ranges::all_of(seam.b, ofTheDart)) doc.remove(id);
        }
    doc.remove(layer);
    putSeamEndsBackOnTheEdge(doc, before, layer);
    return Nothing{};
}

std::expected<Nothing, std::string> SwitchLayer::apply(Document& doc, const Result&) const {
    doc.setEnabled(layer, on);
    return Nothing{};
}

std::expected<Nothing, std::string> MoveLayer::apply(Document& doc, const Result&) const {
    const std::vector<OpId> layers = doc.operations(doc.panelOf(layer));
    const auto from = static_cast<std::size_t>(std::ranges::find(layers, layer) - layers.begin());
    if (from == 0 || to == 0) return std::unexpected("the starting shape stays first, and nothing goes before it");
    if (to >= layers.size()) return std::unexpected("there is no such place among the layers");
    if (to == from) return std::unexpected("the layer is there already");
    doc.move(layer, to);
    return Nothing{};
}

std::expected<Nothing, std::string> SetReference::apply(Document& doc, const Result&) const {
    doc.set(layer, reference, value);
    return Nothing{};
}

std::expected<Nothing, std::string> SetCutSide::apply(Document& doc, const Result&) const {
    doc.set(layer, &Cut::keep, keep);
    return Nothing{};
}

std::expected<Nothing, std::string> SetPointMeasure::apply(Document& doc, const Result&) const {
    const AddPoint point = doc.get(layer);
    if (point.measured == measured) return Nothing{};
    const std::optional<double> place = asNumber(point.at.along);
    if (!place) return std::unexpected("This point's place is a formula. Type a number for it first, then choose how it is measured.");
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
            double low = 0.0, high = 1.0;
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

std::expected<Nothing, std::string> SetPleatKind::apply(Document& doc, const Result&) const {
    doc.set(layer, &Pleats::kind, kind);
    return Nothing{};
}

std::expected<Nothing, std::string> SetDartLegs::apply(Document& doc, const Result&) const {
    doc.set(layer, &Dart::legs, legs);
    const Dart& dart = doc.get(layer);
    const std::optional<double> width = asNumber(dart.width), depth = asNumber(dart.depth), bow = asNumber(dart.bow), fromEdge = asNumber(dart.fromEdge), tail = asNumber(dart.tail);
    if (legs == Dart::Legs::Concave && width && depth && bow) {
        // A dart inside the panel has two tips: the legs to neither may cross.
        double most = Dart::mostConcave(*width, *depth);
        if (fromEdge && tail && *fromEdge > 0.0) most = std::min(most, Dart::mostConcave(*width, *tail));
        if (most = std::floor(most * 100.0) / 100.0; *bow > most) doc.set(layer, &Dart::bow, Expr(most));
    }
    return Nothing{};
}

std::expected<Nothing, std::string> SetMirrorLast::apply(Document& doc, const Result&) const {
    doc.set(layer, &Mirror::appliedLast, last);
    return Nothing{};
}

std::expected<Nothing, std::string> SetInstanceMirrored::apply(Document& doc, const Result&) const {
    doc.set(layer, &Instance::mirrored, mirrored);
    return Nothing{};
}

std::expected<BakePanel::Done, std::string> BakePanel::apply(Document& doc, const Result&) const {
    static_cast<void>(doc.get(panel));  // it is there
    const std::size_t replaced = bake(doc, panel);
    if (replaced == 0) return std::unexpected("Nothing to bake: the panel has no formulas.");
    return Done{replaced};
}

} // namespace twintailor::session
