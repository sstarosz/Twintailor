#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/render/Scene.h"
#include "twintailor/session/Drafting.h"

namespace twintailor {
struct BodySurface;
struct Fabric;
struct FabricColour;
}  // namespace twintailor

namespace twintailor::session {
class Session;
}  // namespace twintailor::session

namespace twintailor::render {

struct SceneOptions {
    std::optional<PanelId> selected{};
    std::vector<PanelId> others{};  // the panels selected with it: amber as it is
    bool body = true;               // the body shown
    bool floorGrid = true;          // the floor's grid drawn
    bool mesh = false;              // the cloth's triangles drawn over it
    std::vector<SeamId> seams{};    // the selected seams
    double pixel = 1.0;             // picture pixels in one pixel of the screen's own scale: how wide lines are
    bool seeThroughBody = false;    // the body drawn so that cloth inside it shows
    bool bodyWire = false;          // the body's triangles drawn over it
    bool markInstances = false;     // instances drawn violet, as the table has them
    bool measures = false;          // the measurements' tapes drawn on the body
    std::vector<SurfaceSpot>
        spotsSoFar{};  // the spots clicked for a tape along the skin that is not finished: marked, and joined once there are two
    std::optional<MeasurementId> litMeasurement{};  // one drawn so that it stands out, also without the others
    std::optional<Seam> sewing{};  // a seam being sewn on the table: its sides in blue and green, and threads where they will meet
    std::optional<session::ClothSpot> clothSpot{};  // the spot of the cloth pressed last (Drafting::clothSpot): a blue dot on it
    friend bool operator==(const SceneOptions&,
                           const SceneOptions&) = default;
};

// The body as the latest scene showed it, with what it was made from.
struct BodyShape {
    std::shared_ptr<const BodySurface> of;  // held, so that no other body is ever taken for it
    std::shared_ptr<const Shape> shape;
    std::optional<Bounds3> box;  // around it
    // The tapes laid round it so far: each is worked out once.
    struct Laid {
        std::vector<SurfaceSpot> spots;
        TapeLie lie{};
        std::vector<Point> round;
        bool closed = true;  // a loop; else a path from the first spot to the last
    };
    std::vector<Laid> tapes{};
};

// The colours of what the cloth's steps watch, from nothing to the top: each is an eighth of the way.
inline constexpr std::array<Colour, 8> heat{
    Colour{0.16F, 0.20F, 0.45F}, Colour{0.18F, 0.36F, 0.75F}, Colour{0.16F, 0.60F, 0.80F}, Colour{0.22F, 0.77F, 0.62F},
    Colour{0.55F, 0.85F, 0.35F}, Colour{0.93F, 0.85F, 0.25F}, Colour{0.98F, 0.55F, 0.18F}, Colour{0.90F, 0.20F, 0.15F},
};

// The colour a fabric's back is drawn in: its own, or the darker shade of its front.
FabricColour backOf(const Fabric& fabric);

// With `body`, what it holds is used if it is of the body shown now, and is
// made again, into it, if not.
Scene sceneOf(const session::Session& session,
              const SceneOptions& options,
              BodyShape* body = nullptr);

// The box around the body and the panels shown, to frame; empty when there is nothing.
std::optional<Bounds3> extentOf(const session::Session& session,
                                const BodyShape* body = nullptr);

// Normals at the points of a surface: the faces around each, weighted by their area.
std::vector<Point> normalsOf(const std::vector<Point>& points,
                             const std::vector<std::uint32_t>& triangles);

}  // namespace twintailor::render
