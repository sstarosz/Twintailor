#include "Symmetry.h"

#include <algorithm>
#include <cmath>
#include <ranges>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Pattern.h"

namespace twintailor::session {

namespace {

// How near a mirror's line a corner beside it may be dragged, in cm: on the line it would meet its
// own image.
constexpr double nearestToTheMirrorLine = 0.1;

// Takes off a name the mirrors it passed through last, and says which they were.
template <class Name>
std::vector<OpId> backThrough(const Document& doc,
                              PanelId panel,
                              Name& name) {
    std::vector<OpId> through;
    for (const OpId mirror : mirrorsOf(doc, panel) | std::views::reverse) {
        if (!name.via.empty() && name.via.back() == mirror) {
            name.via.pop_back();
            through.push_back(mirror);
        }
    }
    return through;
}

}  // namespace

std::vector<OpId> mirrorsOf(const Document& doc,
                            PanelId panel) {
    std::vector<OpId> mirrors;
    for (const OpId op : doc.operations(panel)) {
        if (const Mirror* mirror = std::get_if<Mirror>(&doc.get(op)); mirror && mirror->appliedLast && doc.enabled(op)) {
            mirrors.push_back(op);
        }
    }
    return mirrors;
}

DrawnCorner drawnSide(const Document& doc,
                      PanelId panel,
                      const CornerRef& corner) {
    DrawnCorner drawn{.corner = corner, .through = {}};
    drawn.through = backThrough(doc, panel, drawn.corner);
    return drawn;
}

DrawnEdge drawnSide(const Document& doc,
                    PanelId panel,
                    const EdgeRef& edge) {
    DrawnEdge drawn{.edge = edge, .through = {}};
    drawn.through = backThrough(doc, panel, drawn.edge);
    return drawn;
}

Vec2 acrossTheMirrors(const Document& doc,
                      const Result& shapes,
                      PanelId panel,
                      Vec2 moved,
                      const std::vector<OpId>& through,
                      std::optional<Vec2> position) {
    const std::vector<SymmetryAxis>& axes = shapes[panel].axes;
    // The direction of a mirror's axis, if it has one.
    const auto along = [](const SymmetryAxis* axis) -> std::optional<Vec2> {
        if (!axis || length(axis->end - axis->start) < 1e-9) {
            return std::nullopt;
        }
        return normalized(axis->end - axis->start);
    };
    for (const OpId mirror : through) {
        if (const std::optional<Vec2> unit = along(findBy(axes, mirror, &SymmetryAxis::mirror))) {
            moved = *unit * (2.0 * dot(moved, *unit)) - moved;
        }
    }
    if (!position) {
        return moved;
    }
    for (const OpId mirror : mirrorsOf(doc, panel)) {
        const SymmetryAxis* axis = findBy(axes, mirror, &SymmetryAxis::mirror);
        const std::optional<Vec2> unit = along(axis);
        if (!unit) {
            continue;
        }
        // How far the point is from the line, on the drawn side of it: the outline runs
        // counter-clockwise, so that side is on the left.
        const Vec2 inwards = leftOf(*unit);
        const double from = dot(*position - axis->start, inwards);
        if (std::abs(from) < 1e-6) {
            moved = *unit * dot(moved, *unit);
            continue;
        }
        // A point across the line already is left free, so that it can be brought back.
        const double least = std::min(0.0, nearestToTheMirrorLine - from);
        if (const double towards = dot(moved, inwards); from > 0.0 && towards < least) {
            moved = moved + inwards * (least - towards);
        }
    }
    return moved;
}

}  // namespace twintailor::session
