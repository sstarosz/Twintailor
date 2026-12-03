#include "twintailor/session/TableSeams.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Find.h"
#include "OnTable.h"

namespace twintailor::session {

namespace {

// A side of a seam as one line, its edges one after the other as they are walked, and the places where one
// edge ends and the next begins, as fractions of its length.
struct Walk {
    std::vector<Vec2> line;
    std::vector<Vec2> joins;
    std::vector<double> at;
};

Walk walkOf(const std::vector<std::vector<Vec2>>& edges, const std::vector<SeamEdge>& side, const std::vector<double>& lengths) {
    Walk walk;
    const double total = std::accumulate(lengths.begin(), lengths.end(), 0.0);
    double sum = 0.0;
    for (std::size_t i = 0; i < edges.size(); ++i) {
        std::vector<Vec2> points = edges[i];
        if (side[i].backwards) std::ranges::reverse(points);
        if (i > 0 && total > 0.0) {
            walk.joins.push_back(points.front());
            walk.at.push_back(sum / total);
        }
        sum += lengths[i];
        walk.line.insert(walk.line.end(), points.begin(), points.end());
    }
    return walk;
}

// The point a fraction of the way along a line, by its length.
Vec2 pointAlong(const std::vector<Vec2>& line, double fraction) {
    double total = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) total += length(line[i] - line[i - 1]);
    double left = std::clamp(fraction, 0.0, 1.0) * total;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const double span = length(line[i] - line[i - 1]);
        if (left <= span && span > 0.0) return line[i - 1] + (line[i] - line[i - 1]) * (left / span);
        left -= span;
    }
    return line.back();
}

} // namespace

std::vector<TableSeam> tableSeams(const Document& doc, const Result& shapes) {
    std::vector<TableSeam> seams;
    for (const SeamId id : doc.seams()) {
        const Seam& seam = doc.get(id);
        TableSeam placed{.seam = id, .sides = {}, .links = {}, .on = seam.on};
        std::array<std::vector<std::vector<Vec2>>, 2> edges;  // each side's edges, where the table has them
        std::size_t there = 0;
        for (const std::vector<SeamEdge>* side : {&seam.a, &seam.b})
            for (const SeamEdge& part : *side) {
                const PanelEdge& edge = part.edge;
                const PanelResult* result = findBy(shapes.panels, edge.panel, &PanelResult::panel);
                if (!result || !doc.contains(edge.panel) || !result->pattern.contains(edge.edge)) continue;
                placed.sides.push_back({edge.panel, onTable(doc.get(edge.panel), result->pattern, result->pattern.edge(edge.edge))});
                edges[side == &seam.b].push_back(placed.sides.back().along);
                ++there;
            }
        const SeamResult* sewn = findBy(shapes.seams, id, &SeamResult::seam);
        const bool whole = there == seam.a.size() + seam.b.size() && there > 0;
        if (sewn && sewn->sewn() && whole && std::ranges::all_of(placed.sides, [](const TableSeam::Side& side) { return side.along.size() >= 2; })) {
            const Walk a = walkOf(edges[0], seam.a, sewn->partsA);
            const Walk b = walkOf(edges[1], seam.b, sewn->partsB);
            const auto ends = linksBetween(a.line, b.line, seam.reversed);
            placed.links.assign(ends.begin(), ends.end());
            // Where an edge ends on one side, the other side has its place for it.
            for (std::size_t i = 0; i < a.at.size(); ++i)
                placed.links.emplace_back(a.joins[i], pointAlong(b.line, seam.reversed ? a.at[i] : 1.0 - a.at[i]));
            for (std::size_t i = 0; i < b.at.size(); ++i) {
                const double along = seam.reversed ? b.at[i] : 1.0 - b.at[i];  // as far along the seam
                if (std::ranges::none_of(a.at, [&](double mine) { return std::abs(mine - along) < 1e-6; })) placed.links.emplace_back(pointAlong(a.line, along), b.joins[i]);
            }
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
