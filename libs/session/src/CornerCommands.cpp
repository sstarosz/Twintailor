#include "twintailor/session/CornerCommands.h"

#include <algorithm>
#include <ranges>
#include <variant>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/session/DrawingCommands.h"
#include "twintailor/session/LayerCommands.h"
#include "Drags.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// Whether a layer leaves the corners made before it where they are: one that adds a point, a line
// or a crease, or bends an edge. A corner moved before it or after it comes to the same place.
bool leavesCornersInPlace(const OpData& data) {
    return std::holds_alternative<AddPoint>(data) || std::holds_alternative<Curve>(data) || std::holds_alternative<Bezier>(data) ||
           std::holds_alternative<Line>(data) || std::holds_alternative<LineBetween>(data) || std::holds_alternative<Crease>(data);
}

// Whether a point was put on an edge that `corner` is an end of: moved from under it, the point
// would move too. The edge is the one the point's layer got to work on, whatever divided it since.
bool liesOnAnEdgeOf(const Document& doc,
                    const OpRef<AddPoint>& layer,
                    const AddPoint& point,
                    const CornerRef& corner) {
    const Pattern saw = outlineBefore(doc, layer.id);
    if (!saw.contains(point.at.edge)) {
        return false;
    }
    const Edge& edge = saw.edge(point.at.edge);
    return saw.vertices[edge.start].name == corner || saw.vertices[edge.end].name == corner;
}

// The layer that goes on moving `corner`: the last one that moves it, if that is an Adjust point of
// plain numbers or the Point layer that made the corner, with nothing after it but layers that
// leave corners in place, adjustments of other corners, layers that are off and a mirror applied last.
// A point put after it on an edge the corner ends would move with the corner: a drag of one corner
// moves no other, so that ends it too, unless those points are dragged `together` with it and are
// put where they belong afterwards. Nothing: the drag gets an Adjust point of its own.
using Mover = std::variant<std::monostate, OpRef<AdjustPoint>, OpRef<AddPoint>>;
Mover moverOf(const Document& doc,
              PanelId panel,
              const CornerRef& corner,
              bool together) {
    const std::vector<OpId> operations = doc.operations(panel);
    for (const OpId op : operations | std::views::reverse) {
        if (!doc.enabled(op)) {
            continue;
        }
        const OpData& data = doc.get(op);
        if (const Mirror* mirror = std::get_if<Mirror>(&data); mirror && mirror->appliedLast) {
            continue;
        }
        if (const AddPoint* point = std::get_if<AddPoint>(&data)) {
            if (corner == OpRef<AddPoint>(op).corner()) {
                if (asNumber(point->offset.x) && asNumber(point->offset.y)) {
                    return OpRef<AddPoint>(op);
                }
                break;
            }
            if (!together && liesOnAnEdgeOf(doc, OpRef<AddPoint>(op), *point, corner)) {
                break;
            }
            continue;
        }
        if (const AdjustPoint* adjust = std::get_if<AdjustPoint>(&data)) {
            if (!(adjust->corner == corner)) {
                continue;
            }
            if (asNumber(adjust->dx) && asNumber(adjust->dy)) {
                return OpRef<AdjustPoint>(op);
            }
            break;
        }
        if (!leavesCornersInPlace(data)) {
            break;
        }
    }
    return std::monostate{};
}

