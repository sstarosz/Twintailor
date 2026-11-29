// Taking hold of a panel's gizmo and dragging it.

#include "twintailor/render/Gizmo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "Geometry.h"
#include "GizmoParts.h"
#include "twintailor/render/Picking.h"
#include "twintailor/sim/Layout.h"

namespace twintailor::render {

namespace {

using session::GizmoMode;

constexpr double smallest = 0.01;        // a scale never goes below a hundredth

// Which of the three a handle is.
constexpr std::optional<std::size_t> indexIn(const std::array<GizmoHandle, 3>& handles, GizmoHandle handle) {
    const auto found = std::ranges::find(handles, handle);
    if (found == handles.end()) return std::nullopt;
    return static_cast<std::size_t>(found - handles.begin());
}

// How near a place in the picture comes to a ring as drawn, in picture pixels.
double distanceToRing(const Ring& ring, const View& view, PicturePoint at) {
    double best = 1e300;
    std::optional<PicturePoint> previous, first;
    for (const Vec3& point : ring.points) {
        const std::optional<PicturePoint> drawn = pictureOf(view, point);
        if (!drawn) {
            previous.reset();
            continue;
        }
        if (!first) first = drawn;
        if (previous) best = std::min(best, distanceToSegment(at, *previous, *drawn));
        previous = drawn;
    }
    if (ring.closed && previous && first) best = std::min(best, distanceToSegment(at, *previous, *first));
    return best;
}

// Whether a place is inside a closed ring as drawn: on the disc it goes round.
bool insideRing(const Ring& ring, const View& view, PicturePoint at) {
    std::vector<PicturePoint> drawn;
    drawn.reserve(ring.points.size());
    for (const Vec3& point : ring.points) {
        const std::optional<PicturePoint> there = pictureOf(view, point);
        if (!there) return false;
        drawn.push_back(*there);
    }
    return insideConvex(at, drawn);
}

// Where along the line `from + axis * t` the ray passes closest; empty when they run (almost) together.
std::optional<double> along(Vec3 from, Vec3 axis, const Ray& ray) {
    const double b = dot(axis, ray.direction), across = 1.0 - b * b;
    if (across < 1e-3) return std::nullopt;
    const Vec3 between = from - ray.from;
    return std::clamp((b * dot(ray.direction, between) - dot(axis, between)) / across, -5000.0, 5000.0);
}

// The angle of a place about the centre as the screen shows it: counter-clockwise, in degrees.
double screenAngle(PicturePoint at, PicturePoint centre) { return degrees(angleOf({at.x - centre.x, centre.y - at.y})); }
double withinHalfTurn(double degrees) { return std::remainder(degrees, 360.0); }
double snapped(double value, double step) { return step > 0.0 ? std::round(value / step) * step : value; }

} // namespace

std::optional<Gizmo> gizmoOf(const session::Session& session, PanelId panel) {
    if (!session.document().contains(panel)) return std::nullopt;
    const sim::PanelMesh* mesh = session.mesh()->find(panel);
    const sim::PanelMesh* shown = session.shownMesh().find(panel);
    if (!mesh || !shown || shown->triangles.empty()) return std::nullopt;
    const Arrangement place = sim::arrangementOf(session.document(), *mesh);
    Vec3 centre = place.at;
    // Cloth hangs away from where it is arranged: then the gizmo stands on it,
    // at the particle that is nearest the anchor in the flat pattern.
    if (session.clothShown()) {
        const auto p = static_cast<std::size_t>(shown - session.shownMesh().panels.data());
        const sim::Placement& positions = session.shownPositions();
        if (p < positions.size() && positions[p].size() == shown->points.size()) {
            const auto nearest = std::ranges::min_element(shown->points, {}, [&](Vec2 point) { return dot(point - shown->anchor, point - shown->anchor); });
            centre = positions[p][static_cast<std::size_t>(nearest - shown->points.begin())];
        }
    }
    return Gizmo{.centre = centre, .ownX = sim::inSpace(place, {1.0, 0.0, 0.0}), .ownY = sim::inSpace(place, {0.0, 1.0, 0.0})};
}

std::optional<GizmoHandle> handleAt(const Gizmo& gizmo, const View& view, PicturePoint at) {
    const std::optional<Seen> seen = seenFrom(gizmo, view);
    if (!seen) return std::nullopt;
    const double reach = reachPixels * gizmo.pixel;
    if (gizmo.mode == GizmoMode::Rotate) {
        std::optional<GizmoHandle> nearest;
        double best = reach;
        for (std::size_t i = 0; i < 3; ++i)
            if (const double d = distanceToRing(ringOf(gizmo, *seen, axes[i], gizmoRingPixels * seen->perPixel, true), view, at); d <= best) {
                best = d;
                nearest = aboutHandles[i];
            }
        if (nearest) return nearest;
        // The outer ring and the ball as they are drawn: away from the middle of the picture they are not round.
        const Ring outer = ringOf(gizmo, *seen, seen->toEye, gizmoViewRingPixels * seen->perPixel, false);
        if (distanceToRing(outer, view, at) <= reach) return GizmoHandle::AboutView;
        const Ring ball = ringOf(gizmo, *seen, seen->toEye, gizmoRingPixels * seen->perPixel, false);
        if (insideRing(ball, view, at)) return GizmoHandle::Free;  // between the rings
        return std::nullopt;
    }
    if (std::abs(at.x - seen->centre.x) <= reach && std::abs(at.y - seen->centre.y) <= reach) return GizmoHandle::Middle;
    // A plane's square first: inside it is the plane, even where an arrow passes near.
    for (const Plane& plane : planesOf(gizmo)) {
        if (!planeShown(*seen, plane)) continue;
        std::array<PicturePoint, 4> quad;
        bool drawn = true;
        const std::array<Vec3, 4> corners = planeCorners(gizmo, *seen, plane);
        for (std::size_t c = 0; c < 4; ++c)
            if (const std::optional<PicturePoint> p = pictureOf(view, corners[c])) quad[c] = *p;
            else drawn = false;
        if (drawn && insideConvex(at, quad)) return plane.handle;
    }
    std::optional<GizmoHandle> nearest;
    double best = reach;
    const std::vector<Vec3> directions = directionsOf(gizmo);
    for (std::size_t i = 0; i < directions.size(); ++i)
        if (const std::optional<PicturePoint> tip = tipOf(gizmo, *seen, view, directions[i]))
            if (const double d = distanceToSegment(at, seen->centre, *tip); d <= best) {
                best = d;
                nearest = alongHandles[i];
            }
    return nearest;
}

std::optional<Vec3> moveBy(const Gizmo& gizmo, GizmoHandle handle, const View& view, PicturePoint pressed, PicturePoint now, double step) {
    if (gizmo.mode != GizmoMode::Move) return std::nullopt;
    const auto rounded = [step](Vec3 by) { return Vec3{snapped(by.x, step), snapped(by.y, step), snapped(by.z, step)}; };
    const Ray from = rayThrough(view, pressed), to = rayThrough(view, now);
    if (const std::optional<std::size_t> axis = indexIn(alongHandles, handle)) {
        const std::optional<double> start = along(gizmo.centre, axes[*axis], from), end = along(gizmo.centre, axes[*axis], to);
        if (!start || !end) return std::nullopt;
        return axes[*axis] * snapped(*end - *start, step);
    }
    if (const std::optional<std::size_t> facing = indexIn(planeHandles, handle)) {
        const std::optional<Vec3> start = onPlane(from, gizmo.centre, axes[*facing]), end = onPlane(to, gizmo.centre, axes[*facing]);
        if (!start || !end) return std::nullopt;
        Vec3 by = *end - *start;
        by = by - axes[*facing] * dot(by, axes[*facing]);  // exactly in the plane
        return rounded(by);
    }
    if (handle != GizmoHandle::Middle) return std::nullopt;
    // Across the view: in the plane through the centre that faces the camera.
    const std::optional<Vec3> by = acrossTheView(view, gizmo.centre, pressed, now);
    if (!by) return std::nullopt;
    return rounded(*by);
}

std::optional<Turn> turnBy(const Gizmo& gizmo, GizmoHandle handle, const View& view, PicturePoint pressed, PicturePoint now, double step) {
    if (gizmo.mode != GizmoMode::Rotate) return std::nullopt;
    const std::optional<Seen> seen = seenFrom(gizmo, view);
    if (!seen) return std::nullopt;
    const double swept = withinHalfTurn(screenAngle(now, seen->centre) - screenAngle(pressed, seen->centre));
    if (handle == GizmoHandle::AboutView) return Turn{seen->toEye, snapped(swept, step)};
    if (handle == GizmoHandle::Free) {
        // The ball: the drag, as a direction in space, turns the front of the
        // ball along with it, about the line in the screen square to it.
        const Axes screen = axesAlong(seen->toEye * -1.0);
        const Vec2 dragged = (now - pressed) * (1.0 / gizmo.pixel);
        const double pixels = length(dragged);
        if (pixels < 1e-9) return Turn{screen.up, 0.0};
        const Vec3 drag = screen.right * dragged.x - screen.up * dragged.y;  // the picture's y runs down
        return Turn{normalized(cross(seen->toEye, drag)), snapped(degrees(pixels / gizmoRingPixels), step)};
    }
    const std::optional<std::size_t> axis = indexIn(aboutHandles, handle);
    if (!axis) return std::nullopt;
    const double facing = dot(axes[*axis], seen->toEye);
    // Seen face on, the ring turns with the mouse going round the centre.
    if (std::abs(facing) > 0.5) return Turn{axes[*axis], snapped(facing > 0.0 ? swept : -swept, step)};
    // Seen aslant, by how far the mouse moves along the ring where it was taken hold of.
    const Ring ring = ringOf(gizmo, *seen, axes[*axis], gizmoRingPixels * seen->perPixel, true);
    const Vec3 held = *std::ranges::min_element(ring.points, {}, [&](Vec3 point) {
        const std::optional<PicturePoint> drawn = pictureOf(view, point);
        return drawn ? length(*drawn - pressed) : std::numeric_limits<double>::infinity();
    });
    const Vec3 tangent = normalized(cross(axes[*axis], held - gizmo.centre));
    const std::optional<PicturePoint> a = pictureOf(view, held), b = pictureOf(view, held + tangent * (seen->arrow * 0.1));
    if (!a || !b) return std::nullopt;
    const Vec2 along = *b - *a;
    if (length(along) < 1e-6) return std::nullopt;
    const double pixels = dot(now - pressed, along) / length(along);
    return Turn{axes[*axis], snapped(degrees(pixels / (gizmoRingPixels * gizmo.pixel)), step)};
}

std::optional<session::Factors> scaleBy(const Gizmo& gizmo, GizmoHandle handle, const View& view, PicturePoint pressed, PicturePoint now,
                                        double step) {
    if (gizmo.mode != GizmoMode::Scale) return std::nullopt;
    const auto rounded = [step](double factor) { return std::max(snapped(std::max(factor, smallest), step), smallest); };
    if (handle == GizmoHandle::Middle) {
        const double even = rounded(1.0 + (now.x - pressed.x) / gizmo.pixel / 100.0);
        return session::Factors{even, even};
    }
    if (handle != GizmoHandle::AlongX && handle != GizmoHandle::AlongY && handle != GizmoHandle::PlaneXY) return std::nullopt;
    const std::optional<Seen> seen = seenFrom(gizmo, view);
    if (!seen) return std::nullopt;
    // The square between x and y scales both, by how far along the line between them the mouse goes.
    const Vec3 direction = normalized(handle == GizmoHandle::AlongX   ? gizmo.ownX
                                           : handle == GizmoHandle::AlongY ? gizmo.ownY
                                                                            : normalized(gizmo.ownX) + normalized(gizmo.ownY));
    const std::optional<double> start = along(gizmo.centre, direction, rayThrough(view, pressed));
    const std::optional<double> end = along(gizmo.centre, direction, rayThrough(view, now));
    if (!start || !end) return std::nullopt;
    // Taken hold of right at the middle, the handle's own length stands in for the distance.
    const double held = std::abs(*start) > seen->arrow * 0.1 ? *start : seen->arrow;
    const double factor = rounded(1.0 + (*end - *start) / held);
    if (handle == GizmoHandle::PlaneXY) return session::Factors{factor, factor};
    return handle == GizmoHandle::AlongX ? session::Factors{factor, 1.0} : session::Factors{1.0, factor};
}

} // namespace twintailor::render
