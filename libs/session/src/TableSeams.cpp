#include "twintailor/session/TableSeams.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Units.h"
#include "OnTable.h"

namespace twintailor::session {

namespace {

constexpr double stitchSpacing = 2.0_cm;  // between stitch lines, along the longer side
constexpr int mostStitches = 500;         // so that a very long seam does not draw thousands
constexpr double samePlace = 1e-6_cm;     // two points this near are one place on the table

double lengthOf(const std::vector<Vec2>& line) {
    double sum = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        sum += length(line[i] - line[i - 1]);
    }
    return sum;
}

// The point a fraction of the line's length along it.
Vec2 pointAlong(const std::vector<Vec2>& line,
                double fraction) {
    const double target = lengthOf(line) * std::clamp(fraction, 0.0, 1.0);
    double before = 0.0;
    for (std::size_t i = 1; i < line.size(); ++i) {
        const double span = length(line[i] - line[i - 1]);
        if (before + span >= target && span > 0.0) {
            return line[i - 1] + (line[i] - line[i - 1]) * std::clamp((target - before) / span, 0.0, 1.0);
        }
        before += span;
    }
    return line.back();
}

// A part where the table has it, from where it is walked from to where it is walked to; empty if its edge is not there.
std::vector<Vec2> placed(const EdgeOnTable& edgeAt,
                         const SewnPart& part) {
    std::vector<Vec2> edge = edgeAt(part.edge);
    if (edge.size() < 2) {
        return {};
    }
    const double low = std::min(part.from, part.to);
    const double high = std::max(part.from, part.to);
    if (low <= 0.0 && high >= 1.0) {  // the whole edge, as most seams sew
        if (part.backwards()) {
            std::ranges::reverse(edge);
        }
        return edge;
    }
    const double total = lengthOf(edge);
    std::vector<Vec2> along{pointAlong(edge, low)};
    double before = 0.0;
    for (std::size_t i = 1; i + 1 < edge.size(); ++i) {
        before += length(edge[i] - edge[i - 1]);
        if (before > low * total && before < high * total) {
            along.push_back(edge[i]);
        }
    }
    along.push_back(pointAlong(edge, high));
    if (part.backwards()) {
        std::ranges::reverse(along);
    }
    return along;
}

// A side of a seam as the table has it, measured once: the place a share of
// its length along it is on the part that share falls in (by the parts' own
// lengths), as far along that part's line on the table.
class SideOnTable {
public:
    // `along`: each part's line on the table, at least two points each.
    SideOnTable(const std::vector<SewnPart>& side,
                const std::vector<std::vector<Vec2>>& along)
        : m_along(&along) {
        double total = 0.0;
        for (const SewnPart& part : side) {
            total += part.length;
        }
        double sum = 0.0;
        for (std::size_t i = 0; i < side.size(); ++i) {
            sum += side[i].length;
            m_ends.push_back(total > 0.0 ? sum / total : static_cast<double>(i + 1) / static_cast<double>(side.size()));
            std::vector<double> run{0.0};
            for (std::size_t j = 1; j < along[i].size(); ++j) {
                run.push_back(run.back() + length(along[i][j] - along[i][j - 1]));
            }
            m_runs.push_back(std::move(run));
        }
    }
    // At a place where one part ends and the next starts, the end of the first, or with `next` the start of the
    // next: on the table the two may lie apart.
    Vec2 at(double share,
            bool next = false) const {
        share = std::clamp(share, 0.0, 1.0);
        const auto found = next ? std::ranges::upper_bound(m_ends, share) : std::ranges::lower_bound(m_ends, share);
        const std::size_t i = std::min(static_cast<std::size_t>(found - m_ends.begin()), m_ends.size() - 1);
        const double from = i == 0 ? 0.0 : m_ends[i - 1];
        const double span = m_ends[i] - from;
        const std::vector<double>& run = m_runs[i];
        const std::vector<Vec2>& line = (*m_along)[i];
        const double target = (span > 0.0 ? (share - from) / span : 0.0) * run.back();
        const std::size_t j =
            std::clamp(static_cast<std::size_t>(std::ranges::upper_bound(run, target) - run.begin()), std::size_t{1}, run.size() - 1);
        const double piece = run[j] - run[j - 1];
        return line[j - 1] + (line[j] - line[j - 1]) * (piece > 0.0 ? std::clamp((target - run[j - 1]) / piece, 0.0, 1.0) : 0.0);
    }
    // Where each part but the last ends, as a share of the side's length.
    std::vector<double> joints() const { return {m_ends.begin(), m_ends.end() - 1}; }

private:
    const std::vector<std::vector<Vec2>>* m_along;
    std::vector<double> m_ends;               // where each part ends, as a share of the side's length
    std::vector<std::vector<double>> m_runs;  // each part's line: how far along it each point is, on the table
};

}  // namespace

