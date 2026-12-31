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

// What the cloth is coloured by (View > Developer): its fabric, how far it is from how it was cut, how fast it moves, or
// how hard the floor or the avatar presses on it.
enum class ClothColouring : std::uint8_t {
    Fabric,
    Length,     // its warp or weft longer or shorter, whichever is further off: 0.01 is 1 % longer, -0.01 shorter
    Sheared,    // warp and weft turned against each other: the sine of the angle
    Bent,       // its curvature across a side of a triangle, less the side's as cut: 1 / the radius of the bend in cm
    Speed,      // cm/s
    PressedOn,  // by the floor or the avatar, in Pa (cloth::PanelMotion::pressedOn)
    Seams,      // what its seams do with it (cloth::Sewing)
    NearCloth,  // whether other cloth, or its own, is near it or nearer than the fabrics need (cloth::PanelMotion::roomToCloth)
};
inline constexpr std::size_t clothColourings = 8;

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
    ClothColouring colouring = ClothColouring::Fabric;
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

// The colours of cloth coloured by how it is deformed, from nothing to Scene::hottest: each is an eighth of the way.
inline constexpr std::array<Colour, 8> heat{
    Colour{0.16F, 0.20F, 0.45F}, Colour{0.18F, 0.36F, 0.75F}, Colour{0.16F, 0.60F, 0.80F}, Colour{0.22F, 0.77F, 0.62F},
    Colour{0.55F, 0.85F, 0.35F}, Colour{0.93F, 0.85F, 0.25F}, Colour{0.98F, 0.55F, 0.18F}, Colour{0.90F, 0.20F, 0.15F},
};

// Of a particle that is held between two parts of the avatar, in ClothColouring::PressedOn.
inline constexpr Colour squeezedColour{0.62F, 0.25F, 0.80F};

// Of each cloth::Sewing, in ClothColouring::Seams.
inline constexpr std::array<Colour, 4> ofSewing{Colour{0.55F, 0.57F, 0.60F}, Colour{0.30F, 0.75F, 0.40F}, Colour{0.90F, 0.22F, 0.20F},
                                                Colour{0.35F, 0.75F, 0.98F}};

// In ClothColouring::NearCloth: of cloth that no cloth is near, that cloth is near, and that is nearer to cloth than
// their fabrics need. It says nothing of whether one presses on the other.
inline constexpr std::array<Colour, 3> ofNearness{Colour{0.55F, 0.57F, 0.60F}, Colour{0.93F, 0.85F, 0.25F}, Colour{0.90F, 0.20F, 0.15F}};

// And of cloth coloured by the length of its threads, from as much shorter as Scene::hottest to as much longer.
inline constexpr std::array<Colour, 9> shorterToLonger{
    Colour{0.13F, 0.25F, 0.70F}, Colour{0.22F, 0.42F, 0.82F}, Colour{0.40F, 0.58F, 0.86F},
    Colour{0.58F, 0.68F, 0.80F}, Colour{0.62F, 0.62F, 0.62F}, Colour{0.82F, 0.66F, 0.56F},
    Colour{0.90F, 0.50F, 0.36F}, Colour{0.90F, 0.33F, 0.22F}, Colour{0.80F, 0.14F, 0.12F},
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
