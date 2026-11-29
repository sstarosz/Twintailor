#include "twintailor/session/CornerCommands.h"

#include <algorithm>
#include <ranges>

#include "twintailor/core/Fields.h"
#include "Drags.h"
#include "Symmetry.h"

namespace twintailor::session {

namespace {

// The adjustment that goes on moving `corner`: its own, of plain numbers, with
// nothing after it but adjustments of other corners (applied in any order, they
// come to the same), layers that are off and a mirror applied last.
std::optional<OpRef<AdjustPoint>> adjustmentOf(const Document& doc, PanelId panel, const CornerRef& corner) {
    const std::vector<OpId> operations = doc.operations(panel);
    for (const OpId op : operations | std::views::reverse) {
        if (!doc.enabled(op)) continue;
        const OpData& data = doc.get(op);
        if (const Mirror* mirror = std::get_if<Mirror>(&data); mirror && mirror->appliedLast) continue;
        const AdjustPoint* adjust = std::get_if<AdjustPoint>(&data);
        if (!adjust) break;
        if (!(adjust->corner == corner)) continue;
        if (asNumber(adjust->dx) && asNumber(adjust->dy)) return OpRef<AdjustPoint>(op);
        break;
    }
    return std::nullopt;
}

} // namespace

std::expected<Nothing, std::string> MoveCorners::apply(Document& doc, const Result& before) const {
    const Vec2 own = turned(by, -doc.get(panel).angle);  // the movement in the panel's own coordinates
    const std::expected<std::vector<MovingCorner>, std::string> moving = movableCorners(doc, before, panel, corners, own);
    if (!moving) return std::unexpected(moving.error().empty() ? std::string("there is no such corner") : moving.error());
    for (const MovingCorner& m : *moving) {
        const std::optional<OpRef<AdjustPoint>> kept = adjustmentOf(doc, panel, m.corner);
        if (!kept) {
            doc.add(panel, AdjustPoint{.corner = m.corner, .dx = Expr(m.by.x), .dy = Expr(m.by.y)});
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
    for (const CornerRef& corner : corners) {
        const OpId made = drawnSide(doc, panel, corner).corner.op;
        if (!doc.contains(made)) continue;
        if (!(doc.panelOf(made) == panel))
            return std::unexpected("This corner comes from the panel " + doc.get(doc.panelOf(made)).name + ". Change that panel instead.");
        if (!std::holds_alternative<AddPoint>(doc.get(made)))
            return std::unexpected("This corner belongs to the " + layerName(made, doc) + " layer. Remove or change that layer instead.");
        if (!std::ranges::contains(points, made)) points.push_back(made);
    }
    if (points.empty()) return std::unexpected("There is no such corner to delete.");
    for (const OpId point : points) doc.remove(point);
    return Nothing{};
}

} // namespace twintailor::session
