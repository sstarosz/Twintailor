#include "twintailor/cloth/SimulationWorld.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>

#include "../Arranging.h"
#include "../Locator.h"
#include "../SpotsBefore.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Normals.h"

namespace twintailor::cloth {

namespace {

bool sameParticles(const PanelMesh& a,
                   const PanelMesh& b) {
    return &a == &b || (a.triangles == b.triangles && a.points == b.points);
}

// The push of still air on a piece of cloth of this area that faces `normal` and moves at `velocity`, in g cm/s²: by
// its area and the square of the speed it meets the air with. Much where it meets the air with its face, little where
// the air runs along it. It is always against the way the piece moves.
Vec3 airPushOn(Vec3 normal,
               double area,
               Vec3 velocity,
               const Air& air) {
    const double throughFace = dot(velocity, normal);
    const Vec3 alongCloth = velocity - normal * throughFace;
    return (normal * (air.dragOnFace * std::abs(throughFace) * throughFace) + alongCloth * (air.dragAlongCloth * length(alongCloth))) *
           (-0.5 * air.density * area);
}

// O(particles + triangles), one pass over each: every corner of a triangle has a third of its area, and the air pushes
// on that third by the speed of that corner. The particles are gone over first only to start their sums at nothing.
void gatherAirPushes(std::vector<Vec3>& pushesOut,
                     std::span<const Vec3> positions,
                     std::span<const Vec3> velocities,
                     std::span<const std::array<uint32_t, 3>> triangles,
                     const Air& air) {
    std::ranges::fill(pushesOut, Vec3{});
    for (const auto& [a, b, c] : triangles) {
        const Vec3 twiceArea = cross(positions[b] - positions[a], positions[c] - positions[a]);
        const double twice = length(twiceArea);
        if (twice <= 0.0) {
            continue;
        }
        const Vec3 normal = twiceArea * (1.0 / twice);
        const double third = twice / 6.0;
        pushesOut[a] = pushesOut[a] + airPushOn(normal, third, velocities[a], air);
        pushesOut[b] = pushesOut[b] + airPushOn(normal, third, velocities[b], air);
        pushesOut[c] = pushesOut[c] + airPushOn(normal, third, velocities[c], air);
    }
}

// What a particle gains of speed each second: its weight gives every particle the same, the air by what it weighs.
// Air slows cloth and never turns it round: in `seconds` it takes from a particle at most the speed it has. Only cloth
// that is far faster or far more stretched than cloth ever is comes to that. A pinned particle (inverse mass 0) gains none.
Vec3 accelerationOf(Vec3 gravity,
                    Vec3 airPush,
                    double inverseMass,
                    Vec3 velocity,
                    double seconds) {
    if (inverseMass <= 0.0) {
        return {};
    }
    const Vec3 byAir = airPush * inverseMass;
    const double asked = length(byAir);
    const double most = length(velocity) / seconds;
    return gravity + (asked > most ? byAir * (most / asked) : byAir);
}

// In how many parts a step is taken: as many as the settings ask for, and more where the air, which pushes harder the
// faster cloth is, would take of a speed more than a part in one of them. O(1).
int partsOfAStep(double fastestSpeed,
                 double weight,
                 const Environment& environment,
                 const SolverSettings& settings) {
    constexpr double gPerCm2 = 1e-4;  // of a g/m²
    const double fastest = fastestSpeed + length(environment.gravity) * settings.deltaTime;
    const double takenEachSecond = environment.air.density * environment.air.dragOnFace * fastest / (weight * gPerCm2);
    const int forTheAir = std::min(static_cast<int>(std::ceil(takenEachSecond * settings.deltaTime / settings.mostAirTakesInASmallStep)),
                                   settings.mostSmallSteps);
    return std::max({1, settings.smallSteps, forTheAir});
}

// The threads of every triangle where the particles are now, and how far they are strained. O(triangles).
void strainTriangles(std::vector<StrainedTriangle>& strainedOut,
                     std::span<const TriangleAtRest> atRest,
                     std::span<const Vec3> positions,
                     std::span<const std::array<uint32_t, 3>> triangles) {
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        const auto& [a, b, c] = triangles[t];
        const Threads threads = threadsOf(atRest[t], positions[a], positions[b], positions[c]);
        const double warp = length(threads.warp);
        const double weft = length(threads.weft);
        if (atRest[t].area <= 0.0 || warp <= 0.0 || weft <= 0.0) {
            strainedOut[t] = {};  // no cloth: nothing to keep
            continue;
        }
        const Vec3 alongWarp = threads.warp * (1.0 / warp);
        const Vec3 alongWeft = threads.weft * (1.0 / weft);
        const double sine = dot(alongWarp, alongWeft);
        strainedOut[t] = {.alongWarp = alongWarp,
                          .alongWeft = alongWeft,
                          .shearByWarp = (alongWeft - alongWarp * sine) * (1.0 / warp),
                          .shearByWeft = (alongWarp - alongWeft * sine) * (1.0 / weft),
                          .strain = {warp - 1.0, weft - 1.0, sine},
                          .warpLength = warp,
                          .weftLength = weft};
    }
}

// How far every side inside the panel is turned from how it was cut, for cloth that is looked at for the first time.
// Cloth does not go through itself, so a side is turned no further than shut, either way. Shut, the two ways look
// alike but for rounding: then it is shut the way it was cut to fold. O(sides).
std::vector<double> turnsSeenFirst(std::span<const SideAtRest> atRest,
                                   std::span<const Vec3> positions) {
    constexpr double rounding = 1e-6;
    std::vector<double> turns(atRest.size(), 0.0);
    for (std::size_t s = 0; s < atRest.size(); ++s) {
        const SideAtRest& rest = atRest[s];
        const Vec3 side = positions[rest.b] - positions[rest.a];
        const Vec3 ofLeft = cross(side, positions[rest.left] - positions[rest.a]);
        const Vec3 ofRight = cross(positions[rest.right] - positions[rest.a], side);
        const double along = length(side);
        if (along <= 0.0 || dot(ofLeft, ofLeft) <= 0.0 || dot(ofRight, ofRight) <= 0.0) {
            continue;
        }
        double seen = std::atan2(dot(cross(ofRight, ofLeft), side) / along, dot(ofRight, ofLeft));
        if (seen > std::numbers::pi - rounding && rest.turn < 0.0) {
            seen -= 2.0 * std::numbers::pi;
        }
        if (seen < -std::numbers::pi + rounding && rest.turn > 0.0) {
            seen += 2.0 * std::numbers::pi;
        }
        turns[s] = seen - rest.turn;
    }
    return turns;
}

// How far every side inside the panel is turned from how it was cut, where the particles are now, and how its turn
// grows as they move. Where the particles are says a turn only up to a whole one round: a side goes on from the turn it
// had (`turnsInOut`, the drape's), by the shorter way, and writes the new one there. O(sides).
void bendSides(std::vector<BentSide>& bentOut,
               std::span<double> turnsInOut,
               std::span<const SideAtRest> atRest,
               std::span<const Vec3> positions) {
    for (std::size_t s = 0; s < atRest.size(); ++s) {
        const SideAtRest& rest = atRest[s];
        const Vec3 a = positions[rest.a];
        const Vec3 side = positions[rest.b] - a;
        const Vec3 toLeft = positions[rest.left] - a;
        const Vec3 toRight = positions[rest.right] - a;
        const Vec3 ofLeft = cross(side, toLeft);  // each triangle's normal, as long as twice its area
        const Vec3 ofRight = cross(toRight, side);
        const double along2 = dot(side, side);
        const double left2 = dot(ofLeft, ofLeft);
        const double right2 = dot(ofRight, ofRight);
        if (along2 <= 0.0 || left2 <= 0.0 || right2 <= 0.0) {
            bentOut[s] = {.turn = turnsInOut[s]};  // a triangle with no area turnsInOut nothing, and its side stays as it was turned
            continue;
        }
        const double along = std::sqrt(along2);
        const double seen = std::atan2(dot(cross(ofRight, ofLeft), side) / along, dot(ofRight, ofLeft)) - rest.turn;
        const double turn = turnsInOut[s] + std::remainder(seen - turnsInOut[s], 2.0 * std::numbers::pi);
        turnsInOut[s] = turn;
        // A far corner moved along its triangle's normal by its height over the side turnsInOut the triangle by 1; the
        // side's ends the other way, by how near the corner's foot on the side is to each.
        const Vec3 byLeft = ofLeft * (along / left2);
        const Vec3 byRight = ofRight * (along / right2);
        const double footOfLeft = dot(toLeft, side) / along2;
        const double footOfRight = dot(toRight, side) / along2;
        bentOut[s] = {.turnsBy = {byLeft * (footOfLeft - 1.0) + byRight * (footOfRight - 1.0),
                                  byLeft * -footOfLeft + byRight * -footOfRight, byLeft, byRight},
                      .turn = turn};
    }
}

// What the triangles hold against the turns (or changes of turn) of their sides, gathered at each side: its moment,
// in erg/rad. O(sides + triangles).
void gatherMoments(std::vector<BentSide>& bent,
                   std::span<const TriangleBendAtRest> triangles,
                   double BentSide::* turned) {
    for (BentSide& side : bent) {
        side.moment = 0.0;
    }
    for (const TriangleBendAtRest& triangle : triangles) {
        const auto& k = triangle.stiffness;
        std::array<double, 3> by{};
        for (std::size_t i = 0; i < 3; ++i) {
            by[i] = triangle.sides[i] == TriangleBendAtRest::noSide ? 0.0 : bent[triangle.sides[i]].*turned;
        }
        const std::array<double, 3> moments{k[0] * by[0] + k[1] * by[1] + k[2] * by[2], k[1] * by[0] + k[3] * by[1] + k[4] * by[2],
                                            k[2] * by[0] + k[4] * by[1] + k[5] * by[2]};
        for (std::size_t i = 0; i < 3; ++i) {
            if (triangle.sides[i] != TriangleBendAtRest::noSide) {
                bent[triangle.sides[i]].moment += moments[i];
            }
        }
    }
}

// A side's moment becomes forces on its four particles, times `by`.
void addToParticles(std::vector<Vec3>& forces,
                    const SideAtRest& side,
                    const BentSide& now,
                    double by) {
    forces[side.a] = forces[side.a] + now.turnsBy[0] * by;
    forces[side.b] = forces[side.b] + now.turnsBy[1] * by;
    forces[side.left] = forces[side.left] + now.turnsBy[2] * by;
    forces[side.right] = forces[side.right] + now.turnsBy[3] * by;
}

// What a step's length times a fabric's stiffness is for one triangle, in g: by its area and the square of the time.
struct StiffnessInAStep {
    double warp, weft, shear;
};

StiffnessInAStep stiffnessInAStep(const StretchStiffness& stiffness,
                                  double area,
                                  double seconds) {
    // TODO(refactor/solver): cloth that does not give at all (a stretch of 0 %) is taken as a thousand times as stiff as
    // cotton: the equations of particle moves have no place for infinitely stiff.
    constexpr double stiffest = 1e10;
    const double by = area * seconds * seconds;
    return {std::min(stiffness.warp, stiffest) * by, std::min(stiffness.weft, stiffest) * by, std::min(stiffness.shear, stiffest) * by};
}

// How many times as hard a fabric holds against a turn made within a part of a step as against the turn itself: its
// damping holds against the speed of the turning.
double heldAgainstAChange(double dampingTime,
                          double seconds) {
    return 1.0 + dampingTime / seconds;
}

// A force on a triangle's warp and weft threads becomes forces on its corners (a's is what is left: a triangle moved
// as a whole is not strained).
void addToCorners(std::vector<Vec3>& forces,
                  const std::array<uint32_t, 3>& corners,
                  const TriangleAtRest& rest,
                  Vec3 onWarp,
                  Vec3 onWeft) {
    const Vec3 onB = onWarp * rest.warpB + onWeft * rest.weftB;
    const Vec3 onC = onWarp * rest.warpC + onWeft * rest.weftC;
    forces[corners[0]] = forces[corners[0]] - onB - onC;
    forces[corners[1]] = forces[corners[1]] + onB;
    forces[corners[2]] = forces[corners[2]] + onC;
}

// The left side of the equations of keepLengths, for the moves `of`: what a particle weighs times its move, and how
// the pulls of the strained cloth and the moments of the bent cloth change by the moves. O(particles + triangles), one
// pass over each and two over the sides.
void changeOfPulls(std::vector<Vec3>& changedOut,
                   std::span<const Vec3> of,
                   PanelWork& work,
                   std::span<const std::array<uint32_t, 3>> triangles,
                   double seconds) {
    const double held = heldAgainstAChange(work.dampingTime, seconds);
    for (std::size_t k = 0; k < of.size(); ++k) {
        changedOut[k] = of[k] * work.masses[k];
    }
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        const TriangleAtRest& rest = work.trianglesAtRest[t];
        const StrainedTriangle& now = work.stretch.strained[t];
        if (now.warpLength <= 0.0) {
            continue;
        }
        const auto& [a, b, c] = triangles[t];
        const Vec3 ab = of[b] - of[a];
        const Vec3 ac = of[c] - of[a];
        const Vec3 warpMoves = ab * rest.warpB + ac * rest.warpC;
        const Vec3 weftMoves = ab * rest.weftB + ac * rest.weftC;
        const StiffnessInAStep stiffness = stiffnessInAStep(work.stretchStiffness, rest.area, seconds);
        // Along a thread its stiffness answers. Across a thread that is under pull, the pull itself answers: that is
        // what lets a wave run across pulled cloth. A thread that is pushed has no such answer.
        const double longerWarp = dot(now.alongWarp, warpMoves);
        const double longerWeft = dot(now.alongWeft, weftMoves);
        const double sheared = stiffness.shear * (dot(now.shearByWarp, warpMoves) + dot(now.shearByWeft, weftMoves));
        const Vec3 onWarp = now.alongWarp * (stiffness.warp * longerWarp) +
                            (warpMoves - now.alongWarp * longerWarp) * (stiffness.warp * std::max(now.strain.warp, 0.0) / now.warpLength) +
                            now.shearByWarp * sheared;
        const Vec3 onWeft = now.alongWeft * (stiffness.weft * longerWeft) +
                            (weftMoves - now.alongWeft * longerWeft) * (stiffness.weft * std::max(now.strain.weft, 0.0) / now.weftLength) +
                            now.shearByWeft * sheared;
        addToCorners(changedOut, triangles[t], rest, onWarp, onWeft);
    }
    // A side's turn changes by its particles' moves, and its triangles hold against that as against the turn itself.
    std::vector<BentSide>& bent = work.stretch.bent;
    for (std::size_t s = 0; s < bent.size(); ++s) {
        const SideAtRest& side = work.bendsAtRest.sides[s];
        const auto& by = bent[s].turnsBy;
        bent[s].change = dot(by[0], of[side.a]) + dot(by[1], of[side.b]) + dot(by[2], of[side.left]) + dot(by[3], of[side.right]);
    }
    gatherMoments(bent, work.bendsAtRest.triangles, &BentSide::change);
    for (std::size_t s = 0; s < bent.size(); ++s) {
        addToParticles(changedOut, work.bendsAtRest.sides[s], bent[s], bent[s].moment * seconds * seconds * held);
    }
    for (std::size_t k = 0; k < of.size(); ++k) {
        if (work.inverseMasses[k] <= 0.0) {
            changedOut[k] = {};  // nothing moves a pinned particle
        }
    }
}

