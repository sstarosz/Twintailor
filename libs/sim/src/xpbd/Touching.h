#pragma once
// Which parts of a cloth's triangles are near each other, and where each pair is nearest, for the library's
// own use. Two triangles are nearest at a corner of one and the face of the other, or at a side of each, so
// those are the pairs: a particle with a triangle, and a side with a side.
//
//   std::vector<Touch> near = touchesWithin(at, faces, sides, {flat, panelOf, 2.0}, leftOut, 0.5);
//   const Nearest nearest = nearestOf(near[0], at);   // nearest.apart: how far apart the two are
//
// Lengths are cm.

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "twintailor/core/Math.h"

namespace twintailor::sim::xpbd {

// A particle and a triangle (who[0], and who[1..3]), or two sides (who[0..1] and who[2..3]).
struct Touch {
    std::array<uint32_t, 4> who{};
    bool sides = false;
    std::array<uint32_t, 2> which{};  // found by touchesWithin(): the places of the two in its lists of particles, triangles and sides
    friend bool operator==(const Touch& a, const Touch& b) { return a.who == b.who && a.sides == b.sides; }
};

// Where the two of a Touch are nearest: the sum of each particle's place times its share is the step from
// the second's nearest point to the first's, and `apart` is how long that step is. The first's shares add
// up to one, the second's to minus one.
struct Nearest {
    std::array<double, 4> share{};
    double apart = 0.0;
};
Nearest nearestOf(const Touch& touch, std::span<const Vec3> at);

// Where a particle is in the flat pattern of its sheet, and which sheet that is.
struct InPattern {
    std::span<const Vec2> flat;
    std::span<const uint32_t> sheet;
    double neighbours = 0.0;  // particles of one sheet nearer than this in its pattern are neighbours in the mesh
    // Of each particle, those sewn to it, sewnTo[sewnFirst[i]] to sewnTo[sewnFirst[i + 1]]: they are as good
    // as the same particle, so their neighbours are its neighbours too. Empty: nothing is sewn.
    std::span<const uint32_t> sewnFirst, sewnTo;
};

// Every pair nearer than `reach` that the mesh itself does not hold apart (the two have a particle in
// common, or particles that are neighbours in the pattern) and that has no particle that is `leftOut`.
// The list is the caller's thread's, and is good until that thread asks again.
const std::vector<Touch>& touchesWithin(std::span<const Vec3> at, std::span<const std::array<uint32_t, 3>> faces, std::span<const std::array<uint32_t, 2>> sides,
                                 const InPattern& pattern, std::span<const char> leftOut, double reach);

} // namespace twintailor::sim::xpbd
