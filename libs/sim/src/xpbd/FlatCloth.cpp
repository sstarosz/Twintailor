#include "FlatCloth.h"

#include <map>
#include <utility>

namespace twintailor::sim::xpbd {

FlatCloth::FlatCloth(const ClothMesh& mesh, const Placement& start) : firstOf(mesh.panels.size(), none), sizes_(mesh.panels.size(), 0) {
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        if (p >= start.size() || start[p].size() != panel.points.size() || panel.triangles.empty()) continue;
        firstOf[p] = static_cast<std::uint32_t>(flat.size());
        panels.push_back(static_cast<std::uint32_t>(p));
        sizes_[p] = panel.points.size();
        panelOf.insert(panelOf.end(), panel.points.size(), static_cast<std::uint32_t>(p));
        flat.insert(flat.end(), panel.points.begin(), panel.points.end());
    }
}

Sides sidesOf(std::span<const std::array<std::uint32_t, 3>> triangles) {
    Sides sides;
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::size_t> seen;  // by its two ends, the lower first: its place in sides.all
    std::vector<char> isShared;
    for (const std::array<std::uint32_t, 3>& t : triangles)
        for (std::size_t i = 0; i < 3; ++i) {
            const Side side{t[i], t[(i + 1) % 3], t[(i + 2) % 3]};
            const auto [place, isNew] = seen.try_emplace(std::minmax(side.from, side.to), sides.all.size());
            if (isNew) {
                sides.all.push_back(side);
                isShared.push_back(0);
            } else if (isShared[place->second] == 0) {
                sides.shared.push_back({sides.all[place->second], side});
                isShared[place->second] = 1;
            }
        }
    for (std::size_t n = 0; n < sides.all.size(); ++n)
        if (isShared[n] == 0) sides.outline.push_back(sides.all[n]);
    return sides;
}

} // namespace twintailor::sim::xpbd
