#include "Drags.h"

#include <algorithm>
#include <utility>

#include "twintailor/session/Locks.h"
#include "Symmetry.h"

namespace twintailor::session {

std::expected<std::vector<MovingCorner>, std::string> movableCorners(const Document& doc, const Result& shapes, PanelId panel,
                                                                     const std::vector<CornerRef>& corners, Vec2 own) {
    const Pattern& shape = shapes[panel];
    std::vector<MovingCorner> moving;
    std::string locked;
    for (const CornerRef& corner : corners) {
        if (!shape.contains(corner)) continue;
        const DrawnCorner drawn = drawnSide(doc, panel, corner);
        // A corner and its own image count once.
        if (std::ranges::contains(moving, drawn.corner, &MovingCorner::corner)) continue;
        // Corners that come from a formula stay where they are.
        if (std::string why = cornerLock(doc, shapes, panel, drawn.corner); !why.empty()) {
            locked = std::move(why);
            continue;
        }
        // Where the drawn one is says which axes it lies on.
        const Vec2 where = shape.position(shape.contains(drawn.corner) ? drawn.corner : corner);
        moving.push_back({drawn.corner, acrossTheMirrors(doc, shapes, panel, own, drawn.through, where)});
    }
    if (moving.empty()) return std::unexpected(std::move(locked));
    return moving;
}

std::optional<OpRef<Bezier>> curveOf(const Document& doc, PanelId panel, const EdgeRef& edge) {
    std::optional<OpRef<Bezier>> found;
    for (const OpId op : doc.operations(panel))
        if (const Bezier* bezier = std::get_if<Bezier>(&doc.get(op)))
            if (bezier->edge == edge && doc.enabled(op)) found = OpRef<Bezier>(op);  // the last one wins, as it does when evaluated
    return found;
}

} // namespace twintailor::session
