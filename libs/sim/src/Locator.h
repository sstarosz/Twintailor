#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim {

// Finds, for a spot on a panel, the triangle of a mesh it lies in, and how its three corners share it (weights
// adding up to one). Off the mesh, it is the nearest triangle, and the weights carry on beyond it. The mesh must
// outlive it.
class Locator {
public:
    explicit Locator(const PanelMesh& mesh);

    struct Found {
        std::array<uint32_t, 3> corners{};
        std::array<double, 3> weight{1.0, 0.0, 0.0};
        bool inside = false;  // in a triangle of the mesh, not beyond the nearest
        // A value at the spot, from the values at the mesh's points.
        template <class Value>
        constexpr Value blend(const Value* values) const {
            return values[corners[0]] * weight[0] + values[corners[1]] * weight[1] + values[corners[2]] * weight[2];
        }
    };
    Found find(Vec2 spot) const;
    // Of a mesh folded flat, its layers over one another: the triangle over the spot that lies highest, by the height
    // of each point of the mesh; not `inside` where there is none.
    Found highest(Vec2 spot,
                  std::span<const double> height) const;

    // A spot off the mesh is as far beyond the outline as `inside` is within it: value = 2 outline - inside, so
    // that cloth goes on there with its folds. One flat triangle carried on would turn away from its neighbours.
    struct Beyond {
        Found outline, inside;
        constexpr Vec3 blend(const Vec3* values) const { return outline.blend(values) * 2.0 - inside.blend(values); }
    };
    Beyond beyond(const Found& nearest,
                  Vec2 spot) const;

private:
    int columnOf(double x) const;
    int rowOf(double y) const;
    std::array<double, 3> weights(uint32_t triangle,
                                  Vec2 spot) const;  // all to the first corner for one with no area

    const PanelMesh& m_mesh;
    Bounds m_box;
    double m_cell = 1.0;
    int m_columns = 0, m_rows = 0;
    std::vector<std::vector<uint32_t>> m_cells;
};

}  // namespace twintailor::sim
