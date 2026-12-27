#include "Drags.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/CornerCommands.h"
#include "twintailor/session/Locks.h"
#include "Symmetry.h"

namespace twintailor::session {

Offset movedOn(const Offset& was,
               Vec2 by) {
    const std::optional<double> x = asNumber(was.x);
    const std::optional<double> y = asNumber(was.y);
    return x && y ? Offset{Expr(*x + by.x), Expr(*y + by.y)} : was;
}

std::expected<std::vector<MovingCorner>, std::string> movableCorners(const Document& doc,
                                                                     const Result& shapes,
                                                                     const std::vector<PanelCorner>& corners,
                                                                     Vec2 onTable) {
    std::vector<MovingCorner> moving;
    std::string locked;
    for (const auto& [panel, corner] : corners) {
        if (!doc.contains(panel)) {
            continue;
        }
        const Pattern& shape = shapes[panel];
        if (!shape.contains(corner)) {
            continue;
        }
        const DrawnCorner drawn = drawnSide(doc, panel, corner);
        // A corner and its own image count once.
        if (std::ranges::any_of(moving, [&](const MovingCorner& m) { return m.panel == panel && m.corner == drawn.corner; })) {
            continue;
        }
        // Corners that come from a formula stay where they are.
        if (std::string why = cornerLock(doc, shapes, panel, drawn.corner); !why.empty()) {
            locked = std::move(why);
            continue;
        }
        // Where the drawn one is says which axes it lies on.
        const Vec2 where = shape.position(shape.contains(drawn.corner) ? drawn.corner : corner);
        const Vec2 own = turned(onTable, -doc.get(panel).angle);  // the movement in the panel's own coordinates
        moving.push_back({panel, drawn.corner, acrossTheMirrors(doc, shapes, panel, own, drawn.through, where)});
    }
    if (moving.empty()) {
        return std::unexpected(std::move(locked));
    }
    // Whether a panel this one is an instance of moves the same corner.
    const auto followed = [&](const MovingCorner& m) {
        for (std::optional<Instance> of = doc.instanceOf(m.panel); of; of = doc.instanceOf(of->source)) {
            if (std::ranges::any_of(moving,
                                    [&](const MovingCorner& other) { return other.panel == of->source && other.corner == m.corner; })) {
                return true;
            }
        }
        return false;
    };
    std::vector<MovingCorner> own;
    std::ranges::copy_if(moving, std::back_inserter(own), [&](const MovingCorner& m) { return !followed(m); });
    return own;
}

std::optional<OpRef<Bezier>> curveOf(const Document& doc,
                                     PanelId panel,
                                     const EdgeRef& edge) {
    std::optional<OpRef<Bezier>> found;
    for (const OpId op : doc.operations(panel)) {
        if (const Bezier* bezier = std::get_if<Bezier>(&doc.get(op))) {
            if (bezier->edge == edge && doc.enabled(op)) {
                found = OpRef<Bezier>(op);  // the last one wins, as it does when evaluated
            }
        }
    }
    return found;
}

std::optional<OpRef<Curve>> arcOf(const Document& doc,
                                  PanelId panel,
                                  const EdgeRef& edge) {
    std::optional<OpRef<Curve>> found;
    for (const OpId op : doc.operations(panel)) {
        if (!doc.enabled(op)) {
            continue;
        }
        if (const Curve* curve = std::get_if<Curve>(&doc.get(op)); curve && curve->edge == edge) {
            found = OpRef<Curve>(op);
        }
        if (const Bezier* bezier = std::get_if<Bezier>(&doc.get(op)); bezier && bezier->edge == edge) {
            found.reset();  // the last one wins
        }
    }
    return found;
}

std::expected<std::pair<Vec2, Vec2>, std::string> startingHandles(const Pattern& shape,
                                                                  const Edge& edge) {
    const Vec2 start = shape.vertices[edge.start].position;
    const Vec2 end = shape.vertices[edge.end].position;
    const auto tenth = [](double v) { return std::round(v * 10.0) / 10.0; };
    if (edge.arc) {
        const std::optional<CubicCurve> follow = cubicFromArc(shape, edge);
        if (!follow) {
            return std::unexpected("a whole circle has no ends to bend between. Make it a slice, or cut it first.");
        }
        return std::pair{Vec2{tenth(follow->control1.x - start.x), tenth(follow->control1.y - start.y)},
                         Vec2{tenth(follow->control2.x - end.x), tenth(follow->control2.y - end.y)}};
    }
    const Vec2 first{tenth((end.x - start.x) / 3.0), tenth((end.y - start.y) / 3.0)};
    return std::pair{first, Vec2{-first.x, -first.y}};
}

}  // namespace twintailor::session
