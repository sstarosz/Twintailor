#include "twintailor/session/PlacingCommands.h"

#include <algorithm>
#include <cmath>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/TableGizmo.h"
#include "twintailor/sim/Layout.h"

namespace twintailor::session {

namespace {

// How one panel is scaled, in the way that adds the least to the document (see
// ScalePanels), and what it was like before.
struct ScalePart {
    PanelId panel;
    std::optional<OpId> layer{};      // the Scale layer changed; empty to add one
    std::optional<OpId> shape{};      // the starting operation whose lengths are scaled instead of a layer
    double baseA = 1.0, baseB = 1.0;  // the layer's x and y, or the shape's two lengths
    Vec2 middle{};                    // the middle of its box on the table
    Vec2 ownMiddle{};                 // the same in the panel's own coordinates
    std::optional<Vec2> anchor;       // the anchor it is placed in space by, if one is said
};

std::expected<ScalePart, std::string> scalePartOf(const Document& doc,
                                                  const Result& shapes,
                                                  PanelId panel) {
    const Panel& placed = doc.get(panel);
    ScalePart part{.panel = panel, .anchor = placed.arrangement.anchor};
    if (const std::optional<Bounds> box = bounds(shapes[panel])) {
        part.ownMiddle = box->middle();
        part.middle = placed.at + turned(part.ownMiddle, placed.angle);
    }
    const std::string name = "the panel " + placed.name;
    const std::vector<OpId> layers = doc.operations(panel);
    // The last operation that runs and is on: a mirror applied last waits until the end, so look past it.
    std::optional<OpId> last;
    for (const OpId op : layers) {
        const Mirror* mirror = std::get_if<Mirror>(&doc.get(op));
        if (doc.enabled(op) && !(mirror && mirror->appliedLast)) {
            last = op;
        }
    }
    if (last) {
        if (const Scale* scale = std::get_if<Scale>(&doc.get(*last))) {
            const std::optional<double> x = asNumber(scale->x);
            const std::optional<double> y = asNumber(scale->y);
            if (!x || !y) {
                return std::unexpected("the scale of " + name + " is set by a formula. Change it in the Attribute Editor.");
            }
            part.layer = *last;
            part.baseA = *x;
            part.baseB = *y;
            return part;
        }
    }
    // No Scale layer to change: scale the starting shape's own lengths, so nothing is added.
    // Not when an edge has a length of its own (SetLength): that would stay as it is.
    const bool setsLengths = std::ranges::any_of(layers, [&](OpId op) {
        return (doc.enabled(op) && std::holds_alternative<SetLength>(doc.get(op))) || std::holds_alternative<SetLineLength>(doc.get(op));
    });
    const OpId first = layers.front();
    if (doc.enabled(first) && !setsLengths) {
        const OpData& data = doc.get(first);
        // A length that a formula sets is not overwritten: the formula keeps driving the shape, and a Scale layer goes on top.
        const auto lengths = [&](const Expr& a, const Expr& b) {
            if (!asNumber(a) || !asNumber(b)) {
                return;
            }
            part.shape = first;
            part.baseA = *asNumber(a);
            part.baseB = *asNumber(b);
        };
        if (const Rect* rect = std::get_if<Rect>(&data)) {
            lengths(rect->width, rect->height);
        } else if (const Circle* circle = std::get_if<Circle>(&data)) {
            lengths(circle->radius, circle->radius);
        } else if (const RingSector* ring = std::get_if<RingSector>(&data)) {
            lengths(ring->innerLength, ring->depth);
        }
    }
    return part;  // else it gets a Scale layer of its own
}

// A thousandth, so that the numbers stay readable.
double times(double base,
             double factor) {
    return factor == 1.0 ? base : std::max(std::round(base * factor * 1000.0) / 1000.0, 0.001);
}

void scale(Document& doc,
           const ScalePart& part,
           double x,
           double y) {
    if (!part.shape) {
        const OpRef<Scale> layer(part.layer ? *part.layer : doc.add(part.panel, Scale{}).id);
        doc.set(layer, &Scale::x, Expr(times(part.baseA, x)));
        doc.set(layer, &Scale::y, Expr(times(part.baseB, y)));
    } else if (std::holds_alternative<Rect>(doc.get(*part.shape))) {
        const OpRef<Rect> rect(*part.shape);
        doc.set(rect, &Rect::width, Expr(times(part.baseA, x)));
        doc.set(rect, &Rect::height, Expr(times(part.baseB, y)));
    } else if (std::holds_alternative<Circle>(doc.get(*part.shape))) {
        doc.set(OpRef<Circle>(*part.shape), &Circle::radius, Expr(times(part.baseA, x)));
    } else {
        const OpRef<RingSector> ring(*part.shape);
        doc.set(ring, &RingSector::innerLength, Expr(times(part.baseA, x)));
        doc.set(ring, &RingSector::depth, Expr(times(part.baseB, x)));
    }
}

// Where a panel starts a move or a turn in space from.
std::expected<Arrangement, std::string> placeInSpace(const Document& doc,
                                                     const Result& shapes,
                                                     PanelId panel) {
    const Panel& placed = doc.get(panel);
    if (placed.arrangement.placed) {
        return placed.arrangement;
    }
    const Arrangement first = sim::firstPlace(placed, shapes[panel]);
    if (!first.placed) {
        return std::unexpected(placed.name + " has no place in space yet: draw its outline first.");
    }
    return first;
}

}  // namespace

std::expected<Nothing, std::string> MovePanels::apply(Document& doc,
                                                      const Result&) const {
    for (const PanelId panel : panels) {
        doc.place(panel, doc.get(panel).at + by);
    }
    return Nothing{};
}

std::expected<Nothing, std::string> TurnPanels::apply(Document& doc,
                                                      const Result& before) const {
    for (const PanelId panel : panels) {
        static_cast<void>(doc.get(panel));  // each is there
    }
    // One panel with no outline turns where it is.
    const Vec2 pivot = middleOfPanels(doc, before, panels).value_or(panels.size() == 1 ? doc.get(panels.front()).at : Vec2{});
    for (const PanelId panel : panels) {
        const Panel& placed = doc.get(panel);
        const Vec2 offset = turned(placed.at - pivot, degrees);
        const double angle = placed.angle + degrees;
        doc.place(panel, pivot + offset);
        doc.turn(panel, angle);
    }
    return Nothing{};
}

std::expected<Nothing, std::string> ScalePanels::apply(Document& doc,
                                                       const Result& before) const {
    if (x == 1.0 && y == 1.0) {
        return Nothing{};
    }
    std::vector<ScalePart> parts;
    for (const PanelId panel : panels) {
        static_cast<void>(doc.get(panel));  // it is there
        if (doc.operations(panel).empty()) {
            continue;  // nothing to scale
        }
        std::expected<ScalePart, std::string> part = scalePartOf(doc, before, panel);
        if (!part) {
            return std::unexpected(std::move(part.error()));
        }
        parts.push_back(*part);
    }
    const bool evenly = std::abs(x - y) < 1e-9;
    if (panels.size() > 1 && !evenly) {
        return std::unexpected(
            "several panels are scaled evenly only. Scale them the same in x and y, or click one panel to stretch it one way.");
    }
    // A circle's radius and a ring's radius are one length: there is no stretching them one way.
    for (const ScalePart& part : parts) {
        if (part.shape && !evenly && !std::holds_alternative<Rect>(doc.get(*part.shape))) {
            return std::unexpected(
                "a circle or a ring is scaled evenly only. Scale it the same in x and y, or change its lengths in the Attribute Editor.");
        }
    }

    const Vec2 pivot = middleOfPanels(doc, before, panels).value_or(Vec2{});
    for (const ScalePart& part : parts) {
        scale(doc, part, x, y);
    }

    // A shape grows about its origin and a layer about its box's middle; what the panel's box now is tells where
    // the place has to be so that its middle goes where the scaling says: the group's middle stays, and each
    // panel's middle moves away from it by as much (a single panel's own middle stays). In space each panel's
    // middle stays: its anchor moves in the panel's own coordinates as far as that middle did.
    const Result after = evaluate(doc);
    for (const ScalePart& part : parts) {
        const std::optional<Bounds> box = bounds(after[part.panel]);
        if (!box) {
            continue;
        }
        const Panel& placed = doc.get(part.panel);
        const Vec2 middle = box->middle();
        const Vec2 want = pivot + (part.middle - pivot) * x;
        const Vec2 at = want - turned(middle, placed.angle);
        // With no anchor said, the middle of the box is the anchor and follows by itself.
        Arrangement arranged = placed.arrangement;
        if (part.anchor) {
            arranged.anchor = *part.anchor + (middle - part.ownMiddle);
        }
        const bool moves = std::abs(at.x - placed.at.x) > 1e-9 || std::abs(at.y - placed.at.y) > 1e-9;
        const bool anchored = !(arranged == placed.arrangement);
        if (moves) {
            doc.place(part.panel, at);
        }
        if (anchored) {
            doc.arrange(part.panel, arranged);
        }
    }
    // A panel that follows a scaled one (an instance) grows with it, and stays where it is as the scaled one does:
    // the middle of its box keeps its place on the table and in space.
    for (const PanelId other : doc.panels()) {
        if (std::ranges::contains(parts, other, &ScalePart::panel)) {
            continue;
        }
        const std::optional<Bounds> was = bounds(before[other]);
        const std::optional<Bounds> now = bounds(after[other]);
        if (!was || !now) {
            continue;
        }
        const Vec2 moved = now->middle() - was->middle();
        if (std::abs(moved.x) < 1e-9 && std::abs(moved.y) < 1e-9) {
            continue;
        }
        const Panel placed = doc.get(other);
        doc.place(other, placed.at - turned(moved, placed.angle));
        if (placed.arrangement.anchor) {
            Arrangement arranged = placed.arrangement;
            arranged.anchor = *arranged.anchor + moved;
            doc.arrange(other, arranged);
        }
    }
    return Nothing{};
}

std::expected<Nothing, std::string> MovePanelInSpace::apply(Document& doc,
                                                            const Result& before) const {
    std::expected<Arrangement, std::string> place = placeInSpace(doc, before, panel);
    if (!place) {
        return std::unexpected(std::move(place.error()));
    }
    place->at = place->at + by;
    place->placed = true;
    doc.arrange(panel, *place);
    return Nothing{};
}

std::expected<Nothing, std::string> TurnPanelInSpace::apply(Document& doc,
                                                            const Result& before) const {
    const std::expected<Arrangement, std::string> place = placeInSpace(doc, before, panel);
    if (!place) {
        return std::unexpected(place.error());
    }
    Arrangement next = about ? sim::turnedAbout(*place, axis, degrees, *about) : sim::turnedAbout(*place, axis, degrees);
    next.placed = true;
    doc.arrange(panel, next);
    return Nothing{};
}

std::expected<Nothing, std::string> PlaceFromTable::apply(Document& doc,
                                                          const Result&) const {
    // No place of its own: the editor gives it one from the table.
    const Arrangement none{.anchor = doc.get(panel).arrangement.anchor};
    doc.arrange(panel, none);
    return Nothing{};
}

}  // namespace twintailor::session