// The grids of the multigrid preconditioner over a panel's pattern. O(particles) for each grid, when the cloth is
// another, never in a step.
void layGrids(std::vector<PatternGrid>& gridsOut,
              const PanelMesh& mesh) {
    constexpr std::size_t mostGrids = 16;
    gridsOut.clear();
    if (mesh.points.empty()) {
        return;
    }
    Vec2 low = mesh.points.front();
    Vec2 high = low;
    for (const Vec2 point : mesh.points) {
        low = {std::min(low.x, point.x), std::min(low.y, point.y)};
        high = {std::max(high.x, point.x), std::max(high.y, point.y)};
    }
    std::vector<uint32_t> nodeOf;  // of a place in the whole grid: its number among the nodes that carry cloth
    std::vector<std::array<uint32_t, 2>> finerNodes, placedNodes;  // column and row of each node, of the grid before and of this
    for (double cell = 2.0 * mesh.particleDistance; gridsOut.size() < mostGrids; cell *= 2.0) {
        const auto cellsAcross = static_cast<uint32_t>((high.x - low.x) / cell) + 1;
        const auto cellsUp = static_cast<uint32_t>((high.y - low.y) / cell) + 1;
        constexpr uint32_t none = std::numeric_limits<uint32_t>::max();
        nodeOf.assign(static_cast<std::size_t>(cellsAcross + 1) * (cellsUp + 1), none);
        PatternGrid grid;
        placedNodes.clear();
        // The cell a place lies in, in cells from the grid's corner, and its shares of the cell's four nodes.
        const auto lay = [&](double across, double up, std::vector<std::array<uint32_t, 4>>& nodesOf,
                             std::vector<std::array<float, 4>>& sharesOf) {
            const uint32_t column = std::min(static_cast<uint32_t>(across), cellsAcross - 1);
            const uint32_t row = std::min(static_cast<uint32_t>(up), cellsUp - 1);
            const double u = across - column;
            const double v = up - row;
            const std::array<double, 4> shares{(1.0 - u) * (1.0 - v), u * (1.0 - v), (1.0 - u) * v, u * v};
            std::array<uint32_t, 4> corners{};
            std::array<float, 4> kept{};
            for (uint32_t corner = 0; corner < 4; ++corner) {
                if (shares[corner] <= 0.0) {
                    continue;  // it does not move with that node, which may carry no cloth at all
                }
                uint32_t& node = nodeOf[static_cast<std::size_t>(row + corner / 2) * (cellsAcross + 1) + column + corner % 2];
                if (node == none) {
                    node = static_cast<uint32_t>(placedNodes.size());
                    placedNodes.push_back({column + corner % 2, row + corner / 2});
                }
                corners[corner] = node;
                kept[corner] = static_cast<float>(shares[corner]);
            }
            nodesOf.push_back(corners);
            sharesOf.push_back(kept);
        };
        for (const Vec2 point : mesh.points) {
            lay((point.x - low.x) / cell, (point.y - low.y) / cell, grid.nodesOfParticle, grid.sharesOfParticle);
        }
        if (!gridsOut.empty()) {
            for (const auto& [column, row] : finerNodes) {
                lay(column / 2.0, row / 2.0, grid.nodesOfFinerNode, grid.sharesOfFinerNode);
            }
        }
        grid.easeOfNode.resize(placedNodes.size());
        grid.ofNode.resize(placedNodes.size());
        finerNodes = placedNodes;
        gridsOut.push_back(std::move(grid));
        if (cellsAcross == 1 && cellsUp == 1) {
            break;
        }
    }
}

void add(Symmetric3& to,
         Vec3 way,
         double times) {
    to.xx += times * way.x * way.x, to.xy += times * way.x * way.y, to.xz += times * way.x * way.z;
    to.yy += times * way.y * way.y, to.yz += times * way.y * way.z, to.zz += times * way.z * way.z;
}

void addEachWay(Symmetric3& to,
                double amount) {
    to.xx += amount, to.yy += amount, to.zz += amount;
}

Symmetric3 inverseOf(const Symmetric3& m) {
    const double a = m.yy * m.zz - m.yz * m.yz;
    const double b = m.xz * m.yz - m.xy * m.zz;
    const double c = m.xy * m.yz - m.xz * m.yy;
    const double determinant = m.xx * a + m.xy * b + m.xz * c;
    if (!(determinant > 0.0)) {
        return {};
    }
    const double by = 1.0 / determinant;
    return {a * by, b * by, c * by, (m.xx * m.zz - m.xz * m.xz) * by, (m.xy * m.xz - m.xx * m.yz) * by, (m.xx * m.yy - m.xy * m.xy) * by};
}

Vec3 operator*(const Symmetric3& m,
               Vec3 v) {
    return {m.xx * v.x + m.xy * v.y + m.xz * v.z, m.xy * v.x + m.yy * v.y + m.yz * v.z, m.xz * v.x + m.yz * v.y + m.zz * v.z};
}

// For the simple preconditioner, every particle by itself, as if its neighbours stood still, each way it can move: cloth
// that is not flat is stiff along its threads, which lie along no axis. What holds each particle; how easily it is
// moved is the inverse, taken when the stitches and the sewn particles are in (moveCloth). O(particles + triangles).
void particlesAlone(std::vector<Symmetric3>& aloneOut,
                    const PanelWork& work,
                    std::span<const std::array<uint32_t, 3>> triangles,
                    double seconds) {
    for (std::size_t k = 0; k < aloneOut.size(); ++k) {
        aloneOut[k] = {};
        addEachWay(aloneOut[k], work.masses[k]);
    }
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        const TriangleAtRest& rest = work.trianglesAtRest[t];
        const StrainedTriangle& now = work.stretch.strained[t];
        if (now.warpLength <= 0.0) {
            continue;
        }
        const StiffnessInAStep stiffness = stiffnessInAStep(work.stretchStiffness, rest.area, seconds);
        const double acrossWarp = std::max(now.strain.warp, 0.0) / now.warpLength;
        const double acrossWeft = std::max(now.strain.weft, 0.0) / now.weftLength;
        const std::array<std::array<double, 2>, 3> shares{
            {{-rest.warpB - rest.warpC, -rest.weftB - rest.weftC}, {rest.warpB, rest.weftB}, {rest.warpC, rest.weftC}}};
        for (std::size_t corner = 0; corner < 3; ++corner) {
            const auto [ofWarp, ofWeft] = shares[corner];
            Symmetric3& sum = aloneOut[triangles[t][corner]];
            add(sum, now.alongWarp, stiffness.warp * ofWarp * ofWarp * (1.0 - acrossWarp));
            add(sum, now.alongWeft, stiffness.weft * ofWeft * ofWeft * (1.0 - acrossWeft));
            addEachWay(sum, stiffness.warp * ofWarp * ofWarp * acrossWarp + stiffness.weft * ofWeft * ofWeft * acrossWeft);
            add(sum, now.shearByWarp * ofWarp + now.shearByWeft * ofWeft, stiffness.shear);
        }
    }
    const double held = heldAgainstAChange(work.dampingTime, seconds);
    for (std::size_t s = 0; s < work.stretch.bent.size(); ++s) {
        const SideAtRest& side = work.bendsAtRest.sides[s];
        const auto& by = work.stretch.bent[s].turnsBy;
        const double stiffness = work.stiffnessOfSideAlone[s] * seconds * seconds * held;
        add(aloneOut[side.a], by[0], stiffness);
        add(aloneOut[side.b], by[1], stiffness);
        add(aloneOut[side.left], by[2], stiffness);
        add(aloneOut[side.right], by[3], stiffness);
    }
}

