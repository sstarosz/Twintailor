#include "twintailor/cloth/SimulationWorld.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <optional>
#include <ranges>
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

constexpr double stiffest = 1e10;  // dyn/cm: what a fabric that does not give at all is taken as

// Every triangle where the particles are now, and what it holds in a part of a step of `seconds`. O(triangles).
void strainTriangles(JoinedPanels& cloth,
                     std::span<const Vec3> positions,
                     double seconds) {
    std::vector<StrainedTriangle>& strained = cloth.stretch.strained;
    for (std::size_t t = 0; t < cloth.triangles.size(); ++t) {
        const auto& [a, b, c] = cloth.triangles[t];
        const TriangleAtRest& rest = cloth.trianglesAtRest[t];
        const Threads threads = threadsOf(rest, positions[a], positions[b], positions[c]);
        const double warp = length(threads.warp);
        const double weft = length(threads.weft);
        if (rest.area <= 0.0 || warp <= 0.0 || weft <= 0.0) {
            strained[t] = {};  // no cloth: nothing to keep
            continue;
        }
        const Vec3 alongWarp = threads.warp * (1.0 / warp);
        const Vec3 alongWeft = threads.weft * (1.0 / weft);
        const double sine = dot(alongWarp, alongWeft);
        // TODO(refactor/solver): cloth that does not give at all (a stretch of 0 %) is taken as a thousand times as stiff
        // as cotton: the equations of particle moves have no place for infinitely stiff.
        const StretchStiffness& stiffness = cloth.panels[cloth.panelOfTriangle[t]].stretchStiffness;
        const double by = rest.area * seconds * seconds;
        const double holdsWarp = std::min(stiffness.warp, stiffest) * by;
        const double holdsWeft = std::min(stiffness.weft, stiffest) * by;
        strained[t] = {.alongWarp = alongWarp,
                       .alongWeft = alongWeft,
                       .shearByWarp = (alongWeft - alongWarp * sine) * (1.0 / warp),
                       .shearByWeft = (alongWarp - alongWeft * sine) * (1.0 / weft),
                       .strain = {warp - 1.0, weft - 1.0, sine},
                       .warp = holdsWarp,
                       .weft = holdsWeft,
                       .shear = std::min(stiffness.shear, stiffest) * by,
                       .acrossWarp = holdsWarp * std::max(warp - 1.0, 0.0) / warp,
                       .acrossWeft = holdsWeft * std::max(weft - 1.0, 0.0) / weft};
    }
}

// How far every side is turned from how it was cut, where the particles are now, and how its turn
// grows as they move. Where the particles are says a turn only up to a whole one round: a side goes on from the turn it
// had (`turnsInOut`, the drape's), by the shorter way, and writes the new one there. O(sides).
void bendSides(std::span<BentSide> bentOut,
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
            bentOut[s] = {.turn = turnsInOut[s]};  // a triangle with no area turns nothing, and its side stays as it was turned
            continue;
        }
        const double along = std::sqrt(along2);
        const double seen = std::atan2(dot(cross(ofRight, ofLeft), side) / along, dot(ofRight, ofLeft)) - rest.turn;
        const double turn = turnsInOut[s] + std::remainder(seen - turnsInOut[s], 2.0 * std::numbers::pi);
        turnsInOut[s] = turn;
        // A far corner moved along its triangle's normal by its height over the side turns the triangle by 1; the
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

// The same of one side of cloth that is looked at for the first time: it goes on from cloth laid flat. Cloth does not go
// through itself, so a side is turned no further than shut, either way, and the shorter way from flat is the way it went.
// Shut, the two ways look alike but for rounding: then it is shut the way it was cut to fold. O(1).
double turnSeenFirst(const SideAtRest& rest,
                     std::span<const Vec3> positions) {
    constexpr double rounding = 1e-6_rad;
    double turn = rest.turn == 0.0 ? 0.0 : std::copysign(rounding, rest.turn) - rest.turn;
    BentSide bent;
    bendSides({&bent, 1}, {&turn, 1}, {&rest, 1}, positions);
    return turn;
}

