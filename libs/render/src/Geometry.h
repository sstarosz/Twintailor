#pragma once
// Geometry that drawing, picking and the gizmo share.
//
//   const Axes screen = axesAlong(view.forward);
//   std::optional<Vec3> there = onPlane(rayThrough(view, at), held, view.forward);
//   if (insideConvex(at, corners)) ...

#include <cmath>
#include <optional>
#include <span>

#include "twintailor/render/Camera.h"
#include "twintailor/render/Scene.h"

namespace twintailor::render {

constexpr Point pointOf(Vec3 v) { return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)}; }
constexpr Vec3 spaceOf(Point p) { return {p.x, p.y, p.z}; }

// A picture's right and up in space.
struct Axes {
    Vec3 right, up;
};
// Of a picture looked into along `forward`, a direction of unit length, held
// upright as y is up in space. Looking straight up or down, its right is x.
inline Axes axesAlong(Vec3 forward) {
    Vec3 right = cross(forward, {0.0, 1.0, 0.0});
    right = length(right) < 1e-6 ? Vec3{1.0, 0.0, 0.0} : normalized(right);
    return {right, cross(right, forward)};
}

// Where a ray meets the plane through `through` facing `normal`; empty when it
// runs (almost) along the plane, or would meet it behind where it starts.
inline std::optional<Vec3> onPlane(const Ray& ray, Vec3 through, Vec3 normal) {
    const double facing = dot(ray.direction, normal);
    if (std::abs(facing) < 1e-3) return std::nullopt;
    const double t = dot(through - ray.from, normal) / facing;
    if (t <= 0.0) return std::nullopt;
    return ray.from + ray.direction * t;
}

// Whether a place is inside a convex shape of the picture, its corners in order.
constexpr bool insideConvex(PicturePoint at, std::span<const PicturePoint> corners) {
    bool positive = false, negative = false;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const PicturePoint a = corners[i], b = corners[(i + 1) % corners.size()];
        const double side = cross(b - a, at - a);
        positive = positive || side > 0.0;
        negative = negative || side < 0.0;
    }
    return !(positive && negative);
}

} // namespace twintailor::render
