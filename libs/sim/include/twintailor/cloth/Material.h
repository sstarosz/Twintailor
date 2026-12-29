#pragma once
// Woven cloth as a material: what its fabric's numbers say about how hard it is to deform, and how far a triangle of
// it is deformed. No solver is in here, and a solver reads the cloth only through this.
//
//   fabric's numbers -> StretchStiffness
//   where a triangle's corners are -> its Threads -> its Strain
//   elastic energy of a triangle, in erg = area / 2 * (stiffness.warp * strain.warp² + stiffness.weft * strain.weft² +
//                                                      stiffness.shear * strain.shear²)

#include <cmath>
#include <limits>
#include <vector>

#include "twintailor/core/ClothMesh.h"
#include "twintailor/core/Math.h"

namespace twintailor::cloth {

// How hard cloth is to pull longer along its warp and along its weft, and to shear (its warp and weft turned against
// each other): the pull on each cm of width, in dyn, for a strain of 1. Infinite: it does not give at all.
struct StretchStiffness {
    double warp = std::numeric_limits<double>::infinity();
    double weft = std::numeric_limits<double>::infinity();
    double shear = std::numeric_limits<double>::infinity();
};

// From what a fabric gives in the laboratory (Fabric::stretchWarp, stretchWeft, stretchBias). A strip cut on the bias
// gets longer by its threads stretching, a quarter of each way's, and by their turning against each other: what the
// bias number has more than the threads give is the shear. A bias number below what the threads alone give: no shear.
StretchStiffness stretchStiffnessOf(const PanelMesh& fabric);

// A triangle of cloth as it was cut. Its warp thread, which is 1 long in cloth that is not stretched, is
// (b - a) * warpB + (c - a) * warpC of where its corners a, b and c are; its weft thread alike.
struct TriangleAtRest {
    double warpB = 0.0, warpC = 0.0;
    double weftB = 0.0, weftC = 0.0;
    double area = 0.0;  // cm²; 0: it has no cloth, and no threads
};

// O(triangles).
void trianglesAtRest(std::vector<TriangleAtRest>& made,
                     const PanelMesh& mesh);

struct Threads {
    Vec3 warp, weft;
};

inline Threads threadsOf(const TriangleAtRest& rest,
                         Vec3 a,
                         Vec3 b,
                         Vec3 c) {
    const Vec3 ab = b - a;
    const Vec3 ac = c - a;
    return {ab * rest.warpB + ac * rest.warpC, ab * rest.weftB + ac * rest.weftC};
}

// How much longer the threads are, as a part of their length, and the sine of the angle they turned against each other.
struct Strain {
    double warp = 0.0, weft = 0.0, shear = 0.0;
};

inline Strain strainOf(const Threads& threads) {
    const double warp = length(threads.warp);
    const double weft = length(threads.weft);
    return {warp - 1.0, weft - 1.0, warp > 0.0 && weft > 0.0 ? dot(threads.warp, threads.weft) / (warp * weft) : 0.0};
}

}  // namespace twintailor::cloth
