// A gizmo, and the axes in the corner, as surfaces to draw.

#include "twintailor/render/Gizmo.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "Geometry.h"
#include "GizmoParts.h"
#include "twintailor/render/SceneOf.h"

namespace twintailor::render {

namespace {

using session::GizmoMode;

// Sizes on the screen, in pixels of the screen's own scale.
constexpr double linePixels = 1.8;       // half the thickness of a shaft or a ring
constexpr int roundSides = 12;           // sides of a shaft, a cone or a ring's tube

constexpr Colour selectedColour{1.0F, 0.75F, 0.27F};
constexpr Colour middleColour{0.97F, 0.97F, 0.97F};
constexpr Colour viewRingColour{0.55F, 0.85F, 1.0F};  // Maya's light blue for the line of sight
constexpr Colour unusedColour{0.52F, 0.53F, 0.56F};   // the scale gizmo's z: there is no thickness to scale
constexpr Colour ballColour{0.75F, 0.76F, 0.80F, 0.12F};  // the rotate gizmo's ball: faint, the panel shows through

// A round solid along `axis` from `start`: radius `from` at the start, `to` at the end, `length` long, closed at both ends.
void addRound(Surface& into, Vec3 start, Vec3 axis, double length, double from, double to) {
    const Vec3 u = normalized(cross(axis, std::abs(axis.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0}));
    const Vec3 v = cross(axis, u);
    const auto first = static_cast<std::uint32_t>(into.points.size());
    const Vec3 end = start + axis * length;
    for (int side = 0; side < roundSides; ++side) {
        const double angle = 2.0 * pi * side / roundSides;
        const Vec3 out = u * std::cos(angle) + v * std::sin(angle);
        into.points.push_back(pointOf(start + out * from));
        into.points.push_back(pointOf(end + out * to));
    }
    const auto startMiddle = static_cast<std::uint32_t>(into.points.size());
    into.points.push_back(pointOf(start));
    into.points.push_back(pointOf(end));
    for (std::uint32_t side = 0; side < roundSides; ++side) {
        const std::uint32_t next = (side + 1) % roundSides;
        const std::uint32_t a0 = first + 2 * side, a1 = a0 + 1, b0 = first + 2 * next, b1 = b0 + 1;
        into.triangles.insert(into.triangles.end(), {a0, b0, b1, a0, b1, a1, startMiddle, b0, a0, startMiddle + 1, a1, b1});
    }
}

// A thin tube along a ring's points.
void addTube(Surface& into, const Ring& ring, double radius) {
    const std::size_t count = ring.points.size();
    for (std::size_t i = 0; i + 1 < count + (ring.closed ? 1 : 0); ++i) {
        const Vec3 a = ring.points[i], b = ring.points[(i + 1) % count];
        const double piece = length(b - a);
        if (piece > 1e-9) addRound(into, a, (b - a) * (1.0 / piece), piece, radius, radius);
    }
}

// A box about `centre`, `half` out along each of three directions.
void addBox(Surface& into, Vec3 centre, Vec3 a, Vec3 b, Vec3 c, double half) {
    const auto first = static_cast<std::uint32_t>(into.points.size());
    for (int corner = 0; corner < 8; ++corner)
        into.points.push_back(pointOf(centre + a * (corner & 1 ? half : -half) + b * (corner & 2 ? half : -half) + c * (corner & 4 ? half : -half)));
    // Two triangles for each face, the corners numbered by their bits a, b, c.
    constexpr std::array<std::array<std::uint32_t, 4>, 6> faces{
        {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}};
    for (const auto& f : faces) into.triangles.insert(into.triangles.end(), {first + f[0], first + f[1], first + f[2], first + f[0], first + f[2], first + f[3]});
}

void addQuad(Surface& into, const std::array<Vec3, 4>& corners) {
    const auto first = static_cast<std::uint32_t>(into.points.size());
    for (const Vec3& corner : corners) into.points.push_back(pointOf(corner));
    into.triangles.insert(into.triangles.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
}

void put(std::vector<Surface>& overlay, Surface surface) {
    if (surface.triangles.empty()) return;
    surface.normals = normalsOf(surface.points, surface.triangles);
    overlay.push_back(std::move(surface));
}

} // namespace

void addGizmo(std::vector<Surface>& overlay, const Gizmo& gizmo, const View& view, std::optional<GizmoHandle> lit) {
    const std::optional<Seen> seen = seenFrom(gizmo, view);
    if (!seen) return;
    const double arrow = seen->arrow, line = linePixels * seen->perPixel;
    const auto colourOf = [&](GizmoHandle handle, Colour own) { return lit == handle ? selectedColour : own; };

    if (gizmo.mode == GizmoMode::Rotate) {
        for (std::size_t i = 0; i < 3; ++i) {
            Surface ring{.colour = colourOf(aboutHandles[i], axisColours[i]), .lit = false};
            addTube(ring, ringOf(gizmo, *seen, axes[i], gizmoRingPixels * seen->perPixel, true), line * 1.2);
            put(overlay, std::move(ring));
        }
        Surface outer{.colour = colourOf(GizmoHandle::AboutView, viewRingColour), .lit = false};
        addTube(outer, ringOf(gizmo, *seen, seen->toEye, gizmoViewRingPixels * seen->perPixel, false), line);
        put(overlay, std::move(outer));
        // The ball between the rings: a faint disc facing the eye, drawn last so
        // that the parts of the rings just behind it show through it.
        const auto [right, up] = axesAlong(seen->toEye * -1.0);
        Surface ball{.colour = lit == GizmoHandle::Free ? Colour{selectedColour.red, selectedColour.green, selectedColour.blue, 0.22F} : ballColour,
                     .lit = false};
        const double radius = gizmoRingPixels * seen->perPixel;
        ball.points.push_back(pointOf(gizmo.centre));
        for (int i = 0; i < ringSegments; ++i) {
            const double angle = 2.0 * pi * i / ringSegments;
            ball.points.push_back(pointOf(gizmo.centre + (right * std::cos(angle) + up * std::sin(angle)) * radius));
            const auto at = static_cast<std::uint32_t>(i + 1), next = static_cast<std::uint32_t>((i + 1) % ringSegments + 1);
            ball.triangles.insert(ball.triangles.end(), {0, at, next});
        }
        put(overlay, std::move(ball));
        return;
    }

    const std::vector<Vec3> directions = directionsOf(gizmo);
    const double middleHalf = arrow * 0.07;
    for (std::size_t i = 0; i < directions.size(); ++i) {
        if (!tipOf(gizmo, *seen, view, directions[i])) continue;
        const Vec3 d = directions[i];
        const bool unused = gizmo.mode == GizmoMode::Scale && i == 2;  // the panel's own z: it has no thickness to scale
        Surface handle{.colour = unused ? unusedColour : colourOf(alongHandles[i], axisColours[i]), .lit = false};
        if (gizmo.mode == GizmoMode::Move) {
            // A thin shaft and a cone at its tip.
            const double shaft = arrow * 0.78;
            addRound(handle, gizmo.centre + d * middleHalf, d, shaft - middleHalf, line, line);
            addRound(handle, gizmo.centre + d * shaft, d, arrow - shaft, arrow * 0.065, 0.0);
        } else {
            // A thin shaft and a cube at its end, square to the panel.
            const double cube = arrow * 0.06;
            const Vec3 other = normalized(i == 0 ? gizmo.ownY : gizmo.ownX), out = normalized(cross(d, other));
            addRound(handle, gizmo.centre + d * middleHalf, d, arrow - cube - middleHalf, line, line);
            addBox(handle, gizmo.centre + d * (arrow - cube), d, other, out, cube);
        }
        put(overlay, std::move(handle));
    }
    for (const Plane& plane : planesOf(gizmo)) {
        if (!planeShown(*seen, plane)) continue;
        Surface square{.colour = colourOf(plane.handle, plane.colour), .lit = false};
        addQuad(square, planeCorners(gizmo, *seen, plane));
        put(overlay, std::move(square));
    }
    if (gizmo.mode == GizmoMode::Move) {
        // The middle: a square facing the screen.
        const auto [right, up] = axesAlong(seen->toEye * -1.0);
        const double half = arrow * 0.06;
        Surface middle{.colour = colourOf(GizmoHandle::Middle, middleColour), .lit = false};
        addQuad(middle, {gizmo.centre - right * half - up * half, gizmo.centre + right * half - up * half, gizmo.centre + right * half + up * half,
                         gizmo.centre - right * half + up * half});
        put(overlay, std::move(middle));
    } else {
        Surface middle{.colour = colourOf(GizmoHandle::Middle, middleColour), .lit = false};
        addBox(middle, gizmo.centre, normalized(gizmo.ownX), normalized(gizmo.ownY), ownZ(gizmo), middleHalf);
        put(overlay, std::move(middle));
    }
}

void addCornerAxes(std::vector<Surface>& overlay, const View& view, double pixel) {
    // A spot a little in from the bottom left corner, as deep as what the
    // camera turns about, and arrows as long there as `cornerPixels` on the screen.
    constexpr double cornerPixels = 26.0, inset = 40.0;
    const Ray ray = rayThrough(view, {inset * pixel, view.size.height - inset * pixel});
    const double depth = view.distance / std::max(dot(ray.direction, view.forward), 1e-3);
    const Vec3 at = ray.from + ray.direction * depth;
    const double arrow = cornerPixels * pixel * view.distance / view.focal;
    for (std::size_t i = 0; i < 3; ++i) {
        Surface surface{.colour = axisColours[i], .lit = false};
        addRound(surface, at, axes[i], arrow * 0.72, arrow * 0.04, arrow * 0.04);
        addRound(surface, at + axes[i] * (arrow * 0.72), axes[i], arrow * 0.28, arrow * 0.11, 0.0);
        put(overlay, std::move(surface));
    }
}

} // namespace twintailor::render
