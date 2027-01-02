#pragma once

#include <cstdint>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor {
struct PanelMesh;
}  // namespace twintailor

namespace twintailor::sim {

// For each point of `now`, the spot of `was`, the same panel before a change, whose place in the drape it takes. A
// sewn edge and a crease take the place they had: new cloth laid straight on beyond a seam would go through the
// cloth it is sewn to. Pleats that were not there are laid folded on the drape, their layers one above the other
// in front of it, and pleats that are gone leave the cloth where their faces were. `sewn` has one for each point
// of `now`.
struct Spot {
    Vec2 at;
    double above = 0.0_cm;  // in front of the cloth there
};
std::vector<Spot> spotsBefore(const PanelMesh& now,
                              const std::vector<bool>& sewn,
                              const PanelMesh& was);

}  // namespace twintailor::sim
