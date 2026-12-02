#include "twintailor/session/TableGuides.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "twintailor/core/Text.h"

namespace twintailor::session {

namespace {

// How far a point is from the segment between two others.
double apartFrom(Vec2 point, Vec2 a, Vec2 b) {
    const Vec2 run = b - a;
    const double reach = dot(run, run);
    const double along = reach > 0.0 ? std::clamp(dot(point - a, run) / reach, 0.0, 1.0) : 0.0;
    return length(point - (a + run * along));
}

} // namespace

std::vector<TableGuide> tableGuides(const Document& doc, const Result& shapes) {
    std::vector<TableGuide> placed;
    for (const PanelResult& result : shapes.panels) {
        if (!doc.contains(result.panel)) continue;
        const Panel& panel = doc.get(result.panel);
        for (const GuideLine& line : result.guides) {
            if (!doc.contains(line.guide)) continue;
            const Guide& guide = doc.get(line.guide);
            const std::optional<double> distance = valueOf(guide.distance, shapes);
            const std::string words = distance ? std::format("{}  {}", guide.name, formatValue(*distance, Unit::Length)) : guide.name;
            placed.push_back({line.guide, result.panel, turned(line.start, panel.angle) + panel.at, turned(line.end, panel.angle) + panel.at, words});
        }
    }
    return placed;
}

std::optional<TableGuide> guideAt(std::span<const TableGuide> guides, Vec2 at, double reach) {
    std::optional<TableGuide> best;
    double nearest = reach;
    for (const TableGuide& guide : guides) {
        const double off = apartFrom(at, guide.start, guide.end);
        if (off >= nearest) continue;
        nearest = off;
        best = guide;
    }
    return best;
}

} // namespace twintailor::session
