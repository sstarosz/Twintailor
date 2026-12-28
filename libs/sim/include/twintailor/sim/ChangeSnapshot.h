#pragma once
// A ClothSnapshot made out of another.

#include <memory>
#include <vector>

#include "twintailor/core/ClothSnapshot.h"
#include "twintailor/core/Ids.h"

namespace twintailor::sim {

// The cloth with these panels back where `arranged` has them, to be sewn to the others anew. The others keep their
// drape, and all of it is at rest.
ClothSnapshot resetPanels(const ClothSnapshot& cloth,
                          const std::vector<PanelId>& panels,
                          const Placement& arranged);

// The cloth on another mesh of the same pattern, as a file has it: it holds no stitches and no creases. Where a panel is
// meshed as it was, every particle is exactly where it was; where it is not (a later version may mesh otherwise), the
// cloth is carried over as it is after a change of the pattern. A panel it does not have stands where it is arranged.
ClothSnapshot carriedTo(const ClothSnapshot& cloth,
                        const std::shared_ptr<const ClothMesh>& mesh,
                        const Placement& arranged);

}  // namespace twintailor::sim
