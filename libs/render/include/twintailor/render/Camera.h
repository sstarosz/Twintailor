#pragma once
// Where the 3D view is seen from: a camera that turns about a point, as Maya's
// does (orbit, pan (track) and dolly, and frame a box), and the view it gives
// a picture of one size. The view says how space lands in that picture, and the
// renderer, the picking and the gizmo all read it. In cm and degrees; y is up
// and the body faces +z, so the camera starts in front of it. A place in a
// picture is in its own pixels, from the top left, y down.
//
//   render::OrbitCamera camera;
//   camera.frame({.min = {-30, 0, -20}, .max = {30, 180, 20}}, {1200, 900});
//   camera.orbit(dx, dy);                              // pixels the mouse moved
//   const render::View view = camera.view({1200, 900});
//   std::optional<render::PicturePoint> drawn = render::pictureOf(view, point);
//   render::Ray ray = render::rayThrough(view, {600, 450});

#include <array>
#include <cstddef>
#include <optional>

#include "twintailor/core/Math.h"

namespace twintailor::render {

// The picture's size, in its own pixels.
struct ViewSize {
    int width = 1, height = 1;
};

// A place in the picture, in its pixels from the top left, y down.
using PicturePoint = Vec2;

// A 4 by 4 matrix, column after column, as the shaders read it.
struct Matrix {
    std::array<float, 16> values{};
    constexpr float& at(int row, int column) { return values[static_cast<std::size_t>(column) * 4 + static_cast<std::size_t>(row)]; }
    constexpr float at(int row, int column) const { return values[static_cast<std::size_t>(column) * 4 + static_cast<std::size_t>(row)]; }
};

struct Ray {
    Vec3 from;       // the eye
    Vec3 direction;  // of unit length
};

// How a picture of one size shows space.
struct View {
    ViewSize size;
    Vec3 eye;
    Vec3 forward, right, up;  // the picture's own directions in space, each of unit length
    double focal = 1.0;       // how many pixels one cm sideways spans, one cm ahead
    double distance = 1.0;    // cm from the eye to what the camera turns about
    Vec3 toLight{0.0, 0.0, 1.0};  // the direction the light comes from, of unit length
    // From space (cm) to the picture the graphics card draws: x and y from -1
    // to 1 (y down), depth from 0 (near) to 1 (far), behind the eye where w <= 0.
    Matrix matrix;
};

class OrbitCamera {
public:
    Vec3 target{0.0, 100.0, 0.0};  // what it turns about
    double yaw = 0.0;        // degrees about the up axis; 0 looks at the front (from +z)
    double pitch = 10.0;     // degrees up from level; positive looks down on the target
    double distance = 400.0; // cm from the target
    double fieldOfView = 35.0;  // degrees, top to bottom

    void orbit(double dxPixels, double dyPixels);
    // Moves the target with the mouse, so that what is under it stays under it.
    void pan(double dxPixels, double dyPixels, double viewHeightPixels);
    // Nearer (factor below 1) or farther (above 1).
    void dolly(double factor);
    // Everything in the box in view of a picture of this size, seen from where
    // the camera looks now: by its height, or from farther off when the picture
    // is too narrow for its sides.
    void frame(const Bounds3& box, ViewSize size);

    Vec3 eye() const;
    Vec3 toEye() const;  // the unit direction from the target to the eye
    // A picture of this size seen from here, lit from the eye, a little above it.
    View view(ViewSize size) const;
};

// The ray from the eye through a place in the picture.
Ray rayThrough(const View& view, PicturePoint at);
// Where a point in space is drawn; empty when it is behind the camera.
std::optional<PicturePoint> pictureOf(const View& view, Vec3 point);

} // namespace twintailor::render
