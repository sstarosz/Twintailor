#include "twintailor/session/CornerCommands.h"

#include <algorithm>
#include <ranges>
#include <variant>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "Drags.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// Whether a layer leaves the corners made before it where they are: one that adds a point, a line
// or a crease, or bends an edge. A corner moved before it or after it comes to the same place.
bool leavesCornersInPlace(const OpData& data) {
    return std::holds_alternative<AddPoint>(data) || std::holds_alternative<Curve>(data) || std::holds_alternative<Bezier>(data) || std::holds_alternative<Line>(data) ||
           std::holds_alternative<LineBetween>(data) || std::holds_alternative<Crease>(data);
}

// Whether a point was put on an edge that `corner` is an end of: moved from under it, the point
// would move too. `shape` is the panel as it is now: the edge still begins at the corner, or the
// piece after the point still ends at it.
bool liesOnAnEdgeOf(const Pattern& shape, const OpRef<AddPoint>& layer, const AddPoint& point, const CornerRef& corner) {
    const auto endsAt = [&](const EdgeRef& name, bool itsStart) {
        if (!shape.contains(name)) return false;
        const Edge& edge = shape.edge(name);
        return shape.vertices[itsStart ? edge.start : edge.end].name == corner;
    };
    return endsAt(point.at.edge, true) || endsAt(layer.after(point.at.edge), false);
}

// The layer that goes on moving `corner`: the last one that moves it, if that is an Adjust point of
// plain numbers or the Point layer that made the corner, with nothing after it but layers that
// leave corners in place, adjustments of other corners, layers that are off and a mirror applied last.
// A point put after it on an edge the corner ends would move with the corner: a drag of one corner
// moves no other, so that ends it too. Nothing: the drag gets an Adjust point of its own.
using Mover = std::variant<std::monostate, OpRef<AdjustPoint>, OpRef<AddPoint>>;
Mover moverOf(const Document& doc, const Pattern& shape, PanelId panel, const CornerRef& corner) {
    const std::vector<OpId> operations = doc.operations(panel);
    for (const OpId op : operations | std::views::reverse) {
        if (!doc.enabled(op)) continue;
        const OpData& data = doc.get(op);
        if (const Mirror* mirror = std::get_if<Mirror>(&data); mirror && mirror->appliedLast) continue;
        if (const AddPoint* point = std::get_if<AddPoint>(&data)) {
            if (corner == OpRef<AddPoint>(op).corner()) {
                if (asNumber(point->offset.x) && asNumber(point->offset.y)) return OpRef<AddPoint>(op);
                break;
            }
            if (liesOnAnEdgeOf(shape, OpRef<AddPoint>(op), *point, corner)) break;
            continue;
        }
        if (const AdjustPoint* adjust = std::get_if<AdjustPoint>(&data)) {
            if (!(adjust->corner == corner)) continue;
            if (asNumber(adjust->dx) && asNumber(adjust->dy)) return OpRef<AdjustPoint>(op);
            break;
        }
        if (!leavesCornersInPlace(data)) break;
    }
    return std::monostate{};
}

} // namespace

std::expected<Nothing, std::string> MoveCorners::apply(Document& doc, const Result& before) const {
    const std::expected<std::vector<MovingCorner>, std::string> moving = movableCorners(doc, before, corners, by);
    if (!moving) return std::unexpected(moving.error().empty() ? std::string("there is no such corner") : moving.error());
    for (const MovingCorner& m : *moving) {
        // The end of a line is moved by the line's own offset from its corner.
        if (doc.contains(m.corner.op))
            if (const LineBetween* line = std::get_if<LineBetween>(&doc.get(m.corner.op)); line && m.corner.via.empty()) {
                const OpRef<LineBetween> drawn(m.corner.op);
                const bool atStart = m.corner == drawn.start();
                const Offset& was = atStart ? line->fromOffset : line->toOffset;
                doc.set(drawn, atStart ? &LineBetween::fromOffset : &LineBetween::toOffset, Offset{Expr(*asNumber(was.x) + m.by.x), Expr(*asNumber(was.y) + m.by.y)});
                continue;
            }
        const Mover mover = moverOf(doc, before[m.panel], m.panel, m.corner);
        if (const OpRef<AddPoint>* point = std::get_if<OpRef<AddPoint>>(&mover)) {
            // A Point layer's own corner is moved by the layer's offset: one layer says where it is.
            const Offset& was = doc.get(*point).offset;
            doc.set(*point, &AddPoint::offset, Offset{Expr(*asNumber(was.x) + m.by.x), Expr(*asNumber(was.y) + m.by.y)});
            continue;
        }
        const OpRef<AdjustPoint>* kept = std::get_if<OpRef<AdjustPoint>>(&mover);
        if (!kept) {
            doc.add(m.panel, AdjustPoint{.corner = m.corner, .dx = Expr(m.by.x), .dy = Expr(m.by.y)});
            continue;
        }
        const double x = *asNumber(doc.get(*kept).dx) + m.by.x, y = *asNumber(doc.get(*kept).dy) + m.by.y;
        doc.set(*kept, &AdjustPoint::dx, Expr(x));
        doc.set(*kept, &AdjustPoint::dy, Expr(y));
    }
    return Nothing{};
}

std::expected<Nothing, std::string> DeleteCorners::apply(Document& doc, const Result&) const {
    std::vector<OpId> points;
    for (const auto& [panel, corner] : corners) {
        if (!doc.contains(panel)) continue;
        const OpId made = drawnSide(doc, panel, corner).corner.op;
        if (!doc.contains(made)) continue;
        if (const PanelId owner = doc.panelOf(made); !(owner == panel)) {
            // It goes with the owner's corner, if that is one of those to delete.
            if (std::ranges::contains(corners, PanelCorner{owner, corner})) continue;
            return std::unexpected("This corner comes from the panel " + doc.get(owner).name + ". Change that panel instead.");
        }
        if (!std::holds_alternative<AddPoint>(doc.get(made)))
            return std::unexpected("This corner belongs to the " + layerName(made, doc) + " layer. Remove or change that layer instead.");
        if (!std::ranges::contains(points, made)) points.push_back(made);
    }
    if (points.empty()) return std::unexpected("There is no such corner to delete.");
    for (const OpId point : points) doc.remove(point);
    return Nothing{};
}

} // namespace twintailor::session
