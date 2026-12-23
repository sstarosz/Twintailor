#pragma once

#include <cstdint>
#include <vector>

#include "twintailor/core/Math.h"

namespace twintailor::sim {

struct PanelMesh;

// For each point of `now`, the spot of `was`, the same panel before a change, whose place in the drape it takes. A
// sewn edge and a crease take the place they had: new cloth laid straight on beyond a seam would go through the
// cloth it is sewn to. `sewn` has one for each point of `now`.
std::vector<Vec2> spotsBefore(const PanelMesh& now, const std::vector<bool>& sewn, const PanelMesh& was);

} // namespace twintailor::sim
