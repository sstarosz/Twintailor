#include "twintailor/session/TableCorners.h"

#include <algorithm>

#include "twintailor/core/Drawing.h"

namespace twintailor::session {

std::vector<TableCorner> tableCorners(const Document& doc, const Result& shapes) {
    std::vector<TableCorner> corners;
    for (const PanelResult& result : shapes.panels) {
        if (!doc.contains(result.panel)) continue;
        const Panel& panel = doc.get(result.panel);
        for (const Vertex& vertex : result.pattern.vertices)
            corners.push_back({result.panel, vertex.name, turned(vertex.position, panel.angle) + panel.at});
    }
    return corners;
}

std::optional<TableCorner> cornerAt(std::span<const TableCorner> corners, Vec2 at, double reach, std::optional<PanelId> chosen) {
    constexpr double onePlace = 1e-6;  // cm
    std::optional<TableCorner> nearest;
    double off = reach;
    for (const TableCorner& corner : corners) {
        const double here = length(corner.at - at);
        // Nearer than the one found, or as near and of the chosen panel.
        if (here < off - onePlace || (nearest && chosen == corner.panel && here <= off + onePlace)) off = here, nearest = corner;
    }
    return nearest;
}

std::vector<TableCorner> cornersIn(std::span<const TableCorner> corners, Vec2 corner, Vec2 opposite, std::optional<PanelId> chosen) {
    const Bounds box{{std::min(corner.x, opposite.x), std::min(corner.y, opposite.y)}, {std::max(corner.x, opposite.x), std::max(corner.y, opposite.y)}};
    // The corners are listed panel by panel, so each panel's are a run of them.
    std::vector<TableCorner> taken, run;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const Vec2 at = corners[i].at;
        if (at.x >= box.min.x && at.x <= box.max.x && at.y >= box.min.y && at.y <= box.max.y) run.push_back(corners[i]);
        if (i + 1 < corners.size() && corners[i + 1].panel == corners[i].panel) continue;
        if (!run.empty() && chosen == run.front().panel) return run;
        if (run.size() > taken.size()) taken = std::move(run);
        run.clear();
    }
    return taken;
}

} // namespace twintailor::session