// How easily the cloth that moves with each node of a grid is moved: the equations of keepLengths for a node alone,
// as if the other nodes stood still. O(particles + triangles) for a grid, once in a solve.
void easeOfNodes(PatternGrid& grid,
                 const PanelWork& work,
                 std::span<const std::array<uint32_t, 3>> triangles,
                 double seconds) {
    std::ranges::fill(grid.easeOfNode, Symmetric3{});
    const double held = heldAgainstAChange(work.dampingTime, seconds);
    // A pinned particle moves with no node.
    const auto shareOf = [&](uint32_t particle, uint32_t node) {
        double share = 0.0;
        if (work.inverseMasses[particle] > 0.0) {
            for (std::size_t slot = 0; slot < 4; ++slot) {
                if (grid.nodesOfParticle[particle][slot] == node) {
                    share += grid.sharesOfParticle[particle][slot];
                }
            }
        }
        return share;
    };
    for (uint32_t k = 0; k < grid.nodesOfParticle.size(); ++k) {
        if (work.inverseMasses[k] > 0.0) {
            for (std::size_t slot = 0; slot < 4; ++slot) {
                const double share = grid.sharesOfParticle[k][slot];
                addEachWay(grid.easeOfNode[grid.nodesOfParticle[k][slot]], share * share * work.masses[k]);
            }
        }
    }
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        const TriangleAtRest& rest = work.trianglesAtRest[t];
        const StrainedTriangle& now = work.stretch.strained[t];
        if (now.warpLength <= 0.0) {
            continue;
        }
        const StiffnessInAStep stiffness = stiffnessInAStep(work.stretchStiffness, rest.area, seconds);
        const double acrossWarp = std::max(now.strain.warp, 0.0) / now.warpLength;
        const double acrossWeft = std::max(now.strain.weft, 0.0) / now.weftLength;
        const auto& [a, b, c] = triangles[t];
        std::array<uint32_t, 12> done{};
        std::size_t count = 0;
        // On a coarse grid the three corners mostly lie in one cell: then its four nodes are all there is to do.
        const bool oneCell = grid.nodesOfParticle[a] == grid.nodesOfParticle[b] && grid.nodesOfParticle[a] == grid.nodesOfParticle[c];
        for (const uint32_t corner : triangles[t]) {
            if (oneCell && corner != a) {
                break;
            }
            for (const uint32_t node : grid.nodesOfParticle[corner]) {
                if (std::find(done.begin(), done.begin() + count, node) != done.begin() + count) {
                    continue;
                }
                done[count++] = node;
                // How much the triangle's threads change as the node moves by 1.
                const double ofA = shareOf(a, node);
                const double ofB = shareOf(b, node) - ofA;
                const double ofC = shareOf(c, node) - ofA;
                const double warp = ofB * rest.warpB + ofC * rest.warpC;
                const double weft = ofB * rest.weftB + ofC * rest.weftC;
                Symmetric3& ease = grid.easeOfNode[node];
                add(ease, now.alongWarp, stiffness.warp * warp * warp * (1.0 - acrossWarp));
                add(ease, now.alongWeft, stiffness.weft * weft * weft * (1.0 - acrossWeft));
                addEachWay(ease, stiffness.warp * warp * warp * acrossWarp + stiffness.weft * weft * weft * acrossWeft);
                add(ease, now.shearByWarp * warp + now.shearByWeft * weft, stiffness.shear);
            }
        }
    }
    for (std::size_t s = 0; s < work.stretch.bent.size(); ++s) {
        const SideAtRest& side = work.bendsAtRest.sides[s];
        const auto& by = work.stretch.bent[s].turnsBy;
        const std::array<uint32_t, 4> particles{side.a, side.b, side.left, side.right};
        std::array<uint32_t, 16> done{};
        std::size_t count = 0;
        for (const uint32_t particle : particles) {
            for (const uint32_t node : grid.nodesOfParticle[particle]) {
                if (std::find(done.begin(), done.begin() + count, node) != done.begin() + count) {
                    continue;
                }
                done[count++] = node;
                // How much the side turns as the node moves by 1, each way.
                Vec3 turns{};
                for (std::size_t i = 0; i < 4; ++i) {
                    turns = turns + by[i] * shareOf(particles[i], node);
                }
                add(grid.easeOfNode[node], turns, work.stiffnessOfSideAlone[s] * seconds * seconds * held);
            }
        }
    }
    for (Symmetric3& each : grid.easeOfNode) {
        each = inverseOf(each);
    }
}

// The three below look at the held particles after a solve of the lengths and say whether any of them is held another
// way now, by more than `tolerance`, in cm: the lengths are then solved anew.

// A plane lets go of each particle that it has to pull at to keep it, if the particle would rise when let go, as far
// as it can be told for the particle alone (`alone`). O(held).
bool planesLetGo(std::vector<HeldOnPlane>& heldInOut,
                 std::span<const Symmetric3> alone,
                 double tolerance) {
    return std::erase_if(heldInOut, [&](const HeldOnPlane& held) {
               return !held.squeezed && held.left * dot(held.normal, alone[held.particle] * held.normal) > tolerance;
           }) > 0;
}

Vec3 alongPlane(Vec3 vector,
                Vec3 normal) {
    return vector - normal * dot(vector, normal);
}

// Friction pulls each particle back to where it grips with the fabric's friction times what presses it on now, and
// with less while it is nearer than `gives` to there. `positions` and `moves` are where the solve puts the particles.
// O(held).
bool gripsChange(std::span<HeldOnPlane> heldInOut,
                 std::span<const Vec3> positions,
                 std::span<const Vec3> moves,
                 std::span<const double> inverseMasses,
                 std::span<const double> countsAs,
                 double friction,
                 double gives,
                 double tolerance) {
    bool changed = false;
    for (HeldOnPlane& held : heldInOut) {
        const double far = length(alongPlane(positions[held.particle] + moves[held.particle] - held.gripsAt, held.normal));
        // Sewn particles are pressed on as one: each grips with its own fabric's friction for its share.
        const double pressedOn = (held.squeezed ? std::abs(held.left) : std::max(0.0, -held.left)) * countsAs[held.particle];
        const double grip = friction * pressedOn / std::max(far, gives);
        changed = changed || std::abs(grip - held.grip) * far * inverseMasses[held.particle] > tolerance;
        held.grip = grip;
    }
    return changed;
}

// A plane holds each particle that the solve moved through it. O(particles).
bool planesHoldMore(std::vector<HeldOnPlane>& heldInOut,
                    std::span<const Plane> nearest,
                    std::span<const Vec3> positions,
                    std::span<const Vec3> moves,
                    std::span<const double> inverseMasses,
                    double tolerance) {
    const std::size_t before = heldInOut.size();
    for (std::size_t k = 0; k < positions.size(); ++k) {
        const Plane& plane = nearest[k];
        const Vec3 lands = positions[k] + moves[k];
        if (const double over = dot(plane.normal, lands) - plane.level;
            (over < -tolerance || (plane.squeezed && over > tolerance)) && inverseMasses[k] > 0.0) {
            heldInOut.push_back({.particle = static_cast<uint32_t>(k),
                                 .normal = plane.normal,
                                 .level = plane.level,
                                 .squeezed = plane.squeezed,
                                 .gripsAt = lands - plane.normal * over});
        }
    }
    return heldInOut.size() != before;
}

// The plane of the floor or of the avatar's skin, whichever a point is nearer to, if one is within `reach`.
// O(1), with one look into the avatar's distances, and a second one for a point near the skin.
Plane nearestPlane(Vec3 position,
                   const Environment& environment,
                   bool floorInReach,
                   double reach) {
    const double floorLevel = environment.ground.height + environment.ground.clearance;
    double over = reach;
    Plane nearest;
    if (floorInReach && position.y - floorLevel < over) {
        over = position.y - floorLevel;
        nearest = {.normal = {0, 1, 0}, .level = floorLevel};
    }
    for (const Collider& collider : environment.colliders) {
        if (!collider.enabled || !collider.geometry) {
            continue;
        }
        const sim::Contact skin = collider.geometry->contact(position);
        if (skin.distance - collider.clearance >= over) {
            continue;
        }
        Plane plane{.normal = skin.outward, .level = dot(skin.outward, position) - skin.distance + collider.clearance};
        if (skin.distance < collider.clearance) {
            // The room is divided: where another part of the skin faces this one from nearer than twice what cloth
            // keeps from skin, as an arm does that lies on the side, the plane is in the middle between the two. It is
            // the same plane from whichever of the two the particle is nearer to.
            const Vec3 onSkin = position - skin.outward * skin.distance;
            const Vec3 kept = onSkin + skin.outward * collider.clearance;
            const sim::Contact across = collider.geometry->contact(kept);
            if (across.distance < collider.clearance && dot(across.outward, skin.outward) < 0.0) {
                const Vec3 onSkinAcross = kept - across.outward * across.distance;
                plane.normal = normalized(skin.outward - across.outward);
                plane.level = dot(plane.normal, (onSkin + onSkinAcross) * 0.5);
                plane.squeezed = skin.distance >= 0.0;  // one inside the skin is brought out first
            }
        }
        if (const double overThis = dot(plane.normal, position) - plane.level; overThis < over) {
            over = overThis;
            nearest = plane;
        }
    }
    return nearest;
}

// The nearest plane of each particle that is within `reach` of one. A particle that is through its plane already is
// held where it is, and not thrown back by the solve: the repair brings it out (bringOut). Whether any is.
// O(particles).
bool findNearestPlanes(std::span<Plane> planesOut,
                       std::span<const Vec3> positions,
                       const Environment& environment,
                       bool floorInReach,
                       double reach,
                       double tolerance) {
    bool someAreUnder = false;
    for (std::size_t k = 0; k < positions.size(); ++k) {
        Plane& plane = planesOut[k];
        plane = nearestPlane(positions[k], environment, floorInReach, reach);
        if (const double at = dot(plane.normal, positions[k]); at < plane.level && !plane.squeezed) {
            someAreUnder = someAreUnder || at < plane.level - tolerance;
            plane.level = at;
        }
    }
    return someAreUnder;
}

// A hand does not take cloth into the floor or the avatar: where it would, its particle stays on the plane, and goes
// along it after the hand.
Vec3 keptOutByPlane(Vec3 position,
                    const Plane& plane) {
    const double under = plane.level - dot(plane.normal, position);
    return under > 0.0 || plane.squeezed ? position + plane.normal * under : position;
}

// How far under the floor or inside the avatar a point is; 0 or less outside. O(1).
double depthUnder(Vec3 position,
                  const Environment& environment) {
    const Plane plane = nearestPlane(position, environment, environment.ground.enabled, 0.0);
    return plane.squeezed ? 0.0 : plane.level - dot(plane.normal, position);
}

