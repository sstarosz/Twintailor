#include "twintailor/session/CornerCommands.h"

#include <algorithm>
#include <ranges>

#include "twintailor/core/Document.h"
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
        const std::optional<OpRef<AdjustPoint>> kept = adjustmentOf(doc, m.panel, m.corner);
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