// What the triangles hold against the turns of their sides, gathered at each side. O(sides + triangles).
void gatherMoments(std::vector<BentSide>& bent,
                   std::span<const TriangleBendAtRest> triangles) {
    for (BentSide& side : bent) {
        side.moment = 0.0;
    }
    for (const TriangleBendAtRest& triangle : triangles) {
        const auto& k = triangle.stiffness;
        std::array<double, 3> by{};
        for (std::size_t i = 0; i < 3; ++i) {
            by[i] = triangle.sides[i] == TriangleBendAtRest::noSide ? 0.0 : bent[triangle.sides[i]].turn;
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

// What the thread of an open stitch holds against its end b moving away from its end a by `apartBy`, on b: less than
// nothing towards a. In dyn. O(1).
Vec3 threadHolds(const OpenStitch& stitch,
                 Vec3 apartBy) {
    const Vec3 along = stitch.fromAToB * dot(stitch.fromAToB, apartBy);
    return along * stitch.holdsAlong + (apartBy - along) * stitch.holdsAcross;
}

// Whether a side of a triangle does not end at its own corners (PullTable::OfTriangle::beforeShut). O(1).
bool isBeforeShut(const JoinedPanels& cloth,
                  uint32_t triangle) {
    const std::array<uint32_t, 3>& corners = cloth.triangles[triangle];
    const std::array<uint32_t, 3>& sides = cloth.bendsAtRest.triangles[triangle].sides;
    for (std::size_t i = 0; i < 3; ++i) {
        if (sides[i] == TriangleBendAtRest::noSide) {
            continue;
        }
        const SideAtRest& side = cloth.bendsAtRest.sides[sides[i]];
        const uint32_t from = corners[i];
        const uint32_t to = corners[(i + 1) % 3];
        const uint32_t across = corners[(i + 2) % 3];
        if (std::minmax(side.a, side.b) != std::minmax(from, to) || (side.left != across && side.right != across)) {
            return true;
        }
    }
    return false;
}

// The pairs of particles that pull at each other through a triangle. `each(first, second, where)` is told of every one, with
// its place in PullTable::OfTriangle::pairs; of a triangle beside a seam that bends before it is shut also of those with
// the ends of the seam's side, which have none. O(1).
constexpr std::size_t noPlace = 15;

template <class Each>
void pairsOfTriangle(const JoinedPanels& cloth,
                     uint32_t triangle,
                     const Each& each) {
    constexpr std::array<std::array<std::size_t, 2>, 3> twoOf{{{0, 1}, {1, 2}, {2, 0}}};
    const std::array<uint32_t, 3>& corners = cloth.triangles[triangle];
    for (std::size_t two = 0; two < 3; ++two) {
        each(corners[twoOf[two][0]], corners[twoOf[two][1]], two);
    }
    const std::array<uint32_t, 3>& sides = cloth.bendsAtRest.triangles[triangle].sides;
    if (isBeforeShut(cloth, triangle)) {
        for (std::size_t i = 0; i < 3; ++i) {
            for (std::size_t j = i; j < 3; ++j) {
                if (sides[i] == TriangleBendAtRest::noSide || sides[j] == TriangleBendAtRest::noSide) {
                    continue;
                }
                const SideAtRest& one = cloth.bendsAtRest.sides[sides[i]];
                const SideAtRest& other = cloth.bendsAtRest.sides[sides[j]];
                for (const uint32_t first : {one.a, one.b, one.left, one.right}) {
                    for (const uint32_t second : {other.a, other.b, other.left, other.right}) {
                        each(first, second, noPlace);
                    }
                }
            }
        }
        return;
    }
    std::array<uint32_t, 3> beyond{};
    for (std::size_t i = 0; i < 3; ++i) {
        if (sides[i] == TriangleBendAtRest::noSide) {
            continue;
        }
        const SideAtRest& side = cloth.bendsAtRest.sides[sides[i]];
        beyond[i] = side.left == corners[(i + 2) % 3] ? side.right : side.left;
        for (std::size_t corner = 0; corner < 3; ++corner) {
            each(beyond[i], corners[corner], 3 + 3 * i + corner);
        }
    }
    for (std::size_t two = 0; two < 3; ++two) {
        if (sides[twoOf[two][0]] != TriangleBendAtRest::noSide && sides[twoOf[two][1]] != TriangleBendAtRest::noSide) {
            each(beyond[twoOf[two][0]], beyond[twoOf[two][1]], 12 + two);
        }
    }
}

// The place of a pair of two particles that pull at each other. O(log(pairs of a particle)).
std::size_t pairOf(const PullTable& pulls,
                   uint32_t lower,
                   uint32_t higher) {
    const auto begin = pulls.higher.begin();
    return static_cast<std::size_t>(std::lower_bound(begin + pulls.firstPair[lower], begin + pulls.firstPair[lower + 1], higher) - begin);
}

// Which particles pull at each other, when the cloth is another or a stitch of it shuts.
// O(particles + triangles), and it asks for no memory once it had room for all pairs (roomForPairs).
void findPairs(JoinedPanels& cloth) {
    PullTable& pulls = cloth.stretch.pulls;
    const std::size_t count = cloth.positions.size();
    const auto everyPair = [&](const auto& each) {
        const auto ofTwo = [&](uint32_t first, uint32_t second, std::size_t /*where*/) {
            if (first != second) {
                each(std::min(first, second), std::max(first, second));
            }
        };
        for (uint32_t t = 0; t < cloth.triangles.size(); ++t) {
            pairsOfTriangle(cloth, t, ofTwo);
        }
        for (const OpenStitch& stitch : cloth.openStitches) {
            ofTwo(stitch.a, stitch.b, noPlace);
        }
    };
    // Each pair as often as it is met, by its lower particle; then each once.
    pulls.firstPair.assign(count + 1, 0);
    everyPair([&](uint32_t lower, uint32_t /*higher*/) { ++pulls.firstPair[lower]; });
    uint32_t met = 0;
    for (uint32_t& first : pulls.firstPair) {
        met += first;
        first = met;  // for now where its pairs end: they are put in from there down
    }
    pulls.higher.resize(met);
    everyPair([&](uint32_t lower, uint32_t higher) { pulls.higher[--pulls.firstPair[lower]] = higher; });
    uint32_t kept = 0;
    for (std::size_t k = 0; k < count; ++k) {
        const auto begin = pulls.higher.begin() + pulls.firstPair[k];
        const auto end = pulls.higher.begin() + pulls.firstPair[k + 1];
        std::sort(begin, end);
        const auto once = std::unique(begin, end);
        pulls.firstPair[k] = kept;
        kept = static_cast<uint32_t>(std::copy(begin, once, pulls.higher.begin() + kept) - pulls.higher.begin());
    }
    pulls.firstPair[count] = kept;
    pulls.higher.resize(kept);
    pulls.blocks.resize(kept + 1);
    pulls.ofTriangles.resize(cloth.triangles.size());
    for (uint32_t t = 0; t < cloth.triangles.size(); ++t) {
        PullTable::OfTriangle& its = pulls.ofTriangles[t];
        its = {};
        its.pairs.fill(kept);
        pairsOfTriangle(cloth, t, [&](uint32_t first, uint32_t second, std::size_t where) {
            if (first != second && where != noPlace) {
                its.pairs[where] = static_cast<uint32_t>(pairOf(pulls, std::min(first, second), std::max(first, second)));
                its.firstIsHigher |= static_cast<std::uint16_t>((first > second ? 1U : 0U) << where);
            }
        });
        its.beforeShut = isBeforeShut(cloth, t);
        for (std::size_t i = 0; i < 3; ++i) {
            if (const uint32_t s = cloth.bendsAtRest.triangles[t].sides[i]; s != TriangleBendAtRest::noSide) {
                const SideAtRest& side = cloth.bendsAtRest.sides[s];
                its.sideRunsBack |= static_cast<std::uint8_t>((side.a == cloth.triangles[t][i] ? 0U : 1U) << i);
                its.isOnTheRight |= static_cast<std::uint8_t>((side.left == cloth.triangles[t][(i + 2) % 3] ? 0U : 1U) << i);
            }
        }
    }
}

// Room for all pairs, so that shutting a seam asks for no memory: a side of a seam that bends brings the particles of the
// triangle beyond it. O(triangles).
void roomForPairs(JoinedPanels& cloth) {
    constexpr std::size_t ofATriangle = 15;
    constexpr std::size_t ofATriangleBeforeShut = 99;  // each as often as findPairs meets it
    PullTable& pulls = cloth.stretch.pulls;
    const std::size_t most =
        ofATriangle * cloth.triangles.size() + ofATriangleBeforeShut * 2 * cloth.seamSides.size() + cloth.openStitches.size();
    pulls.firstPair.reserve(cloth.positions.size() + 1);
    pulls.higher.reserve(most);
    findPairs(cloth);
    constexpr std::size_t newOfASeamSide = 40;  // at most 5 beside its left triangle and 18 beside its right one
    pulls.blocks.reserve(pulls.blocks.size() + newOfASeamSide * cloth.seamSides.size());
}

// A block of nine numbers, `first` times `second` turned.
void addProduct(std::array<double, 9>& to,
                Vec3 first,
                Vec3 second) {
    to[0] += first.x * second.x, to[1] += first.x * second.y, to[2] += first.x * second.z;
    to[3] += first.y * second.x, to[4] += first.y * second.y, to[5] += first.y * second.z;
    to[6] += first.z * second.x, to[7] += first.z * second.y, to[8] += first.z * second.z;
}

void addTo(PullTable::Block& block,
           const std::array<double, 9>& more) {
    for (std::size_t i = 0; i < block.size(); ++i) {
        block[i] += more[i];
    }
}

// The bends of a triangle beside a seam that bends before it is shut (PullTable::OfTriangle::beforeShut): of every two
// particles of its sides. O(log(pairs of a particle)).
void pullsBeforeShut(JoinedPanels& cloth,
                     const TriangleBendAtRest& bend,
                     const std::array<std::array<double, 3>, 3>& stiffness) {
    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < 3; ++j) {
            if (bend.sides[i] == TriangleBendAtRest::noSide || bend.sides[j] == TriangleBendAtRest::noSide) {
                continue;
            }
            const SideAtRest& one = cloth.bendsAtRest.sides[bend.sides[i]];
            const SideAtRest& other = cloth.bendsAtRest.sides[bend.sides[j]];
            const std::array lower{one.a, one.b, one.left, one.right};
            const std::array higher{other.a, other.b, other.left, other.right};
            for (std::size_t m = 0; m < lower.size(); ++m) {
                for (std::size_t n = 0; n < higher.size(); ++n) {
                    if (lower[m] < higher[n]) {
                        std::array<double, 9> more{};
                        addProduct(more, cloth.stretch.bent[bend.sides[i]].turnsBy[m] * stiffness[i][j],
                                   cloth.stretch.bent[bend.sides[j]].turnsBy[n]);
                        addTo(cloth.stretch.pulls.blocks[pairOf(cloth.stretch.pulls, lower[m], higher[n])], more);
                    }
                }
            }
        }
    }
}

// The table of the pulls where the particles are as the part of the step begins. O(pairs + triangles), one pass over each.
void fillPulls(JoinedPanels& cloth,
               double seconds) {
    PullTable& pulls = cloth.stretch.pulls;
    std::ranges::fill(pulls.blocks, PullTable::Block{});
    for (std::size_t t = 0; t < cloth.triangles.size(); ++t) {
        const TriangleAtRest& rest = cloth.trianglesAtRest[t];
        const StrainedTriangle& now = cloth.stretch.strained[t];
        const JoinedPanel& panel = cloth.panels[cloth.panelOfTriangle[t]];
        const PullTable::OfTriangle& its = pulls.ofTriangles[t];
        const auto addPair = [&](std::size_t where, Vec3 first, Vec3 second) {
            if ((its.firstIsHigher >> where & 1U) != 0) {
                std::swap(first, second);
            }
            std::array<double, 9> more{};
            addProduct(more, first, second);
            addTo(pulls.blocks[its.pairs[where]], more);
        };
        // How the turn of each side grows as each corner moves; and what the triangle's three sides hold for that.
        std::array<std::array<Vec3, 3>, 3> turnsBy{};
        std::array<std::array<Vec3, 3>, 3> held{};
        const TriangleBendAtRest& bend = cloth.bendsAtRest.triangles[t];
        const double times = heldAgainstAChange(panel.dampingTime, seconds) * seconds * seconds;
        const std::array<double, 6>& k = bend.stiffness;
        const std::array<std::array<double, 3>, 3> stiffness{{{k[0] * times, k[1] * times, k[2] * times},
                                                              {k[1] * times, k[3] * times, k[4] * times},
                                                              {k[2] * times, k[4] * times, k[5] * times}}};
        if (its.beforeShut) {
            pullsBeforeShut(cloth, bend, stiffness);
        }
        std::array<Vec3, 3> beyond{};
        for (std::size_t i = 0; i < 3; ++i) {
            if (bend.sides[i] == TriangleBendAtRest::noSide || its.beforeShut) {
                continue;
            }
            const std::array<Vec3, 4>& by = cloth.stretch.bent[bend.sides[i]].turnsBy;
            const std::size_t back = its.sideRunsBack >> i & 1U;
            const std::size_t right = its.isOnTheRight >> i & 1U;
            turnsBy[i][i] = by[back];
            turnsBy[i][(i + 1) % 3] = by[1 - back];
            turnsBy[i][(i + 2) % 3] = by[2 + right];
            beyond[i] = by[3 - right];
        }
        for (std::size_t i = 0; i < 3; ++i) {
            for (std::size_t corner = 0; corner < 3; ++corner) {
                held[i][corner] =
                    turnsBy[0][corner] * stiffness[i][0] + turnsBy[1][corner] * stiffness[i][1] + turnsBy[2][corner] * stiffness[i][2];
                addPair(3 + 3 * i + corner, beyond[i], held[i][corner]);
            }
        }
        addPair(12, beyond[0] * stiffness[0][1], beyond[1]);
        addPair(13, beyond[1] * stiffness[1][2], beyond[2]);
        addPair(14, beyond[2] * stiffness[2][0], beyond[0]);
        const std::array<double, 3> warp{-rest.warpB - rest.warpC, rest.warpB, rest.warpC};
        const std::array<double, 3> weft{-rest.weftB - rest.weftC, rest.weftB, rest.weftC};
        for (std::size_t two = 0; two < 3; ++two) {
            std::size_t p = two;
            std::size_t q = (two + 1) % 3;
            if ((its.firstIsHigher >> two & 1U) != 0) {
                std::swap(p, q);
            }
            std::array<double, 9> more{};
            for (std::size_t i = 0; i < 3; ++i) {
                addProduct(more, turnsBy[i][p], held[i][q]);
            }
            const double warps = warp[p] * warp[q];
            const double wefts = weft[p] * weft[q];
            addProduct(more, now.alongWarp * (warps * (now.warp - now.acrossWarp)), now.alongWarp);
            addProduct(more, now.alongWeft * (wefts * (now.weft - now.acrossWeft)), now.alongWeft);
            addProduct(more, (now.shearByWarp * warp[p] + now.shearByWeft * weft[p]) * now.shear,
                       now.shearByWarp * warp[q] + now.shearByWeft * weft[q]);
            const double eachWay = warps * now.acrossWarp + wefts * now.acrossWeft;
            more[0] += eachWay, more[4] += eachWay, more[8] += eachWay;
            addTo(pulls.blocks[its.pairs[two]], more);
        }
    }
    for (const OpenStitch& stitch : cloth.openStitches | std::views::take(cloth.closing)) {
        std::array<double, 9> more{};
        const double across = -stitch.holdsAcross * seconds * seconds;
        addProduct(more, stitch.fromAToB * ((stitch.holdsAcross - stitch.holdsAlong) * seconds * seconds), stitch.fromAToB);
        more[0] += across, more[4] += across, more[8] += across;
        addTo(pulls.blocks[pairOf(pulls, std::min(stitch.a, stitch.b), std::max(stitch.a, stitch.b))], more);
    }
}

// The left side of the equations of keepLengths, for the moves `of`: what a particle weighs times its move, and how
// the pulls of the cloth and of the threads of open seams change by the moves. Only how two particles move apart is
// looked at, so cloth that is moved as a whole is not strained by how the table is rounded.
// O(particles + pairs), one pass over each.
void changeOfPulls(std::vector<Vec3>& changedOut,
                   std::span<const Vec3> of,
                   const JoinedPanels& cloth) {
    const PullTable& pulls = cloth.stretch.pulls;
    std::ranges::fill(changedOut, Vec3{});
    for (std::size_t k = 0; k < of.size(); ++k) {
        const Vec3 own = of[k];
        Vec3 changed = changedOut[k] + own * cloth.masses[k];
        for (uint32_t pair = pulls.firstPair[k]; pair < pulls.firstPair[k + 1]; ++pair) {
            const PullTable::Block& block = pulls.blocks[pair];
            const Vec3 away = of[pulls.higher[pair]] - own;
            changed.x += block[0] * away.x + block[1] * away.y + block[2] * away.z;
            changed.y += block[3] * away.x + block[4] * away.y + block[5] * away.z;
            changed.z += block[6] * away.x + block[7] * away.y + block[8] * away.z;
            Vec3& other = changedOut[pulls.higher[pair]];
            other.x -= block[0] * away.x + block[3] * away.y + block[6] * away.z;
            other.y -= block[1] * away.x + block[4] * away.y + block[7] * away.z;
            other.z -= block[2] * away.x + block[5] * away.y + block[8] * away.z;
        }
        changedOut[k] = cloth.inverseMasses[k] > 0.0 ? changed : Vec3{};  // nothing moves a pinned particle
    }
}

// The grids of the multigrid preconditioner over the patterns of the panels. O(points) for each grid, when the cloth is
// another, never in a step.
std::vector<PatternGrid> gridsOver(std::span<const PanelMesh* const> meshes) {
    constexpr std::size_t mostGrids = 16;
    constexpr std::size_t fewNodes = 64;
    constexpr uint32_t none = std::numeric_limits<uint32_t>::max();
    struct Pattern {
        const PanelMesh* mesh = nullptr;
        Vec2 low, high;
        std::vector<std::array<uint32_t, 2>> placed{};  // column and row of each of its nodes in the last grid
    };
    std::vector<Pattern> patterns;
    for (const PanelMesh* const mesh : meshes) {
        if (mesh->points.empty()) {
            continue;
        }
        Pattern pattern{.mesh = mesh, .low = mesh->points.front(), .high = mesh->points.front()};
        for (const Vec2 point : mesh->points) {
            pattern.low = {std::min(pattern.low.x, point.x), std::min(pattern.low.y, point.y)};
            pattern.high = {std::max(pattern.high.x, point.x), std::max(pattern.high.y, point.y)};
        }
        patterns.push_back(std::move(pattern));
    }
    std::vector<PatternGrid> grids;
    std::vector<uint32_t> nodeOf;  // of a place in the whole grid over a pattern: its number among the nodes that carry cloth
    bool oneCellOverEach = patterns.empty();
    // The last grid is solved with its nodes all together (joinNodes), which grids that are coarser yet add nothing to.
    const auto isTheLast = [&] {
        return oneCellOverEach || grids.size() == mostGrids || (!grids.empty() && grids.back().ofNode.size() <= fewNodes);
    };
    for (double times = 2.0; !isTheLast(); times *= 2.0) {
        PatternGrid grid;
        uint32_t nodes = 0;
        oneCellOverEach = true;
        for (Pattern& pattern : patterns) {
            const double cell = times * pattern.mesh->particleDistance;
            const auto cellsAcross = static_cast<uint32_t>((pattern.high.x - pattern.low.x) / cell) + 1;
            const auto cellsUp = static_cast<uint32_t>((pattern.high.y - pattern.low.y) / cell) + 1;
            oneCellOverEach = oneCellOverEach && cellsAcross == 1 && cellsUp == 1;
            nodeOf.assign(static_cast<std::size_t>(cellsAcross + 1) * (cellsUp + 1), none);
            const std::vector<std::array<uint32_t, 2>> finer = std::exchange(pattern.placed, {});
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
                        node = nodes++;
                        pattern.placed.push_back({column + corner % 2, row + corner / 2});
                    }
                    corners[corner] = node;
                    kept[corner] = static_cast<float>(shares[corner]);
                }
                nodesOf.push_back(corners);
                sharesOf.push_back(kept);
            };
            for (const Vec2 point : pattern.mesh->points) {
                lay((point.x - pattern.low.x) / cell, (point.y - pattern.low.y) / cell, grid.nodesOfPoint, grid.sharesOfPoint);
            }
            if (!grids.empty()) {
                for (const auto& [column, row] : finer) {
                    lay(column / 2.0, row / 2.0, grid.nodesOfFinerNode, grid.sharesOfFinerNode);
                }
            }
        }
        grid.easeOfNode.resize(nodes);
        grid.ofNode.resize(nodes);
        grids.push_back(std::move(grid));
    }
    return grids;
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

// What holds the cloth in keepLengths, as squares to be added up: `along(particles, ways, stiffness)` holds against the sum
// of each particle's move along its way, and `eachWay(particles, shares, stiffness)` against the sum of their moves times
// their shares, whichever way it goes. `meet(particles)` comes before all that is of the same particles. The
// preconditioners are made of this. O(particles + triangles).
template <class Meet, class Along, class EachWay>
void whatHolds(const JoinedPanels& cloth,
               double seconds,
               const Meet& meet,
               const Along& along,
               const EachWay& eachWay) {
    for (uint32_t k = 0; k < cloth.masses.size(); ++k) {
        meet(std::array{k});
        eachWay(std::array{k}, std::array{1.0}, cloth.masses[k]);
    }
    for (std::size_t t = 0; t < cloth.triangles.size(); ++t) {
        const TriangleAtRest& rest = cloth.trianglesAtRest[t];
        const StrainedTriangle& now = cloth.stretch.strained[t];
        if (rest.area <= 0.0) {
            continue;
        }
        const std::array<uint32_t, 3>& corners = cloth.triangles[t];
        const std::array<double, 3> warp{-rest.warpB - rest.warpC, rest.warpB, rest.warpC};
        const std::array<double, 3> weft{-rest.weftB - rest.weftC, rest.weftB, rest.weftC};
        const auto ways = [&](Vec3 byWarp, Vec3 byWeft) {
            return std::array{byWarp * warp[0] + byWeft * weft[0], byWarp * warp[1] + byWeft * weft[1],
                              byWarp * warp[2] + byWeft * weft[2]};
        };
        meet(corners);
        along(corners, ways(now.alongWarp, {}), now.warp - now.acrossWarp);
        along(corners, ways({}, now.alongWeft), now.weft - now.acrossWeft);
        along(corners, ways(now.shearByWarp, now.shearByWeft), now.shear);
        if (now.acrossWarp > 0.0) {
            eachWay(corners, warp, now.acrossWarp);
        }
        if (now.acrossWeft > 0.0) {
            eachWay(corners, weft, now.acrossWeft);
        }
    }
    for (std::size_t s = 0; s < cloth.stretch.bent.size(); ++s) {
        const SideAtRest& side = cloth.bendsAtRest.sides[s];
        const std::array corners{side.a, side.b, side.left, side.right};
        meet(corners);
        along(corners, cloth.stretch.bent[s].turnsBy,
              cloth.stiffnessOfSideAlone[s] * seconds * seconds + cloth.dampingOfSideAlone[s] * seconds);
    }
    for (const OpenStitch& stitch : cloth.openStitches | std::views::take(cloth.closing)) {
        const std::array ends{stitch.a, stitch.b};
        meet(ends);
        along(ends, std::array{stitch.fromAToB * -1.0, stitch.fromAToB}, (stitch.holdsAlong - stitch.holdsAcross) * seconds * seconds);
        eachWay(ends, std::array{-1.0, 1.0}, stitch.holdsAcross * seconds * seconds);
    }
}