// The way from a point straight along `direction` until it is out of the floor and the avatar, `longest` at most.
// O(way / depth).
double wayOutAlong(Vec3 from,
                   Vec3 direction,
                   const Environment& environment,
                   double tolerance,
                   double longest) {
    double way = 0.0;
    for (double depth = depthUnder(from, environment); depth > tolerance && way < longest;
         depth = depthUnder(from + direction * way, environment)) {
        way += depth;  // nothing nearer than its depth is outside
    }
    return std::min(way, longest);
}

// A repair, not physics: cloth that is under the floor or inside the avatar, as cloth is that was arranged there, is
// brought out, by `way` at most. It gains no speed by that, and the physics of the step then works on the cloth as it
// finds it.
// A particle goes straight to its nearest way out, unless that takes it through the cloth to the other side than the
// rest of its piece leaves by: a shoulder that starts inside an arm would end on both sides of the arm, round it. A
// piece is the cloth under that hangs together, and it leaves by the side its particles have the shorter way to, each
// along the way the cloth faces there.
// How many particles it moved. O(particles), and O(triangles) while cloth is under.
std::size_t bringOut(std::span<Vec3> positionsInOut,
                     std::span<const double> inverseMasses,
                     std::span<const std::array<uint32_t, 3>> triangles,
                     const Environment& environment,
                     double way,
                     double tolerance) {
    constexpr uint32_t none = std::numeric_limits<uint32_t>::max();
    constexpr double longest = 100.0_cm;  // no body is thicker
    const std::size_t count = positionsInOut.size();
    std::vector<Plane> nearest(count);
    std::vector<uint32_t> pieceOf(count, none);  // of a particle that is under: the lowest particle of its piece
    std::size_t under = 0;
    for (std::size_t k = 0; k < count; ++k) {
        if (inverseMasses[k] <= 0.0) {
            continue;
        }
        nearest[k] = nearestPlane(positionsInOut[k], environment, environment.ground.enabled, 0.0);
        if (!nearest[k].squeezed && nearest[k].level - dot(nearest[k].normal, positionsInOut[k]) > tolerance) {
            pieceOf[k] = static_cast<uint32_t>(k);
            ++under;
        }
    }
    if (under == 0) {
        return 0;
    }
    const auto pieceNow = [&](uint32_t k) {
        while (pieceOf[k] != k) {
            pieceOf[k] = pieceOf[pieceOf[k]];
            k = pieceOf[k];
        }
        return k;
    };
    std::vector<Vec3> faces(count);  // the way the cloth faces at a particle that is under
    for (const std::array<uint32_t, 3>& t : triangles) {
        const Vec3 facing = cross(positionsInOut[t[1]] - positionsInOut[t[0]], positionsInOut[t[2]] - positionsInOut[t[0]]);
        for (std::size_t side = 0; side < 3; ++side) {
            const uint32_t a = t[side];
            const uint32_t b = t[(side + 1) % 3];
            if (pieceOf[a] == none) {
                continue;
            }
            faces[a] = faces[a] + facing;
            if (pieceOf[b] != none) {
                const uint32_t one = pieceNow(a);
                const uint32_t other = pieceNow(b);
                pieceOf[std::max(one, other)] = std::min(one, other);
            }
        }
    }
    // Of each piece, at its lowest particle: the ways of all its particles out by the front and out by the back.
    std::vector<double> byFront(count, 0.0);
    std::vector<double> byBack(count, 0.0);
    for (std::size_t k = 0; k < count; ++k) {
        if (pieceOf[k] == none) {
            continue;
        }
        const double area = length(faces[k]);
        faces[k] = area > 0.0 ? faces[k] * (1.0 / area) : Vec3{};
        const uint32_t piece = pieceNow(static_cast<uint32_t>(k));
        byFront[piece] += wayOutAlong(positionsInOut[k], faces[k], environment, tolerance, longest);
        byBack[piece] += wayOutAlong(positionsInOut[k], faces[k] * -1.0, environment, tolerance, longest);
    }
    for (std::size_t k = 0; k < count; ++k) {
        if (pieceOf[k] == none) {
            continue;
        }
        const uint32_t piece = pieceNow(static_cast<uint32_t>(k));
        const Vec3 leavesBy = byFront[piece] <= byBack[piece] ? faces[k] : faces[k] * -1.0;
        if (dot(nearest[k].normal, leavesBy) < 0.0) {
            positionsInOut[k] =
                positionsInOut[k] + leavesBy * std::min(wayOutAlong(positionsInOut[k], leavesBy, environment, tolerance, longest), way);
        } else {
            const double depth = nearest[k].level - dot(nearest[k].normal, positionsInOut[k]);
            positionsInOut[k] = positionsInOut[k] + nearest[k].normal * std::min(depth, way);
        }
    }
    return under;
}

// A held particle is on the plane that is nearest to it now: the skin is round, and a particle that slides over it
// comes to another plane. One with no plane near is let go. O(held).
void heldFollowPlanes(std::vector<HeldOnPlane>& heldInOut,
                      std::span<const Plane> nearest) {
    std::erase_if(heldInOut, [&](const HeldOnPlane& held) { return !std::isfinite(nearest[held.particle].level); });
    for (HeldOnPlane& held : heldInOut) {
        held.normal = nearest[held.particle].normal;
        held.level = nearest[held.particle].level;
        held.squeezed = nearest[held.particle].squeezed;
    }
}

// A particle that slid: where it grips follows it, `gives` behind. O(held).
void gripsFollow(std::span<HeldOnPlane> heldInOut,
                 std::span<const Vec3> positions,
                 double gives) {
    for (HeldOnPlane& held : heldInOut) {
        const Vec3 pulled = alongPlane(positions[held.particle] - held.gripsAt, held.normal);
        if (const double far = length(pulled); far > gives) {
            held.gripsAt = held.gripsAt + pulled * (1.0 - gives / far);
        }
    }
}

// A held particle moves only along its plane: what a vector has along the plane's normal is taken out. O(held).
void keepOnPlanes(std::span<Vec3> vectorsInOut,
                  std::span<const HeldOnPlane> held) {
    for (const HeldOnPlane& each : held) {
        vectorsInOut[each.particle] = alongPlane(vectorsInOut[each.particle], each.normal);
    }
}

// The same of what is left of the equations: what is taken out is left to the plane, which holds against it. O(held).
void leaveToPlanes(std::span<Vec3> leftInOut,
                   std::span<HeldOnPlane> heldInOut) {
    for (HeldOnPlane& each : heldInOut) {
        Vec3& left = leftInOut[each.particle];
        const double along = dot(left, each.normal);
        each.left += along;
        left = left - each.normal * along;
    }
}

// What friction changes of the pulls when the particles move by `moves`. O(held).
void addChangeOfGrips(std::span<Vec3> changedInOut,
                      std::span<const Vec3> moves,
                      std::span<const HeldOnPlane> held) {
    for (const HeldOnPlane& each : held) {
        changedInOut[each.particle] = changedInOut[each.particle] + alongPlane(moves[each.particle], each.normal) * each.grip;
    }
}

// What is left of the equations, made into moves that are near the ones that would clear it: each particle by itself,
// and with the multigrid preconditioner also each node of each grid by itself, all added. O(particles) for each grid.
void precondition(StretchSolve& solve,
                  const PanelWork& work,
                  Preconditioner preconditioner) {
    const std::size_t count = solve.left.size();
    for (std::size_t k = 0; k < count; ++k) {
        solve.preconditioned[k] = solve.alone[k] * solve.left[k];
    }
    if (preconditioner != Preconditioner::Multigrid) {
        return;
    }
    if (solve.grids.empty()) {
        return;
    }
    // What is left is gathered at the nodes of the finest grid, and from each grid at the nodes of the next.
    for (PatternGrid& grid : solve.grids) {
        std::ranges::fill(grid.ofNode, Vec3{});
    }
    PatternGrid& finest = solve.grids.front();
    for (std::size_t k = 0; k < count; ++k) {
        for (std::size_t slot = 0; slot < 4; ++slot) {
            Vec3& node = finest.ofNode[finest.nodesOfParticle[k][slot]];
            node = node + solve.left[k] * static_cast<double>(finest.sharesOfParticle[k][slot]);
        }
    }
    for (std::size_t g = 1; g < solve.grids.size(); ++g) {
        PatternGrid& grid = solve.grids[g];
        const std::vector<Vec3>& finer = solve.grids[g - 1].ofNode;
        for (std::size_t n = 0; n < finer.size(); ++n) {
            for (std::size_t slot = 0; slot < 4; ++slot) {
                Vec3& node = grid.ofNode[grid.nodesOfFinerNode[n][slot]];
                node = node + finer[n] * static_cast<double>(grid.sharesOfFinerNode[n][slot]);
            }
        }
    }
    // From the coarsest grid back: each node's own move, and what the coarser grids move it by.
    for (std::size_t g = solve.grids.size(); g-- > 0;) {
        PatternGrid& grid = solve.grids[g];
        for (std::size_t n = 0; n < grid.ofNode.size(); ++n) {
            Vec3 moved = grid.easeOfNode[n] * grid.ofNode[n];
            if (g + 1 < solve.grids.size()) {
                const PatternGrid& coarser = solve.grids[g + 1];
                for (std::size_t slot = 0; slot < 4; ++slot) {
                    moved =
                        moved + coarser.ofNode[coarser.nodesOfFinerNode[n][slot]] * static_cast<double>(coarser.sharesOfFinerNode[n][slot]);
                }
            }
            grid.ofNode[n] = moved;
        }
    }
    for (std::size_t k = 0; k < count; ++k) {
        if (work.inverseMasses[k] > 0.0) {
            for (std::size_t slot = 0; slot < 4; ++slot) {
                solve.preconditioned[k] = solve.preconditioned[k] + finest.ofNode[finest.nodesOfParticle[k][slot]] *
                                                                        static_cast<double>(finest.sharesOfParticle[k][slot]);
            }
        }
    }
}

constexpr uint32_t byItself = std::numeric_limits<uint32_t>::max();  // PanelWork::sewnIn of a particle that is sewn to none

Symmetric3 operator+(const Symmetric3& a,
                     const Symmetric3& b) {
    return {a.xx + b.xx, a.xy + b.xy, a.xz + b.xz, a.yy + b.yy, a.yz + b.yz, a.zz + b.zz};
}

// Particles that shut stitches made one are one unknown of the equations: what the cloth of each panel asks of its
// own is added up, and each of them has the sum. O(sewn particles).
template <class Value>
void addUpOverSewn(std::span<PanelWork> works,
                   std::span<const std::vector<ParticleOfCloth>> sewn,
                   std::vector<Value> StretchSolve::* what) {
    for (const std::vector<ParticleOfCloth>& one : sewn) {
        Value sum{};
        for (const ParticleOfCloth each : one) {
            sum = sum + (works[each.panel].stretch.*what)[each.particle];
        }
        for (const ParticleOfCloth each : one) {
            (works[each.panel].stretch.*what)[each.particle] = sum;
        }
    }
}

