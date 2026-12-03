#include "twintailor/session/TableSeams.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Find.h"
#include "twintailor/session/Drafting.h"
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

// The links of a seam: two between the ends that meet, and one for each place where an edge ends on a side that has
// several, from that place to the place on the other side that meets it.
std::vector<std::pair<Vec2, Vec2>> linksOf(const std::vector<std::vector<Vec2>>& edgesA, const std::vector<SeamEdge>& a, const std::vector<double>& lengthsA,
                                           const std::vector<std::vector<Vec2>>& edgesB, const std::vector<SeamEdge>& b, const std::vector<double>& lengthsB, bool reversed) {
    const Walk walkA = walkOf(edgesA, a, lengthsA);
    const Walk walkB = walkOf(edgesB, b, lengthsB);
    const auto ends = linksBetween(walkA.line, walkB.line, reversed);
    std::vector<std::pair<Vec2, Vec2>> links(ends.begin(), ends.end());
    for (std::size_t i = 0; i < walkA.at.size(); ++i) links.emplace_back(walkA.joins[i], pointAlong(walkB.line, reversed ? walkA.at[i] : 1.0 - walkA.at[i]));
    for (std::size_t i = 0; i < walkB.at.size(); ++i) {
        const double along = reversed ? walkB.at[i] : 1.0 - walkB.at[i];  // as far along the seam
        if (std::ranges::none_of(walkA.at, [&](double mine) { return std::abs(mine - along) < 1e-6; })) links.emplace_back(pointAlong(walkA.line, along), walkB.joins[i]);
    }
    return links;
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
            placed.links = linksOf(edges[0], seam.a, sewn->partsA, edges[1], seam.b, sewn->partsB, seam.reversed);
        }
        seams.push_back(std::move(placed));
    }
    return seams;
}

SewingPlan planSewing(const std::vector<PlacedEdge>& a, const std::vector<PlacedEdge>& b, double aAlong, double bAlong) {
    const auto middle = [](const PlacedEdge& edge) { return (edge.along.front() + edge.along.back()) * 0.5; };
    // The way a side runs on the table.
    const auto runOf = [&](const std::vector<PlacedEdge>& side) {
        const Vec2 run = side.size() == 1 ? side.front().along.back() - side.front().along.front() : middle(side.back()) - middle(side.front());
        return length(run) < 1e-9 ? Vec2{1.0, 0.0} : run;
    };
    const Vec2 runA = runOf(a), runB = runOf(b);
    SewingPlan plan;
    // Each edge is walked as its side runs.
    const auto walked = [](const std::vector<PlacedEdge>& side, Vec2 run) {
        std::vector<SeamEdge> edges;
        edges.reserve(side.size());
        for (const PlacedEdge& edge : side) edges.push_back({edge.edge, side.size() > 1 && dot(edge.along.back() - edge.along.front(), run) < 0.0});
        return edges;
    };
    plan.seam.a = walked(a, runA);
    plan.seam.b = walked(b, runB);
    plan.seam.reversed = a.size() == 1 && b.size() == 1 ? sewsReversed(aAlong, bAlong) : dot(runA, runB) > 0.0;
    const auto alongs = [](const std::vector<PlacedEdge>& side) {
        std::vector<std::vector<Vec2>> points;
        points.reserve(side.size());
        for (const PlacedEdge& edge : side) points.push_back(edge.along);
        return points;
    };
    const auto lengths = [](const std::vector<PlacedEdge>& side) {
        std::vector<double> parts;
        parts.reserve(side.size());
        for (const PlacedEdge& edge : side) parts.push_back(edge.length);
        return parts;
    };
    plan.links = linksOf(alongs(a), plan.seam.a, lengths(a), alongs(b), plan.seam.b, lengths(b), plan.seam.reversed);
    return plan;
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
