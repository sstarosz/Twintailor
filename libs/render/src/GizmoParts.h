#pragma once
// Private to the library: where a gizmo's parts are as a view sees it, which
// taking hold of them and drawing them (both in Gizmo.cpp) share, so that what is
// drawn is what is taken hold of.
//
//   if (const std::optional<Seen> seen = seenFrom(gizmo, view))
//       const Ring ring = ringOf(gizmo, *seen, axes[0], gizmoRingPixels * seen->perPixel, true);

#include <array>
#include <optional>
#include <vector>

#include "twintailor/render/Gizmo.h"
#include "twintailor/render/Scene.h"

namespace twintailor::render {

// Sizes on the screen, in pixels of the screen's own scale (the handles' lengths are in Gizmo.h).
inline constexpr double reachPixels = 9.0;      // how near the mouse must come to a handle to take hold of it
inline constexpr int ringSegments = 72;         // pieces of a whole ring

inline constexpr std::array<Vec3, 3> axes{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
// The axes' colours: x red, y green, z blue, as Maya has them; strong, to stand out on cloth and body.
inline constexpr std::array<Colour, 3> axisColours{{{1.0F, 0.24F, 0.24F}, {0.30F, 0.95F, 0.30F}, {0.25F, 0.52F, 1.0F}}};

inline constexpr std::array alongHandles{GizmoHandle::AlongX, GizmoHandle::AlongY, GizmoHandle::AlongZ};
inline constexpr std::array planeHandles{GizmoHandle::PlaneYZ, GizmoHandle::PlaneXZ, GizmoHandle::PlaneXY};  // by the axis they face
inline constexpr std::array aboutHandles{GizmoHandle::AboutX, GizmoHandle::AboutY, GizmoHandle::AboutZ};

// How the gizmo is seen now: where its centre is drawn and how big a screen pixel is there.
struct Seen {
    PicturePoint centre{};
    double perPixel = 1.0;  // cm per pixel of the screen's own scale, at the centre
    double arrow = 0.0;     // cm: how long an arrow is
    Vec3 toEye;        // from the centre to the eye, of unit length
};
std::optional<Seen> seenFrom(const Gizmo& gizmo, const View& view);

Vec3 ownZ(const Gizmo& gizmo);

// The directions of a mode's straight handles: the axes in space, or the panel's own x, y and z.
std::vector<Vec3> directionsOf(const Gizmo& gizmo);

// Where a straight handle ends in the picture; empty when it points so nearly
// at the eye that it is too short to show or take hold of.
std::optional<PicturePoint> tipOf(const Gizmo& gizmo, const Seen& seen, const View& view, Vec3 direction);

// A square handle between two axes a and b, coloured as the axis it faces, as in Maya.
struct Plane {
    GizmoHandle handle{};
    Vec3 a, b;
    Colour colour{};
};

// Move: one between each two axes in space; Scale: one between the panel's own x and y.
std::vector<Plane> planesOf(const Gizmo& gizmo);

// The square's corners in order.
constexpr std::array<Vec3, 4> planeCorners(const Gizmo& gizmo, const Seen& seen, const Plane& plane) {
    const Vec3 a = plane.a, b = plane.b;
    const Vec3 middle = gizmo.centre + (a + b) * (seen.arrow * 0.3);
    const double half = seen.arrow * 0.09;
    return {middle - a * half - b * half, middle + a * half - b * half, middle + a * half + b * half, middle - a * half + b * half};
}

// A plane seen nearly edge on (within about 20 degrees) is too thin to show, and would lie over the arrows.
bool planeShown(const Seen& seen, const Plane& plane);

// The points of a ring about `axis`. A ring about an axis shows, as Maya's
// do, only what is in front of the centre or a little behind it: seen edge on
// a little more than its front half, facing the eye the whole of it. The
// ring about the line of sight is always whole.
struct Ring {
    std::vector<Vec3> points;
    bool closed = false;
};
Ring ringOf(const Gizmo& gizmo, const Seen& seen, Vec3 axis, double radius, bool frontOnly);

} // namespace twintailor::render
