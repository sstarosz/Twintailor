#include "OnTable.h"

#include <algorithm>

#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"

namespace twintailor::session {

std::vector<Vec2> onTable(const Panel& panel,
                          const Pattern& shape,
                          const Edge& edge) {
    std::vector<Vec2> along = edgePoints(shape, edge);
    for (Vec2& point : along) {
        point = turned(point, panel.angle) + panel.at;
    }
    return along;
}

bool reaches(std::span<const Vec2> along,
             Vec2 corner,
             Vec2 opposite) {
    const Bounds box{{std::min(corner.x, opposite.x), std::min(corner.y, opposite.y)},
                     {std::max(corner.x, opposite.x), std::max(corner.y, opposite.y)}};
    // Whether the line from a to b has a point in the box.
    const auto crosses = [&box](Vec2 a, Vec2 b) {
        double enter = 0.0;
        double leave = 1.0;  // the part of the line that is between both pairs of sides
        const auto between = [&](double start, double run, double low, double high) {
            if (run == 0.0) {
                return start >= low && start <= high;
            }
            const auto [first, last] = std::minmax({(low - start) / run, (high - start) / run});  // by value
            enter = std::max(enter, first);
            leave = std::min(leave, last);
            return enter <= leave;
        };
        return between(a.x, b.x - a.x, box.min.x, box.max.x) && between(a.y, b.y - a.y, box.min.y, box.max.y);
    };
    for (std::size_t i = 1; i < along.size(); ++i) {
        if (crosses(along[i - 1], along[i])) {
            return true;
        }
    }
    return false;
}

}  // namespace twintailor::session
