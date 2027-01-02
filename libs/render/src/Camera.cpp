#include "twintailor/render/Camera.h"
#include "twintailor/core/Units.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "Geometry.h"

namespace twintailor::render {

namespace {

constexpr double nearest = 10.0_cm, farthest = 20000.0_cm;  // that the camera may come to, or go from, its target
constexpr double lightAbove = 0.4;                          // how far above the eye the light stands

// Width over height, never so narrow that nothing can be worked out.
constexpr double aspectOf(ViewSize size) { return std::max(size.width / static_cast<double>(std::max(size.height, 1)), 0.01); }

constexpr Matrix operator*(const Matrix& a,
                           const Matrix& b) {
    Matrix m;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            float sum = 0.0F;
            for (int k = 0; k < 4; ++k) {
                sum += a.at(row, k) * b.at(k, column);
            }
            m.at(row, column) = sum;
        }
    }
    return m;
}

// From space to the eye's own: right, up and back from the eye.
constexpr Matrix fromEye(const View& view) {
    Matrix m;
    const std::array<Vec3, 3> rows{view.right, view.up, view.forward * -1.0};
    for (int row = 0; row < 3; ++row) {
        m.at(row, 0) = static_cast<float>(rows[row].x);
        m.at(row, 1) = static_cast<float>(rows[row].y);
        m.at(row, 2) = static_cast<float>(rows[row].z);
        m.at(row, 3) = static_cast<float>(-dot(rows[row], view.eye));
    }
    m.at(3, 3) = 1.0F;
    return m;
}

// Vulkan's picture: y runs down and depth from 0 to 1.
Matrix perspective(double fieldOfView,
                   double aspect,
                   double nearPlane,
                   double farPlane) {
    const double focal = 1.0 / std::tan(radians(fieldOfView) / 2.0);
    Matrix m;
    m.at(0, 0) = static_cast<float>(focal / aspect);
    m.at(1, 1) = static_cast<float>(-focal);
    m.at(2, 2) = static_cast<float>(farPlane / (nearPlane - farPlane));
    m.at(2, 3) = static_cast<float>(nearPlane * farPlane / (nearPlane - farPlane));
    m.at(3, 2) = -1.0F;
    return m;
}

}  // namespace

void OrbitCamera::orbit(double dxPixels,
                        double dyPixels) {
    yaw = std::remainder(yaw - dxPixels * 0.3, 360.0);
    pitch = std::clamp(pitch + dyPixels * 0.3, -89.0, 89.0);
}

void OrbitCamera::pan(double dxPixels,
                      double dyPixels,
                      double viewHeightPixels) {
    const double perPixel = 2.0 * distance * std::tan(radians(fieldOfView) / 2.0) / std::max(viewHeightPixels, 1.0);
    const Axes screen = axesAlong(toEye() * -1.0);
    target = target - screen.right * (dxPixels * perPixel) + screen.up * (dyPixels * perPixel);
}

void OrbitCamera::dolly(double factor) { distance = std::clamp(distance * factor, nearest, farthest); }

void OrbitCamera::frame(const Bounds3& box,
                        ViewSize size) {
    constexpr double margin = 1.05;  // room around what is framed
    target = box.middle();
    const double radius = std::max(length(box.max - box.min) / 2.0, 1.0);
    const double upright = radians(fieldOfView) / 2.0;  // half the angle the picture spans, top to bottom
    double needed = radius / std::sin(upright);
    // A narrow picture may need more for the box's sides: as far as brings each
    // corner in from the side it is on.
    const double across = std::tan(upright) * aspectOf(size);  // how far to a side the picture reaches, one cm ahead
    const Axes screen = axesAlong(toEye() * -1.0);
    for (int corner = 0; corner < 8; ++corner) {
        const Vec3 from =
            Vec3{corner & 1 ? box.max.x : box.min.x, corner & 2 ? box.max.y : box.min.y, corner & 4 ? box.max.z : box.min.z} - target;
        needed = std::max(needed, std::abs(dot(from, screen.right)) / across + dot(from, toEye()));
    }
    distance = std::clamp(needed * margin, nearest, farthest);
}

Vec3 OrbitCamera::toEye() const {
    const double up = radians(pitch);
    const double around = radians(yaw);
    return {std::cos(up) * std::sin(around), std::sin(up), std::cos(up) * std::cos(around)};
}

Vec3 OrbitCamera::eye() const { return target + toEye() * distance; }

View OrbitCamera::view(ViewSize size) const {
    const Vec3 forward = toEye() * -1.0;
    const Axes screen = axesAlong(forward);
    View view{.size = size,
              .eye = eye(),
              .forward = forward,
              .right = screen.right,
              .up = screen.up,
              .focal = std::max(size.height, 1) / 2.0 / std::tan(radians(fieldOfView) / 2.0),
              .distance = distance,
              .toLight = normalized(toEye() + Vec3{0.0, lightAbove, 0.0}),
              .matrix = {}};
    // Near enough for a close look, far enough for the floor around the body.
    const double nearPlane = std::max(distance * 0.02, 0.5);
    const double farPlane = distance * 4.0 + 2000.0;
    view.matrix = perspective(fieldOfView, aspectOf(size), nearPlane, farPlane) * fromEye(view);
    return view;
}

Ray rayThrough(const View& view,
               PicturePoint at) {
    return {view.eye, normalized(view.forward * view.focal + view.right * (at.x - view.size.width / 2.0) -
                                 view.up * (at.y - view.size.height / 2.0))};
}

std::optional<PicturePoint> pictureOf(const View& view,
                                      Vec3 point) {
    const Vec3 seen = point - view.eye;
    const double ahead = dot(seen, view.forward);
    if (ahead <= 1e-9) {
        return std::nullopt;
    }
    return PicturePoint{view.size.width / 2.0 + view.focal * dot(seen, view.right) / ahead,
                        view.size.height / 2.0 - view.focal * dot(seen, view.up) / ahead};
}

}  // namespace twintailor::render