// A corner of a dart dragged changes the dart's own layer, so that it stays a dart: its tip, moved
// in or out, makes it deeper or less deep, and moved along the edge takes the dart along it; an end
// of its opening makes it wider or narrower about its middle. Not under a millimetre wide or deep,
// and not nearer a corner of its edge than it has room for. Its numbers are whole millimetres.
// The tip of a dart inside the panel, taken more than 1 cm to the side of the dart's middle line,
// turns the dart about its widest place, to lean as far as the tip was taken, to a tenth of a degree;
// nearer the line than that it only makes the dart deeper or less deep.
void moveDart(Document& doc,
              const Pattern& shape,
              const OpRef<Dart>& layer,
              const CornerRef& corner,
              Vec2 by) {
    const Dart dart = doc.get(layer);
    const std::optional<double> width = asNumber(dart.width), height = asNumber(dart.height), depth = asNumber(dart.depth),
                                place = asNumber(dart.at.along);
    if (!width || !height || !depth || !place || !shape.contains(layer.start()) || !shape.contains(layer.end())) {
        return;
    }
    const Vec2 along = normalized(shape.position(layer.end()) - shape.position(layer.start()));
    constexpr double least = 0.1;
    const auto tenth = [](double cm) { return std::round(cm * 10.0) / 10.0; };
    if (const std::optional<double> fromEdge = asNumber(dart.fromEdge), tail = asNumber(dart.tail); fromEdge && tail && *fromEdge > 0.0) {
        // Inside the panel: its tip goes where it is taken, which makes the dart deeper and leans it; its tail
        // makes the tail longer along the dart's middle line; an end of its widest place makes it wider, and takes
        // the widest place nearer the edge or further from it; the foot, moved along the edge, takes the dart along it.
        if (!shape.contains(layer.foot()) || !shape.contains(layer.tip())) {
            return;
        }
        const Vec2 widest = (shape.position(layer.start()) + shape.position(layer.end())) * 0.5, way = leftOf(along);
        const Vec2 fromFoot = widest - shape.position(layer.foot());
        if (length(fromFoot) < 1e-9) {
            return;
        }
        const Vec2 inward = normalized(fromFoot), onward{inward.y, -inward.x};  // square to the edge, and along it
        const std::optional<double> lean = asNumber(dart.lean);
        const double upright = lean ? std::cos(radians(*lean)) : 1.0;
        // The height stays: a tip or a tail dragged changes its own depth or tail, which the height is added to.
        const double half = Dart::toTail(*height, 0.0);
        if (corner == layer.tip()) {
            const Vec2 to = shape.position(layer.tip()) + by - widest;
            if (!lean || std::abs(dot(by, along)) < 1.0) {
                doc.set(layer, &Dart::depth, Expr(tenth(std::max(least, half + *depth + dot(by, way)) - half)));
                return;
            }
            doc.set(layer, &Dart::depth, Expr(tenth(std::max(least, length(to)) - half)));
            doc.set(layer, &Dart::lean, Expr(leanByHand(degrees(std::atan2(dot(to, onward), dot(to, inward))), false)));
            return;
        }
        if (corner == layer.tail() || corner == layer.tailAgain()) {
            const double toTail =
                std::clamp(half + *tail - dot(by, way), least, std::max(least, std::floor((*fromEdge - least) / upright * 10.0) / 10.0));
            doc.set(layer, &Dart::tail, Expr(tenth(toTail - half)));
            return;
        }
        const double in = dot(by, inward), ahead = dot(by, onward);
        if (corner == layer.start() || corner == layer.end()) {
            doc.set(layer, &Dart::width, Expr(std::max(least, tenth(*width + (corner == layer.end() ? 2.0 : -2.0) * dot(by, along)))));
            doc.set(
                layer, &Dart::fromEdge,
                Expr(std::max(std::ceil((Dart::toTail(*height, *tail) * upright + least) * 10.0 - 1e-9) / 10.0, tenth(*fromEdge + in))));
            return;
        }
        const EdgeRef after = layer.after(dart.at.edge);
        const double whole =
            (shape.contains(dart.at.edge) ? shape.length(dart.at.edge) : 0.0) + (shape.contains(after) ? shape.length(after) : 0.0);
        if (whole <= 2.0 * least) {
            return;
        }
        const double fromStart = dart.measured == AddPoint::Measured::Share       ? *place * whole
                                 : dart.measured == AddPoint::Measured::FromStart ? *place
                                                                                  : whole - *place;
        const double moved = std::clamp(fromStart + ahead, least, whole - least);
        const double kept = dart.measured == AddPoint::Measured::Share       ? moved / whole
                            : dart.measured == AddPoint::Measured::FromStart ? moved
                                                                             : whole - moved;
        if (corner == layer.foot() || corner == layer.footAgain()) {
            doc.set(layer, &Dart::at, EdgePoint{dart.at.edge, Expr(kept)});
        }
        return;
    }
    if (!(corner == layer.tip())) {
        const double wider = (corner == layer.end() ? 2.0 : -2.0) * dot(by, along);
        doc.set(layer, &Dart::width, Expr(std::max(least, tenth(*width + wider))));
        return;
    }
    doc.set(layer, &Dart::depth, Expr(tenth(std::max(least, *height + *depth + dot(by, leftOf(along))) - *height)));
    // The edge as it was before the dart: what is left of it on either side, and the opening.
    const EdgeRef after = layer.after(dart.at.edge);
    const double whole =
        (shape.contains(dart.at.edge) ? shape.length(dart.at.edge) : 0.0) + *width + (shape.contains(after) ? shape.length(after) : 0.0);
    const double room = *width / 2.0 + least;
    if (whole <= 2.0 * room) {
        return;
    }
    const double fromStart = dart.measured == AddPoint::Measured::Share       ? *place * whole
                             : dart.measured == AddPoint::Measured::FromStart ? *place
                                                                              : whole - *place;
    const double moved = std::clamp(fromStart + dot(by, along), room, whole - room);
    const double kept = dart.measured == AddPoint::Measured::Share       ? moved / whole
                        : dart.measured == AddPoint::Measured::FromStart ? moved
                                                                         : whole - moved;
    doc.set(layer, &Dart::at, EdgePoint{dart.at.edge, Expr(kept)});
}

