#include "twintailor/cloth/Material.h"

#include <numbers>

namespace twintailor::cloth {

StretchStiffness stretchStiffnessOf(const PanelMesh& fabric) {
    constexpr double dynOfAGramForce = 980.665;
    constexpr double pullAlongThreads = 100.0;  // gf on each cm of width, for which a fabric's stretch is given
    constexpr double pullOnBias = 5.0;
    constexpr double infinite = std::numeric_limits<double>::infinity();
    // Strain for each gf on a cm of width.
    const double warpGives = fabric.stretchWarp / 100.0 / pullAlongThreads;
    const double weftGives = fabric.stretchWeft / 100.0 / pullAlongThreads;
    const double biasGives = fabric.stretchBias / 100.0 / pullOnBias;
    // On the bias a pull is half along each thread, which makes the strip longer by a quarter of what each gives, and
    // shears the cloth by half of itself, of which half again is length.
    const double byShear = biasGives - (warpGives + weftGives) / 4.0;
    return {.warp = warpGives > 0.0 ? dynOfAGramForce / warpGives : infinite,
            .weft = weftGives > 0.0 ? dynOfAGramForce / weftGives : infinite,
            .shear = byShear > 0.0 ? dynOfAGramForce / (4.0 * byShear) : infinite};
}

void trianglesAtRest(std::vector<TriangleAtRest>& made,
                     const PanelMesh& mesh) {
    const double grain = mesh.grain * std::numbers::pi / 180.0;
    const Vec2 warp{-std::sin(grain), std::cos(grain)};
    const Vec2 weft{std::cos(grain), std::sin(grain)};
    made.assign(mesh.triangles.size(), {});
    for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
        const auto& [a, b, c] = mesh.triangles[t];
        const Vec2 ab = mesh.points[b] - mesh.points[a];
        const Vec2 ac = mesh.points[c] - mesh.points[a];
        const double twice = cross(ab, ac);
        if (twice == 0.0) {
            continue;
        }
        // A thread `d` of the flat pattern is ab * (d x ac) / twice + ac * (ab x d) / twice.
        made[t] = {.warpB = cross(warp, ac) / twice,
                   .warpC = cross(ab, warp) / twice,
                   .weftB = cross(weft, ac) / twice,
                   .weftC = cross(ab, weft) / twice,
                   .area = std::abs(twice) / 2.0};
    }
}

}  // namespace twintailor::cloth
