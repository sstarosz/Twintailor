#pragma once
// Measuring a body: how far round it is where a tape is laid through a spot of
// its surface, as on an arm, a leg or the waist.
//
//   const std::optional<sim::Tape> tape = sim::tapeRound(avatar.surface, spot, TapeLie::Level);
//   if (tape) say(tape->length);     // cm
//   draw(tape->round);               // the loop the tape makes, in space

#include <optional>
#include <vector>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Measurement.h"

namespace twintailor::sim {

struct Tape {
    double length = 0.0;      // cm
    std::vector<Vec3> round;  // the corners of the loop in order; the last joins the first
};

// Where a spot is on a surface that has its triangle; none if it has not.
std::optional<Vec3> placeOf(const BodySurface& body, const SurfaceSpot& spot);

// The tape round a body through a spot, spanning hollows as a tape does. Level,
// it lies at the spot's height. Across, it lies square to the surface there,
// whichever way gives the shortest way round, so that it goes straight across a
// limb however the limb is held (on a trunk it may run aslant). None: the body
// has no such spot.
std::optional<Tape> tapeRound(const BodySurface& body, const SurfaceSpot& spot, TapeLie lie);

} // namespace twintailor::sim
