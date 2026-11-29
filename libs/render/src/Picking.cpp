#include "twintailor/render/Picking.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "Geometry.h"

namespace twintailor::render {

namespace {

// The nearest triangle of the scene's surfaces the ray meets (Möller and Trumbore).
// A see-through body is passed through: what shows behind it can be clicked.
struct Met {
    std::size_t surface;
    std::array<std::uint32_t, 3> corners;
    double distance;
};
std::optional<Met> nearestMet(const Scene& scene, const Ray& ray) {
    std::optional<Met> nearest;
    for (std::size_t s = 0; s < scene.surfaces.size(); ++s) {
        const Surface& surface = scene.surfaces[s];
        if (surface.nearestOnly && !surface.panel) continue;
        const std::vector<Point>& points = surface.shownPoints();
        const std::vector<std::uint32_t>& triangles = surface.shownTriangles();
        const auto at = [&](std::uint32_t i) { return spaceOf(points[i]); };
        for (std::size_t t = 0; t + 2 < triangles.size(); t += 3) {
            const std::array<std::uint32_t, 3> corners{triangles[t], triangles[t + 1], triangles[t + 2]};
            if (corners[0] >= points.size() || corners[1] >= points.size() || corners[2] >= points.size()) continue;
            const Vec3 a = at(corners[0]), ab = at(corners[1]) - a, ac = at(corners[2]) - a;
            const Vec3 p = cross(ray.direction, ac);
            const double det = dot(ab, p);
            if (std::abs(det) < 1e-12) continue;
            const Vec3 fromA = ray.from - a;
            const double u = dot(fromA, p) / det;
            if (u < 0.0 || u > 1.0) continue;
            const Vec3 q = cross(fromA, ab);
            const double v = dot(ray.direction, q) / det;
            if (v < 0.0 || u + v > 1.0) continue;
            const double distance = dot(ac, q) / det;
            if (distance > 0.0 && (!nearest || distance < nearest->distance)) nearest = Met{s, corners, distance};
        }
    }
    return nearest;
}

} // namespace

std::optional<PanelId> panelAt(const Scene& scene, const View& view, PicturePoint at) {
    const std::optional<Met> met = nearestMet(scene, rayThrough(view, at));
    if (!met) return std::nullopt;
    return scene.surfaces[met->surface].panel;
}

std::optional<ClothHit> clothAt(const Scene& scene, const View& view, PicturePoint at) {
    const Ray ray = rayThrough(view, at);
    const std::optional<Met> met = nearestMet(scene, ray);
    if (!met || !scene.surfaces[met->surface].panel) return std::nullopt;  // nothing, or the body in front
    const Surface& surface = scene.surfaces[met->surface];
    const Vec3 spot = ray.from + ray.direction * met->distance;
    const std::uint32_t nearest =
        std::ranges::min(met->corners, {}, [&](std::uint32_t corner) { return length(spaceOf(surface.shownPoints()[corner]) - spot); });
    return ClothHit{*surface.panel, nearest, spot};
}

std::optional<Vec3> acrossTheView(const View& view, Vec3 held, PicturePoint pressed, PicturePoint now) {
    const std::optional<Vec3> from = onPlane(rayThrough(view, pressed), held, view.forward);
    const std::optional<Vec3> to = onPlane(rayThrough(view, now), held, view.forward);
    if (!from || !to) return std::nullopt;
    return *to - *from;
}

} // namespace twintailor::render