// Which of the corners that move have a point on an edge they end, and whether every such point moves
// with them: then each corner's own layer can take the move, and the points are put right after it.
struct Dependents {
    bool any = false;
    bool allMoving = true;
};
Dependents dependentsOf(const Document& doc,
                        const std::vector<MovingCorner>& moving) {
    Dependents found;
    for (const MovingCorner& m : moving) {
        for (const OpId op : doc.operations(m.panel)) {
            const AddPoint* point = std::get_if<AddPoint>(&doc.get(op));
            const OpRef<AddPoint> layer(op);
            if (!point || !doc.enabled(op) || m.corner == layer.corner() || !liesOnAnEdgeOf(doc, layer, *point, m.corner)) {
                continue;
            }
            found.any = true;
            found.allMoving &= std::ranges::any_of(
                moving, [&](const MovingCorner& other) { return other.panel == m.panel && other.corner == layer.corner(); });
        }
    }
    return found;
}

}  // namespace

std::expected<Nothing, std::string> MoveCorners::apply(Document& doc,
                                                       const Result& before) const {
    const std::expected<std::vector<MovingCorner>, std::string> moving = movableCorners(doc, before, corners, by);
    if (!moving) {
        return std::unexpected(moving.error().empty() ? std::string("there is no such corner") : moving.error());
    }
    const Dependents dependents = dependentsOf(doc, *moving);
    const bool together = dependents.any && dependents.allMoving;
    // What moved each corner, for putting it right where another corner's move carried it along.
    struct Moved {
        const MovingCorner* corner;
        std::variant<OpRef<AdjustPoint>, OpRef<AddPoint>> by;
    };
    std::vector<Moved> moved;
    for (const MovingCorner& m : *moving) {
        // The end of a line is moved by the line's own offset from its corner.
        if (doc.contains(m.corner.op)) {
            if (const LineBetween* line = std::get_if<LineBetween>(&doc.get(m.corner.op)); line && m.corner.via.empty()) {
                const OpRef<LineBetween> drawn(m.corner.op);
                const bool atStart = m.corner == drawn.start();
                const Offset& was = atStart ? line->fromOffset : line->toOffset;
                doc.set(drawn, atStart ? &LineBetween::fromOffset : &LineBetween::toOffset,
                        Offset{Expr(*asNumber(was.x) + m.by.x), Expr(*asNumber(was.y) + m.by.y)});
                continue;
            }
        }
        if (doc.contains(m.corner.op) && std::holds_alternative<Dart>(doc.get(m.corner.op)) && m.corner.via.empty() &&
            doc.panelOf(m.corner.op) == m.panel) {
            moveDart(doc, before[m.panel], OpRef<Dart>(m.corner.op), m.corner, m.by);
            continue;
        }
        const Mover mover = moverOf(doc, m.panel, m.corner, together);
        if (const OpRef<AddPoint>* point = std::get_if<OpRef<AddPoint>>(&mover)) {
            // A Point layer's own corner is moved by the layer's offset: one layer says where it is.
            const Offset& was = doc.get(*point).offset;
            doc.set(*point, &AddPoint::offset, Offset{Expr(*asNumber(was.x) + m.by.x), Expr(*asNumber(was.y) + m.by.y)});
            moved.push_back({&m, *point});
            continue;
        }
        const OpRef<AdjustPoint>* kept = std::get_if<OpRef<AdjustPoint>>(&mover);
        if (!kept) {
            moved.push_back({&m, doc.add(m.panel, AdjustPoint{.corner = m.corner, .dx = Expr(m.by.x), .dy = Expr(m.by.y)})});
            continue;
        }
        const double x = *asNumber(doc.get(*kept).dx) + m.by.x, y = *asNumber(doc.get(*kept).dy) + m.by.y;
        doc.set(*kept, &AdjustPoint::dx, Expr(x));
        doc.set(*kept, &AdjustPoint::dy, Expr(y));
        moved.push_back({&m, *kept});
    }
    if (!together) {
        return Nothing{};
    }
    // A point on an edge that a moved corner ends was carried along by that edge, and moved by its own
    // layer too: what it went too far is taken off its layer. Each round puts right the points one
    // edge further from the first corner.
    for (int round = 0; round < 16; ++round) {
        const Result now = evaluate(doc);
        bool right = true;
        for (const Moved& m : moved) {
            const Pattern& was = before[m.corner->panel];
            const Pattern& is = now[m.corner->panel];
            if (!was.contains(m.corner->corner) || !is.contains(m.corner->corner)) {
                continue;
            }
            const Vec2 off = was.position(m.corner->corner) + m.corner->by - is.position(m.corner->corner);
            if (length(off) < 1e-9) {
                continue;
            }
            right = false;
            if (const OpRef<AddPoint>* point = std::get_if<OpRef<AddPoint>>(&m.by)) {
                const Offset& has = doc.get(*point).offset;
                doc.set(*point, &AddPoint::offset, Offset{Expr(*asNumber(has.x) + off.x), Expr(*asNumber(has.y) + off.y)});
            } else {
                const OpRef<AdjustPoint> adjust = std::get<OpRef<AdjustPoint>>(m.by);
                const double x = *asNumber(doc.get(adjust).dx) + off.x, y = *asNumber(doc.get(adjust).dy) + off.y;
                doc.set(adjust, &AdjustPoint::dx, Expr(x));
                doc.set(adjust, &AdjustPoint::dy, Expr(y));
            }
        }
        if (right) {
            break;
        }
    }
    return Nothing{};
}