// The simple preconditioner: every particle by itself, as if its neighbours stood still, each way it can move: cloth
// that is not flat is stiff along its threads, which lie along no axis. O(particles + triangles).
void particlesAlone(std::vector<Symmetric3>& aloneOut,
                    const JoinedPanels& cloth,
                    double seconds) {
    std::ranges::fill(aloneOut, Symmetric3{});
    whatHolds(
        cloth, seconds, [](const auto&) {},
        [&](const auto& particles, const auto& ways, double stiffness) {
            for (std::size_t i = 0; i < particles.size(); ++i) {
                add(aloneOut[particles[i]], ways[i], stiffness);
            }
        },
        [&](const auto& particles, const auto& shares, double stiffness) {
            for (std::size_t i = 0; i < particles.size(); ++i) {
                addEachWay(aloneOut[particles[i]], shares[i] * shares[i] * stiffness);
            }
        });
    for (Symmetric3& each : aloneOut) {
        each = inverseOf(each);
    }
}

// A node of a grid, and how far each of a few particles moves with it.
struct NodeAndShares {
    uint32_t node = 0;
    std::array<double, 4> shares{};
};
// Of four particles whose places in the patterns are up to four each, as where four panels meet.
struct NodesOfParticles {
    std::array<NodeAndShares, 64> nodes;
    std::size_t count = 0;
};

// How what moves along `ways` moves as the node does by 1.
template <std::size_t Count>
Vec3 wayOfNode(const NodeAndShares& node,
               const std::array<Vec3, Count>& ways) {
    Vec3 way;
    for (std::size_t i = 0; i < Count; ++i) {
        way = way + ways[i] * node.shares[i];
    }
    return way;
}

// The nodes that move any of the particles. A particle that is a point of several panels moves with the nodes of all of
// them, by as much less of each; one that nothing moves, with none. O(particles).
template <std::size_t Count>
void nodesOfParticles(NodesOfParticles& nodesOut,
                      const PatternGrid& grid,
                      const JoinedPanels& cloth,
                      const std::array<uint32_t, Count>& particles) {
    nodesOut.count = 0;
    for (std::size_t i = 0; i < Count; ++i) {
        const uint32_t particle = particles[i];
        if (cloth.inverseMasses[particle] <= 0.0) {
            continue;
        }
        const uint32_t first = cloth.aPointThere[particle];
        uint32_t point = first;
        do {
            for (std::size_t slot = 0; slot < 4; ++slot) {
                const double share = grid.sharesOfPoint[point][slot] * cloth.shareOfPoint[particle];
                if (share <= 0.0) {
                    continue;
                }
                const uint32_t node = grid.nodesOfPoint[point][slot];
                std::size_t at = 0;
                while (at < nodesOut.count && nodesOut.nodes[at].node != node) {
                    ++at;
                }
                if (at == nodesOut.nodes.size()) {
                    continue;  // more panels in one place than there is room for: the solve only takes a little longer
                }
                if (at == nodesOut.count) {
                    nodesOut.nodes[nodesOut.count++] = {.node = node};
                }
                nodesOut.nodes[at].shares[i] += share;
            }
            point = cloth.nextPointThere[point];
        } while (point != first);
    }
}

// How easily the cloth that moves with each node of a grid is moved: the equations of keepLengths for a node alone,
// as if the other nodes stood still. O(particles + triangles) for a grid, once in a step.
void easeOfNodes(PatternGrid& grid,
                 const JoinedPanels& cloth,
                 double seconds) {
    std::ranges::fill(grid.easeOfNode, Symmetric3{});
    NodesOfParticles found;
    whatHolds(
        cloth, seconds, [&](const auto& particles) { nodesOfParticles(found, grid, cloth, particles); },
        [&](const auto& /*particles*/, const auto& ways, double stiffness) {
            for (std::size_t n = 0; n < found.count; ++n) {
                add(grid.easeOfNode[found.nodes[n].node], wayOfNode(found.nodes[n], ways), stiffness);
            }
        },
        [&](const auto& /*particles*/, const auto& shares, double stiffness) {
            for (std::size_t n = 0; n < found.count; ++n) {
                double share = 0.0;
                for (std::size_t i = 0; i < shares.size(); ++i) {
                    share += found.nodes[n].shares[i] * shares[i];
                }
                addEachWay(grid.easeOfNode[found.nodes[n].node], share * share * stiffness);
            }
        });
    for (Symmetric3& each : grid.easeOfNode) {
        each = inverseOf(each);
    }
}

// The equations of keepLengths for the nodes of the coarsest grid all together, as they move each other through the cloth
// and through its seams: each grid lies over one pattern piece, and this alone tells the solve that a pull goes on into
// the next piece. A particle that is held moves along its plane only. Made ready to be solved (Cholesky).
// O(particles + triangles + nodes³), once in a step.
void joinNodes(NodesTogether& together,
               const PatternGrid& grid,
               const JoinedPanels& cloth,
               double seconds) {
    const std::size_t size = 3 * grid.ofNode.size();
    std::vector<double>& rows = together.rows;
    std::ranges::fill(rows, 0.0);
    std::ranges::fill(together.normals, Vec3{});
    for (const HeldOnPlane& held : cloth.stretch.onPlanes) {
        together.normals[held.particle] = held.plane.normal;
    }
    NodesOfParticles found;
    // Adds `block(n, m)`, what the found node n holds as the found node m moves, for each pair of them once: only what is
    // under the diagonal is read.
    const auto addBlocks = [&](const auto& block) {
        for (std::size_t n = 0; n < found.count; ++n) {
            for (std::size_t m = 0; m < found.count; ++m) {
                if (found.nodes[m].node <= found.nodes[n].node) {
                    block(n, m,
                          rows.data() + (3 * static_cast<std::size_t>(found.nodes[n].node) * size) +
                              (3 * static_cast<std::size_t>(found.nodes[m].node)));
                }
            }
        }
    };
    std::array<Vec3, std::tuple_size_v<decltype(found.nodes)>> wayOf{};
    const auto along = [&](const auto& particles, const auto& ways, double stiffness) {
        auto freeWays = ways;
        for (std::size_t i = 0; i < particles.size(); ++i) {
            const Vec3 normal = together.normals[particles[i]];
            freeWays[i] = ways[i] - normal * dot(normal, ways[i]);
        }
        for (std::size_t n = 0; n < found.count; ++n) {
            wayOf[n] = wayOfNode(found.nodes[n], freeWays);
        }
        addBlocks([&](std::size_t n, std::size_t m, double* to) {
            const Vec3 by = wayOf[n] * stiffness;
            const Vec3 of = wayOf[m];
            to[0] += by.x * of.x, to[1] += by.x * of.y, to[2] += by.x * of.z;
            to += size;
            to[0] += by.y * of.x, to[1] += by.y * of.y, to[2] += by.y * of.z;
            to += size;
            to[0] += by.z * of.x, to[1] += by.z * of.y, to[2] += by.z * of.z;
        });
    };
    whatHolds(
        cloth, seconds, [&](const auto& particles) { nodesOfParticles(found, grid, cloth, particles); }, along,
        [&](const auto& particles, const auto& shares, double stiffness) {
            std::array<Vec3, std::tuple_size_v<std::remove_cvref_t<decltype(shares)>>> ways;
            const auto isHeld = [&](uint32_t particle) { return dot(together.normals[particle], together.normals[particle]) > 0.0; };
            if (std::ranges::any_of(particles, isHeld)) {
                for (const Vec3 axis : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) {
                    std::ranges::transform(shares, ways.begin(), [&](double share) { return axis * share; });
                    along(particles, ways, stiffness);
                }
                return;
            }
            std::ranges::transform(shares, ways.begin(), [](double share) { return Vec3{share, 0, 0}; });
            for (std::size_t n = 0; n < found.count; ++n) {
                wayOf[n] = wayOfNode(found.nodes[n], ways);
            }
            addBlocks([&](std::size_t n, std::size_t m, double* to) {
                const double amount = wayOf[n].x * wayOf[m].x * stiffness;
                to[0] += amount, to[size + 1] += amount, to[2 * size + 2] += amount;
            });
        });
    for (std::size_t down = 0; down < size; ++down) {
        double* const its = rows.data() + down * size;
        const double own = its[down];
        double left = own;
        for (std::size_t across = 0; across < down; ++across) {
            const double* const above = rows.data() + across * size;
            its[across] = (its[across] - std::inner_product(above, above + across, its, 0.0)) * above[across];
            left -= its[across] * its[across];
        }
        // One over the root. A node whose cloth cannot move that way is left where it is.
        constexpr double rounding = 1e-10;
        its[down] = left > own * rounding ? 1.0 / std::sqrt(left) : 0.0;
    }
}

// What is gathered at the nodes becomes their moves, all together. O(nodes²).
void moveTogether(std::vector<Vec3>& ofNodeInOut,
                  NodesTogether& together) {
    std::vector<double>& moves = together.moves;
    const std::size_t size = moves.size();
    for (std::size_t n = 0; n < ofNodeInOut.size(); ++n) {
        moves[3 * n] = ofNodeInOut[n].x, moves[3 * n + 1] = ofNodeInOut[n].y, moves[3 * n + 2] = ofNodeInOut[n].z;
    }
    for (std::size_t down = 0; down < size; ++down) {
        const double* const row = together.rows.data() + down * size;
        moves[down] = (moves[down] - std::inner_product(row, row + down, moves.begin(), 0.0)) * row[down];
    }
    for (std::size_t down = size; down-- > 0;) {
        const double* const row = together.rows.data() + down * size;
        moves[down] *= row[down];
        for (std::size_t across = 0; across < down; ++across) {
            moves[across] -= row[across] * moves[down];
        }
    }
    for (std::size_t n = 0; n < ofNodeInOut.size(); ++n) {
        ofNodeInOut[n] = {moves[3 * n], moves[3 * n + 1], moves[3 * n + 2]};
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
               return !held.plane.squeezed && held.left * dot(held.plane.normal, alone[held.particle] * held.plane.normal) > tolerance;
           }) > 0;
}

Vec3 alongPlane(Vec3 vector,
                Vec3 normal) {
    return vector - normal * dot(vector, normal);
}