// And they go as one: the weight and the air took each its own way, and they end where and as fast as what they
// weigh together does. One that nothing moves, a pinned one or one in a hand, has the others with it already.
// O(sewn particles).
void sewnGoAsOne(std::span<PanelMotion> motions,
                 std::span<const PanelWork> works,
                 std::span<const std::vector<ParticleOfCloth>> sewn) {
    for (const std::vector<ParticleOfCloth>& one : sewn) {
        if (one.empty() || works[one.front().panel].inverseMasses[one.front().particle] <= 0.0) {
            continue;
        }
        Vec3 at;
        Vec3 speed;
        double mass = 0.0;
        for (const ParticleOfCloth each : one) {
            const double its = works[each.panel].masses[each.particle];
            at = at + motions[each.panel].positions[each.particle] * its;
            speed = speed + motions[each.panel].velocities[each.particle] * its;
            mass += its;
        }
        for (const ParticleOfCloth each : one) {
            motions[each.panel].positions[each.particle] = at * (1.0 / mass);
            motions[each.panel].velocities[each.particle] = speed * (1.0 / mass);
        }
    }
}

// Where the thread of each open stitch runs as the part of the step begins. O(open stitches).
void lookAtStitches(std::span<OpenStitch> stitchesInOut,
                    std::span<const PanelWork> works,
                    std::span<const PanelMotion> motions) {
    for (OpenStitch& stitch : stitchesInOut) {
        const Vec3 b =
            stitch.bMoves ? works[stitch.b.panel].asPartBegan[stitch.b.particle] : motions[stitch.b.panel].positions[stitch.b.particle];
        const Vec3 between = works[stitch.a.panel].asPartBegan[stitch.a.particle] - b;
        stitch.apart = length(between);
        stitch.fromBToA = stitch.apart > 0.0 ? between * (1.0 / stitch.apart) : Vec3{};
    }
}

// A thread pulls as hard however long it is, so along itself it holds against no move. Across itself it does, as any
// thread under pull: by its pull over its length. A thread shorter than this is taken to be this long there, or two
// particles that are about to meet would be held as by a rod.
constexpr double shortestThread = 0.05_cm;

// The pull of the threads on what is left of the equations. O(open stitches).
void addPullOfStitches(std::span<PanelWork> works,
                       std::span<const OpenStitch> stitches,
                       double seamPull,
                       double seconds) {
    for (const OpenStitch& stitch : stitches) {
        const Vec3 pull = stitch.fromBToA * (seamPull * stitch.ofSeam * seconds * seconds);
        works[stitch.a.panel].stretch.left[stitch.a.particle] = works[stitch.a.panel].stretch.left[stitch.a.particle] - pull;
        if (stitch.bMoves) {
            works[stitch.b.panel].stretch.left[stitch.b.particle] = works[stitch.b.panel].stretch.left[stitch.b.particle] + pull;
        }
    }
}

// What the threads change of the pulls when the particles move by StretchSolve::direction, added to
// StretchSolve::changed. O(open stitches).
void addChangeOfStitches(std::span<PanelWork> works,
                         std::span<const OpenStitch> stitches,
                         double seamPull,
                         double seconds) {
    for (const OpenStitch& stitch : stitches) {
        PanelWork& a = works[stitch.a.panel];
        PanelWork& b = works[stitch.b.panel];
        const Vec3 apartBy = a.stretch.direction[stitch.a.particle] - (stitch.bMoves ? b.stretch.direction[stitch.b.particle] : Vec3{});
        const Vec3 across = apartBy - stitch.fromBToA * dot(apartBy, stitch.fromBToA);
        const Vec3 change = across * (seamPull * stitch.ofSeam * seconds * seconds / std::max(stitch.apart, shortestThread));
        if (a.inverseMasses[stitch.a.particle] > 0.0) {
            a.stretch.changed[stitch.a.particle] = a.stretch.changed[stitch.a.particle] + change;
        }
        if (stitch.bMoves && b.inverseMasses[stitch.b.particle] > 0.0) {
            b.stretch.changed[stitch.b.particle] = b.stretch.changed[stitch.b.particle] - change;
        }
    }
}

// And what holds a particle by itself against a move across its thread (particlesAlone). O(open stitches).
void addStitchesAlone(std::span<PanelWork> works,
                      std::span<const OpenStitch> stitches,
                      double seamPull,
                      double seconds) {
    for (const OpenStitch& stitch : stitches) {
        const double holds = seamPull * stitch.ofSeam * seconds * seconds / std::max(stitch.apart, shortestThread);
        for (const ParticleOfCloth each : {stitch.a, stitch.b}) {
            if (each == stitch.b && !stitch.bMoves) {
                continue;
            }
            Symmetric3& alone = works[each.panel].stretch.alone[each.particle];
            addEachWay(alone, holds);
            add(alone, stitch.fromBToA, -holds);
        }
    }
}

// Cloth keeps its lengths: the moves of all particles of the cloth that take every strain back as far as its fabric's
// stiffness lets it in `seconds`. These are XPBD's equations for the three strains of every triangle (along the warp,
// along the weft, sheared), with the compliance of the material's energy, 1 / (stiffness * area), written for the
// moves of the particles instead of the pulls of the constraints, and with the pull across a thread added.
// All of the cloth together, by conjugate gradients, because a pull has to go from one end of the cloth to the other
// in one step: taken one by one it goes only from a particle to the next, and stiff cloth comes out soft. All panels
// in one solve, because a seam carries a pull from one panel into the next: particles that are sewn are one unknown
// (addUpOverSewn), with the cloth of each panel in its own fabric, and an open stitch pulls on both its panels.
// It starts from the moves of the step before, and goes on until no particle is off by more than the tolerance.
// Each iteration is O(particles + triangles); it returns how many it took.
int keepLengths(std::span<const PanelMotion> motions,
                std::span<PanelWork> works,
                const ClothRestShape& restShape,
                std::span<const OpenStitch> stitches,
                std::span<const std::vector<ParticleOfCloth>> sewn,
                const SolverSettings& settings,
                double seconds) {
    const auto moves = [&](std::size_t i) { return restShape.panels[i].mobility == Mobility::Dynamic; };
    const std::size_t panels = works.size();
    for (std::size_t i = 0; i < panels; ++i) {
        if (!moves(i)) {
            continue;
        }
        const PanelMotion& motion = motions[i];
        PanelWork& work = works[i];
        StretchSolve& solve = work.stretch;
        // A particle on a plane is moved to it, and from there on only along it.
        for (HeldOnPlane& held : solve.onPlanes) {
            Vec3& move = solve.moves[held.particle];
            move = move + held.normal * (held.level - dot(held.normal, motion.positions[held.particle] + move));
            held.left = 0.0;
        }
        // What is left: the pulls of the cloth as the part begins, and what a particle's weight times its fall asks
        // for, less what the fall and the moves so far change of the pulls. A held particle's fall is the way its
        // hand takes it.
        for (std::size_t k = 0; k < solve.direction.size(); ++k) {
            solve.direction[k] = motion.positions[k] - work.asPartBegan[k] + solve.moves[k];
        }
        changeOfPulls(solve.changed, solve.direction, work, restShape.panels[i].mesh->triangles, seconds);
        addChangeOfGrips(solve.changed, solve.direction, solve.onPlanes);
    }
    addChangeOfStitches(works, stitches, settings.seamPull, seconds);
    for (std::size_t i = 0; i < panels; ++i) {
        if (!moves(i)) {
            continue;
        }
        const PanelMotion& motion = motions[i];
        PanelWork& work = works[i];
        StretchSolve& solve = work.stretch;
        const std::span<const std::array<uint32_t, 3>> triangles = restShape.panels[i].mesh->triangles;
        for (std::size_t k = 0; k < solve.left.size(); ++k) {
            solve.left[k] = (motion.positions[k] - work.asPartBegan[k]) * work.masses[k] - solve.changed[k];
        }
        for (const HeldOnPlane& held : solve.onPlanes) {
            solve.left[held.particle] =
                solve.left[held.particle] - alongPlane(work.asPartBegan[held.particle] - held.gripsAt, held.normal) * held.grip;
        }
        for (std::size_t t = 0; t < triangles.size(); ++t) {
            const StrainedTriangle& now = solve.strained[t];
            const StiffnessInAStep stiffness = stiffnessInAStep(work.stretchStiffness, work.trianglesAtRest[t].area, seconds);
            const double sheared = stiffness.shear * now.strain.shear;
            addToCorners(solve.left, triangles[t], work.trianglesAtRest[t],
                         (now.alongWarp * (stiffness.warp * now.strain.warp) + now.shearByWarp * sheared) * -1.0,
                         (now.alongWeft * (stiffness.weft * now.strain.weft) + now.shearByWeft * sheared) * -1.0);
        }
        // The fabric's damping holds against a turn since the part began: none yet, so it is in changeOfPulls alone.
        for (BentSide& side : solve.bent) {
            side.change = side.turn;
        }
        gatherMoments(solve.bent, work.bendsAtRest.triangles, &BentSide::change);
        for (std::size_t s = 0; s < solve.bent.size(); ++s) {
            addToParticles(solve.left, work.bendsAtRest.sides[s], solve.bent[s], -solve.bent[s].moment * seconds * seconds);
        }
    }
    addPullOfStitches(works, stitches, settings.seamPull, seconds);
    addUpOverSewn(works, sewn, &StretchSolve::left);
    for (std::size_t i = 0; i < panels; ++i) {
        if (!moves(i)) {
            continue;
        }
        PanelWork& work = works[i];
        StretchSolve& solve = work.stretch;
        for (std::size_t k = 0; k < solve.left.size(); ++k) {
            if (work.inverseMasses[k] <= 0.0) {
                solve.left[k] = {};
            }
        }
        leaveToPlanes(solve.left, solve.onPlanes);
        precondition(solve, work, settings.lengthPreconditioner);
    }
    addUpOverSewn(works, sewn, &StretchSolve::preconditioned);
    double offMost = 0.0;  // cm: how far what is left would take a particle
    double before = 0.0;
    // What is added up over the particles counts sewn ones once, and what is left at one is what all of them weigh.
    const auto lookAtWhatIsLeft = [&](double& alongOut) {
        offMost = 0.0;
        for (std::size_t i = 0; i < panels; ++i) {
            if (!moves(i)) {
                continue;
            }
            PanelWork& work = works[i];
            StretchSolve& solve = work.stretch;
            keepOnPlanes(solve.preconditioned, solve.onPlanes);
            for (std::size_t k = 0; k < solve.left.size(); ++k) {
                alongOut += dot(solve.left[k], solve.preconditioned[k]) * work.countsAs[k];
                const double eased = work.inverseMasses[k] * work.countsAs[k];
                offMost = std::max(offMost, dot(solve.left[k], solve.left[k]) * eased * eased);
            }
        }
    };
    lookAtWhatIsLeft(before);
    for (std::size_t i = 0; i < panels; ++i) {
        if (moves(i)) {
            std::ranges::copy(works[i].stretch.preconditioned, works[i].stretch.direction.begin());
        }
    }
    const double tolerance = settings.lengthTolerance * settings.lengthTolerance;
    int iterations = 0;
    while (offMost > tolerance && iterations < settings.mostLengthIterations && before > 0.0) {
        for (std::size_t i = 0; i < panels; ++i) {
            if (moves(i)) {
                StretchSolve& solve = works[i].stretch;
                changeOfPulls(solve.changed, solve.direction, works[i], restShape.panels[i].mesh->triangles, seconds);
                addChangeOfGrips(solve.changed, solve.direction, solve.onPlanes);
            }
        }
        addChangeOfStitches(works, stitches, settings.seamPull, seconds);
        addUpOverSewn(works, sewn, &StretchSolve::changed);
        double along = 0.0;
        for (std::size_t i = 0; i < panels; ++i) {
            if (moves(i)) {
                const PanelWork& work = works[i];
                for (std::size_t k = 0; k < work.stretch.direction.size(); ++k) {
                    along += dot(work.stretch.direction[k], work.stretch.changed[k]) * work.countsAs[k];
                }
            }
        }
        if (along <= 0.0) {
            break;
        }
        const double far = before / along;
        for (std::size_t i = 0; i < panels; ++i) {
            if (!moves(i)) {
                continue;
            }
            PanelWork& work = works[i];
            StretchSolve& solve = work.stretch;
            for (std::size_t k = 0; k < solve.left.size(); ++k) {
                solve.moves[k] = solve.moves[k] + solve.direction[k] * far;
                solve.left[k] = solve.left[k] - solve.changed[k] * far;
            }
            leaveToPlanes(solve.left, solve.onPlanes);
            precondition(solve, work, settings.lengthPreconditioner);
        }
        addUpOverSewn(works, sewn, &StretchSolve::preconditioned);
        double now = 0.0;
        lookAtWhatIsLeft(now);
        const double turn = now / before;
        for (std::size_t i = 0; i < panels; ++i) {
            if (moves(i)) {
                StretchSolve& solve = works[i].stretch;
                for (std::size_t k = 0; k < solve.direction.size(); ++k) {
                    solve.direction[k] = solve.preconditioned[k] + solve.direction[k] * turn;
                }
            }
        }
        before = now;
        ++iterations;
    }
    return iterations;
}

