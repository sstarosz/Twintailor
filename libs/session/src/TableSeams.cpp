#include "twintailor/session/TableSeams.h"

#include <algorithm>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Find.h"

namespace twintailor::session {

namespace {

// Whether the line from a to b has a point in the box.
bool crosses(Vec2 a, Vec2 b, const Bounds& box) {
    double enter = 0.0, leave = 1.0;  // the part of the line that is between both pairs of sides
    const auto between = [&](double start, double along, double low, double high) {
        if (along == 0.0) return start >= low && start <= high;
        const auto [first, last] = std::minmax({(low - start) / along, (high - start) / along});  // by value
        enter = std::max(enter, first);
        leave = std::min(leave, last);
        return enter <= leave;
    };
    return between(a.x, b.x - a.x, box.min.x, box.max.x) && between(a.y, b.y - a.y, box.min.y, box.max.y);
}

} // namespace

std::vector<TableSeam> tableSeams(const Document& doc, const Result& shapes) {
    std::vector<TableSeam> seams;
    for (const SeamId id : doc.seams()) {
        const Seam& seam = doc.get(id);
        TableSeam placed{.seam = id, .sides = {}, .links = {}, .on = seam.on};
        for (const SeamSide& side : {seam.a, seam.b}) {
            const PanelResult* result = findBy(shapes.panels, side.panel, &PanelResult::panel);
            if (!result || !doc.contains(side.panel) || !result->pattern.contains(side.edge)) continue;
            const Panel& panel = doc.get(side.panel);
            std::vector<Vec2> along = edgePoints(result->pattern, result->pattern.edge(side.edge));
            for (Vec2& point : along) point = turned(point, panel.angle) + panel.at;
            placed.sides.push_back({side.panel, std::move(along)});
        }
        const SeamResult* sewn = findBy(shapes.seams, id, &SeamResult::seam);
        if (sewn && sewn->sewn() && placed.sides.size() == 2 && placed.sides[0].along.size() >= 2 && placed.sides[1].along.size() >= 2) {
            const auto links = linksBetween(placed.sides[0].along, placed.sides[1].along, seam.reversed);
            placed.links.assign(links.begin(), links.end());
        }
        seams.push_back(std::move(placed));
    }
    return seams;
}

std::array<std::pair<Vec2, Vec2>, 2> linksBetween(const std::vector<Vec2>& a, const std::vector<Vec2>& b, bool reversed) {
    return {std::pair{a.front(), reversed ? b.front() : b.back()}, std::pair{a.back(), reversed ? b.back() : b.front()}};
}

std::optional<SeamId> seamAt(std::span<const TableSeam> seams, Vec2 at, double reach) {
    std::optional<SeamId> byEdge, byLink;
    double edgeOff = reach, linkOff = reach;
    for (const TableSeam& seam : seams) {
        for (const TableSeam::Side& side : seam.sides)
            for (std::size_t i = 1; i < side.along.size(); ++i)
                if (const double off = distanceToSegment(at, side.along[i - 1], side.along[i]); off < edgeOff) edgeOff = off, byEdge = seam.seam;
        for (const auto& [from, to] : seam.links)
            if (const double off = distanceToSegment(at, from, to); off < linkOff) linkOff = off, byLink = seam.seam;
    }
    return byEdge ? byEdge : byLink;
}

std::vector<SeamId> seamsIn(std::span<const TableSeam> seams, Vec2 corner, Vec2 opposite) {
    const Bounds box{{std::min(corner.x, opposite.x), std::min(corner.y, opposite.y)}, {std::max(corner.x, opposite.x), std::max(corner.y, opposite.y)}};
    const auto touched = [&](const TableSeam::Side& side) {
        for (std::size_t i = 1; i < side.along.size(); ++i)
            if (crosses(side.along[i - 1], side.along[i], box)) return true;
        return false;
    };
    std::vector<SeamId> taken;
    for (const TableSeam& seam : seams)
        if (std::ranges::any_of(seam.sides, touched)) taken.push_back(seam.seam);
    return taken;
}

} // namespace twintailor::session
