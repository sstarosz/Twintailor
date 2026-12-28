#pragma once
// Measuring a body: how far round it is where a tape is laid through a spot of
// its surface, as on an arm, a leg or the waist; or how far it is along the skin
// from one spot to the next, as from the hip to the knee.
//
//   const std::optional<sim::Tape> tape = sim::tapeRound(avatar.surface, spot, TapeLie::Level);
//   if (tape) say(tape->length);     // cm
//   draw(tape->round);               // the loop the tape makes, in space
//   const std::optional<sim::Tape> along = sim::tapeAlong(avatar.surface, {hip, knee});

#include <cstdint>
#include <optional>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor {
struct BodySurface;
struct SurfaceSpot;
enum class TapeLie : uint8_t;
}  // namespace twintailor

namespace twintailor::sim {

struct Tape {
    double length = 0.0_cm;
    std::vector<Vec3> round;  // the corners of the loop in order; the last joins the first
    bool closed = true;       // false: a path from the first spot to the last, which are not joined
};

// Where a spot is on a surface that has its triangle; none if it has not.
std::optional<Vec3> placeOf(const BodySurface& body,
                            const SurfaceSpot& spot);

// The tape round a body through a spot, spanning hollows as a tape does. Level,
// it lies at the spot's height. Across, it lies square to the surface there,
// whichever way gives the shortest way round, so that it goes straight across a
// limb however the limb is held (on a trunk it may run aslant). None: the body
// has no such spot.
std::optional<Tape> tapeRound(const BodySurface& body,
                              const SurfaceSpot& spot,
                              TapeLie lie);

// The tape pulled taut over the skin from each spot to the next, through all of them: the
// shortest way along the surface, as a tape lies. Its `round` is the path, open. None: a
// spot is not on the body, or the surface does not join two of them.
std::optional<Tape> tapeAlong(const BodySurface& body,
                              const std::vector<SurfaceSpot>& spots);

// The tape of a measurement as it lies on a body: round it at the one spot, level or across,
// or along the skin through two or more, by `lie`. None: the spots are not those a tape of
// that kind has, or are not on the body, or the surface does not join them.
std::optional<Tape> tapeThrough(const BodySurface& body,
                                const std::vector<SurfaceSpot>& spots,
                                TapeLie lie);

}  // namespace twintailor::sim
