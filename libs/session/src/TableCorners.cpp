#include "twintailor/session/TableCorners.h"

#include <algorithm>
#include <array>
#include <iterator>

#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Units.h"

namespace twintailor::session {

std::vector<TableCorner> tableCorners(const Document& doc,
                                      const Result& shapes) {
    std::vector<TableCorner> corners;
    for (const PanelResult& result : shapes.panels) {
        if (!doc.contains(result.panel)) {
            continue;
        }
        const Panel& panel = doc.get(result.panel);
        for (const Vertex& vertex : result.pattern.vertices) {
            if (!vertex.seam) {
                corners.push_back({result.panel, vertex.name, turned(vertex.position, panel.angle) + panel.at});
            }
        }
        // The end of a line is a corner of its own only where it is off the outline.
        for (const InnerPoint& point : result.pattern.points) {
            if (const std::optional<OutlinePoint> near = nearestOnOutline(result.pattern, point.position);
                !near || length(near->position - point.position) > 1e-5) {
                corners.push_back({result.panel, point.name, turned(point.position, panel.angle) + panel.at});
            }
        }
    }
    return corners;
}

std::optional<TableCorner> cornerAt(std::span<const TableCorner> corners,
                                    Vec2 at,
                                    double reach,
                                    std::optional<PanelId> chosen) {
    constexpr double onePlace = 1e-6_cm;
    std::optional<TableCorner> nearest;
    double off = reach;
    for (const TableCorner& corner : corners) {
        const double here = length(corner.at - at);
        // Nearer than the one found, or as near and of the chosen panel.
        if (here < off - onePlace || (nearest && chosen == corner.panel && here <= off + onePlace)) {
            off = here, nearest = corner;
        }
    }
    return nearest;
}

std::vector<TableCorner> cornersIn(std::span<const TableCorner> corners,
                                   Vec2 corner,
                                   Vec2 opposite) {
    const Bounds box = bounds(std::array{corner, opposite}).value_or(Bounds{});
    std::vector<TableCorner> taken;
    std::ranges::copy_if(corners, std::back_inserter(taken), [&](const TableCorner& one) {
        return one.at.x >= box.min.x && one.at.x <= box.max.x && one.at.y >= box.min.y && one.at.y <= box.max.y;
    });
    return taken;
}

}  // namespace twintailor::session
