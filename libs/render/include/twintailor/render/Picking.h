#pragma once
// What is under a place in the 3D view's picture: the panel or the spot of
// cloth the ray through it meets (the body in front hides what is behind it),
// and how a spot held there moves with the mouse across the view. In picture
// pixels, so it is tested without a window.
//
//   const render::View view = camera.view({1200, 900});
//   std::optional<PanelId> panel = render::panelAt(scene, view, {600, 450});
//   std::optional<render::ClothHit> hit = render::clothAt(scene, view, pressed);
//   std::optional<Vec3> by = render::acrossTheView(view, hit->at, pressed, now);

#include <cstdint>
#include <optional>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Measurement.h"
#include "twintailor/render/Camera.h"
#include "twintailor/render/Scene.h"

namespace twintailor::render {

// The panel drawn at a place, if the nearest surface there is one (not the body).
std::optional<PanelId> panelAt(const Scene& scene, const View& view, PicturePoint at);

// The cloth at a place: the panel, its particle nearest the spot, and the spot.
struct ClothHit {
    PanelId panel;
    std::uint32_t point = 0;
    Vec3 at;
};
std::optional<ClothHit> clothAt(const Scene& scene, const View& view, PicturePoint at);

// The spot of the body under a place, whatever cloth is in front of it: a body
// that is see-through counts too. Empty beside the body.
std::optional<SurfaceSpot> bodyAt(const Scene& scene, const View& view, PicturePoint at);

// How far a spot `held`, taken hold of at `pressed`, moves when the mouse is
// at `now`: in the plane through it that faces the camera, so that it stays
// under the mouse. Empty when the mouse's ray runs along that plane.
std::optional<Vec3> acrossTheView(const View& view, Vec3 held, PicturePoint pressed, PicturePoint now);

} // namespace twintailor::render