// Friction pulls each particle back to where it grips with its fabric's friction times what presses it on now, and
// with less while it is nearer than `gives` to there. `positions` and `moves` are where the solve puts the particles.
// One that a thread draws slides: two ends on opposite sides of an arm are pressed onto it by their own thread, and
// friction would keep them there. Without it they go round the arm to each other.
// O(held).
bool gripsChange(std::span<HeldOnPlane> heldInOut,
                 std::span<const Vec3> positions,
                 std::span<const Vec3> moves,
                 std::span<const double> inverseMasses,
                 std::span<const double> frictions,
                 std::span<const std::uint8_t> drawn,
                 double gives,
                 double tolerance) {
    bool changed = false;
    for (HeldOnPlane& held : heldInOut) {
        const double far = length(alongPlane(positions[held.particle] + moves[held.particle] - held.gripsAt, held.plane.normal));
        const double friction = drawn[held.particle] != 0 ? 0.0 : frictions[held.particle];
        const double grip = friction * held.pressing() / std::max(far, gives);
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
            heldInOut.push_back({.particle = static_cast<uint32_t>(k), .plane = plane, .gripsAt = lands - plane.normal * over});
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
// Such a particle's plane faces the way the repair takes it out (`leavesBy`): the cloth may pull it on that way and
// not back. Facing its nearest way out instead, the plane would hold it against the repair and let the cloth pull it
// out by the other side.
// O(particles).
bool findNearestPlanes(std::span<Plane> planesOut,
                       std::span<const Vec3> positions,
                       std::span<const Vec3> leavesBy,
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
            if (k < leavesBy.size() && dot(leavesBy[k], leavesBy[k]) > 0.0) {
                plane.normal = leavesBy[k];
            }
            plane.level = dot(plane.normal, positions[k]);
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
                     std::vector<Vec3>& leavesByOut,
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
    leavesByOut.clear();
    if (under == 0) {
        return 0;
    }
    leavesByOut.resize(count);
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
            leavesByOut[k] = leavesBy;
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
        held.plane = nearest[held.particle];
    }
}

// A particle that slid: where it grips follows it, `gives` behind. O(held).
void gripsFollow(std::span<HeldOnPlane> heldInOut,
                 std::span<const Vec3> positions,
                 double gives) {
    for (HeldOnPlane& held : heldInOut) {
        const Vec3 pulled = alongPlane(positions[held.particle] - held.gripsAt, held.plane.normal);
        if (const double far = length(pulled); far > gives) {
            held.gripsAt = held.gripsAt + pulled * (1.0 - gives / far);
        }
    }
}

// A held particle moves only along its plane: what a vector has along the plane's normal is taken out. O(held).
void keepOnPlanes(std::span<Vec3> vectorsInOut,
                  std::span<const HeldOnPlane> held) {
    for (const HeldOnPlane& each : held) {
        vectorsInOut[each.particle] = alongPlane(vectorsInOut[each.particle], each.plane.normal);
    }
}

// The same of what is left of the equations: what is taken out is left to the plane, which holds against it. O(held).
void leaveToPlanes(std::span<Vec3> leftInOut,
                   std::span<HeldOnPlane> heldInOut) {
    for (HeldOnPlane& each : heldInOut) {
        Vec3& left = leftInOut[each.particle];
        const double along = dot(left, each.plane.normal);
        each.left += along;
        left = left - each.plane.normal * along;
    }
}

// What friction changes of the pulls when the particles move by `moves`. O(held).
void addChangeOfGrips(std::span<Vec3> changedInOut,
                      std::span<const Vec3> moves,
                      std::span<const HeldOnPlane> held) {
    for (const HeldOnPlane& each : held) {
        changedInOut[each.particle] = changedInOut[each.particle] + alongPlane(moves[each.particle], each.plane.normal) * each.grip;
    }
}

// What is left of the equations, made into moves that are near the ones that would clear it: each particle by itself,
// and with the multigrid preconditioner also each node of each grid by itself and those of the coarsest together, all added.
// O(particles) for each grid.
void precondition(JoinedPanels& cloth,
                  Preconditioner preconditioner) {
    StretchSolve& solve = cloth.stretch;
    const std::size_t count = solve.left.size();
    for (std::size_t k = 0; k < count; ++k) {
        solve.preconditioned[k] = solve.alone[k] * solve.left[k];
    }
    if (preconditioner != Preconditioner::Multigrid || solve.grids.empty()) {
        return;
    }
    // What is left is gathered at the nodes of the finest grid, and from each grid at the nodes of the next.
    for (PatternGrid& grid : solve.grids) {
        std::ranges::fill(grid.ofNode, Vec3{});
    }
    PatternGrid& finest = solve.grids.front();
    for (std::size_t p = 0; p < finest.nodesOfPoint.size(); ++p) {
        const uint32_t k = cloth.particleOfPoint[p];
        const Vec3 left = solve.left[k] * cloth.shareOfPoint[k];
        for (std::size_t slot = 0; slot < 4; ++slot) {
            Vec3& node = finest.ofNode[finest.nodesOfPoint[p][slot]];
            node = node + left * static_cast<double>(finest.sharesOfPoint[p][slot]);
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
        if (g + 1 == solve.grids.size() && !solve.coarsest.rows.empty()) {
            moveTogether(grid.ofNode, solve.coarsest);
            continue;
        }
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
    for (std::size_t p = 0; p < finest.nodesOfPoint.size(); ++p) {
        const uint32_t k = cloth.particleOfPoint[p];
        if (cloth.inverseMasses[k] > 0.0) {
            for (std::size_t slot = 0; slot < 4; ++slot) {
                solve.preconditioned[k] =
                    solve.preconditioned[k] + finest.ofNode[finest.nodesOfPoint[p][slot]] *
                                                  (static_cast<double>(finest.sharesOfPoint[p][slot]) * cloth.shareOfPoint[k]);
            }
        }
    }
}

// Whether what is left of the equations moves no particle by more than the root of `tolerance` even if nothing but its
// weight held it, as in cloth that falls freely or lies at rest. The cloth around it only holds it more. O(particles).
bool isInBalance(const JoinedPanels& cloth,
                 double tolerance) {
    for (std::size_t k = 0; k < cloth.inverseMasses.size(); ++k) {
        const Vec3 far = cloth.stretch.left[k] * cloth.inverseMasses[k];
        if (dot(far, far) > tolerance) {
            return false;
        }
    }
    return true;
}

// Once for all parts of a step, and only for cloth that needs an iteration: the threads turn little in a step.
// O(particles + triangles) for each grid.
void makeGridsReady(JoinedPanels& cloth,
                    double seconds) {
    StretchSolve& solve = cloth.stretch;
    for (PatternGrid& grid : solve.grids) {
        if (&grid == &solve.grids.back() && !solve.coarsest.rows.empty()) {
            joinNodes(solve.coarsest, grid, cloth, seconds);
        } else {
            easeOfNodes(grid, cloth, seconds);
        }
    }
    solve.gridsReady = true;
}

// Cloth keeps its lengths: the moves of all particles of the cloth that take every strain back as far as its fabric's
// stiffness lets it in `seconds`. These are XPBD's equations for the three strains of every triangle (along the warp,
// along the weft, sheared), with the compliance of the material's energy, 1 / (stiffness * area), written for the
// moves of the particles instead of the pulls of the constraints, and with the pull across a thread added.
// All of the cloth together, by conjugate gradients, because a pull has to go from one end of the cloth to the other in
// one step: taken one by one it goes only from a particle to the next, and stiff cloth comes out soft. The panels that
// seams join are one cloth: at a shut seam the triangles of both hang on the same particles, and the thread of an open
// one is in the equations as any other pull.
// It starts from the moves of the step before, and goes on until no particle is off by more than the tolerance.
// Each iteration is O(particles + triangles); it returns how many it took.
int keepLengths(JoinedPanels& cloth,
                std::span<const Vec3> asPartBegan,
                const SolverSettings& settings,
                double seconds) {
    StretchSolve& solve = cloth.stretch;
    const std::size_t count = cloth.positions.size();
    // A particle on a plane is moved to it, and from there on only along it.
    for (HeldOnPlane& held : solve.onPlanes) {
        Vec3& move = solve.moves[held.particle];
        move = move + held.plane.normal * (held.plane.level - dot(held.plane.normal, cloth.positions[held.particle] + move));
        held.left = 0.0;
    }
    // What is left: the pulls of the cloth as the part begins, and what a particle's weight times its fall asks for,
    // less what the fall and the moves so far change of the pulls. A held particle's fall is the way its hand takes it.
    for (std::size_t k = 0; k < count; ++k) {
        solve.direction[k] = cloth.positions[k] - asPartBegan[k] + solve.moves[k];
    }
    changeOfPulls(solve.changed, solve.direction, cloth);
    addChangeOfGrips(solve.changed, solve.direction, solve.onPlanes);
    for (std::size_t k = 0; k < count; ++k) {
        solve.left[k] = (cloth.positions[k] - asPartBegan[k]) * cloth.masses[k] - solve.changed[k];
    }
    for (const HeldOnPlane& held : solve.onPlanes) {
        solve.left[held.particle] =
            solve.left[held.particle] - alongPlane(asPartBegan[held.particle] - held.gripsAt, held.plane.normal) * held.grip;
    }
    for (std::size_t t = 0; t < cloth.triangles.size(); ++t) {
        const StrainedTriangle& now = solve.strained[t];
        const double sheared = now.shear * now.strain.shear;
        addToCorners(solve.left, cloth.triangles[t], cloth.trianglesAtRest[t],
                     (now.alongWarp * (now.warp * now.strain.warp) + now.shearByWarp * sheared) * -1.0,
                     (now.alongWeft * (now.weft * now.strain.weft) + now.shearByWeft * sheared) * -1.0);
    }
    // The fabric's damping holds against a turn since the part began: none yet, so it is in changeOfPulls alone.
    gatherMoments(solve.bent, cloth.bendsAtRest.triangles);
    for (std::size_t s = 0; s < solve.bent.size(); ++s) {
        addToParticles(solve.left, cloth.bendsAtRest.sides[s], solve.bent[s], -solve.bent[s].moment * seconds * seconds);
    }
    for (const OpenStitch& stitch : cloth.openStitches | std::views::take(cloth.closing)) {
        const Vec3 pull = stitch.pull * (seconds * seconds);
        solve.left[stitch.a] = solve.left[stitch.a] + pull;
        solve.left[stitch.b] = solve.left[stitch.b] - pull;
    }
    for (std::size_t k = 0; k < count; ++k) {
        if (cloth.inverseMasses[k] <= 0.0) {
            solve.left[k] = {};
        }
    }
    const double tolerance = settings.lengthTolerance * settings.lengthTolerance;
    double before = 0.0;
    for (int iterations = 0;; ++iterations) {
        leaveToPlanes(solve.left, solve.onPlanes);
        if (iterations == 0 && isInBalance(cloth, tolerance)) {
            return 0;
        }
        if (settings.lengthPreconditioner == Preconditioner::Multigrid && !solve.gridsReady) {
            makeGridsReady(cloth, seconds);
        }
        precondition(cloth, settings.lengthPreconditioner);
        keepOnPlanes(solve.preconditioned, solve.onPlanes);
        // cm²: how far what is left would still take a particle, as near as the preconditioner can tell. As if nothing but
        // its weight held it, it would be 20 to 60 times as far, and the solve would go on long after the cloth is where it
        // goes.
        double offMost = 0.0;
        double now = 0.0;
        for (std::size_t k = 0; k < count; ++k) {
            now += dot(solve.left[k], solve.preconditioned[k]);
            offMost = std::max(offMost, dot(solve.preconditioned[k], solve.preconditioned[k]));
        }
        if (offMost <= tolerance || iterations >= settings.mostLengthIterations || now <= 0.0) {
            return iterations;
        }
        const double turn = iterations == 0 ? 0.0 : now / before;
        for (std::size_t k = 0; k < count; ++k) {
            solve.direction[k] = solve.preconditioned[k] + solve.direction[k] * turn;
        }
        before = now;
        changeOfPulls(solve.changed, solve.direction, cloth);
        addChangeOfGrips(solve.changed, solve.direction, solve.onPlanes);
        double along = 0.0;
        for (std::size_t k = 0; k < count; ++k) {
            along += dot(solve.direction[k], solve.changed[k]);
        }
        if (along <= 0.0) {
            return iterations;
        }
        const double far = before / along;
        for (std::size_t k = 0; k < count; ++k) {
            solve.moves[k] = solve.moves[k] + solve.direction[k] * far;
            solve.left[k] = solve.left[k] - solve.changed[k] * far;
        }
    }
}

// What the solve of the lengths moves a particle by, its speed gains too. O(particles).
void moveBySolve(JoinedPanels& cloth,
                 std::span<const Vec3> moves,
                 double seconds) {
    for (std::size_t k = 0; k < moves.size(); ++k) {
        cloth.positions[k] = cloth.positions[k] + moves[k];
        cloth.velocities[k] = cloth.velocities[k] + moves[k] * (1.0 / seconds);
    }
}

// The thread of each open stitch is drawn in for the next part of the step, and pulls as hard as it is longer then than
// it is to be. It is drawn in as fast as its ends come together already and faster by what a seam gathers, which is what
// makes it a pull and not an even creep; where something holds the ends apart, only at the least speed. A thread also
// holds its ends back across it, as any thread does that is under pull.
// Drawn in whole it still gives a little, and cloth that is under pull would keep its ends that far apart. So it goes on
// pulling as it did when the last part ended, and as much more as they are still apart, part after part: that brings them
// together to any nearness. As it did when that part began would not do: then the ends swing past each other for ever.
// O(open stitches that close).
void drawThreads(JoinedPanels& cloth,
                 std::span<const Vec3> positions,
                 const SolverSettings& settings,
                 double seconds) {
    for (OpenStitch& stitch : cloth.openStitches | std::views::take(cloth.closing)) {
        const Vec3 between = positions[stitch.b] - positions[stitch.a];
        const double apart = length(between);
        const double mostPull = stitch.mostPull * settings.seamStretchesAtMost;
        const double mostLonger = mostPull / stitch.stiffness;
        if (stitch.threadLength > 0.0 || apart > mostLonger) {
            stitch.fromAToB = apart > 0.0 ? between * (1.0 / apart) : Vec3{0, 1, 0};
            const double comesTogether = dot(stitch.fromAToB, cloth.velocities[stitch.a] - cloth.velocities[stitch.b]);
            const double speed = std::max(settings.seamClosesAt, comesTogether + settings.seamGathers * seconds);
            const double drawnIn = std::max(0.0, std::min(stitch.threadLength, apart) - speed * seconds);
            // As they go already they come nearer by themselves: the thread pulls for the rest.
            stitch.threadLength = std::max(drawnIn, apart - std::max(comesTogether, 0.0) * seconds - mostLonger);
            const double pull = stitch.stiffness * std::max(0.0, apart - stitch.threadLength);
            stitch.pull = stitch.fromAToB * pull;
            stitch.drawnInWhole = false;
            stitch.holdsAlong = stitch.stiffness;
            stitch.holdsAcross = apart > 0.0 ? std::min(pull / apart, stitch.stiffness) : stitch.stiffness;
            continue;
        }
        const Vec3 pulled = stitch.drawnInWhole ? stitch.pull + threadHolds(stitch, between - stitch.between) : Vec3{};
        const Vec3 asked = pulled + between * stitch.stiffness;
        const double pull = length(asked);
        stitch.pull = pull > mostPull ? asked * (mostPull / pull) : asked;
        stitch.between = between;
        stitch.drawnInWhole = true;
        stitch.holdsAlong = stitch.holdsAcross = stitch.stiffness;
    }
}

// The time since `last`, which becomes now, is the part's.
void addTime(Diagnostics& stepInOut,
             StepPart part,
             std::chrono::steady_clock::time_point& last) {
    const auto now = std::chrono::steady_clock::now();
    stepInOut.milliseconds[static_cast<std::size_t>(part)] += std::chrono::duration<double, std::milli>(now - last).count();
    last = now;
}

// The particle a hand has taken, and where the hand is at the end of the step.
struct LedByHand {
    uint32_t particle = 0;
    Vec3 to;
};

// Moves the particles of a cloth as their speed, their weight and the air take them in deltaTime, and keeps the cloth's
// lengths, with the particles that reach the floor held on it. It reads where they were (`cloth.positionsBefore`) and
// writes where they are: nothing is copied.
// Weight and air by the midpoint rule: what works on them is looked at where they are half a part on, which is exact
// to a thousandth of a fall. In each part of the step (SolverSettings::smallSteps) it goes
//   over the triangles twice for the air, where the particles are and where they are half a part on, once to
//                                   see how they pull (fillPulls), and once in each solve of the lengths (keepLengths); an
//                                   iteration of the solve goes over the pairs of particles once instead,
//   over the particles three times: to half a part on, to the end, and by what the solve moves them; with the floor
//                                   in reach twice more, for what it holds, and the lengths are solved again each
//                                   time that changes (SolverSettings::mostPlaneRounds).
void moveParticles(JoinedPanels& cloth,
                   const Environment& environment,
                   const SolverSettings& settings,
                   const std::optional<LedByHand>& led,
                   Diagnostics& stepInOut) {
    const double deltaTime = settings.deltaTime;
    const std::size_t count = cloth.positions.size();
    const int parts = partsOfAStep(cloth.fastestSpeed, cloth.lightestFabric, environment, settings);
    const double part = deltaTime / parts;
    const Vec3 gravity = environment.gravity;
    const double floorLevel = environment.ground.height + environment.ground.clearance;
    // No particle comes further in a step than twice the way of the fastest one that also falls freely.
    const double mostFall = 2.0 * (cloth.fastestSpeed + length(gravity) * deltaTime) * deltaTime;
    const bool floorInReach = environment.ground.enabled && cloth.lowestHeight - mostFall < floorLevel;
    const bool planesInReach =
        floorInReach || std::ranges::any_of(environment.colliders, [](const Collider& each) { return each.enabled && each.geometry; });
    double fastestSquared = 0.0;
    double largestSquared = 0.0;
    double sum = 0.0;  // not finite if a position is not
    auto clock = std::chrono::steady_clock::now();
    cloth.stretch.gridsReady = false;
    for (int p = 0; p < parts; ++p) {
        if (p > 0) {
            std::swap(cloth.positions, cloth.positionsAsPartBegan);  // no copy
        }
        const std::span<const Vec3> from = p == 0 ? cloth.positionsBefore : cloth.positionsAsPartBegan;
        gatherAirPushes(cloth.airPushes, from, cloth.velocities, cloth.triangles, environment.air);
        for (std::size_t k = 0; k < count; ++k) {
            cloth.midVelocities[k] =
                cloth.velocities[k] +
                accelerationOf(gravity, cloth.airPushes[k], cloth.inverseMasses[k], cloth.velocities[k], part / 2.0) * (part / 2.0);
            cloth.midPositions[k] = from[k] + cloth.velocities[k] * (part / 2.0);
        }
        gatherAirPushes(cloth.airPushes, cloth.midPositions, cloth.midVelocities, cloth.triangles, environment.air);
        for (std::size_t k = 0; k < count; ++k) {
            cloth.positions[k] = from[k] + cloth.midVelocities[k] * part;
            cloth.velocities[k] = cloth.velocities[k] +
                                  accelerationOf(gravity, cloth.airPushes[k], cloth.inverseMasses[k], cloth.midVelocities[k], part) * part;
        }
        if (led) {
            // The hand goes its way evenly through the step, as far in each part as in any other: all of it in the
            // first part would be a jerk at several times its speed, which throws the cloth.
            const Vec3 began = cloth.positionsBefore[led->particle];
            cloth.positions[led->particle] = began + (led->to - began) * (static_cast<double>(p + 1) / parts);
        }
        addTime(stepInOut, StepPart::WeightAndAir, clock);
        if (planesInReach) {
            const bool someAreUnder = findNearestPlanes(cloth.stretch.nearestPlanes, from, cloth.leavesBy, environment, floorInReach,
                                                        mostFall, settings.planeTolerance);
            cloth.someAreUnder = p == 0 ? someAreUnder : cloth.someAreUnder;
            heldFollowPlanes(cloth.stretch.onPlanes, cloth.stretch.nearestPlanes);
            if (led) {
                cloth.positions[led->particle] = keptOutByPlane(cloth.positions[led->particle], cloth.stretch.nearestPlanes[led->particle]);
            }
        } else {
            cloth.stretch.onPlanes.clear();
            cloth.someAreUnder = false;
        }
        addTime(stepInOut, StepPart::Ground, clock);
        // The cloth is looked at where it is as the part begins, not where its weight alone would take it: there its
        // pulls are known, and cloth that hangs at rest is in balance exactly, however long the part is. Where it would
        // fall to, the cloth beside a held particle is strained by the whole fall, far from anything the equations are
        // right for.
        // TODO(refactor/solver): the threads are not damped yet. Damped as the bends are, the solve of a large cloth
        // needs 260 iterations where it has 50, and the cloth never rests; it waits for a solve that ends sooner.
        drawThreads(cloth, from, settings, part);
        strainTriangles(cloth, from, part);
        bendSides(cloth.stretch.bent, cloth.turns, cloth.bendsAtRest.sides, from);
        fillPulls(cloth, part);
        particlesAlone(cloth.stretch.alone, cloth, part);
        for (int round = 0; round < settings.mostPlaneRounds; ++round) {
            const int iterations = keepLengths(cloth, from, settings, part);
            ++stepInOut.lengthSolves;
            stepInOut.lengthIterations += iterations;
            stepInOut.lengthSolvesAtLimit += iterations >= settings.mostLengthIterations ? 1 : 0;
            addTime(stepInOut, StepPart::Lengths, clock);
            std::vector<HeldOnPlane>& held = cloth.stretch.onPlanes;
            const bool letGo = planesLetGo(held, cloth.stretch.alone, settings.planeTolerance);
            const bool gripped = gripsChange(held, cloth.positions, cloth.stretch.moves, cloth.inverseMasses, cloth.frictions, cloth.drawn,
                                             settings.gripGives, settings.planeTolerance);
            const bool more = planesInReach && planesHoldMore(held, cloth.stretch.nearestPlanes, cloth.positions, cloth.stretch.moves,
                                                              cloth.inverseMasses, settings.planeTolerance);
            const bool others = letGo || gripped || more;
            addTime(stepInOut, StepPart::Ground, clock);
            if (!others) {
                break;
            }
        }
        moveBySolve(cloth, cloth.stretch.moves, part);
        gripsFollow(cloth.stretch.onPlanes, cloth.positions, settings.gripGives);
        addTime(stepInOut, StepPart::Lengths, clock);
    }
    double lowestHeight = std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < count; ++k) {
        const Vec3 position = cloth.positions[k];
        fastestSquared = std::max(fastestSquared, dot(cloth.velocities[k], cloth.velocities[k]));
        const Vec3 inTheStep = position - cloth.positionsBefore[k];
        largestSquared = std::max(largestSquared, dot(inTheStep, inTheStep));
        sum += position.x + position.y + position.z;
        lowestHeight = std::min(lowestHeight, position.y);
    }
    std::ranges::fill(cloth.pressedOn, 0.0F);
    std::ranges::fill(cloth.squeezed, std::uint8_t{0});
    for (const HeldOnPlane& held : cloth.stretch.onPlanes) {
        // What is left along the normal is the push times part²; 1 Pa is 10 dyn/cm².
        const double push = held.pressing() / (part * part);
        cloth.pressedOn[held.particle] = static_cast<float>(push / cloth.areas[held.particle] * 0.1);
        cloth.squeezed[held.particle] = held.plane.squeezed ? 1 : 0;
        stepInOut.squeezed += held.plane.squeezed ? 1 : 0;
    }
    cloth.lowestHeight = lowestHeight;
    cloth.fastestSpeed = std::sqrt(fastestSquared);
    ++stepInOut.cloths;
    stepInOut.particles += count;
    stepInOut.smallSteps = std::max(stepInOut.smallSteps, parts);
    stepInOut.largestMove = std::max(stepInOut.largestMove, std::sqrt(largestSquared));
    stepInOut.finite = stepInOut.finite && std::isfinite(sum);
}

// Whether a thread between two particles has anything to pull. O(1).
bool pulls(const JoinedPanels& cloth,
           const OpenStitch& stitch) {
    return cloth.inverseMasses[stitch.a] > 0.0 || cloth.inverseMasses[stitch.b] > 0.0;
}

// The stitches whose thread pulls first, those that wait after them. When something is held or let go. O(particles).
void sortStitches(JoinedPanels& cloth) {
    const auto waiting = std::ranges::partition(cloth.openStitches, [&](const OpenStitch& each) { return pulls(cloth, each); });
    cloth.closing = cloth.openStitches.size() - waiting.size();
    cloth.drawn.assign(cloth.positions.size(), 0);
    for (const OpenStitch& stitch : cloth.openStitches | std::views::take(cloth.closing)) {
        cloth.drawn[stitch.a] = cloth.drawn[stitch.b] = 1;
    }
}

// Nothing moves the particle from now on: the solve of the lengths leaves it out, and what the solve moved it by in the
// step before, which it starts from, is forgotten with it. O(1).
void holdStill(JoinedPanels& cloth,
               uint32_t particle) {
    cloth.inverseMasses[particle] = 0.0;
    cloth.velocities[particle] = {};
    cloth.stretch.moves[particle] = {};
}

// What a triangle holds against bending, for the sides it has now. O(1), and it asks for no memory.
void bendAnew(JoinedPanels& cloth,
              uint32_t triangle) {
    const JoinedPanel& panel = cloth.panels[cloth.panelOfTriangle[triangle]];
    TriangleBendAtRest& bend = cloth.bendsAtRest.triangles[triangle];
    constexpr std::array<std::size_t, 3> ofItself{0, 3, 5};
    const auto addToSides = [&](double times) {
        for (std::size_t i = 0; i < 3; ++i) {
            if (bend.sides[i] != TriangleBendAtRest::noSide) {
                cloth.stiffnessOfSideAlone[bend.sides[i]] += times * bend.stiffness[ofItself[i]];
                cloth.dampingOfSideAlone[bend.sides[i]] += times * bend.stiffness[ofItself[i]] * panel.dampingTime;
            }
        }
    };
    addToSides(-1.0);
    std::array<const BendResponse*, 3> responses{};
    std::array<BendResponse, 3> atSeams{};
    for (std::size_t i = 0; i < 3; ++i) {
        const uint32_t side = bend.sides[i];
        if (side == TriangleBendAtRest::noSide) {
            continue;
        }
        if (cloth.seamSideOf[side] == JoinedPanels::notOfASeam) {
            responses[i] = &cloth.bendsAtRest.responses[side];
            continue;
        }
        // At a seam the two triangles answer each in its own way.
        const SeamSide& seamSide = cloth.seamSides[cloth.seamSideOf[side]];
        const bool onLeft = seamSide.left.triangle == triangle && seamSide.left.at.side == i;
        const SeamSide::Half& half = onLeft ? seamSide.left : seamSide.right;
        const SeamSide::Half& other = onLeft ? seamSide.right : seamSide.left;
        const auto isPinned = [&](uint32_t point) { return cloth.pinned[cloth.particleOfPoint[point]] != 0; };
        const bool besideAWall = isPinned(other.a) && isPinned(other.b) && isPinned(other.farCorner);
        atSeams[i] = besideAWall ? responseAtSeamBesideAWall(half.at) : responseAtSeam(half.at, other.at, seamSide.run);
        if (!onLeft && seamSide.run == SidesRun::AlongEachOther) {
            for (double& each : atSeams[i]) {
                each = -each;  // a turn has its sign by the front of the left triangle, and this one faces the other way
            }
        }
        responses[i] = &atSeams[i];
    }
    bend.stiffness = bendOfTriangle(panel.bendStiffness, cloth.trianglesAtRest[triangle].area, responses);
    addToSides(1.0);
}

// Whether the two sides of a seam are nearer to each other, at both ends of one of its sides, than that side is long. O(1).
bool endsAreNear(const JoinedPanels& cloth,
                 const SeamSide& side) {
    const auto at = [&](uint32_t point) { return cloth.positions[cloth.particleOfPoint[point]]; };
    const double near = length(at(side.left.b) - at(side.left.a));
    return length(at(side.left.a) - at(side.right.a)) <= near && length(at(side.left.b) - at(side.right.b)) <= near;
}

// The cloth of the two sides bends across the seam from now on as beside it. O(sides of seams).
void joinAcross(JoinedPanels& cloth,
                SeamSide& side) {
    side.bends = true;
    cloth.bendsAtRest.sides[side.side] = {.a = cloth.particleOfPoint[side.left.a],
                                          .b = cloth.particleOfPoint[side.left.b],
                                          .left = cloth.particleOfPoint[side.left.farCorner],
                                          .right = cloth.particleOfPoint[side.right.farCorner],
                                          .turn = side.turn};
    for (const SeamSide::Half* const half : {&side.left, &side.right}) {
        if (half->triangle != TriangleBendAtRest::noSide) {
            cloth.bendsAtRest.triangles[half->triangle].sides[half->at.side] = side.side;
        }
    }
    for (const SeamSide::Half* const half : {&side.left, &side.right}) {
        if (half->triangle != TriangleBendAtRest::noSide) {
            bendAnew(cloth, half->triangle);
        }
    }
}

// A seam's fold says to which side its pieces turn, so it works before the seam is shut: shut, they have turned already.
// Whether any more sides bend now.
// O(sides of seams).
bool bendAcrossNearSeams(JoinedPanels& cloth) {
    bool more = false;
    for (SeamSide& side : cloth.seamSides) {
        if (!side.bends && endsAreNear(cloth, side)) {
            joinAcross(cloth, side);
            cloth.turns[side.side] = turnSeenFirst(cloth.bendsAtRest.sides[side.side], cloth.positions);
            more = true;
        }
    }
    return more;
}

// Particle `other` becomes `one`: where both are by what they weigh, with the speed that keeps their momentum. One that
// nothing moves stays where it is. O(1).
void becomeOne(JoinedPanels& cloth,
               uint32_t one,
               uint32_t other) {
    const auto mean = [](auto a, auto b, double shareOfB) { return a + (b - a) * shareOfB; };
    const double mass = cloth.masses[one] + cloth.masses[other];
    const bool oneIsHeld = cloth.inverseMasses[one] <= 0.0;
    const bool otherIsHeld = cloth.inverseMasses[other] <= 0.0;
    const double byMass = mass > 0.0 ? cloth.masses[other] / mass : 0.5;
    const double share = oneIsHeld ? 0.0 : otherIsHeld ? 1.0 : byMass;
    cloth.positions[one] = mean(cloth.positions[one], cloth.positions[other], share);
    cloth.velocities[one] = mean(cloth.velocities[one], cloth.velocities[other], share);
    cloth.stretch.moves[one] = mean(cloth.stretch.moves[one], cloth.stretch.moves[other], share);
    cloth.frictions[one] = mean(cloth.frictions[one], cloth.frictions[other], byMass);
    cloth.masses[one] = mass;
    cloth.areas[one] += cloth.areas[other];
    cloth.inverseMasses[one] = oneIsHeld || otherIsHeld || mass <= 0.0 ? 0.0 : 1.0 / mass;
    cloth.pinned[one] = cloth.pinned[one] | cloth.pinned[other];
    cloth.pressedOn[one] = std::max(cloth.pressedOn[one], cloth.pressedOn[other]);
    cloth.squeezed[one] = cloth.squeezed[one] | cloth.squeezed[other];
    std::swap(cloth.nextPointThere[cloth.aPointThere[one]], cloth.nextPointThere[cloth.aPointThere[other]]);
    if (cloth.inHand == other) {
        cloth.inHand = one;
    }
}

// The cloth without the particles that became others: `newNumber` says of each particle the one it is, which has a
// lower number or is itself. O(particles + triangles), and it asks for no memory.
void leaveOutParticles(JoinedPanels& cloth) {
    std::vector<uint32_t>& newNumber = cloth.newNumber;
    uint32_t kept = 0;
    for (uint32_t k = 0; k < newNumber.size(); ++k) {
        if (newNumber[k] != k) {
            newNumber[k] = newNumber[newNumber[k]];  // its one has its new number already
            continue;
        }
        const auto move = [&](auto&... ofEach) { ((ofEach[kept] = ofEach[k]), ...); };
        move(cloth.positions, cloth.velocities, cloth.aPointThere, cloth.masses, cloth.inverseMasses, cloth.pinned, cloth.areas,
             cloth.frictions, cloth.pressedOn, cloth.squeezed, cloth.stretch.moves);
        newNumber[k] = kept++;
    }
    const auto shorten = [&](auto&... ofEach) { (ofEach.resize(kept), ...); };
    shorten(cloth.positions, cloth.velocities, cloth.aPointThere, cloth.shareOfPoint, cloth.masses, cloth.inverseMasses, cloth.pinned,
            cloth.areas, cloth.frictions, cloth.pressedOn, cloth.squeezed, cloth.positionsBefore, cloth.positionsAsPartBegan,
            cloth.midPositions, cloth.midVelocities, cloth.airPushes, cloth.stretch.moves, cloth.stretch.alone, cloth.stretch.left,
            cloth.stretch.preconditioned, cloth.stretch.direction, cloth.stretch.changed, cloth.stretch.nearestPlanes);
    std::ranges::fill(cloth.shareOfPoint, 0.0);
    for (uint32_t& particle : cloth.particleOfPoint) {
        particle = newNumber[particle];
        cloth.shareOfPoint[particle] += 1.0;
    }
    for (double& share : cloth.shareOfPoint) {
        share = 1.0 / share;
    }
    for (auto& [a, b, c] : cloth.triangles) {
        a = newNumber[a], b = newNumber[b], c = newNumber[c];
    }
    for (SideAtRest& side : cloth.bendsAtRest.sides) {
        side.a = newNumber[side.a], side.b = newNumber[side.b];
        side.left = newNumber[side.left], side.right = newNumber[side.right];
    }
    for (OpenStitch& stitch : cloth.openStitches) {
        stitch.a = newNumber[stitch.a], stitch.b = newNumber[stitch.b];
    }
    if (cloth.inHand) {
        cloth.inHand = newNumber[*cloth.inHand];
    }
    for (HeldOnPlane& held : cloth.stretch.onPlanes) {
        held.particle = newNumber[held.particle];
    }
    // Two that a plane held may be one now.
    std::vector<uint32_t>& seen = newNumber;  // its numbers are used up: the particles that are held, as a list of marks
    std::ranges::fill(seen, 0U);
    std::erase_if(cloth.stretch.onPlanes, [&](const HeldOnPlane& held) { return seen[held.particle]++ > 0; });
    newNumber.resize(kept);
}

// The particle that this one became, after the others it was sewn to. O(particles it became, one after the other).
uint32_t oneOf(const JoinedPanels& cloth,
               uint32_t particle) {
    while (cloth.newNumber[particle] != particle) {
        particle = cloth.newNumber[particle];
    }
    return particle;
}

// A triangle whose corners the pattern sews to each other, as beside the tip of a dart, has no cloth once they are shut.
// It holds nothing from the start: as a strut between them it would keep them open. O(particles + triangles).
void giveUpTrianglesSewnAway(JoinedPanels& cloth) {
    std::ranges::iota(cloth.newNumber, 0U);
    for (const OpenStitch& stitch : cloth.openStitches) {
        const uint32_t a = oneOf(cloth, stitch.a);
        const uint32_t b = oneOf(cloth, stitch.b);
        cloth.newNumber[std::max(a, b)] = std::min(a, b);
    }
    for (uint32_t t = 0; t < cloth.triangles.size(); ++t) {
        const auto& [a, b, c] = cloth.triangles[t];
        const uint32_t oneOfA = oneOf(cloth, a);
        const uint32_t oneOfB = oneOf(cloth, b);
        const uint32_t oneOfC = oneOf(cloth, c);
        if ((oneOfA == oneOfB || oneOfB == oneOfC || oneOfC == oneOfA) && cloth.trianglesAtRest[t].area > 0.0) {
            cloth.trianglesAtRest[t] = {};
            bendAnew(cloth, t);
        }
    }
}

// Sewing ends here, stitch by stitch: the two particles of each open stitch that met become one, for good, and the
// stitch is gone. Of two that nothing moves none is moved: they stay two. O(open stitches), and O(particles +
// triangles) in a step in which any met; nothing once all are shut.
bool shutStitchesThatMet(JoinedPanels& cloth,
                         double meets) {
    const auto met = [&](const OpenStitch& stitch) {
        return pulls(cloth, stitch) && length(cloth.positions[stitch.b] - cloth.positions[stitch.a]) <= meets;
    };
    if (std::ranges::none_of(cloth.openStitches, met)) {
        return false;
    }
    std::ranges::iota(cloth.newNumber, 0U);
    for (OpenStitch& stitch : cloth.openStitches) {
        stitch.a = oneOf(cloth, stitch.a), stitch.b = oneOf(cloth, stitch.b);
        if (stitch.a != stitch.b && met(stitch)) {
            const auto [one, other] = std::minmax(stitch.a, stitch.b);
            becomeOne(cloth, one, other);
            cloth.newNumber[other] = one;
        }
    }
    for (uint32_t& number : cloth.newNumber) {
        number = oneOf(cloth, number);
    }
    leaveOutParticles(cloth);
    std::erase_if(cloth.openStitches, [](const OpenStitch& stitch) { return stitch.a == stitch.b; });
    sortStitches(cloth);
    return true;
}

}  // namespace

std::string_view nameOf(StepPart part) {
    switch (part) {
    case StepPart::WeightAndAir: return "Weight and air";
    case StepPart::Lengths: return "Lengths and bends";
    case StepPart::Ground: return "Floor and avatar";
    case StepPart::Sewing: return "Seams: sides that met become one";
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
    ClothMotion motion;
    motion.panels.reserve(restShape.panels.size());
    for (std::size_t i = 0; i < restShape.panels.size(); ++i) {
        const std::size_t particles = positions[i].size();
        motion.panels.push_back(
            {.id = restShape.panels[i].id, .positions = std::move(positions[i]), .velocities = std::vector<Vec3>(particles)});
    }
    return motion;
}

namespace {

// A panel's cloth as it was, to take a spot of the flat panel from.
struct ClothBefore {
    const PanelRestShape* panel = nullptr;
    const PanelMotion* motion = nullptr;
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
    const sim::Motion moving = moved ? sim::Motion{.before = was->panel->arrangement, .after = panel.arrangement} : sim::Motion{};
    // A new wrap bends the panel itself, which no motion through space does: each particle goes where the new
    // arrangement puts its spot, plus how far it hung from where the old arrangement put it.
    std::vector<Vec3> arrangedBefore, arrangedNow;
    if (moved && moving.before.wrap != moving.after.wrap) {
        arrangedBefore = sim::arrangedPanel(moving.before, *was->panel->mesh);
        arrangedNow = sim::arrangedPanel(moving.after, mesh);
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
        Vec3 position = there(from->motion->positions.data());
        if (spots[i].above != 0.0 && was && from == &*was) {
            if (front.empty()) {
                const PanelMesh* const before = was->panel->mesh.get();
                front = sim::clothNormals({&before, 1}, {}, {std::span<const Vec3>(was->motion->positions)}).front();
            }
            position = position + normalized(found.blend(front.data())) * spots[i].above;
        }
        Vec3 velocity = there(from->motion->velocities.data());
        if (moved && arrangedBefore.empty()) {
            position = moving(position);
            velocity = moving.turned(velocity);
        } else if (moved) {
            position = arrangedNow[i] + moving.turned(position - there(arrangedBefore.data()));
            velocity = moving.turned(velocity);
        }
        next.positions[i] = position;
        next.velocities[i] = velocity;
    }
    return next;
}

}  // namespace

ClothMotion transferMotion(const ClothRestShape& before,
                           const ClothMotion& motion,
                           const ClothRestShape& after) {
    if (!motion.draped()) {
        return arranged(after);
    }
    const auto clothOf = [&](const PanelRestShape& panel) -> std::optional<ClothBefore> {
        const auto had = std::ranges::find(motion.panels, panel.id, &PanelMotion::id);
        if (had == motion.panels.end() || had->positions.empty()) {
            return std::nullopt;
        }
        return ClothBefore{.panel = &panel, .motion = &*had};
    };
    std::vector<std::vector<bool>> sewn;
    for (const PanelRestShape& panel : after.panels) {
        sewn.emplace_back(panel.mesh->points.size());
    }
    for (const Stitch& stitch : after.stitches) {
        sewn[stitch.panelA][stitch.pointA] = sewn[stitch.panelB][stitch.pointB] = true;
    }
    ClothMotion next{.panels = {}, .seconds = motion.seconds};
    std::optional<ClothMotion> flat;  // worked out only for a panel that needs it
    for (std::size_t i = 0; i < after.panels.size(); ++i) {
        const PanelRestShape& panel = after.panels[i];
        const PanelRestShape* const same = before.find(panel.id);
        std::optional<ClothBefore> was = same ? clothOf(*same) : std::nullopt;
        if (was && was->panel->arrangement == panel.arrangement && sameParticles(*was->panel->mesh, *panel.mesh)) {
            next.panels.push_back(*was->motion);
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

std::vector<std::span<const Vec3>> positionsOf(const ClothMotion& motion) {
    std::vector<std::span<const Vec3>> positions;
    positions.reserve(motion.panels.size());
    for (const PanelMotion& panel : motion.panels) {
        positions.emplace_back(panel.positions);
    }
    return positions;
}

std::vector<WaitingSeam> waitingSeams(const ClothSnapshot& cloth) {
    std::vector<WaitingSeam> waiting;
    for (const Stitch& stitch : cloth.restShape->stitches) {
        const PanelMotion& a = cloth.motion.panels[stitch.panelA];
        const PanelMotion& b = cloth.motion.panels[stitch.panelB];
        if (stitch.pointA >= a.sewing.size() || stitch.pointB >= b.sewing.size() || a.sewing[stitch.pointA] != Sewing::Waiting ||
            b.sewing[stitch.pointB] != Sewing::Waiting) {
            continue;
        }
        if (waiting.empty() || waiting.back().seam != stitch.seam) {  // a seam's stitches follow each other
            waiting.push_back({stitch.seam});
        }
        waiting.back().widest = std::max(waiting.back().widest, length(a.positions[stitch.pointA] - b.positions[stitch.pointB]));
    }
    return waiting;
}

void SimulationWorld::apply(Scene next) {
    if (next.restShape != m_scene.restShape) {
        ClothMotion carried = transferMotion(*m_scene.restShape, motion(), *next.restShape);
        m_pins.clear();
        if (m_grab && !next.restShape->find(m_grab->panel)) {
            m_grab.reset();
        }
        m_scene = std::move(next);
        prepare(std::move(carried));
    } else {
        m_scene = std::move(next);
    }
}

void SimulationWorld::restore(Scene next,
                              const Shared<ClothSnapshot>& source) {
    m_grab.reset();
    m_pins.clear();
    ClothMotion restored = !source                               ? arranged(*next.restShape)
                           : source->restShape == next.restShape ? source->motion
                                                                 : transferMotion(*source->restShape, source->motion, *next.restShape);
    m_scene = std::move(next);
    prepare(std::move(restored));
}

void SimulationWorld::resetAll() {
    m_grab.reset();
    m_pins.clear();
    prepare(arranged(*m_scene.restShape));
}

// The seams of the panels that are laid anew are open again.
void SimulationWorld::resetPanels(std::span<const PanelId> panels) {
    ClothMotion flat = arranged(*m_scene.restShape);
    ClothMotion now = motion();
    for (std::size_t i = 0; i < now.panels.size(); ++i) {
        if (std::ranges::contains(panels, now.panels[i].id)) {
            now.panels[i] = std::move(flat.panels[i]);
        }
    }
    prepare(std::move(now));
}

SimulationWorld::Place SimulationWorld::placeOf(PanelId panel) const {
    const PanelRestShape* const found = m_scene.restShape->find(panel);
    return found ? m_places[static_cast<std::size_t>(found - m_scene.restShape->panels.data())] : Place{};
}

void SimulationWorld::beginGrab(const Grab& grab) {
    // The particle nearest to where the cloth was taken goes with the hand. Found once, here, not in every step.
    if (placeOf(grab.panel).cloth != Place::none) {
        letOutOfHand();
        m_grab = grab;
        takeInHand();
    }
}

// O(points of the panel), when the hand takes hold and when the cloth is another, never in a step.
void SimulationWorld::takeInHand() {
    if (!m_grab) {
        return;
    }
    const Place place = placeOf(m_grab->panel);
    if (place.cloth == Place::none) {
        m_grab.reset();
        return;
    }
    JoinedPanels& cloth = m_cloths[place.cloth];
    const JoinedPanel& panel = cloth.panels[place.index];
    const std::vector<Vec2>& points = m_scene.restShape->panels[panel.panel].mesh->points;
    const auto nearest = std::ranges::min_element(points, {}, [&](Vec2 point) { return length(point - m_grab->materialPoint); });
    cloth.inHand = cloth.particleOfPoint[panel.firstPoint + static_cast<uint32_t>(nearest - points.begin())];
    holdStill(cloth, *cloth.inHand);
    sortStitches(cloth);
}

void SimulationWorld::letOutOfHand() {
    for (JoinedPanels& cloth : m_cloths) {
        if (cloth.inHand) {
            const uint32_t particle = *cloth.inHand;
            cloth.inverseMasses[particle] =
                cloth.pinned[particle] != 0 || cloth.masses[particle] <= 0.0 ? 0.0 : 1.0 / cloth.masses[particle];
            cloth.inHand.reset();
            sortStitches(cloth);
        }
    }
    m_grab.reset();
}

void SimulationWorld::moveGrab(Vec3 target) {
    if (m_grab) {
        m_grab->target = target;
    }
}

void SimulationWorld::endGrab() { letOutOfHand(); }

void SimulationWorld::pin(const Pin& pin) {
    const Place place = placeOf(pin.panel);
    if (place.cloth == Place::none || std::ranges::contains(m_pins, pin)) {
        return;
    }
    JoinedPanels& cloth = m_cloths[place.cloth];
    const JoinedPanel& panel = cloth.panels[place.index];
    if (pin.particle >= panel.points) {
        return;
    }
    m_pins.push_back(pin);
    const uint32_t particle = cloth.particleOfPoint[panel.firstPoint + pin.particle];
    cloth.pinned[particle] = 1;
    holdStill(cloth, particle);
    sortStitches(cloth);
    m_bendsKnowThePins = false;
}

namespace {

constexpr double cm2OfAM2 = 1e4;

// The seams of the cloth as sides between triangles: where two stitches follow each other in a seam and run along a side
// on the outline of both panels. A side joins one other at most: of a seam through the layers of a pleat, the layer that
// shows. O(stitches * log(sides on the outline)).
struct FoundSeamSide {
    std::array<uint32_t, 2> panels{};
    std::array<OutlineTriangle, 2> at;
    std::array<uint32_t, 2> a{}, b{}, farCorner{};  // points of each panel
    SidesRun run = SidesRun::AgainstEachOther;
    double turn = 0.0_rad;
};

std::vector<FoundSeamSide> seamSidesOf(const ClothRestShape& restShape) {
    struct OnOutline {
        OutlineTriangle at;
        bool taken = false;
    };
    std::vector<std::map<std::pair<uint32_t, uint32_t>, OnOutline>> outlines(restShape.panels.size());
    for (std::size_t i = 0; i < restShape.panels.size(); ++i) {
        const PanelMesh& mesh = *restShape.panels[i].mesh;
        for (uint32_t t = 0; t < mesh.triangles.size(); ++t) {
            for (uint32_t side = 0; side < 3; ++side) {
                const auto ends = std::minmax(mesh.triangles[t][side], mesh.triangles[t][(side + 1) % 3]);
                const auto [other, first] = outlines[i].try_emplace(ends, OnOutline{{&mesh, t, side}});
                if (!first) {
                    outlines[i].erase(other);  // it has cloth on both sides
                }
            }
        }
    }
    std::vector<FoundSeamSide> found;
    const auto moves = [&](uint32_t panel) { return restShape.panels[panel].mobility == Mobility::Dynamic; };
    const auto there = [&](uint32_t panel) { return restShape.panels[panel].mobility != Mobility::Excluded; };
    for (const bool layerThatShows : {true, false}) {
        for (std::size_t s = 0; s + 1 < restShape.stitches.size(); ++s) {
            const Stitch& stitch = restShape.stitches[s];
            const Stitch& next = restShape.stitches[s + 1];
            if ((stitch.under == 0.0 || stitch.lap != 0.0) != layerThatShows || stitch.seam != next.seam || stitch.panelA != next.panelA ||
                stitch.panelB != next.panelB || !there(stitch.panelA) || !there(stitch.panelB) ||
                (!moves(stitch.panelA) && !moves(stitch.panelB))) {
                continue;
            }
            const auto a = outlines[stitch.panelA].find(std::minmax(stitch.pointA, next.pointA));
            const auto b = outlines[stitch.panelB].find(std::minmax(stitch.pointB, next.pointB));
            if (a == outlines[stitch.panelA].end() || b == outlines[stitch.panelB].end() || a == b || a->second.taken || b->second.taken) {
                continue;
            }
            a->second.taken = b->second.taken = true;
            const auto corner = [](const OutlineTriangle& at, uint32_t which) {
                return at.mesh->triangles[at.triangle][(at.side + which) % 3];
            };
            const OutlineTriangle& left = a->second.at;
            const OutlineTriangle& right = b->second.at;
            // The side runs as the left triangle has it, and the right one's ends are what those are sewn to.
            const bool asStitched = corner(left, 0) == stitch.pointA;
            const uint32_t rightA = asStitched ? stitch.pointB : next.pointB;
            const uint32_t rightB = asStitched ? next.pointB : stitch.pointB;
            found.push_back({.panels = {stitch.panelA, stitch.panelB},
                             .at = {left, right},
                             .a = {corner(left, 0), rightA},
                             .b = {corner(left, 1), rightB},
                             .farCorner = {corner(left, 2), corner(right, 2)},
                             .run = corner(right, 0) == rightA ? SidesRun::AlongEachOther : SidesRun::AgainstEachOther,
                             .turn = radians((stitch.fold + next.fold) / 2.0)});
        }
    }
    return found;
}

// How hard a fabric is to stretch, for the thread that sews it; one that does not give at all, as in strainTriangles.
double stiffestThread(const StretchStiffness& stiffness) { return std::min(std::max(stiffness.warp, stiffness.weft), stiffest); }

}  // namespace

// Everything a step needs and does not make itself, from where the cloth is now: which panels are one cloth, its
// particles and what they weigh, the grids, the open seams, and the memory a step works in. Stitches whose particles are
// together already are shut at once: that is how a drape that was sewn before is taken up again.
// O(particles + triangles), when the cloth is another or is put back (apply, restore, resetAll), never in a step.
void SimulationWorld::prepare(ClothMotion motion) {
    const std::vector<PanelRestShape>& panels = m_scene.restShape->panels;
    m_seconds = motion.seconds;
    m_cloths.clear();
    m_places.assign(panels.size(), Place{});
    m_stitches = 0;
    m_waitingBesideCloths = 0;
    const auto moves = [&](uint32_t panel) { return panels[panel].mobility == Mobility::Dynamic; };
    const auto there = [&](uint32_t panel) { return panels[panel].mobility != Mobility::Excluded; };
    // Each panel is joined to the lowest one that seams join it to.
    std::vector<uint32_t> joinedTo(panels.size());
    std::ranges::iota(joinedTo, 0U);
    const auto lowest = [&](uint32_t panel) {
        while (joinedTo[panel] != panel) {
            panel = joinedTo[panel];
        }
        return panel;
    };
    for (const Stitch& stitch : m_scene.restShape->stitches) {
        if (moves(stitch.panelA) && moves(stitch.panelB)) {
            const uint32_t a = lowest(stitch.panelA);
            const uint32_t b = lowest(stitch.panelB);
            joinedTo[std::max(a, b)] = std::min(a, b);
        }
    }
    for (uint32_t i = 0; i < panels.size(); ++i) {
        if (!moves(i) || panels[i].mesh->triangles.empty()) {
            continue;
        }
        const uint32_t with = lowest(i);
        if (with == i || m_places[with].cloth == Place::none) {
            m_places[with].cloth = static_cast<uint32_t>(m_cloths.size());
            m_cloths.emplace_back();
        }
        JoinedPanels& cloth = m_cloths[m_places[with].cloth];
        m_places[i] = {.cloth = m_places[with].cloth, .index = static_cast<uint32_t>(cloth.panels.size())};
        const PanelMesh& mesh = *panels[i].mesh;
        const auto firstPoint = static_cast<uint32_t>(cloth.positions.size());
        cloth.panels.push_back({.panel = i,
                                .firstPoint = firstPoint,
                                .firstTriangle = static_cast<uint32_t>(cloth.triangles.size()),
                                .points = static_cast<uint32_t>(mesh.points.size()),
                                .triangles = static_cast<uint32_t>(mesh.triangles.size()),
                                .stretchStiffness = stretchStiffnessOf(mesh),
                                .bendStiffness = bendStiffnessOf(mesh),
                                .dampingTime = dampingTimeOf(mesh)});
        cloth.lightestFabric = cloth.panels.size() == 1 ? mesh.weight : std::min(cloth.lightestFabric, mesh.weight);
        PanelMotion& its = motion.panels[i];
        cloth.positions.insert(cloth.positions.end(), its.positions.begin(), its.positions.end());
        cloth.velocities.insert(cloth.velocities.end(), its.velocities.begin(), its.velocities.end());
        cloth.trianglesAtRest.append_range(trianglesAtRest(mesh));
        cloth.panelOfTriangle.insert(cloth.panelOfTriangle.end(), mesh.triangles.size(), static_cast<uint32_t>(cloth.panels.size() - 1));
        cloth.masses.resize(cloth.positions.size(), 0.0);
        cloth.areas.resize(cloth.positions.size(), 0.0);
        cloth.frictions.resize(cloth.positions.size(), mesh.friction);
        for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
            const auto& [a, b, c] = mesh.triangles[t];
            cloth.triangles.push_back({a + firstPoint, b + firstPoint, c + firstPoint});
            // A third of every triangle hangs on each of its corners.
            const double third = std::abs(cross(mesh.points[b] - mesh.points[a], mesh.points[c] - mesh.points[a])) / 6.0;
            for (const uint32_t corner : cloth.triangles.back()) {
                cloth.areas[corner] += third;
                cloth.masses[corner] += third * mesh.weight / cm2OfAM2;
            }
        }
    }

    // A point of a panel, as a particle of the cloth it is sewn to; one of a panel that does not move is given to that
    // cloth as a particle that nothing moves.
    std::vector<std::map<std::pair<uint32_t, uint32_t>, uint32_t>> unmoved(m_cloths.size());
    for (uint32_t i = 0; i < panels.size(); ++i) {
        motion.panels[i].sewing.assign(motion.panels[i].positions.size(), Sewing::None);
    }
    const auto pointIn = [&](uint32_t which, uint32_t panel, uint32_t point) {
        JoinedPanels& cloth = m_cloths[which];
        if (m_places[panel].cloth == which) {
            return cloth.panels[m_places[panel].index].firstPoint + point;
        }
        const auto [known, isNew] = unmoved[which].try_emplace({panel, point}, static_cast<uint32_t>(cloth.positions.size()));
        if (isNew) {
            cloth.unmovedPoints.push_back({panel, point});
            cloth.positions.push_back(motion.panels[panel].positions[point]);
            cloth.velocities.emplace_back();
            cloth.masses.push_back(0.0);
            cloth.areas.push_back(0.0);
            cloth.frictions.push_back(panels[panel].mesh->friction);
        }
        return known->second;
    };
    for (const Stitch& stitch : m_scene.restShape->stitches) {
        const uint32_t which = m_places[stitch.panelA].cloth != Place::none ? m_places[stitch.panelA].cloth : m_places[stitch.panelB].cloth;
        if (!there(stitch.panelA) || !there(stitch.panelB)) {
            continue;
        }
        ++m_stitches;
        if (which == Place::none) {  // both panels are frozen
            PanelMotion& a = motion.panels[stitch.panelA];
            PanelMotion& b = motion.panels[stitch.panelB];
            const bool open = length(a.positions[stitch.pointA] - b.positions[stitch.pointB]) > SolverSettings{}.seamMeets;
            m_waitingBesideCloths += open ? 1 : 0;
            a.sewing[stitch.pointA] = b.sewing[stitch.pointB] = open ? Sewing::Waiting : Sewing::Shut;
            continue;
        }
        const PanelMesh& a = *panels[stitch.panelA].mesh;
        const PanelMesh& b = *panels[stitch.panelB].mesh;
        const double ofA = stiffestThread(stretchStiffnessOf(a));
        const double ofB = stiffestThread(stretchStiffnessOf(b));
        constexpr double longThread = 1.0_cm;
        const double ofSeam = std::min(a.particleDistance, b.particleDistance);
        m_cloths[which].openStitches.push_back({.a = pointIn(which, stitch.panelA, stitch.pointA),
                                                .b = pointIn(which, stitch.panelB, stitch.pointB),
                                                .stiffness = std::min(ofA, ofB) * ofSeam / longThread,
                                                .mostPull = std::min(ofA, ofB) * ofSeam});
    }
    for (const FoundSeamSide& found : seamSidesOf(*m_scene.restShape)) {
        const uint32_t which =
            m_places[found.panels[0]].cloth != Place::none ? m_places[found.panels[0]].cloth : m_places[found.panels[1]].cloth;
        if (which == Place::none) {
            continue;
        }
        JoinedPanels& cloth = m_cloths[which];
        SeamSide side;
        side.run = found.run;
        side.turn = found.turn;
        for (std::size_t i = 0; i < 2; ++i) {
            const uint32_t panel = found.panels[i];
            SeamSide::Half& half = i == 0 ? side.left : side.right;
            half = {.at = found.at[i],
                    .a = pointIn(which, panel, found.a[i]),
                    .b = pointIn(which, panel, found.b[i]),
                    .farCorner = pointIn(which, panel, found.farCorner[i])};
            if (m_places[panel].cloth == which) {
                half.triangle = cloth.panels[m_places[panel].index].firstTriangle + found.at[i].triangle;
            }
        }
        cloth.seamSides.push_back(side);
    }

    for (std::size_t c = 0; c < m_cloths.size(); ++c) {
        JoinedPanels& cloth = m_cloths[c];
        const std::size_t count = cloth.positions.size();
        cloth.particleOfPoint.resize(count);
        std::ranges::iota(cloth.particleOfPoint, 0U);
        cloth.nextPointThere = cloth.aPointThere = cloth.newNumber = cloth.particleOfPoint;
        cloth.shareOfPoint.assign(count, 1.0);
        cloth.pinned.assign(count, 0);
        std::fill(cloth.pinned.end() - static_cast<std::ptrdiff_t>(cloth.unmovedPoints.size()), cloth.pinned.end(), std::uint8_t{1});
        for (const Pin& pin : m_pins) {
            if (const Place place = placeOf(pin.panel); place.cloth == c) {
                cloth.pinned[cloth.panels[place.index].firstPoint + pin.particle] = 1;
            }
        }
        cloth.inverseMasses.assign(count, 0.0);
        for (std::vector<Vec3>* const each :
             {&cloth.positionsBefore, &cloth.positionsAsPartBegan, &cloth.midPositions, &cloth.midVelocities, &cloth.airPushes,
              &cloth.stretch.moves, &cloth.stretch.left, &cloth.stretch.preconditioned, &cloth.stretch.direction, &cloth.stretch.changed}) {
            each->resize(count);
        }
        cloth.pressedOn.resize(count);
        cloth.squeezed.resize(count);
        cloth.stretch.alone.resize(count);
        cloth.stretch.nearestPlanes.resize(count);
        cloth.stretch.onPlanes.reserve(count);
        cloth.stretch.strained.resize(cloth.triangles.size());
        std::vector<const PanelMesh*> meshes;
        meshes.reserve(cloth.panels.size());
        for (const JoinedPanel& panel : cloth.panels) {
            meshes.push_back(panels[panel.panel].mesh.get());
        }
        cloth.stretch.grids = gridsOver(meshes);
        cloth.stretch.coarsest = {};
        if (!cloth.stretch.grids.empty() && cloth.stretch.grids.back().ofNode.size() <= NodesTogether::most) {
            const std::size_t size = 3 * cloth.stretch.grids.back().ofNode.size();
            cloth.stretch.coarsest = {
                .rows = std::vector<double>(size * size), .moves = std::vector<double>(size), .normals = std::vector<Vec3>(count)};
        }
        double fastestSquared = 0.0;
        for (uint32_t k = 0; k < count; ++k) {
            cloth.inverseMasses[k] = cloth.pinned[k] == 0 && cloth.masses[k] > 0.0 ? 1.0 / cloth.masses[k] : 0.0;
            if (cloth.pinned[k] != 0) {
                cloth.velocities[k] = {};
            }
            fastestSquared = std::max(fastestSquared, dot(cloth.velocities[k], cloth.velocities[k]));
        }
        cloth.fastestSpeed = std::sqrt(fastestSquared);
        sortStitches(cloth);
    }
    prepareBends();
    // The turns of the drape, and of cloth that has none yet as it is seen now.
    for (JoinedPanels& cloth : m_cloths) {
        giveUpTrianglesSewnAway(cloth);
        shutStitchesThatMet(cloth, SolverSettings{}.seamMeets);
        bendAcrossNearSeams(cloth);
        roomForPairs(cloth);
        for (const JoinedPanel& panel : cloth.panels) {
            const std::vector<double>& kept = motion.panels[panel.panel].turns;
            for (uint32_t s = 0; s < panel.sides; ++s) {
                const uint32_t side = panel.firstSide + s;
                cloth.turns[side] = kept.size() == panel.sides ? kept[s] : turnSeenFirst(cloth.bendsAtRest.sides[side], cloth.positions);
            }
        }
    }
    for (uint32_t i = 0; i < panels.size(); ++i) {
        if (m_places[i].cloth != Place::none) {
            motion.panels[i] = {.id = panels[i].id, .positions = {}, .velocities = {}};
        }
    }
    m_unmoved = std::move(motion);
    takeInHand();
}

// What the cloth holds against bending, which is another beside pinned cloth. O(triangles), and it asks for memory:
// before the first step, and before the first step after a pin was added.
void SimulationWorld::prepareBends() {
    for (JoinedPanels& cloth : m_cloths) {
        BendsAtRest& bends = cloth.bendsAtRest;
        const bool first = cloth.turns.empty();
        bends = {};
        cloth.seamSideOf.clear();
        for (JoinedPanel& panel : cloth.panels) {
            const auto index = static_cast<uint32_t>(&panel - cloth.panels.data());
            const PanelMesh& mesh = *m_scene.restShape->panels[panel.panel].mesh;
            std::vector<bool> held(mesh.points.size(), false);
            for (std::size_t point = 0; point < held.size(); ++point) {
                held[point] = cloth.pinned[cloth.particleOfPoint[panel.firstPoint + point]] != 0;
            }
            BendsAtRest its = bendsAtRest(mesh, held);
            panel.firstSide = static_cast<uint32_t>(bends.sides.size());
            for (SideAtRest side : its.sides) {
                for (uint32_t* const end : {&side.a, &side.b, &side.left, &side.right}) {
                    *end = cloth.particleOfPoint[panel.firstPoint + *end];
                }
                bends.sides.push_back(side);
            }
            for (TriangleBendAtRest triangle : its.triangles) {
                for (uint32_t& side : triangle.sides) {
                    side += side == TriangleBendAtRest::noSide ? 0 : panel.firstSide;
                }
                bends.triangles.push_back(triangle);
            }
            bends.responses.append_range(its.responses);
            cloth.seamSideOf.resize(bends.sides.size(), JoinedPanels::notOfASeam);
            // The sides of its seams come after its own: of a seam between two panels that move, the first one's.
            for (uint32_t s = 0; s < cloth.seamSides.size(); ++s) {
                SeamSide& side = cloth.seamSides[s];
                const uint32_t triangle = side.left.triangle != TriangleBendAtRest::noSide ? side.left.triangle : side.right.triangle;
                if (cloth.panelOfTriangle[triangle] == index) {
                    side.side = static_cast<uint32_t>(bends.sides.size());
                    bends.sides.emplace_back();
                    bends.responses.emplace_back();
                    cloth.seamSideOf.push_back(s);
                }
            }
            panel.sides = static_cast<uint32_t>(bends.sides.size()) - panel.firstSide;
        }
        cloth.stretch.bent.resize(bends.sides.size());
        if (first) {
            cloth.turns.assign(bends.sides.size(), 0.0);
        }
        cloth.stiffnessOfSideAlone.assign(bends.sides.size(), 0.0);
        cloth.dampingOfSideAlone.assign(bends.sides.size(), 0.0);
        for (std::size_t t = 0; t < bends.triangles.size(); ++t) {
            constexpr std::array<std::size_t, 3> ofItself{0, 3, 5};
            const TriangleBendAtRest& triangle = bends.triangles[t];
            for (std::size_t side = 0; side < 3; ++side) {
                if (triangle.sides[side] != TriangleBendAtRest::noSide) {
                    cloth.stiffnessOfSideAlone[triangle.sides[side]] += triangle.stiffness[ofItself[side]];
                    cloth.dampingOfSideAlone[triangle.sides[side]] +=
                        triangle.stiffness[ofItself[side]] * cloth.panels[cloth.panelOfTriangle[t]].dampingTime;
                }
            }
        }
        for (uint32_t t = 0; t < cloth.triangles.size(); ++t) {
            if (cloth.trianglesAtRest[t].area <= 0.0) {
                bendAnew(cloth, t);  // sewn to nothing (leaveOutParticles)
            }
        }
        for (SeamSide& side : cloth.seamSides) {
            if (side.bends) {
                joinAcross(cloth, side);
            }
        }
    }
    m_bendsKnowThePins = true;
}

// TODO(refactor/solver): cloth goes through cloth.
// O(particles + triangles) of the panels that move. It asks for no memory and copies no particle data.
Diagnostics SimulationWorld::step(const SolverSettings& settings) {
    if (empty()) {
        return {};
    }
    if (!m_bendsKnowThePins) {
        prepareBends();
        std::ranges::for_each(m_cloths, findPairs);
    }
    const auto began = std::chrono::steady_clock::now();
    Diagnostics diagnostics{.stitchesWaiting = m_waitingBesideCloths, .stitchesShut = m_stitches};
    for (JoinedPanels& cloth : m_cloths) {
        if (cloth.someAreUnder) {
            auto clock = std::chrono::steady_clock::now();
            diagnostics.broughtOut += bringOut(cloth.positions, cloth.leavesBy, cloth.inverseMasses, cloth.triangles, m_scene.environment,
                                               settings.comesOutAt * settings.deltaTime, settings.planeTolerance);
            addTime(diagnostics, StepPart::Repair, clock);
        } else {
            cloth.leavesBy.clear();
        }
        std::swap(cloth.positions, cloth.positionsBefore);  // no copy: where the particles are becomes where they were
        // The hand: the particle it took goes to where the hand is, and the cloth follows it. O(1).
        std::optional<LedByHand> led;
        if (cloth.inHand && m_grab) {
            led = LedByHand{*cloth.inHand, m_grab->target};
            cloth.velocities[*cloth.inHand] = {};
        }
        moveParticles(cloth, m_scene.environment, settings, led, diagnostics);
        auto clock = std::chrono::steady_clock::now();
        if (!cloth.openStitches.empty()) {
            const bool shut = shutStitchesThatMet(cloth, settings.seamMeets);
            const bool bends = bendAcrossNearSeams(cloth);
            if (shut || bends) {
                findPairs(cloth);
            }
        }
        addTime(diagnostics, StepPart::Sewing, clock);
        diagnostics.stitchesClosing += cloth.closing;
        diagnostics.stitchesWaiting += cloth.openStitches.size() - cloth.closing;
    }
    diagnostics.stitchesShut -= diagnostics.stitchesClosing + diagnostics.stitchesWaiting;
    m_seconds += settings.deltaTime;
    diagnostics.seconds = m_seconds;
    const double whole = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    diagnostics.milliseconds[static_cast<std::size_t>(StepPart::Rest)] = std::max(0.0, whole - diagnostics.whole());
    return diagnostics;
}

// Where every point of every panel is: at its particle. O(points).
ClothMotion SimulationWorld::motion() const {
    ClothMotion made = m_unmoved;
    made.seconds = m_seconds;
    for (const JoinedPanels& cloth : m_cloths) {
        for (const JoinedPanel& panel : cloth.panels) {
            PanelMotion& its = made.panels[panel.panel];
            const auto ofEach = [&](const auto& ofParticles, auto& ofPointsOut) {
                ofPointsOut.reserve(panel.points);
                for (uint32_t point = 0; point < panel.points; ++point) {
                    ofPointsOut.push_back(ofParticles[cloth.particleOfPoint[panel.firstPoint + point]]);
                }
            };
            ofEach(cloth.positions, its.positions);
            ofEach(cloth.velocities, its.velocities);
            ofEach(cloth.pressedOn, its.pressedOn);
            ofEach(cloth.squeezed, its.squeezed);
            const auto firstTurn = cloth.turns.begin() + panel.firstSide;
            its.turns.assign(firstTurn, firstTurn + panel.sides);
            its.sewing.reserve(panel.points);
            for (uint32_t point = 0; point < panel.points; ++point) {
                const bool alone = cloth.nextPointThere[panel.firstPoint + point] == panel.firstPoint + point;
                its.sewing.push_back(alone ? Sewing::None : Sewing::Shut);
            }
        }
        const std::size_t firstUnmoved = cloth.particleOfPoint.size() - cloth.unmovedPoints.size();
        const auto sewingOf = [&](uint32_t point) -> Sewing& {
            if (point >= firstUnmoved) {
                const JoinedPanels::UnmovedPoint& there = cloth.unmovedPoints[point - firstUnmoved];
                return made.panels[there.panel].sewing[there.point];
            }
            const JoinedPanel& panel = *std::ranges::find_if(
                cloth.panels, [&](const JoinedPanel& each) { return point >= each.firstPoint && point < each.firstPoint + each.points; });
            return made.panels[panel.panel].sewing[point - panel.firstPoint];
        };
        for (std::size_t point = firstUnmoved; point < cloth.particleOfPoint.size(); ++point) {
            sewingOf(static_cast<uint32_t>(point)) = cloth.nextPointThere[point] == point ? Sewing::None : Sewing::Shut;
        }
        for (std::size_t s = 0; s < cloth.openStitches.size(); ++s) {
            for (const uint32_t end : {cloth.openStitches[s].a, cloth.openStitches[s].b}) {
                const uint32_t first = cloth.aPointThere[end];
                uint32_t point = first;
                do {
                    sewingOf(point) = s < cloth.closing ? Sewing::Closing : Sewing::Waiting;
                    point = cloth.nextPointThere[point];
                } while (point != first);
            }
        }
    }
    return made;
}

Shared<ClothSnapshot> SimulationWorld::snapshot() const {
    return empty() ? nullptr : std::make_shared<const ClothSnapshot>(m_scene.restShape, motion());
}

}  // namespace twintailor::cloth
