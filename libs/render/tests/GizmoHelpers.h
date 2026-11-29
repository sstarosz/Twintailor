#pragma once
// What the gizmo's tests look at: one gizmo, and a camera that sees it aslant.
//
//   addGizmo(overlay, inMode(GizmoMode::Rotate), aslant().view(size), std::nullopt);

#include "twintailor/render/Gizmo.h"

namespace twintailor::tests {

using namespace twintailor::render;
using twintailor::session::GizmoMode;

inline OrbitCamera aslant() {
    OrbitCamera camera;
    camera.target = {0.0, 100.0, 0.0};
    camera.yaw = 25.0;
    camera.pitch = 15.0;
    camera.distance = 400.0;
    return camera;
}

inline constexpr ViewSize size{.width = 1200, .height = 900};
inline const Gizmo gizmo{.centre = {0.0, 100.0, 0.0}, .pixel = 1.0};

inline Gizmo inMode(GizmoMode mode) {
    Gizmo shown = gizmo;
    shown.mode = mode;
    return shown;
}

} // namespace twintailor::tests
