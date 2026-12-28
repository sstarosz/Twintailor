#include "twintailor/sim/ChangeSnapshot.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <numeric>
#include <utility>

#include "twintailor/core/ClothMesh.h"
#include "twintailor/sim/Simulator.h"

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

ClothSnapshot carriedTo(const ClothSnapshot& cloth,
                        const std::shared_ptr<const ClothMesh>& mesh,
                        const Placement& arranged) {
    const std::vector<PanelMesh>& before = cloth.mesh->panels;
    const std::size_t panels = mesh->panels.size();
    ClothSnapshot snapshot{.mesh = mesh,
                           .positions = arranged,
                           .speeds = std::vector<std::vector<Vec3>>(panels),
                           .time = cloth.time,
                           .sewing = cloth.sewing,
                           .deactivated = cloth.deactivated,
                           .frozen = cloth.frozen,
                           .memory = {.eagerness = cloth.memory.eagerness,
                                      .pushedOut = cloth.memory.pushedOut,
                                      .searchedWithin = cloth.memory.searchedWithin}};
    snapshot.positions.resize(panels);
    SolverMemory& memory = snapshot.memory;
    memory.eagernessOfParts.assign(panels, 1.0);
    memory.leastOfParts.assign(panels, std::numeric_limits<double>::infinity());
    memory.searchedAt.resize(panels);
    memory.stopped.resize(panels);
    memory.goesWith.resize(panels);
    memory.skinFoundAt.resize(panels);
    std::vector<std::size_t> otherwise;  // panels meshed differently now
    for (std::size_t p = 0; p < panels; ++p) {
        const PanelMesh& now = mesh->panels[p];
        const auto was = std::ranges::find(before, now.panel, &PanelMesh::panel);
        if (was == before.end()) {
            continue;
        }
        const auto old = static_cast<std::size_t>(was - before.begin());
        if (std::ranges::contains(cloth.draped, static_cast<std::uint32_t>(old))) {
            snapshot.draped.push_back(static_cast<std::uint32_t>(p));
        }
        const bool same = was->triangles == now.triangles && std::ranges::equal(was->points, now.points, [](const Vec2& a, const Vec2& b) {
                              return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-9;
                          });
        if (!same) {
            otherwise.push_back(p);
            continue;
        }
        snapshot.positions[p] = cloth.positions[old];
        // A list that is not there says that nothing is known.
        const auto keep = [&](const auto& from, auto& to) {
            if (old < from.size()) {
                to[p] = from[old];
            }
        };
        keep(cloth.speeds, snapshot.speeds);
        keep(cloth.memory.eagernessOfParts, memory.eagernessOfParts);
        keep(cloth.memory.leastOfParts, memory.leastOfParts);
        keep(cloth.memory.searchedAt, memory.searchedAt);
        keep(cloth.memory.stopped, memory.stopped);
        keep(cloth.memory.skinFoundAt, memory.skinFoundAt);
        if (const auto with = old < cloth.memory.goesWith.size() ? cloth.memory.goesWith[old] : std::nullopt) {
            const auto found = std::ranges::find(mesh->panels, before[*with].panel, &PanelMesh::panel);
            if (found != mesh->panels.end()) {
                memory.goesWith[p] = static_cast<std::uint32_t>(found - mesh->panels.begin());
            }
        }
    }
    if (otherwise.empty()) {
        memory.lookedForParts = cloth.memory.lookedForParts;
        return snapshot;
    }
    // Carried over, the cloth crosses elsewhere: what is on the wrong side is looked for at once.
    ClothSnapshot then{.mesh = cloth.mesh,
                       .positions = cloth.positions,
                       .speeds = cloth.speeds,
                       .time = cloth.time,
                       .draped = std::vector<std::uint32_t>(before.size()),
                       .memory = cloth.memory};
    std::ranges::iota(then.draped, std::uint32_t{0});
    then.memory.stopped.clear();
    then.memory.goesWith.clear();
    then.memory.skinFoundAt.clear();
    Simulator carried;
    carried.setSnapshot(then);
    carried.setModel(mesh, arranged);
    ClothSnapshot after;
    carried.copySnapshot(after);
    for (const std::size_t p : otherwise) {
        snapshot.positions[p] = std::move(after.positions[p]);
        snapshot.speeds[p] = std::move(after.speeds[p]);
    }
    return snapshot;
}

}  // namespace twintailor::sim
