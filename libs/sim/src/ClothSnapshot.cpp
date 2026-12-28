#include "twintailor/sim/ClothSnapshot.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

#include "twintailor/sim/Mesh.h"

namespace twintailor::sim {

ClothSnapshot resetPanels(const ClothSnapshot& cloth,
                          const std::vector<PanelId>& panels,
                          const Placement& arranged) {
    ClothSnapshot snapshot{.mesh = cloth.mesh,
                           .positions = cloth.positions,
                           .time = cloth.time,
                           .sewing = true,
                           .deactivated = cloth.deactivated,
                           .frozen = cloth.frozen};
    const auto isReset = [&](std::size_t p) { return std::ranges::contains(panels, cloth.mesh->panels[p].panel); };
    for (std::size_t p = 0; p < snapshot.positions.size(); ++p) {
        if (isReset(p)) {
            snapshot.positions[p] = arranged[p];
        }
    }
    std::ranges::remove_copy_if(cloth.draped, std::back_inserter(snapshot.draped), isReset);
    return snapshot;
}

}  // namespace twintailor::sim