// What the solve of the lengths moves a particle by, its speed gains too. O(particles).
void moveBySolve(PanelMotion& motion,
                 std::span<const Vec3> moves,
                 double seconds) {
    for (std::size_t k = 0; k < moves.size(); ++k) {
        motion.positions[k] = motion.positions[k] + moves[k];
        motion.velocities[k] = motion.velocities[k] + moves[k] * (1.0 / seconds);
    }
}

struct Moved {
    double largestMove = 0.0_cm;
    bool finite = true;
    int smallSteps = 0;
    int lengthSolves = 0;
    int lengthIterations = 0;
    int lengthSolvesAtLimit = 0;
    std::size_t squeezed = 0;
    std::array<double, stepParts> milliseconds{};  // by StepPart; Rest is not filled here
};

double millisecondsSince(std::chrono::steady_clock::time_point& last) {
    const auto now = std::chrono::steady_clock::now();
    const double passed = std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
    return passed;
}

// Moves the particles of the cloth as their speed, their weight and the air take them in deltaTime, and keeps the
// cloth's lengths, with the particles that reach the floor or the avatar held on it, the sewn ones as one, and the
// open stitches pulling. It reads where they were (PanelWork::positionsBefore) and writes where they are: nothing is
// copied.
// Weight and air by the midpoint rule: what works on them is looked at where they are half a part on, which is exact
// to a thousandth of a fall. In each part of the step (SolverSettings::smallSteps) it goes
//   over the triangles twice for the air, where the particles are and where they are half a part on, and twice in each
//                                   iteration of the cloth's lengths (keepLengths),
//   over the particles three times: to half a part on, to the end, and by what the solve moves them; with the floor
//                                   or the avatar in reach twice more, for what they hold, and the lengths are solved
//                                   again each time that changes (SolverSettings::mostPlaneRounds).
Moved moveCloth(std::span<PanelMotion> motions,
                std::span<PanelWork> works,
                const ClothRestShape& restShape,
                std::span<OpenStitch> stitches,
                std::span<const std::vector<ParticleOfCloth>> sewn,
                const Environment& environment,
                const SolverSettings& settings,
                std::span<const ParticleOfCloth> inHand,
                Vec3 handAt) {
    const double deltaTime = settings.deltaTime;
    const Vec3 gravity = environment.gravity;
    const double floorLevel = environment.ground.height + environment.ground.clearance;
    const auto moves = [&](std::size_t i) { return restShape.panels[i].mobility == Mobility::Dynamic; };
    const std::size_t panels = works.size();
    // All panels go in the same parts and look for the floor alike: sewn particles of two panels are one.
    int parts = 1;
    double fastestSpeed = 0.0;
    double lowestHeight = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < panels; ++i) {
        if (moves(i)) {
            parts = std::max(parts, partsOfAStep(works[i].fastestSpeed, restShape.panels[i].mesh->weight, environment, settings));
            fastestSpeed = std::max(fastestSpeed, works[i].fastestSpeed);
            lowestHeight = std::min(lowestHeight, works[i].lowestHeight);
        }
    }
    const double part = deltaTime / parts;
    // No particle comes further in a step than twice the way of the fastest one that also falls freely.
    const double mostFall = 2.0 * (fastestSpeed + length(gravity) * deltaTime) * deltaTime;
    const bool floorInReach = environment.ground.enabled && lowestHeight - mostFall < floorLevel;
    const bool planesInReach =
        floorInReach || std::ranges::any_of(environment.colliders, [](const Collider& each) { return each.enabled && each.geometry; });
    Moved moved{.smallSteps = parts};
    auto clock = std::chrono::steady_clock::now();
    if (settings.lengthPreconditioner == Preconditioner::Multigrid) {
        // The grids are made ready once for all parts of the step: the threads turn little in a step.
        for (std::size_t i = 0; i < panels; ++i) {
            if (moves(i)) {
                PanelWork& work = works[i];
                const PanelMesh& mesh = *restShape.panels[i].mesh;
                strainTriangles(work.stretch.strained, work.trianglesAtRest, work.positionsBefore, mesh.triangles);
                for (PatternGrid& grid : work.stretch.grids) {
                    easeOfNodes(grid, work, mesh.triangles, part);
                }
            }
        }
    }
    for (int p = 0; p < parts; ++p) {
        for (std::size_t i = 0; i < panels; ++i) {
            if (!moves(i)) {
                continue;
            }
            PanelMotion& motion = motions[i];
            PanelWork& work = works[i];
            const PanelMesh& mesh = *restShape.panels[i].mesh;
            const std::size_t count = motion.positions.size();
            if (p > 0) {
                std::swap(motion.positions, work.positionsAsPartBegan);  // no copy
            }
            work.asPartBegan = p == 0 ? work.positionsBefore : work.positionsAsPartBegan;
            const std::span<const Vec3> from = work.asPartBegan;
            gatherAirPushes(work.airPushes, from, motion.velocities, mesh.triangles, environment.air);
            for (std::size_t k = 0; k < count; ++k) {
                work.midVelocities[k] =
                    motion.velocities[k] +
                    accelerationOf(gravity, work.airPushes[k], work.inverseMasses[k], motion.velocities[k], part / 2.0) * (part / 2.0);
                work.midPositions[k] = from[k] + motion.velocities[k] * (part / 2.0);
            }
            gatherAirPushes(work.airPushes, work.midPositions, work.midVelocities, mesh.triangles, environment.air);
            for (std::size_t k = 0; k < count; ++k) {
                motion.positions[k] = from[k] + work.midVelocities[k] * part;
                motion.velocities[k] =
                    motion.velocities[k] +
                    accelerationOf(gravity, work.airPushes[k], work.inverseMasses[k], work.midVelocities[k], part) * part;
            }
        }
        // The hand goes its way evenly through the step, as far in each part as in any other: all of it in the first
        // part would be a jerk at several times its speed, which throws the cloth.
        for (const ParticleOfCloth held : inHand) {
            const Vec3 began = works[held.panel].positionsBefore[held.particle];
            motions[held.panel].positions[held.particle] = began + (handAt - began) * (static_cast<double>(p + 1) / parts);
        }
        sewnGoAsOne(motions, works, sewn);
        moved.milliseconds[static_cast<std::size_t>(StepPart::WeightAndAir)] += millisecondsSince(clock);
        for (std::size_t i = 0; i < panels; ++i) {
            if (!moves(i)) {
                continue;
            }
            PanelWork& work = works[i];
            if (planesInReach) {
                const bool someAreUnder = findNearestPlanes(work.stretch.nearestPlanes, work.asPartBegan, environment, floorInReach,
                                                            mostFall, settings.lengthTolerance);
                work.someAreUnder = p == 0 ? someAreUnder : work.someAreUnder;
                heldFollowPlanes(work.stretch.onPlanes, work.stretch.nearestPlanes);
            } else {
                work.stretch.onPlanes.clear();
            }
        }
        if (planesInReach) {
            for (const ParticleOfCloth held : inHand) {
                Vec3& position = motions[held.panel].positions[held.particle];
                position = keptOutByPlane(position, works[held.panel].stretch.nearestPlanes[held.particle]);
            }
        }
        moved.milliseconds[static_cast<std::size_t>(StepPart::Ground)] += millisecondsSince(clock);
        lookAtStitches(stitches, works, motions);
        moved.milliseconds[static_cast<std::size_t>(StepPart::Sewing)] += millisecondsSince(clock);
        // The cloth is looked at where it is as the part begins, not where its weight alone would take it: there its
        // pulls are known, and cloth that hangs at rest is in balance exactly, however long the part is. Where it would
        // fall to, the cloth beside a held particle is strained by the whole fall, far from anything the equations are
        // right for.
        // TODO(refactor/solver): the threads are not damped yet. Damped as the bends are, the solve of a large cloth
        // needs 260 iterations where it has 50, and the cloth never rests; it waits for a solve that ends sooner.
        for (std::size_t i = 0; i < panels; ++i) {
            if (moves(i)) {
                PanelWork& work = works[i];
                const PanelMesh& mesh = *restShape.panels[i].mesh;
                strainTriangles(work.stretch.strained, work.trianglesAtRest, work.asPartBegan, mesh.triangles);
                bendSides(work.stretch.bent, motions[i].turns, work.bendsAtRest.sides, work.asPartBegan);
                particlesAlone(work.stretch.alone, work, mesh.triangles, part);
            }
        }
        addStitchesAlone(works, stitches, settings.seamPull, part);
        addUpOverSewn(works, sewn, &StretchSolve::alone);
        for (std::size_t i = 0; i < panels; ++i) {
            if (moves(i)) {
                for (Symmetric3& each : works[i].stretch.alone) {
                    each = inverseOf(each);
                }
            }
        }
        for (int round = 0; round < settings.mostPlaneRounds; ++round) {
            const int iterations = keepLengths(motions, works, restShape, stitches, sewn, settings, part);
            ++moved.lengthSolves;
            moved.lengthIterations += iterations;
            moved.lengthSolvesAtLimit += iterations >= settings.mostLengthIterations ? 1 : 0;
            moved.milliseconds[static_cast<std::size_t>(StepPart::Lengths)] += millisecondsSince(clock);
            bool others = false;
            for (std::size_t i = 0; i < panels; ++i) {
                if (!moves(i)) {
                    continue;
                }
                PanelWork& work = works[i];
                std::vector<HeldOnPlane>& held = work.stretch.onPlanes;
                const bool letGo = planesLetGo(held, work.stretch.alone, settings.lengthTolerance);
                const bool gripped = gripsChange(held, motions[i].positions, work.stretch.moves, work.inverseMasses, work.countsAs,
                                                 restShape.panels[i].mesh->friction, settings.gripGives, settings.lengthTolerance);
                const bool more = planesInReach && planesHoldMore(held, work.stretch.nearestPlanes, motions[i].positions,
                                                                  work.stretch.moves, work.inverseMasses, settings.lengthTolerance);
                others = others || letGo || gripped || more;
            }
            moved.milliseconds[static_cast<std::size_t>(StepPart::Ground)] += millisecondsSince(clock);
            if (!others) {
                break;
            }
        }
        for (std::size_t i = 0; i < panels; ++i) {
            if (moves(i)) {
                moveBySolve(motions[i], works[i].stretch.moves, part);
                gripsFollow(works[i].stretch.onPlanes, motions[i].positions, settings.gripGives);
            }
        }
        moved.milliseconds[static_cast<std::size_t>(StepPart::Lengths)] += millisecondsSince(clock);
    }
    double largestSquared = 0.0;
    double sum = 0.0;  // not finite if a position is not
    for (std::size_t i = 0; i < panels; ++i) {
        if (!moves(i)) {
            continue;
        }
        PanelMotion& motion = motions[i];
        PanelWork& work = works[i];
        const std::size_t count = motion.positions.size();
        double fastestSquared = 0.0;
        double lowest = std::numeric_limits<double>::infinity();
        for (std::size_t k = 0; k < count; ++k) {
            const Vec3 position = motion.positions[k];
            fastestSquared = std::max(fastestSquared, dot(motion.velocities[k], motion.velocities[k]));
            const Vec3 inTheStep = position - work.positionsBefore[k];
            largestSquared = std::max(largestSquared, dot(inTheStep, inTheStep));
            sum += position.x + position.y + position.z;
            lowest = std::min(lowest, position.y);
        }
        motion.pressedOn.assign(count, 0.0F);
        motion.squeezed.assign(count, 0);
        for (const HeldOnPlane& held : work.stretch.onPlanes) {
            // What is left along the normal is the push times part²; a particle's share of the cloth is its mass by the
            // fabric's weight, which is in g/m²; 1 Pa is 10 dyn/cm². Sewn particles are pressed on as one.
            const double push =
                (held.squeezed ? std::abs(held.left) : std::max(0.0, -held.left)) * work.countsAs[held.particle] / (part * part);
            motion.pressedOn[held.particle] =
                static_cast<float>(push * restShape.panels[i].mesh->weight * 1e-4 / work.masses[held.particle] * 0.1);
            motion.squeezed[held.particle] = held.squeezed ? 1 : 0;
            moved.squeezed += held.squeezed ? 1 : 0;
        }
        work.lowestHeight = lowest;
        work.fastestSpeed = std::sqrt(fastestSquared);
    }
    moved.largestMove = std::sqrt(largestSquared);
    moved.finite = std::isfinite(sum);
    return moved;
}

