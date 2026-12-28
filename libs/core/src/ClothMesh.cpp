#include "twintailor/core/ClothMesh.h"

#include <algorithm>
#include <cmath>

namespace twintailor {

const EdgeParticles* PanelMesh::along(const EdgeRef& edge) const {
    const auto found = std::ranges::find(edges, edge, &EdgeParticles::edge);
    return found == edges.end() ? nullptr : &*found;
}

double PanelMesh::area() const {
    double sum = 0.0;
    for (const std::array<uint32_t, 3>& t : triangles) {
        const Vec2 a = points[t[0]];
        const Vec2 b = points[t[1]];
        const Vec2 c = points[t[2]];
        sum += cross(b - a, c - a) / 2.0;
    }
    return sum;
}

const PanelMesh* ClothMesh::find(PanelId panel) const {
    const auto found = std::ranges::find(panels, panel, &PanelMesh::panel);
    return found == panels.end() ? nullptr : &*found;
}

}  // namespace twintailor
