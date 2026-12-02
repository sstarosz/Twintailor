#include "twintailor/session/TableSeams.h"

#include <algorithm>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Find.h"
#include "OnTable.h"

namespace twintailor::session {

std::vector<TableSeam> tableSeams(const Document& doc, const Result& shapes) {
    std::vector<TableSeam> seams;
    for (const SeamId id : doc.seams()) {
        const Seam& seam = doc.get(id);
        TableSeam placed{.seam = id, .sides = {}, .links = {}, .on = seam.on};
        for (const PanelEdge& side : {seam.a, seam.b}) {
            const PanelResult* result = findBy(shapes.panels, side.panel, &PanelResult::panel);
            if (!result || !doc.contains(side.panel) || !result->pattern.contains(side.edge)) continue;
            placed.sides.push_back({side.panel, onTable(doc.get(side.panel), result->pattern, result->pattern.edge(side.edge))});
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
    const auto touched = [&](const TableSeam::Side& side) { return reaches(side.along, corner, opposite); };
    std::vector<SeamId> taken;
    for (const TableSeam& seam : seams)
        if (std::ranges::any_of(seam.sides, touched)) taken.push_back(seam.seam);
    return taken;
}

} // namespace twintailor::session
