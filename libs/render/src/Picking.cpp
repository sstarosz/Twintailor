#include "twintailor/render/Picking.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "Geometry.h"
#include "twintailor/cloth/Scene.h"
#include "twintailor/core/Measurement.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::render {

namespace {

// The nearest triangle the ray meets (Möller and Trumbore) of the surfaces that count.
struct Met {
    std::size_t surface;
    std::size_t triangle;
    std::array<std::uint32_t, 3> corners;
    double distance;
    double u, v;  // the shares of its second and third corners where it is met
};
template <class Counts>
std::optional<Met> nearestMet(const Scene& scene,
                              const Ray& ray,
                              const Counts& counts) {
    std::optional<Met> nearest;
    for (std::size_t s = 0; s < scene.surfaces.size(); ++s) {
        const Surface& surface = scene.surfaces[s];
        if (!counts(surface)) {
            continue;
        }
        const std::vector<Point>& points = surface.shownPoints();
        const std::vector<std::uint32_t>& triangles = surface.shownTriangles();
        const auto at = [&](std::uint32_t i) { return spaceOf(points[i]); };
        for (std::size_t t = 0; t + 2 < triangles.size(); t += 3) {
            const std::array<std::uint32_t, 3> corners{triangles[t], triangles[t + 1], triangles[t + 2]};
            if (corners[0] >= points.size() || corners[1] >= points.size() || corners[2] >= points.size()) {
                continue;
            }
            const Vec3 a = at(corners[0]);
            const Vec3 ab = at(corners[1]) - a;
            const Vec3 ac = at(corners[2]) - a;
            const Vec3 p = cross(ray.direction, ac);
            const double det = dot(ab, p);
            if (std::abs(det) < 1e-12) {
                continue;
            }
            const Vec3 fromA = ray.from - a;
            const double u = dot(fromA, p) / det;
            if (u < 0.0 || u > 1.0) {
                continue;
            }
            const Vec3 q = cross(fromA, ab);
            const double v = dot(ray.direction, q) / det;
            if (v < 0.0 || u + v > 1.0) {
                continue;
            }
            const double distance = dot(ac, q) / det;
            if (distance > 0.0 && (!nearest || distance < nearest->distance)) {
                nearest = Met{s, t / 3, corners, distance, u, v};
            }
        }
    }
    return nearest;
}

// A see-through body is passed through: what shows behind it can be clicked.
bool seen(const Surface& surface) { return !surface.nearestOnly || surface.panel; }

}  // namespace

std::optional<SurfaceSpot> bodyAt(const Scene& scene,
                                  const View& view,
                                  PicturePoint at) {
    // The body is the surface that shows no panel.
    const std::optional<Met> met = nearestMet(scene, rayThrough(view, at), [](const Surface& surface) { return !surface.panel; });
    if (!met) {
        return std::nullopt;
    }
    return SurfaceSpot{static_cast<std::uint32_t>(met->triangle), met->u, met->v};
}

std::optional<PanelId> panelAt(const Scene& scene,
                               const View& view,
                               PicturePoint at) {
    const std::optional<Met> met = nearestMet(scene, rayThrough(view, at), seen);
    if (!met) {
        return std::nullopt;
    }
    return scene.surfaces[met->surface].panel;
}

std::optional<ClothHit> clothAt(const Scene& scene,
                                const View& view,
                                PicturePoint at) {
    const Ray ray = rayThrough(view, at);
    const std::optional<Met> met = nearestMet(scene, ray, seen);
    if (!met) {
        return std::nullopt;
    }
    const Surface& surface = scene.surfaces[met->surface];
    const std::optional<PanelId> panel = surface.panel;
    if (!panel) {
        return std::nullopt;  // the body in front
    }
    const Vec3 spot = ray.from + ray.direction * met->distance;
    const auto particles = static_cast<std::uint32_t>(surface.particles());
    const std::uint32_t layers = particles * std::max(surface.sides, 1U);
    // A corner beside a crease (Surface::between) lies between two particles, and the nearest particle is asked
    // of those.
    const auto particlesOf = [&](std::uint32_t point) {
        if (point < layers) {
            return std::pair{point % particles, point % particles};
        }
        const Surface::Between& between = surface.between[point - layers];
        return std::pair{between.from, between.to};
    };
    ClothHit hit{.panel = *panel, .point = 0, .at = spot, .particles = {}, .shares = {}};
    // The particles the spot lies between: all of the one triangle of the cloth its piece was cut from.
    std::size_t found = 0;
    double nearest = -1.0;
    const auto share = [&](std::uint32_t particle, double of) {
        std::size_t k = 0;
        while (k < found && hit.particles[k] != particle) {
            ++k;
        }
        if (k == hit.particles.size()) {
            return;
        }
        if (k == found) {
            hit.particles[found++] = particle;
        }
        hit.shares[k] += of;
    };
    const std::array<double, 3> ofCorner{1.0 - met->u - met->v, met->u, met->v};
    for (std::size_t corner = 0; corner < 3; ++corner) {
        const std::uint32_t point = met->corners[corner];
        const double away = length(spaceOf(surface.shownPoints()[point]) - spot);
        const double along = point < layers ? 0.0 : static_cast<double>(surface.between[point - layers].share);
        const auto [from, to] = particlesOf(point);
        if (nearest < 0.0 || away < nearest) {
            nearest = away, hit.point = along > 0.5 ? to : from;
        }
        share(from, ofCorner[corner] * (1.0 - along));
        if (along > 0.0) {
            share(to, ofCorner[corner] * along);
        }
    }
    // Fewer than three: the last again, with no share.
    for (std::size_t k = found; k < hit.particles.size(); ++k) {
        hit.particles[k] = hit.particles[found - 1];
    }
    return hit;
}

std::optional<Vec2> flatOf(const cloth::ClothRestShape& model,
                           const ClothHit& hit) {
    const cloth::PanelRestShape* const found = model.find(hit.panel);
    const PanelMesh* panel = found ? found->mesh.get() : nullptr;
    if (!panel || std::ranges::any_of(hit.particles, [&](std::uint32_t p) { return p >= panel->points.size(); })) {
        return std::nullopt;
    }
    Vec2 flat{};
    for (std::size_t k = 0; k < 3; ++k) {
        flat = flat + panel->points[hit.particles[k]] * hit.shares[k];
    }
    return flat;
}

std::optional<Vec3> acrossTheView(const View& view,
                                  Vec3 held,
                                  PicturePoint pressed,
                                  PicturePoint now) {
    const std::optional<Vec3> from = onPlane(rayThrough(view, pressed), held, view.forward);
    const std::optional<Vec3> to = onPlane(rayThrough(view, now), held, view.forward);
    if (!from || !to) {
        return std::nullopt;
    }
    return *to - *from;
}

}  // namespace twintailor::render