std::optional<DeleteCorners::Refusal> DeleteCorners::refusal(const Document& doc) const {
    for (const auto& [panel, corner] : corners) {
        if (!doc.contains(panel)) {
            continue;
        }
        const OpId made = drawnSide(doc, panel, corner).corner.op;
        if (!doc.contains(made)) {
            continue;
        }
        if (const PanelId owner = doc.panelOf(made); !(owner == panel)) {
            // It goes with the owner's corner, if that is one of those to delete.
            if (std::ranges::contains(corners, PanelCorner{owner, corner})) {
                continue;
            }
            return Refusal{"This corner comes from the panel " + doc.get(owner).name + ". Change that panel instead."};
        }
        if (!std::holds_alternative<AddPoint>(doc.get(made)) && !std::holds_alternative<Dart>(doc.get(made))) {
            return Refusal{"This corner belongs to the " + layerName(made, doc) + " layer. Remove or change that layer instead.", made};
        }
    }
    return std::nullopt;
}

std::expected<Nothing, std::string> DeleteCorners::apply(Document& doc,
                                                         const Result& before) const {
    if (const std::optional<Refusal> no = refusal(doc)) {
        return std::unexpected(no->why);
    }
    std::vector<OpId> points;
    for (const auto& [panel, corner] : corners) {
        if (!doc.contains(panel)) {
            continue;
        }
        const OpId made = drawnSide(doc, panel, corner).corner.op;
        if (!doc.contains(made)) {
            continue;
        }
        if (!(doc.panelOf(made) == panel)) {
            continue;  // it goes with its owner's
        }
        if (!std::ranges::contains(points, made)) {
            points.push_back(made);
        }
    }
    if (points.empty()) {
        return std::unexpected("There is no such corner to delete.");
    }
    // A corner of a dart takes the whole dart, and the seam of its legs.
    for (const OpId point : points) {
        if (const auto gone = RemoveLayer{point}.apply(doc, before); !gone) {
            return std::unexpected(gone.error());
        }
    }
    return Nothing{};
}

}  // namespace twintailor::session
