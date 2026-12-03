#include "twintailor/session/TableSeams.h"

#include <algorithm>
#include <array>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Find.h"
#include "OnTable.h"

namespace twintailor::session {

namespace {

double lengthOf(const std::vector<Vec2>& line) {
    double sum = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) sum += length(line[i] - line[i - 1]);
    return sum;
}

// The point a fraction of the line's length along it.
Vec2 pointAlong(const std::vector<Vec2>& line, double fraction) {
    const double target = lengthOf(line) * std::clamp(fraction, 0.0, 1.0);
    double before = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const double span = length(line[i] - line[i - 1]);
        if (before + span >= target && span > 0.0) return line[i - 1] + (line[i] - line[i - 1]) * std::clamp((target - before) / span, 0.0, 1.0);
        before += span;
    }
    return line.back();
}

// A part where the table has it, from where it is walked from to where it is walked to; empty if its edge is not there.
std::vector<Vec2> placed(const EdgeOnTable& edgeAt, const SewnPart& part) {
    std::vector<Vec2> edge = edgeAt(part.edge);
    if (edge.size() < 2) return {};
    const double low = std::min(part.from, part.to), high = std::max(part.from, part.to);
    if (low <= 0.0 && high >= 1.0) {  // the whole edge, as most seams sew
        if (part.backwards()) std::ranges::reverse(edge);
        return edge;
    }
    const double total = lengthOf(edge);
    std::vector<Vec2> along{pointAlong(edge, low)};
    double before = 0.0;
    for (std::size_t i = 1; i + 1 < edge.size(); ++i) {
        before += length(edge[i] - edge[i - 1]);
        if (before > low * total && before < high * total) along.push_back(edge[i]);
    }
    along.push_back(pointAlong(edge, high));
    if (part.backwards()) std::ranges::reverse(along);
    return along;
}

// The place a share of a side's length along it: on the part it falls in, as far along that part.
Vec2 placeAt(const std::vector<SewnPart>& side, const std::vector<std::vector<Vec2>>& along, double share) {
    double total = 0.0;
    for (const SewnPart& part : side) total += part.length;
    double target = std::clamp(share, 0.0, 1.0) * total;
    for (std::size_t i = 0; i < side.size(); ++i) {
        if (target <= side[i].length || i + 1 == side.size()) return pointAlong(along[i], side[i].length > 0.0 ? target / side[i].length : 0.0);
        target -= side[i].length;
    }
    return {};
}

// Where each part but the last ends, as a share of the side's length.
std::vector<double> joints(const std::vector<SewnPart>& side) {
    double total = 0.0;
    for (const SewnPart& part : side) total += part.length;
    std::vector<double> shares;
    double sum = 0.0;
    for (std::size_t i = 0; i + 1 < side.size(); ++i) shares.push_back(total > 0.0 ? (sum += side[i].length) / total : 0.0);
    return shares;
}

} // namespace

TableSeam tableSeamOf(const EdgeOnTable& edgeAt, const std::vector<SewnPart>& a, const std::vector<SewnPart>& b) {
    TableSeam seam;
    std::array<std::vector<std::vector<Vec2>>, 2> along;
    bool whole = true;  // every part is on the table
    for (std::size_t s = 0; s < 2; ++s)
        for (const SewnPart& part : s == 0 ? a : b) {
            along[s].push_back(placed(edgeAt, part));
            if (along[s].back().empty()) whole = false;
            else seam.parts.push_back({part.edge.panel, along[s].back(), s == 1});
        }
    if (!whole || a.empty() || b.empty()) return seam;
    seam.links = {{along[0].front().front(), along[1].front().front()}, {along[0].back().back(), along[1].back().back()}};
    for (const double share : joints(a)) seam.links.emplace_back(placeAt(a, along[0], share), placeAt(b, along[1], share));
    for (const double share : joints(b)) seam.links.emplace_back(placeAt(a, along[0], share), placeAt(b, along[1], share));
    return seam;
}

std::vector<TableSeam> tableSeams(const Document& doc, const Result& shapes) {
    const EdgeOnTable edgeAt = [&](const PanelEdge& edge) -> std::vector<Vec2> {
        const PanelResult* result = findBy(shapes.panels, edge.panel, &PanelResult::panel);
        if (!result || !doc.contains(edge.panel) || !result->pattern.contains(edge.edge)) return {};
        return onTable(doc.get(edge.panel), result->pattern, result->pattern.edge(edge.edge));
    };
    std::vector<TableSeam> seams;
    for (const SeamId id : doc.seams()) {
        const Seam& seam = doc.get(id);
        const SeamResult* sewn = findBy(shapes.seams, id, &SeamResult::seam);
        TableSeam placed;
        if (sewn && sewn->sewn()) {
            placed = tableSeamOf(edgeAt, sewn->partsA, sewn->partsB);
        } else {
            // Broken: the parts of the stretches that are there, with no links.
            std::array<std::vector<SewnPart>, 2> sides;
            for (std::size_t s = 0; s < 2; ++s)
                for (const SeamStretch& stretch : s == 0 ? seam.a : seam.b)
                    if (const PanelResult* result = findBy(shapes.panels, stretch.panel, &PanelResult::panel)) {
                        const std::vector<SewnPart> parts = partsOf(result->pattern, stretch);
                        sides[s].insert(sides[s].end(), parts.begin(), parts.end());
                    }
            placed = tableSeamOf(edgeAt, sides[0], sides[1]);
            placed.links.clear();
        }
        placed.seam = id;
        placed.on = seam.on;
        seams.push_back(std::move(placed));
    }
    return seams;
}

std::optional<SeamId> seamAt(std::span<const TableSeam> seams, Vec2 at, double reach) {
    std::optional<SeamId> byPart, byLink;
    double partOff = reach, linkOff = reach;
    for (const TableSeam& seam : seams) {
        for (const TableSeam::Part& part : seam.parts)
            for (std::size_t i = 1; i < part.along.size(); ++i)
                if (const double off = distanceToSegment(at, part.along[i - 1], part.along[i]); off < partOff) partOff = off, byPart = seam.seam;
        for (const auto& [from, to] : seam.links)
            if (const double off = distanceToSegment(at, from, to); off < linkOff) linkOff = off, byLink = seam.seam;
    }
    return byPart ? byPart : byLink;
}

std::vector<SeamId> seamsIn(std::span<const TableSeam> seams, Vec2 corner, Vec2 opposite) {
    const auto touched = [&](const TableSeam::Part& part) { return reaches(part.along, corner, opposite); };
    std::vector<SeamId> taken;
    for (const TableSeam& seam : seams)
        if (std::ranges::any_of(seam.parts, touched)) taken.push_back(seam.seam);
    return taken;
}

} // namespace twintailor::session
