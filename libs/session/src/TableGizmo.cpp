#include "twintailor/session/TableGizmo.h"

#include <algorithm>
#include <cmath>

#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"

namespace twintailor::session {

namespace {

constexpr double smallest = 0.01;  // a scale never goes below a hundredth

// The unit direction an axis handle points along; for the square, the line between x and y.
Vec2 directionOf(const TableGizmo& gizmo,
                 TableHandle along) {
    const Vec2 axis = along == TableHandle::AlongY  ? Vec2{0.0, 1.0}
                      : along == TableHandle::Plane ? Vec2{std::sqrt(0.5), std::sqrt(0.5)}
                                                    : Vec2{1.0, 0.0};
    return gizmo.mode == GizmoMode::Scale ? turned(axis, gizmo.angle) : axis;
}

constexpr bool insideQuad(Vec2 p,
                          const std::array<Vec2, 4>& quad) {
    bool positive = false;
    bool negative = false;
    for (std::size_t i = 0; i < 4; ++i) {
        const Vec2 a = quad[i];
        const Vec2 b = quad[(i + 1) % 4];
        const double side = cross(b - a, p - a);
        positive = positive || side > 0.0;
        negative = negative || side < 0.0;
    }
    return !(positive && negative);
}

}  // namespace

std::optional<Vec2> middleOfPanels(const Document& doc,
                                   const Result& shapes,
                                   const std::vector<PanelId>& panels) {
    if (panels.size() == 1) {
        if (!doc.contains(panels.front())) {
            return std::nullopt;
        }
        const std::optional<Bounds> own = bounds(shapes[panels.front()]);
        if (!own) {
            return std::nullopt;
        }
        const Panel& placed = doc.get(panels.front());
        return placed.at + turned(own->middle(), placed.angle);
    }
    std::optional<Bounds> all;
    for (const PanelId panel : panels) {
        if (!doc.contains(panel)) {
            continue;
        }
        const Panel& placed = doc.get(panel);
        const std::optional<Bounds> box = bounds(turned(shapes[panel], placed.angle));
        if (!box) {
            continue;
        }
        if (!all) {
            all = Bounds{box->min + placed.at, box->max + placed.at};
        }
        all->include(box->min + placed.at);
        all->include(box->max + placed.at);
    }
    if (!all) {
        return std::nullopt;
    }
    return all->middle();
}

Vec2 handleEnd(const TableGizmo& gizmo,
               TableHandle along) {
    return gizmo.centre + directionOf(gizmo, along) * (tableArrowPixels * gizmo.cmPerPixel);
}

std::array<Vec2, 4> planeCorners(const TableGizmo& gizmo) {
    const Vec2 a = directionOf(gizmo, TableHandle::AlongX);
    const Vec2 b = directionOf(gizmo, TableHandle::AlongY);
    const double out = 0.3 * tableArrowPixels * gizmo.cmPerPixel;
    const double half = tablePlanePixels * gizmo.cmPerPixel;
    const Vec2 middle = gizmo.centre + (a + b) * out;
    const auto corner = [&](double alongA, double alongB) { return middle + (a * alongA + b * alongB) * half; };
    return {corner(-1, -1), corner(1, -1), corner(1, 1), corner(-1, 1)};
}

std::optional<TableHandle> handleAt(const TableGizmo& gizmo,
                                    Vec2 at) {
    const double reach = tableReachPixels * gizmo.cmPerPixel;
    const Vec2 off = at - gizmo.centre;
    if (gizmo.mode == GizmoMode::Rotate) {
        if (std::abs(length(off) - tableRingPixels * gizmo.cmPerPixel) <= reach) {
            return TableHandle::Ring;
        }
        return std::nullopt;
    }
    // The middle square stands square to the screen, whatever the panel's angle.
    const double half = (tableMiddlePixels + 2.0) * gizmo.cmPerPixel;
    if (std::abs(off.x) <= half && std::abs(off.y) <= half) {
        return TableHandle::Middle;
    }
    if (gizmo.mode == GizmoMode::Scale && insideQuad(at, planeCorners(gizmo))) {
        return TableHandle::Plane;
    }
    std::optional<TableHandle> nearest;
    double best = reach;
    for (const TableHandle along : {TableHandle::AlongX, TableHandle::AlongY}) {
        if (const double d = distanceToSegment(at, gizmo.centre, handleEnd(gizmo, along)); d <= best) {
            best = d;
            nearest = along;
        }
    }
    return nearest;
}

double turnBy(const TableGizmo& gizmo,
              Vec2 pressed,
              Vec2 now) {
    const Vec2 from = pressed - gizmo.centre;
    const Vec2 to = now - gizmo.centre;
    if (length(from) < 1e-12 || length(to) < 1e-12) {
        return 0.0;
    }
    return degrees(angleOf(to) - angleOf(from));
}

Factors scaleBy(const TableGizmo& gizmo,
                TableHandle handle,
                Vec2 pressed,
                Vec2 now) {
    if (handle == TableHandle::Middle || handle == TableHandle::Ring) {
        const double pixels = (now.x - pressed.x) / gizmo.cmPerPixel;
        const double even = std::max(1.0 + pixels / 100.0, smallest);
        return {even, even};
    }
    const Vec2 direction = directionOf(gizmo, handle);
    const double from = dot(pressed - gizmo.centre, direction);
    const double to = dot(now - gizmo.centre, direction);
    // Taken hold of right at the middle, the handle's own length stands in for the distance.
    const double held = std::abs(from) > tableMiddlePixels * gizmo.cmPerPixel ? from : tableArrowPixels * gizmo.cmPerPixel;
    const double factor = std::max(1.0 + (to - from) / held, smallest);
    if (handle == TableHandle::Plane) {
        return {factor, factor};
    }
    return handle == TableHandle::AlongX ? Factors{factor, 1.0} : Factors{1.0, factor};
}

}  // namespace twintailor::session