TableSeam tableSeamOf(const EdgeOnTable& edgeAt,
                      const std::vector<SewnPart>& a,
                      const std::vector<SewnPart>& b) {
    TableSeam seam;
    std::array<std::vector<std::vector<Vec2>>, 2> along;
    bool whole = true;  // every part is on the table
    for (std::size_t s = 0; s < 2; ++s) {
        for (const SewnPart& part : s == 0 ? a : b) {
            along[s].push_back(placed(edgeAt, part));
            if (along[s].back().empty()) {
                whole = false;
            } else {
                seam.parts.push_back({part.edge.panel, along[s].back(), s == 1, part.stretch});
            }
        }
    }
    if (!whole || a.empty() || b.empty()) {
        return seam;
    }
    const std::pair<Vec2, Vec2> starts{along[0].front().front(), along[1].front().front()};
    const std::pair<Vec2, Vec2> ends{along[0].back().back(), along[1].back().back()};
    seam.fromOnePlace = length(starts.first - starts.second) < samePlace || length(ends.first - ends.second) < samePlace;
    if (!seam.fromOnePlace) {
        seam.links = {starts, ends};
    }
    const SideOnTable first(a, along[0]);
    const SideOnTable second(b, along[1]);
    // Where a part ends and where the next starts, each to its place on the other side: one link where the two are
    // one place on the table, two where they lie apart, as on two panels.
    const auto link = [&](double share) {
        for (const bool next : {false, true}) {
            const std::pair<Vec2, Vec2> places{first.at(share, next), second.at(share, next)};
            const auto same = [&](const std::pair<Vec2, Vec2>& there) {
                return length(there.first - places.first) < 1e-9 && length(there.second - places.second) < 1e-9;
            };
            if (std::ranges::none_of(seam.links, same)) {
                seam.links.push_back(places);
            }
        }
    };
    if (!seam.fromOnePlace) {
        for (const double share : first.joints()) {
            link(share);
        }
        for (const double share : second.joints()) {
            link(share);
        }
    }
    double longer = 0.0;
    for (const std::vector<SewnPart>* side : {&a, &b}) {
        double sum = 0.0;
        for (const SewnPart& part : *side) {
            sum += part.length;
        }
        longer = std::max(longer, sum);
    }
    const int pieces = std::clamp(static_cast<int>(std::ceil(longer / stitchSpacing)), 1, mostStitches);
    for (int k = 1; k < pieces; ++k) {
        const double share = static_cast<double>(k) / pieces;
        seam.stitches.emplace_back(first.at(share), second.at(share));
    }
    return seam;
}

