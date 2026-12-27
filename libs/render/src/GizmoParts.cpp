#include <algorithm>
#include <cmath>

#include "GizmoParts.h"

namespace twintailor::render {

namespace {

using session::GizmoMode;

constexpr Colour dimmed(Colour colour,
                        float by) {
    return {colour.red * by, colour.green * by, colour.blue * by, colour.alpha};
}

constexpr double behind = 0.25;  // how far behind the centre a ring still shows, as a part of its radius

}  // namespace

std::optional<Seen> seenFrom(const Gizmo& gizmo,
                             const View& view) {
    const std::optional<PicturePoint> centre = pictureOf(view, gizmo.centre);
    if (!centre) {
        return std::nullopt;
    }
    const double depth = std::max(dot(gizmo.centre - view.eye, view.forward), 1.0);
    const double perPixel = depth / view.focal * gizmo.pixel;
    return Seen{*centre, perPixel, gizmoArrowPixels * perPixel, normalized(view.eye - gizmo.centre)};
}

Vec3 ownZ(const Gizmo& gizmo) { return normalized(cross(gizmo.ownX, gizmo.ownY)); }

std::vector<Vec3> directionsOf(const Gizmo& gizmo) {
    if (gizmo.mode == GizmoMode::Scale) {
        return {normalized(gizmo.ownX), normalized(gizmo.ownY), ownZ(gizmo)};
    }
    if (gizmo.mode == GizmoMode::Move) {
        return {axes[0], axes[1], axes[2]};
    }
    return {};
}

std::optional<PicturePoint> tipOf(const Gizmo& gizmo,
                                  const Seen& seen,
                                  const View& view,
                                  Vec3 direction) {
    const std::optional<PicturePoint> tip = pictureOf(view, gizmo.centre + direction * seen.arrow);
    if (!tip || length(*tip - seen.centre) <= 2.0 * reachPixels * gizmo.pixel) {
        return std::nullopt;
    }
    return tip;
}

std::vector<Plane> planesOf(const Gizmo& gizmo) {
    if (gizmo.mode == GizmoMode::Move) {
        std::vector<Plane> planes;
        planes.reserve(3);
        for (int facing = 0; facing < 3; ++facing) {
            planes.push_back({planeHandles[facing], axes[(facing + 1) % 3], axes[(facing + 2) % 3], dimmed(axisColours[facing], 0.85F)});
        }
        return planes;
    }
    if (gizmo.mode == GizmoMode::Scale) {
        return {{GizmoHandle::PlaneXY, normalized(gizmo.ownX), normalized(gizmo.ownY), dimmed(axisColours[2], 0.85F)}};
    }
    return {};
}

bool planeShown(const Seen& seen,
                const Plane& plane) {
    return std::abs(dot(cross(plane.a, plane.b), seen.toEye)) > 0.35;
}

Ring ringOf(const Gizmo& gizmo,
            const Seen& seen,
            Vec3 axis,
            double radius,
            bool frontOnly) {
    // u points from the centre towards the eye, within the ring's plane: what shows is either side of it.
    Vec3 u = seen.toEye - axis * dot(seen.toEye, axis);
    const double lean = length(u);  // 0: the ring faces the eye; 1: it is seen edge on
    if (lean < 1e-6) {
        u = cross(axis, std::abs(axis.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0});
    }
    u = normalized(u);
    const Vec3 v = cross(axis, u);
    Ring ring;
    ring.closed = !frontOnly || lean <= behind;
    // A point at angle a from u is cos(a) · lean · radius in front of the centre.
    const double reach = ring.closed ? pi : std::acos(-behind / lean);
    const int pieces = std::max(8, static_cast<int>(std::ceil(ringSegments * reach / pi)));
    for (int i = 0; i < pieces + (ring.closed ? 0 : 1); ++i) {
        const double angle = -reach + 2.0 * reach * i / pieces;
        ring.points.push_back(gizmo.centre + (u * std::cos(angle) + v * std::sin(angle)) * radius);
    }
    return ring;
}

}  // namespace twintailor::render
