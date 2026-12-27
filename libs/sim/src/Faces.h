#pragma once
// How large a body's surface is, for the library's own use. A point no face
// uses is no part of the body, so it does not count.
//
//   const Bounds3 box = boxOfFaces(surface);

#include "twintailor/core/Math.h"

namespace twintailor {
struct BodySurface;
}  // namespace twintailor

namespace twintailor::sim {

// The box round the points the faces use; of no faces, a box of no size at the
// origin.
Bounds3 boxOfFaces(const BodySurface& surface);

}  // namespace twintailor::sim