std::vector<TableSeam> tableSeams(const Document& doc,
                                  const Result& shapes) {
    const EdgeOnTable edgeAt = [&](const PanelEdge& edge) -> std::vector<Vec2> {
        const PanelResult* result = findBy(shapes.panels, edge.panel, &PanelResult::panel);
        if (!result || !doc.contains(edge.panel) || !result->pattern.contains(edge.edge)) {
            return {};
        }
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
            for (std::size_t s = 0; s < 2; ++s) {
                const std::vector<SeamStretch>& side = s == 0 ? seam.a : seam.b;
                for (std::size_t i = 0; i < side.size(); ++i) {
                    if (const PanelResult* result = findBy(shapes.panels, side[i].panel, &PanelResult::panel)) {
                        for (SewnPart part : partsOf(result->pattern, side[i])) {
                            part.stretch = i;
                            sides[s].push_back(part);
                        }
                    }
                }
            }
            placed = tableSeamOf(edgeAt, sides[0], sides[1]);
            placed.links.clear();
            placed.stitches.clear();
        }
        placed.seam = id;
        placed.on = seam.on;
        placed.fold = seam.fold;
        placed.opens = seam.opens;
        if (sewn && sewn->uneven()) {
            placed.longerBy = sewn->lengthA - sewn->lengthB;
        }
        seams.push_back(std::move(placed));
    }
    // The ends of each opening that a seam sewn from one place closes, and the foot of each dart inside a panel,
    // where an edge only passes the way in to it; a link of another seam to one of them goes.
    std::vector<Vec2> openings;
    for (const PanelResult& result : shapes.panels) {
        for (const Edge& edge : result.pattern.edges) {
            if (edge.seam && doc.contains(edge.name.op) && std::holds_alternative<Dart>(doc.get(edge.name.op))) {
                if (const std::vector<Vec2> slit = edgeAt({result.panel, edge.name}); !slit.empty()) {
                    openings.push_back(edge.name.role == std::to_underlying(Dart::Edge::WayIn) ? slit.front() : slit.back());
                }
            }
        }
    }
    for (const TableSeam& seam : seams) {
        if (!seam.fromOnePlace || seam.parts.empty() || seam.parts.front().sideB || !seam.parts.back().sideB) {
            continue;
        }
        const auto second = std::ranges::find(seam.parts, true, &TableSeam::Part::sideB);
        const Vec2 startA = seam.parts.front().along.front();
        const Vec2 endA = std::prev(second)->along.back();
        const Vec2 startB = second->along.front();
        const Vec2 endB = seam.parts.back().along.back();
        if (length(startA - startB) < samePlace) {
            openings.insert(openings.end(), {endA, endB});
        } else {
            openings.insert(openings.end(), {startA, startB});
        }
    }
    const auto atAnOpening = [&](const std::pair<Vec2, Vec2>& link) {
        return std::ranges::any_of(openings,
                                   [&](Vec2 end) { return length(link.first - end) < samePlace || length(link.second - end) < samePlace; });
    };
    for (TableSeam& seam : seams) {
        if (!seam.fromOnePlace) {
            std::erase_if(seam.links, atAnOpening);
        }
    }
    return seams;
}

std::optional<SeamId> seamAt(std::span<const TableSeam> seams,
                             Vec2 at,
                             double reach,
                             Links links) {
    std::optional<SeamId> byPart;
    std::optional<SeamId> byLink;
    double partOff = reach;
    double linkOff = reach;
    for (const TableSeam& seam : seams) {
        for (const TableSeam::Part& part : seam.parts) {
            for (std::size_t i = 1; i < part.along.size(); ++i) {
                if (const double off = distanceToSegment(at, part.along[i - 1], part.along[i]); off < partOff) {
                    partOff = off, byPart = seam.seam;
                }
            }
        }
        if (links == Links::Drawn) {
            for (const auto& [from, to] : seam.links) {
                if (const double off = distanceToSegment(at, from, to); off < linkOff) {
                    linkOff = off, byLink = seam.seam;
                }
            }
        }
    }
    return byPart ? byPart : byLink;
}

std::vector<SeamId> seamsIn(std::span<const TableSeam> seams,
                            Vec2 corner,
                            Vec2 opposite) {
    const auto touched = [&](const TableSeam::Part& part) { return reaches(part.along, corner, opposite); };
    std::vector<SeamId> taken;
    for (const TableSeam& seam : seams) {
        if (std::ranges::any_of(seam.parts, touched)) {
            taken.push_back(seam.seam);
        }
    }
    return taken;
}

}  // namespace twintailor::session
