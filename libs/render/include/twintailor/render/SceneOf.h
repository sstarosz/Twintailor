#pragma once
// What the 3D view shows of a session: the body, the cloth (draped, or the
// panels where they are arranged), the floor, and the mesh's triangles when
// asked. Colours keep their meaning: a frozen panel is blue and a
// selected one amber, as light or dark as its cloth is, one that is both a paler amber, and, when instances are marked, an instance is violet. A panel's front (the side the
// table shows) has that colour; its back is a darker, cooler shade of it.
// A crease that is held and turned is drawn round, not as a sharp line: a
// fold of thick cloth has a round nose, and the light turns from one side to
// the other in a narrow band along it. A seam that is still open is lined in blue
// along both its edges, with a thin line from each particle to the one it is
// sewn to, where the cloth has them now. A closed seam has no lines, and both
// its sides are shaded as one cloth, with the same normals; the selected seam
// is lined in amber, wider, open or closed. One the cloth could not close
// (sim::Cloth::openSeams) is lined in red. A hidden seam has no lines. A seam
// being sewn on the table (SceneOptions::sewing) is lined in blue along its
// first side and green along its second, with threads from places on the one
// to where they will meet the other: a twisted one's threads cross. The hip
// line of pleats is drawn on the cloth of its selected panel, in the table's
// teal, and so are the lines drawn inside
// that panel, in grey. The spot of the cloth pressed last
// (SceneOptions::clothSpot) has a blue dot where the cloth has it now, seen
// from either side; the table has one on the same spot of the flat panel. The
// measurements' tapes lie round the body in green when asked for, and the one
// pointed at in amber. A
// hidden panel is left out, with its side of every seam; a deactivated one is
// seen through and a frozen one is blue. The body can be see-through too, to show cloth inside it. A
// body being chosen (Session::previewBody) is drawn in the avatar's place.
// While the cloth's steps watch something (Session::setClothWatched, View >
// Developer), the cloth is coloured by it instead, from cool to hot (`heat`):
// each triangle by the most of its three particles, against the top that
// sim::topOf gives.
//
//   render::Scene scene = render::sceneOf(session, {.selected = panel});
//
// The body is the same from picture to picture, and may have millions of
// triangles: a view that asks again and again keeps a BodyShape, and the body
// is made into a Shape once.
//
//   render::BodyShape body;                                     // beside the view
//   scene = render::sceneOf(session, {}, &body);
//   box = render::extentOf(session, &body);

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
    bool body = true;   // the body shown
    bool floorGrid = true;  // the floor's grid drawn
    bool mesh = false;  // the cloth's triangles drawn over it
    std::vector<SeamId> seams{};   // the selected seams
    double pixel = 1.0;            // picture pixels in one pixel of the screen's own scale: how wide lines are
    bool seeThroughBody = false;   // the body drawn so that cloth inside it shows
    bool bodyWire = false;         // the body's triangles drawn over it
    bool markInstances = false;    // instances drawn violet, as the table has them
    bool measures = false;         // the measurements' tapes drawn on the body
    std::vector<SurfaceSpot> spotsSoFar{};  // the spots clicked for a tape along the skin that is not finished: marked, and joined once there are two
    std::optional<MeasurementId> litMeasurement{};  // one drawn so that it stands out, also without the others
    std::optional<Seam> sewing{};  // a seam being sewn on the table: its sides in blue and green, and threads where they will meet
    std::optional<session::ClothSpot> clothSpot{};  // the spot of the cloth pressed last (Drafting::clothSpot): a blue dot on it
    friend bool operator==(const SceneOptions&, const SceneOptions&) = default;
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
Scene sceneOf(const session::Session& session, const SceneOptions& options, BodyShape* body = nullptr);

// The box around the body and the panels shown, to frame; empty when there is nothing.
std::optional<Bounds3> extentOf(const session::Session& session, const BodyShape* body = nullptr);

// Normals at the points of a surface: the faces around each, weighted by their area.
std::vector<Point> normalsOf(const std::vector<Point>& points, const std::vector<std::uint32_t>& triangles);

} // namespace twintailor::render