// Nothing moves the particle from now on: the solve of the lengths leaves it out, and what the solve moved it by in the
// step before, which it starts from, is forgotten with it. O(1).
void holdStill(PanelWork& work,
               uint32_t particle) {
    work.inverseMasses[particle] = 0.0;
    work.stretch.moves[particle] = {};
}

}  // namespace

std::string_view nameOf(StepPart part) {
    switch (part) {
    case StepPart::WeightAndAir: return "Weight and air";
    case StepPart::Lengths: return "Lengths and bends";
    case StepPart::Ground: return "Floor and avatar";
    case StepPart::Repair: return "Repair: cloth out of the floor and the avatar";
    case StepPart::Rest: return "Rest of the step";
    }
    return {};
}

const PanelRestShape* ClothRestShape::find(PanelId id) const {
    const auto found = std::ranges::find(panels, id, &PanelRestShape::id);
    return found == panels.end() ? nullptr : &*found;
}

ClothMotion arranged(const ClothRestShape& restShape) {
    std::vector<const PanelMesh*> meshes;
    std::vector<Arrangement> arrangements;
    std::vector<int> wearOrders;
    for (const PanelRestShape& panel : restShape.panels) {
        meshes.push_back(panel.mesh.get());
        arrangements.push_back(panel.arrangement);
        wearOrders.push_back(panel.wearOrder);
    }
    std::vector<std::vector<Vec3>> positions = sim::arranged(meshes, arrangements, wearOrders, restShape.stitches);
    ClothMotion state;
    state.panels.reserve(restShape.panels.size());
    for (std::size_t i = 0; i < restShape.panels.size(); ++i) {
        const std::size_t particles = positions[i].size();
        state.panels.push_back(
            {.id = restShape.panels[i].id, .positions = std::move(positions[i]), .velocities = std::vector<Vec3>(particles)});
    }
    return state;
}

namespace {

// A panel's cloth as it was, to take a spot of the flat panel from.
struct ClothBefore {
    const PanelRestShape* panel = nullptr;
    const PanelMotion* state = nullptr;
    std::optional<sim::Locator> locator{};  // made when first asked

    const sim::Locator& located() {
        if (!locator) {
            locator.emplace(*panel->mesh);
        }
        return *locator;
    }
};

// The panel's cloth on other particles: each one goes where its spot of the flat panel hung, and moves as that did.
// A spot the panel did not have is taken from another piece of the same whole (a cut switched off or on), or carried
// on beyond the outline.
PanelMotion carriedOver(const PanelRestShape& panel,
                        const std::vector<bool>& sewn,
                        std::optional<ClothBefore> was,
                        std::vector<ClothBefore>& pieces) {
    const PanelMesh& mesh = *panel.mesh;
    PanelMotion next{
        .id = panel.id, .positions = std::vector<Vec3>(mesh.points.size()), .velocities = std::vector<Vec3>(mesh.points.size())};
    std::vector<sim::Spot> spots;
    if (was) {
        spots = sim::spotsBefore(mesh, sewn, *was->panel->mesh);
    } else {
        for (const Vec2 point : mesh.points) {
            spots.push_back({point});
        }
    }
    const bool moved = was && was->panel->arrangement != panel.arrangement;
    const sim::Motion motion = moved ? sim::Motion{.before = was->panel->arrangement, .after = panel.arrangement} : sim::Motion{};
    // A new wrap bends the panel itself, which no motion through space does: each particle goes where the new
    // arrangement puts its spot, plus how far it hung from where the old arrangement put it.
    std::vector<Vec3> arrangedBefore, arrangedNow;
    if (moved && motion.before.wrap != motion.after.wrap) {
        arrangedBefore = sim::arrangedPanel(motion.before, *was->panel->mesh);
        arrangedNow = sim::arrangedPanel(motion.after, mesh);
    }
    std::vector<Vec3> front;  // which way the cloth before faces, worked out when first asked
    for (std::size_t i = 0; i < mesh.points.size(); ++i) {
        const Vec2 spot = spots[i].at;
        sim::Locator::Found found;
        ClothBefore* from = was ? &*was : nullptr;
        if (from) {
            found = from->located().find(spot);
        }
        if (!from || !found.inside) {
            // In the piece that has it; with no cloth of its own, beyond the last piece's if none has it.
            for (std::size_t k = 0; k < pieces.size(); ++k) {
                const sim::Locator::Found of = pieces[k].located().find(spot);
                if (!of.inside && (was || k + 1 < pieces.size())) {
                    continue;
                }
                found = of;
                from = &pieces[k];
                break;
            }
        }
        const std::optional<sim::Locator::Beyond> beyond = found.inside ? std::nullopt : std::optional(from->located().beyond(found, spot));
        const auto there = [&](const Vec3* values) { return beyond ? beyond->blend(values) : found.blend(values); };
        Vec3 position = there(from->state->positions.data());
        if (spots[i].above != 0.0 && was && from == &*was) {
            if (front.empty()) {
                const PanelMesh* const before = was->panel->mesh.get();
                front = sim::clothNormals({&before, 1}, {}, {std::span<const Vec3>(was->state->positions)}).front();
            }
            position = position + normalized(found.blend(front.data())) * spots[i].above;
        }
        Vec3 velocity = there(from->state->velocities.data());
        if (moved && arrangedBefore.empty()) {
            position = motion(position);
            velocity = motion.turned(velocity);
        } else if (moved) {
            position = arrangedNow[i] + motion.turned(position - there(arrangedBefore.data()));
            velocity = motion.turned(velocity);
        }
        next.positions[i] = position;
        next.velocities[i] = velocity;
    }
    return next;
}

}  // namespace

ClothMotion transferMotion(const ClothRestShape& before,
                           const ClothMotion& state,
                           const ClothRestShape& after) {
    if (!state.draped()) {
        return arranged(after);
    }
    const auto clothOf = [&](const PanelRestShape& panel) -> std::optional<ClothBefore> {
        const auto had = std::ranges::find(state.panels, panel.id, &PanelMotion::id);
        if (had == state.panels.end() || had->positions.empty()) {
            return std::nullopt;
        }
        return ClothBefore{.panel = &panel, .state = &*had};
    };
    std::vector<std::vector<bool>> sewn;
    for (const PanelRestShape& panel : after.panels) {
        sewn.emplace_back(panel.mesh->points.size());
    }
    for (const Stitch& stitch : after.stitches) {
        sewn[stitch.panelA][stitch.pointA] = sewn[stitch.panelB][stitch.pointB] = true;
    }
    ClothMotion next{.seconds = state.seconds};
    std::optional<ClothMotion> flat;  // worked out only for a panel that needs it
    for (std::size_t i = 0; i < after.panels.size(); ++i) {
        const PanelRestShape& panel = after.panels[i];
        const PanelRestShape* const same = before.find(panel.id);
        std::optional<ClothBefore> was = same ? clothOf(*same) : std::nullopt;
        if (was && was->panel->arrangement == panel.arrangement && sameParticles(*was->panel->mesh, *panel.mesh)) {
            next.panels.push_back(*was->state);
            continue;
        }
        // The other pieces of its whole. A panel that was moved is carried by itself.
        std::vector<ClothBefore> pieces;
        if (!was || was->panel->arrangement == panel.arrangement) {
            for (const PanelRestShape& other : before.panels) {
                if (other.id != panel.id && other.mesh->whole == panel.mesh->whole) {
                    if (std::optional<ClothBefore> piece = clothOf(other)) {
                        pieces.push_back(std::move(*piece));
                    }
                }
            }
        }
        // TODO(refactor/solver): a panel that has no cloth for now keeps what it had until it has some again.
        if ((!was && pieces.empty()) || panel.mesh->triangles.empty()) {
            if (!flat) {
                flat = arranged(after);
            }
            next.panels.push_back(std::move(flat->panels[i]));  // new cloth, where it is arranged
            continue;
        }
        next.panels.push_back(carriedOver(panel, sewn[i], std::move(was), pieces));
    }
    return next;
}

std::vector<std::span<const Vec3>> positionsOf(const ClothMotion& state) {
    std::vector<std::span<const Vec3>> positions;
    positions.reserve(state.panels.size());
    for (const PanelMotion& panel : state.panels) {
        positions.emplace_back(panel.positions);
    }
    return positions;
}

