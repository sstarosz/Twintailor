#pragma once
// Woven cloth as a material: what its fabric's numbers say about how hard it is to deform, and how far a triangle of
// it is deformed. No solver is in here, and a solver reads the cloth only through this.
//
//   fabric's numbers -> StretchStiffness
//   where a triangle's corners are -> its Threads -> its Strain
//   elastic energy of a triangle, in erg = area / 2 * (stiffness.warp * strain.warp² + stiffness.weft * strain.weft² +
//                                                      stiffness.shear * strain.shear² +
//                                                      stiffness.locked * (what |strain.shear| is over locksAt)²)
//
//   fabric's numbers -> BendStiffness
//   two triangles that share a side -> how far they are turned against each other (turnOf), less the side's turn as cut
//   a triangle's three sides' turns -> how its warp and its weft curve and how it is twisted, and from that
//   elastic energy of a triangle, in erg = 1/2 * sum over its sides i and j of stiffness(i, j) * turn i * turn j

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include "twintailor/core/ClothMesh.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"

namespace twintailor::cloth {

// How hard cloth is to pull longer along its warp and along its weft, and to shear (its warp and weft turned against
// each other): the pull on each cm of width, in dyn, for a strain of 1. Infinite: it does not give at all.
struct StretchStiffness {
    double warp = std::numeric_limits<double>::infinity();
    double weft = std::numeric_limits<double>::infinity();
    double shear = std::numeric_limits<double>::infinity();
    double locked = 0.0;  // more, for what it is sheared beyond locksAt
};

// Woven threads turn against each other until they touch their neighbours: from there the cloth locks. Without it a square
// is sheared to a needle by little. Weaves lock at 30 to 60 degrees; a fabric has no number for it yet. How hard it is
// then, as a part of how hard the threads are to stretch, is taken, not measured.
constexpr double locksAt = 0.64;  // the sine of 40 degrees
constexpr double lockedOfThreads = 0.1;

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

struct ThreadsOfPattern {
    Vec2 warp, weft;
};
ThreadsOfPattern threadsOfPattern(const PanelMesh& mesh);

// O(triangles).
std::vector<TriangleAtRest> trianglesAtRest(const PanelMesh& mesh);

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

// How hard cloth is to bend so that its warp threads curve, and so that its weft threads do: the moment on each cm of
// width, in dyn·cm, for a curvature of 1 / cm. And to twist, for which a fabric has no number: taken as the geometric
// mean of the two, which is right for cloth that is the same both ways.
struct BendStiffness {
    double warp = 0.0, weft = 0.0, twist = 0.0;
};

// From a fabric's bending rigidity (Fabric::stiffnessWarp, stiffnessWeft).
BendStiffness bendStiffnessOf(const PanelMesh& fabric);

// How long a fabric's moment lags behind its shape, in s: bent at a speed, it holds against that as if it were already
// bent as far as it will be this much later. From its loss factor at one swing a second (Fabric::damping).
double dampingTimeOf(const PanelMesh& fabric);

// A side inside a panel, from particle a to particle b, with the far corners of its two triangles: `left` of the
// triangle that has the side as a to b, counter-clockwise, and `right` of the other.
struct SideAtRest {
    uint32_t a = 0, b = 0, left = 0, right = 0;
    double turn = 0.0_rad;  // as cut: 0 for flat cloth, a crease's angle on a crease
};

// What a triangle holds for the turns at its three sides: `sides` index BendsAtRest::sides, in the order of its
// corners, noSide for a side on the outline.
struct TriangleBendAtRest {
    static constexpr uint32_t noSide = 0xffffffff;
    std::array<uint32_t, 3> sides{noSide, noSide, noSide};
    // erg for each rad², of sides 0 and 0, 0 and 1, 0 and 2, 1 and 1, 1 and 2, 2 and 2.
    std::array<double, 6> stiffness{};
};

// A side's turn for a curve of the warp of 1 / cm, of the weft, and for a twist of 1 / cm, while all are small.
using BendResponse = std::array<double, 3>;

struct BendsAtRest {
    std::vector<SideAtRest> sides;
    std::vector<BendResponse> responses;        // of each side
    std::vector<TriangleBendAtRest> triangles;  // one for each of the mesh's
};

// How a triangle's curvature follows from its three turns is measured on the flat mesh: its sides' turns for a known
// curve of the warp, of the weft and a known twist, inverted. That is right for any shape of triangles. A triangle on
// the outline has two turns, or one: of all curvatures that give them it holds the least it can, as cloth at a free
// edge does, which carries no moment there. One so thin that its three turns do not tell its curvature apart is worked
// out from two of them, or one, in the same way.
// `held` says of each particle whether something holds it still; none: no particle is. A triangle with all its corners
// held is a wall: it does not bend and holds nothing, and at a side it shares the cloth leaves it straight, so that
// side's turn tells how the cloth curves away from the wall and nothing else. O(triangles).
// TODO: how firmly a crease is held (CreaseLine::hold) changes nothing yet: a crease is as stiff as its cloth.
BendsAtRest bendsAtRest(const PanelMesh& mesh,
                        const std::vector<bool>& held);

// What a triangle of this area holds for its turns, from how each of them answers its curvature: null for a side that
// tells nothing, as one on the outline. As TriangleBendAtRest::stiffness. It asks for no memory. O(1).
std::array<double, 6> bendOfTriangle(const BendStiffness& fabric,
                                     double area,
                                     const std::array<const BendResponse*, 3>& responses);

// A triangle on the outline of a panel, by its side there: 0 is from its first corner to its second.
struct OutlineTriangle {
    const PanelMesh* mesh = nullptr;
    uint32_t triangle = 0;
    uint32_t side = 0;
};

// A side where two panels are sewn is a side between two triangles as any other, but each of them has the curvature of
// its own fabric. Bent across the seam both carry the same moment, so the softer one curves more, by how much softer it
// is: the turn at the seam answers the curve of `one` by its own share and by that of `other`, taken as so many times
// its own. A wall beside the seam (`other` with all its corners held) turns nothing, as in bendsAtRest.
// Round their outlines the two sides run against each other (end to start), or along each other where the seam joins the
// two panels with their fronts facing opposite ways (Stitch::reversed).
enum class SidesRun : std::uint8_t { AgainstEachOther, AlongEachOther };
BendResponse responseAtSeam(const OutlineTriangle& one,
                            const OutlineTriangle& other,
                            SidesRun run);
BendResponse responseAtSeamBesideAWall(const OutlineTriangle& one);

// How hard the fabric is to bend round a line that runs square to `across`, which is 1 long as warp and weft are: the
// moment on each cm of the line for a curve of 1 / cm.
double stiffnessAcross(const BendStiffness& fabric,
                       Vec2 across,
                       Vec2 warp,
                       Vec2 weft);

// How far the two triangles are turned against each other about their side, in rad: 0 when they lie flat, positive
// when their fronts come together. Flat too where a triangle has no area.
inline double turnOf(Vec3 a,
                     Vec3 b,
                     Vec3 left,
                     Vec3 right) {
    const Vec3 side = b - a;
    const Vec3 ofLeft = cross(side, left - a);
    const Vec3 ofRight = cross(right - a, side);
    const double along = length(side);
    return along > 0.0 ? std::atan2(dot(cross(ofRight, ofLeft), side) / along, dot(ofRight, ofLeft)) : 0.0;
}

}  // namespace twintailor::cloth