void SimulationWorld::apply(Scene next) {
    if (next.restShape != m_scene.restShape) {
        m_motion = transferMotion(*m_scene.restShape, m_motion, *next.restShape);
        m_pins.clear();
        if (m_grab && !next.restShape->find(m_grab->panel)) {
            m_grab.reset();
        }
        m_scene = std::move(next);
        prepare();
    } else {
        m_scene = std::move(next);
    }
}

void SimulationWorld::restore(Scene next,
                              const Shared<ClothSnapshot>& source) {
    m_grab.reset();
    m_pins.clear();
    if (source && source->restShape == next.restShape) {
        m_motion = source->motion;
    } else {
        m_motion = source ? transferMotion(*source->restShape, source->motion, *next.restShape) : arranged(*next.restShape);
    }
    m_scene = std::move(next);
    prepare();
}

void SimulationWorld::resetAll() {
    m_grab.reset();
    m_pins.clear();
    m_motion = arranged(*m_scene.restShape);
    prepare();
}

void SimulationWorld::resetPanels(std::span<const PanelId> panels) {
    ClothMotion flat = arranged(*m_scene.restShape);
    for (std::size_t i = 0; i < m_motion.panels.size(); ++i) {
        if (std::ranges::contains(panels, m_motion.panels[i].id)) {
            m_motion.panels[i] = std::move(flat.panels[i]);
            std::ranges::fill(m_work[i].stretch.moves, Vec3{});  // the solve starts from none: the cloth was laid anew
        }
    }
}

void SimulationWorld::beginGrab(const Grab& grab) {
    // The particle nearest to where the cloth was taken goes with the hand. Found once, here, not in every step.
    if (m_scene.restShape->find(grab.panel)) {
        letOutOfHand();
        m_grab = grab;
        takeInHand();
    }
}

// O(particles of the panel), when the hand takes hold and when the cloth is another, never in a step.
void SimulationWorld::takeInHand() {
    const PanelRestShape* const panel = m_scene.restShape->find(m_grab->panel);
    const auto nearest =
        std::ranges::min_element(panel->mesh->points, {}, [&](Vec2 point) { return length(point - m_grab->materialPoint); });
    m_grabbedParticle = static_cast<uint32_t>(nearest - panel->mesh->points.begin());
    PanelWork& work = m_work[static_cast<std::size_t>(panel - m_scene.restShape->panels.data())];
    m_grabbedInverseMass = work.inverseMasses[*m_grabbedParticle];
    holdStill(work, *m_grabbedParticle);
}

void SimulationWorld::letOutOfHand() {
    const PanelRestShape* const panel = m_grab ? m_scene.restShape->find(m_grab->panel) : nullptr;
    if (panel && m_grabbedParticle) {
        m_work[static_cast<std::size_t>(panel - m_scene.restShape->panels.data())].inverseMasses[*m_grabbedParticle] = m_grabbedInverseMass;
    }
    m_grab.reset();
    m_grabbedParticle.reset();
}

void SimulationWorld::moveGrab(Vec3 target) {
    if (m_grab) {
        m_grab->target = target;
    }
}

void SimulationWorld::endGrab() { letOutOfHand(); }

void SimulationWorld::pin(const Pin& pin) {
    const PanelRestShape* const panel = m_scene.restShape->find(pin.panel);
    if (panel && pin.particle < panel->mesh->points.size() && !std::ranges::contains(m_pins, pin)) {
        m_pins.push_back(pin);
        const auto index = static_cast<std::size_t>(panel - m_scene.restShape->panels.data());
        holdStill(m_work[index], pin.particle);
        m_bendsKnowThePins = false;
        m_motion.panels[index].velocities[pin.particle] = {};
        if (m_grab && m_grab->panel == pin.panel && m_grabbedParticle == pin.particle) {
            m_grabbedInverseMass = 0.0;  // it stays where it is when the hand lets go
        }
    }
}

// What a step needs and does not make itself: the memory it works in, what each particle weighs, and which are pinned.
// O(particles + triangles), when the cloth is another or is put back (apply, restore, resetAll), never in a step.
void SimulationWorld::prepare() {
    constexpr double gPerCm2 = 1e-4;  // of a g/m²
    m_work.resize(m_motion.panels.size());
    for (std::size_t i = 0; i < m_motion.panels.size(); ++i) {
        const PanelMesh& mesh = *m_scene.restShape->panels[i].mesh;
        PanelMotion& motion = m_motion.panels[i];
        PanelWork& work = m_work[i];
        const std::size_t count = motion.positions.size();
        work.positionsBefore.resize(count);
        work.positionsAsPartBegan.resize(count);
        work.midPositions.resize(count);
        work.midVelocities.resize(count);
        work.airPushes.resize(count);
        work.stretchStiffness = stretchStiffnessOf(mesh);
        work.dampingTime = dampingTimeOf(mesh);
        work.trianglesAtRest = trianglesAtRest(mesh);
        work.stretch.strained.resize(mesh.triangles.size());

        layGrids(work.stretch.grids, mesh);
        for (std::vector<Vec3>* const each :
             {&work.stretch.left, &work.stretch.preconditioned, &work.stretch.direction, &work.stretch.changed}) {
            each->resize(count);
        }
        work.stretch.moves.assign(count, Vec3{});
        work.stretch.onPlanes.clear();
        work.stretch.onPlanes.reserve(count);
        work.stretch.nearestPlanes.assign(count, {});
        work.lowestHeight = -std::numeric_limits<double>::infinity();
        work.someAreUnder = true;
        work.stretch.alone.resize(count);
        // g of cloth at each particle: a third of every triangle it is a corner of.
        work.masses.resize(count);
        work.inverseMasses.assign(count, 0.0);
        for (const auto& [a, b, c] : mesh.triangles) {
            const double third =
                std::abs(cross(mesh.points[b] - mesh.points[a], mesh.points[c] - mesh.points[a])) / 6.0 * mesh.weight * gPerCm2;
            work.inverseMasses[a] += third, work.inverseMasses[b] += third, work.inverseMasses[c] += third;
        }
        double fastestSquared = 0.0;
        for (std::size_t k = 0; k < count; ++k) {
            work.masses[k] = work.inverseMasses[k];
            work.inverseMasses[k] = work.inverseMasses[k] > 0.0 ? 1.0 / work.inverseMasses[k] : 0.0;
            fastestSquared = std::max(fastestSquared, dot(motion.velocities[k], motion.velocities[k]));
        }
        work.fastestSpeed = std::sqrt(fastestSquared);
        for (const Pin& pin : m_pins) {
            if (pin.panel == motion.id) {
                work.inverseMasses[pin.particle] = 0.0;
                motion.velocities[pin.particle] = {};
            }
        }
    }
    prepareBends();
    if (m_grab) {
        takeInHand();
    }
}

// What the cloth holds against bending, which is another beside pinned cloth. O(triangles), and it asks for memory:
// before the first step, and before the first step after a pin was added.
void SimulationWorld::prepareBends() {
    for (std::size_t i = 0; i < m_motion.panels.size(); ++i) {
        const PanelMesh& mesh = *m_scene.restShape->panels[i].mesh;
        PanelWork& work = m_work[i];
        std::vector<bool> held(mesh.points.size(), false);
        for (const Pin& pin : m_pins) {
            if (pin.panel == m_motion.panels[i].id) {
                held[pin.particle] = true;
            }
        }
        work.bendsAtRest = bendsAtRest(mesh, held);
        work.stretch.bent.resize(work.bendsAtRest.sides.size());
        work.stiffnessOfSideAlone.assign(work.bendsAtRest.sides.size(), 0.0);
        for (const TriangleBendAtRest& triangle : work.bendsAtRest.triangles) {
            constexpr std::array<std::size_t, 3> ofItself{0, 3, 5};
            for (std::size_t side = 0; side < 3; ++side) {
                if (triangle.sides[side] != TriangleBendAtRest::noSide) {
                    work.stiffnessOfSideAlone[triangle.sides[side]] += triangle.stiffness[ofItself[side]];
                }
            }
        }
    }
    m_bendsKnowThePins = true;
}

// TODO(refactor/solver): the parts of the solver come into step(), each with its physics rating. Until then cloth
// falls through the air to the ground, keeps its lengths and bends: no avatar, no seam, no cloth against cloth, and
// friction on the floor alone.
// O(particles + triangles) of the panels that move. It asks for no memory and copies no particle data.
Diagnostics SimulationWorld::step(const SolverSettings& settings) {
    if (empty()) {
        return {};
    }
    if (!m_bendsKnowThePins) {
        prepareBends();
    }
    const auto began = std::chrono::steady_clock::now();
    Diagnostics diagnostics;
    for (std::size_t i = 0; i < m_motion.panels.size(); ++i) {
        const PanelRestShape& restShape = m_scene.restShape->panels[i];
        if (restShape.mobility != Mobility::Dynamic) {
            continue;
        }
        PanelMotion& motion = m_motion.panels[i];
        PanelWork& work = m_work[i];
        if (motion.turns.size() != work.bendsAtRest.sides.size()) {
            motion.turns = turnsSeenFirst(work.bendsAtRest.sides, motion.positions);
        }
        if (work.someAreUnder) {
            auto clock = std::chrono::steady_clock::now();
            diagnostics.broughtOut += bringOut(motion.positions, work.inverseMasses, restShape.mesh->triangles, m_scene.environment,
                                               settings.comesOutAt * settings.deltaTime, settings.lengthTolerance);
            diagnostics.milliseconds[static_cast<std::size_t>(StepPart::Repair)] += millisecondsSince(clock);
        }
        std::swap(motion.positions, work.positionsBefore);  // no copy: where the particles are becomes where they were
        // The hand: the particle it took goes to where the hand is, and the cloth follows it. O(1).
        std::optional<LedByHand> led;
        if (m_grab && m_grab->panel == motion.id) {
            led = LedByHand{*m_grabbedParticle, m_grab->target};
            motion.velocities[*m_grabbedParticle] = {};
        }
        const Moved moved = moveParticles(motion, work, *restShape.mesh, m_scene.environment, settings, led);
        diagnostics.largestMove = std::max(diagnostics.largestMove, moved.largestMove);
        diagnostics.finite = diagnostics.finite && moved.finite;
        diagnostics.lengthSolves += moved.lengthSolves;
        diagnostics.lengthIterations += moved.lengthIterations;
        diagnostics.lengthSolvesAtLimit += moved.lengthSolvesAtLimit;
        diagnostics.squeezed += moved.squeezed;
        diagnostics.smallSteps = std::max(diagnostics.smallSteps, moved.smallSteps);
        diagnostics.particles += motion.positions.size();
        for (std::size_t part = 0; part < stepParts; ++part) {
            diagnostics.milliseconds[part] += moved.milliseconds[part];
        }
    }
    m_motion.seconds += settings.deltaTime;
    diagnostics.seconds = m_motion.seconds;
    const double whole = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    diagnostics.milliseconds[static_cast<std::size_t>(StepPart::Rest)] = std::max(0.0, whole - diagnostics.whole());
    return diagnostics;
}

Shared<ClothSnapshot> SimulationWorld::snapshot() const {
    return empty() ? nullptr : std::make_shared<const ClothSnapshot>(m_scene.restShape, m_motion);
}

}  // namespace twintailor::cloth
