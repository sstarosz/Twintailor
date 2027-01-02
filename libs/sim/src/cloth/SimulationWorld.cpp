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

// What the cloth in gathers is as long as along its seam (TriangleInGathers), as it lies where the part of the step
// begins, and longer by what has its threads push back as hard as the folds do: always as hard, however deep the folds
// are. So the folds are made where more than that squeezes the cloth, and undone where less does.
// O(those triangles).
void giveInGathers(JoinedPanels& cloth,
                   std::span<const Vec3> positions) {
    for (const TriangleInGathers& each : cloth.trianglesInGathers) {
        TriangleAtRest& rest = cloth.trianglesAtRest[each.triangle];
        if (rest.area <= 0.0) {
            continue;
        }
        const auto& [a, b, c] = cloth.triangles[each.triangle];
        const Threads threads = threadsOf(each.asCut, positions[a], positions[b], positions[c]);
        const double lies = length(threads.warp * each.warp + threads.weft * each.weft);
        const double isLong = std::clamp(lies * (1.0 + each.foldsAt), each.shortest, 1.0);
        // As if it had been cut so much shorter that way, and as wide as it is across.
        const double more = 1.0 / isLong - 1.0;
        const double alongB = more * (each.warp * each.asCut.warpB + each.weft * each.asCut.weftB);
        const double alongC = more * (each.warp * each.asCut.warpC + each.weft * each.asCut.weftC);
        rest.warpB = each.asCut.warpB + alongB * each.warp, rest.warpC = each.asCut.warpC + alongC * each.warp;
        rest.weftB = each.asCut.weftB + alongB * each.weft, rest.weftC = each.asCut.weftC + alongC * each.weft;
    }
}

// The bends that the folds of gathers begin from (SolverSettings::gathersBegin). Made by the fabric's own bending: what
// one particle gets, its neighbours get back. O(triangles in gathers).
void beginGathers(JoinedPanels& cloth,
                  const SolverSettings& settings) {
    for (const TriangleInGathers& each : cloth.trianglesInGathers) {
        for (const uint32_t side : cloth.bendsAtRest.triangles[each.triangle].sides) {
            if (side != TriangleBendAtRest::noSide) {
                cloth.stretch.bent[side].turn += side % 2 == 0 ? settings.gathersBegin : -settings.gathersBegin;
            }
        }
    }
}

// Every triangle where the particles are now, and what it holds in a part of a step of `seconds`. O(triangles).
void strainTriangles(JoinedPanels& cloth,
                     std::span<const Vec3> positions,
                     double seconds) {
    constexpr double leastCosine = 0.05;  // of threads that lie along each other: the push stays finite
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
        const double holdsShear = std::min(stiffness.shear, stiffest) * by;
        // By the angle and not its sine, which hardly grows any more as the threads come to lie along each other.
        const double angle = std::asin(std::clamp(sine, -1.0, 1.0));
        const double angleBySine = 1.0 / std::max(std::cos(angle), leastCosine);
        const double holdsLocked = std::abs(angle) > locksAt ? std::min(stiffness.locked, stiffest) * by * angleBySine : 0.0;
        strained[t] = {.alongWarp = alongWarp,
                       .alongWeft = alongWeft,
                       .shearByWarp = (alongWeft - alongWarp * sine) * (1.0 / warp),
                       .shearByWeft = (alongWarp - alongWeft * sine) * (1.0 / weft),
                       .strain = {warp - 1.0, weft - 1.0, sine},
                       .warp = holdsWarp,
                       .weft = holdsWeft,
                       .shear = holdsShear + holdsLocked * angleBySine,
                       .pullsBack = holdsShear * sine + holdsLocked * (angle - std::copysign(locksAt, angle)),
                       .acrossWarp = holdsWarp * std::max(warp - 1.0, 0.0) / warp,
                       .acrossWeft = holdsWeft * std::max(weft - 1.0, 0.0) / weft};
    }
}

// How far every side is turned from how it was cut, where the particles are now, and how its turn
// grows as they move. Where the particles are says a turn only up to a whole one round: a side goes on from the turn it
// had (`turnsInOut`, the drape's), by the shorter way, and writes the new one there. But cloth does not go through itself
// at a side: what would be turned farther than a little past shut has swung over flat. O(sides).
void bendSides(std::span<BentSide> bentOut,
               std::span<double> turnsInOut,
               std::span<const SideAtRest> atRest,
               std::span<const Vec3> positions) {
    constexpr double mostTurned = std::numbers::pi + 0.5_rad;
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
        const double fromFlat = std::atan2(dot(cross(ofRight, ofLeft), side) / along, dot(ofRight, ofLeft));
        const double had = turnsInOut[s] + rest.turn;
        const double goesOn = had + std::remainder(fromFlat - had, 2.0 * std::numbers::pi);
        const double turn = (std::abs(goesOn) > mostTurned ? fromFlat : goesOn) - rest.turn;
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

// A fold begins where flat cloth is sewn to itself (SolverSettings::foldAsCut). It is the fabric's own bending that begins
// it, so nothing is pushed: what one particle gets, its neighbours get back. It goes the way the creases there go. Where
// there are none it goes on as the cloth is turned already, and flat cloth goes to the back: its fronts come together, as
// in a tuck that is sewn from inside. Returns between how many stitches the cloth is still to fold. O(sides to fold).
std::size_t beginFolds(JoinedPanels& cloth,
                       std::span<const Vec3> positions,
                       double seconds,
                       const SolverSettings& settings) {
    std::size_t toBegin = 0;
    for (OpenStitch& stitch : cloth.openStitches | std::views::take(cloth.closing)) {
        stitch.drawnFlatTo = 0.0_cm;
        if (stitch.throughSeamSide != OpenStitch::none && !cloth.seamSides[stitch.throughSeamSide].bends) {
            continue;
        }
        const std::span<const SideToFold> sides = std::span(cloth.sidesToFold).subspan(stitch.firstToFold, stitch.sidesToFold);
        const auto turnsWith = [&](const SideToFold& each) {  // for each radian from the one point to the other
            const BendResponse& response = cloth.bendsAtRest.responses[each.side];
            return response[0] * each.curve[0] + response[1] * each.curve[1] + response[2] * each.curve[2];
        };
        double creased = 0.0;
        double turned = 0.0;
        double all = 0.0;
        for (const SideToFold& each : sides) {
            const double turns = turnsWith(each);
            const double asCut = cloth.bendsAtRest.sides[each.side].turn;
            creased += asCut * turns;
            turned += (cloth.turns[each.side] + asCut) * turns;
            all += turns * turns;
        }
        turned = all > 0.0 ? turned / all : 0.0;
        if (stitch.foldsTo == 0.0) {
            stitch.foldsTo = std::copysign(1.0, creased != 0.0 ? creased : std::abs(turned) > settings.foldLeans ? turned : 1.0);
        }
        // Where only some of that cloth is soft enough to fold, its stiff part has hardly left the way of the thread by then,
        // and would be pressed out on the other side of it.
        const double begun = std::min(settings.foldBegun / stitch.shareThatFolds, settings.foldAsCut / 2.0);
        const double squeezed = std::max(0.0, stitch.flatFor - settings.bendsAloneFor) * settings.squeezesToFold;
        // Squeezed as far as it is to be it goes on as it leans: its weight may hold it short of foldBegun for good.
        const bool leansFarEnough = creased == 0.0 && std::abs(turned) > settings.foldLeans && 1.0 - squeezed <= settings.squeezedToFold;
        // Cloth that lies between the two points is turned on until all of it is on one side of the thread.
        const bool goesOnByItself = !stitch.foldIsCaught && (leansFarEnough || turned * stitch.foldsTo >= begun);
        if (all == 0.0 || goesOnByItself || (std::abs(turned) >= settings.foldAsCut && !stitch.foldIsCaught)) {
            continue;
        }
        // Its creases turn it by a part of that already.
        const double stillToTurn = std::copysign(std::max(0.0, settings.foldAsCut - std::abs(creased) / all), stitch.foldsTo);
        for (const SideToFold& each : sides) {
            if (cloth.bendsAtRest.sides[each.side].turn == 0.0) {
                cloth.stretch.bent[each.side].turn = cloth.turns[each.side] - stillToTurn * turnsWith(each);
            }
        }
        ++toBegin;
        stitch.flatFor += seconds;
        // Cloth that is squeezed farther than that already folds, in several places: it is turned to and fro, and so as
        // little as flat cloth from the one point to the other. Its thread would hang slack, and the seam stay open for good.
        const bool foldsAlready = length(positions[stitch.b] - positions[stitch.a]) < stitch.clothBetween * settings.squeezedToFold;
        if (!stitch.areNeighbours && !foldsAlready) {
            stitch.drawnFlatTo = stitch.clothBetween * std::max(settings.squeezedToFold, 1.0 - squeezed);
        }
    }
    return toBegin;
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

// How the cloth and the threads of its open seams pull at each particle where it is as the part of the step begins, and
// the table of how that changes. O(particles + pairs + triangles), one pass over each.
void fillPulls(JoinedPanels& cloth,
               double seconds) {
    PullTable& pulls = cloth.stretch.pulls;
    std::vector<Vec3>& pulled = cloth.stretch.pulled;
    std::ranges::fill(pulls.blocks, PullTable::Block{});
    std::ranges::fill(pulled, Vec3{});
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
        // The fabric's damping holds against what a side turned since the part began.
        std::array<double, 3> turns{};
        for (std::size_t i = 0; i < 3; ++i) {
            if (const uint32_t side = bend.sides[i]; side != TriangleBendAtRest::noSide) {
                const double since = cloth.turns[side] - cloth.stretch.turnsAsPartBegan[side];
                turns[i] = (cloth.stretch.bent[side].turn + since * panel.dampingTime / seconds) * seconds * seconds;
            }
        }
        const std::array<double, 3> moments{k[0] * turns[0] + k[1] * turns[1] + k[2] * turns[2],
                                            k[1] * turns[0] + k[3] * turns[1] + k[4] * turns[2],
                                            k[2] * turns[0] + k[4] * turns[1] + k[5] * turns[2]};
        std::array<Vec3, 3> beyond{};
        for (std::size_t i = 0; i < 3; ++i) {
            if (bend.sides[i] == TriangleBendAtRest::noSide) {
                continue;
            }
            const std::array<Vec3, 4>& by = cloth.stretch.bent[bend.sides[i]].turnsBy;
            const SideAtRest& side = cloth.bendsAtRest.sides[bend.sides[i]];
            pulled[side.a] = pulled[side.a] - by[0] * moments[i];
            pulled[side.b] = pulled[side.b] - by[1] * moments[i];
            pulled[side.left] = pulled[side.left] - by[2] * moments[i];
            pulled[side.right] = pulled[side.right] - by[3] * moments[i];
            if (its.beforeShut) {
                continue;
            }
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
        const double sheared = now.pullsBack;
        addToCorners(pulled, cloth.triangles[t], rest, (now.alongWarp * (now.warp * now.strain.warp) + now.shearByWarp * sheared) * -1.0,
                     (now.alongWeft * (now.weft * now.strain.weft) + now.shearByWeft * sheared) * -1.0);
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
        pulled[stitch.a] = pulled[stitch.a] + stitch.pull * (seconds * seconds);
        pulled[stitch.b] = pulled[stitch.b] - stitch.pull * (seconds * seconds);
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
        grid.pulls.ofNode.resize(nodes);
        grid.pulls.isMet.resize(nodes);
        grid.pulls.met.reserve(nodes);
        grids.push_back(std::move(grid));
    }
    return grids;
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

void add(Symmetric3& to,
         const PullTable::Block& pull,
         double times) {
    const double half = 0.5 * times;
    to.xx += times * pull[0], to.xy += half * (pull[1] + pull[3]), to.xz += half * (pull[2] + pull[6]);
    to.yy += times * pull[4], to.yz += half * (pull[5] + pull[7]), to.zz += times * pull[8];
}

// The simple preconditioner: every particle by itself, as if its neighbours stood still, each way it can move: cloth
// that is not flat is stiff along its threads, which lie along no axis. O(particles + pairs).
void particlesAlone(StretchSolve& solve,
                    std::span<const double> masses) {
    const PullTable& pulls = solve.pulls;
    for (std::size_t k = 0; k < masses.size(); ++k) {
        solve.holding[k] = {.xx = masses[k], .yy = masses[k], .zz = masses[k]};
    }
    for (std::size_t k = 0; k < masses.size(); ++k) {
        for (uint32_t pair = pulls.firstPair[k]; pair < pulls.firstPair[k + 1]; ++pair) {
            add(solve.holding[k], pulls.blocks[pair], -1.0);
            add(solve.holding[pulls.higher[pair]], pulls.blocks[pair], -1.0);
        }
        solve.alone[k] = inverseOf(solve.holding[k]);  // its pairs with lower particles are in it already
    }
}

// `each(node, share)` for each node that moves a particle, and how far. A particle that is a point of several panels
// moves with the nodes of all of them, by as much less of each. O(points it is).
template <class Each>
void nodesOfParticle(const PatternGrid& grid,
                     const JoinedPanels& cloth,
                     uint32_t particle,
                     const Each& each) {
    const uint32_t first = cloth.aPointThere[particle];
    uint32_t point = first;
    do {
        for (std::size_t slot = 0; slot < 4; ++slot) {
            if (const double share = grid.sharesOfPoint[point][slot] * cloth.shareOfPoint[particle]; share > 0.0) {
                each(grid.nodesOfPoint[point][slot], share);
            }
        }
        point = cloth.nextPointThere[point];
    } while (point != first);
}

// The equations of keepLengths for the nodes of a grid instead of the particles, from the pulls between the particles.
// `each(node, share, pulls)` is told of each particle and each node that moves it: what is gathered in `pulls` times the
// share, and the same turned about its diagonal with the two nodes changed over, is what the node holds as others move.
// `alongPlanes(block, lower, higher)` leaves of a block what the two particles are free to move. A particle that
// nothing moves moves with no node. O(particles + pairs).
template <class AlongPlanes, class Each>
void pullsOnNodes(PatternGrid& grid,
                  const JoinedPanels& cloth,
                  const AlongPlanes& alongPlanes,
                  const Each& each) {
    const PullTable& table = cloth.stretch.pulls;
    PullsOnNodes& pulls = grid.pulls;
    for (uint32_t k = 0; k < cloth.positions.size(); ++k) {
        if (cloth.inverseMasses[k] <= 0.0) {
            continue;
        }
        const auto gather = [&](uint32_t particle, const PullTable::Block& block) {
            nodesOfParticle(grid, cloth, particle, [&](uint32_t node, double share) {
                if (pulls.isMet[node] == 0) {
                    pulls.isMet[node] = 1;
                    pulls.met.push_back(node);
                }
                std::array<double, 9>& to = pulls.ofNode[node];
                for (std::size_t i = 0; i < to.size(); ++i) {
                    to[i] += block[i] * share;
                }
            });
        };
        Symmetric3 own = cloth.stretch.holding[k];  // half of it: it is added as it is and turned
        const Symmetric3& held = cloth.stretch.heldByContact[k];
        own.xx += held.xx, own.xy += held.xy, own.xz += held.xz, own.yy += held.yy, own.yz += held.yz, own.zz += held.zz;
        gather(k, alongPlanes({own.xx / 2.0, own.xy / 2.0, own.xz / 2.0, own.xy / 2.0, own.yy / 2.0, own.yz / 2.0, own.xz / 2.0,
                               own.yz / 2.0, own.zz / 2.0},
                              k, k));
        for (uint32_t pair = table.firstPair[k]; pair < table.firstPair[k + 1]; ++pair) {
            if (const uint32_t higher = table.higher[pair]; cloth.inverseMasses[higher] > 0.0) {
                gather(higher, alongPlanes(table.blocks[pair], k, higher));
            }
        }
        nodesOfParticle(grid, cloth, k, [&](uint32_t node, double share) { each(node, share, pulls); });
        for (const uint32_t node : pulls.met) {
            pulls.isMet[node] = 0;
            pulls.ofNode[node] = {};
        }
        pulls.met.clear();
    }
}

// How easily the cloth that moves with each node of a grid is moved: the equations of keepLengths for a node alone,
// as if the other nodes stood still. O(particles + pairs) for a grid, once in a step.
void easeOfNodes(PatternGrid& grid,
                 const JoinedPanels& cloth) {
    std::ranges::fill(grid.easeOfNode, Symmetric3{});
    pullsOnNodes(
        grid, cloth, [](const PullTable::Block& block, uint32_t, uint32_t) { return block; },
        [&](uint32_t node, double share, const PullsOnNodes& pulls) { add(grid.easeOfNode[node], pulls.ofNode[node], 2.0 * share); });
    for (Symmetric3& each : grid.easeOfNode) {
        each = inverseOf(each);
    }
}

// The equations of keepLengths for the nodes of the coarsest grid all together, as they move each other through the cloth
// and through its seams: each grid lies over one pattern piece, and this alone tells the solve that a pull goes on into
// the next piece. A particle that is held moves along its plane only. Made ready to be solved (Cholesky).
// O(particles + pairs + nodes³), once in a step.
void joinNodes(NodesTogether& together,
               PatternGrid& grid,
               const JoinedPanels& cloth) {
    const std::size_t size = 3 * grid.ofNode.size();
    std::vector<double>& rows = together.rows;
    std::ranges::fill(rows, 0.0);
    std::ranges::fill(together.normals, Vec3{});
    for (const HeldOnPlane& held : cloth.stretch.onPlanes) {
        together.normals[held.particle] = held.plane.normal;
    }
    const auto alongPlanes = [&](PullTable::Block block, uint32_t lower, uint32_t higher) {
        // What the block has along the lower one's normal, down each column, and along the higher one's, in each row.
        for (const auto& [normal, next, step] : {std::tuple{together.normals[lower], std::size_t{3}, std::size_t{1}},
                                                 std::tuple{together.normals[higher], std::size_t{1}, std::size_t{3}}}) {
            if (dot(normal, normal) <= 0.0) {
                continue;
            }
            for (std::size_t line = 0; line < 3; ++line) {
                double& x = block[line * step];
                double& y = block[line * step + next];
                double& z = block[line * step + 2 * next];
                const Vec3 kept = Vec3{x, y, z} - normal * dot(normal, Vec3{x, y, z});
                x = kept.x, y = kept.y, z = kept.z;
            }
        }
        return block;
    };
    // Only what is under the diagonal is read, so only that is written, and on it what is there twice.
    pullsOnNodes(grid, cloth, alongPlanes, [&](uint32_t node, double share, const PullsOnNodes& pulls) {
        for (const uint32_t other : pulls.met) {
            const std::array<double, 9>& pull = pulls.ofNode[other];
            const auto at = [&](uint32_t row, uint32_t column) {
                return rows.data() + 3 * static_cast<std::size_t>(row) * size + 3 * static_cast<std::size_t>(column);
            };
            if (other <= node) {
                double* const to = at(node, other);
                for (std::size_t i = 0; i < 3; ++i) {
                    for (std::size_t j = 0; j < 3; ++j) {
                        to[i * size + j] += share * pull[3 * i + j];
                    }
                }
            }
            if (node <= other) {
                double* const to = at(other, node);
                for (std::size_t i = 0; i < 3; ++i) {
                    for (std::size_t j = 0; j < 3; ++j) {
                        to[i * size + j] += share * pull[3 * j + i];
                    }
                }
            }
        }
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
               return held.left * dot(held.plane.normal, alone[held.particle] * held.plane.normal) > tolerance;
           }) > 0;
}

Vec3 alongPlane(Vec3 vector,
                Vec3 normal) {
    return vector - normal * dot(vector, normal);
}

// Friction pulls each particle back to where it grips with the friction between its fabric and the plane's surface times what
// presses it on now, and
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
        const double friction = drawn[held.particle] != 0 ? 0.0 : std::sqrt(frictions[held.particle] * held.plane.friction);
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
        const Vec3 lands = positions[k] + moves[k];
        const double height = dot(nearest[k].normal, lands);
        const bool isUnder = height < nearest[k].level - tolerance;
        if ((isUnder || height > nearest[k].most + tolerance) && inverseMasses[k] > 0.0) {
            const Plane plane = isUnder ? nearest[k] : nearest[k].across();
            heldInOut.push_back({.particle = static_cast<uint32_t>(k),
                                 .plane = plane,
                                 .gripsAt = lands - plane.normal * (dot(plane.normal, lands) - plane.level)});
        }
    }
    return heldInOut.size() != before;
}

// What cloth may not go through, as it is seen from a point: the floor, or the nearest skin of one body.
struct SeenSurface {
    double distance = std::numeric_limits<double>::infinity();  // under 0 inside
    Vec3 outward{0, 1, 0};
    double clearance = 0.0_cm;
    double friction = 0.0;
    uint32_t collider = Plane::ofTheFloor;
};

// Calls `see` for the floor and for each body whose skin is known there: farther than the band nobody knows where it is.
// `placeOf` says where the point is for a collider, by its number.
// O(1), with one look into the distances of each body.
template <class PlaceOf, class See>
void eachSurfaceSeen(const PlaceOf& placeOf,
                     const Environment& environment,
                     bool floorInReach,
                     See&& see) {
    if (floorInReach) {
        const Ground& floor = environment.ground;
        see(SeenSurface{.distance = placeOf(Plane::ofTheFloor).y - floor.height, .clearance = floor.clearance, .friction = floor.friction});
    }
    for (uint32_t i = 0; i < environment.colliders.size(); ++i) {
        const Collider& collider = environment.colliders[i];
        if (!collider.enabled || !collider.geometry) {
            continue;
        }
        if (const sim::Contact skin = collider.geometry->nearestSkin(collider.pose.back()(placeOf(i)));
            skin.distance < collider.geometry->band()) {
            see(SeenSurface{skin.distance, collider.pose.turn(skin.outward), collider.clearance, collider.friction, i});
        }
    }
}

// The plane of the floor or of a body's skin, whichever a point is nearer to as the part begins, if one is within `reach`. It is
// where that skin is as the part ends: a skin that moves takes its plane along, and the point is beside the same spot of it.
// O(1), with one look at each surface, and two more for a point near one.
Plane nearestPlane(Vec3 position,
                   const Surroundings& around,
                   bool floorInReach,
                   double reach) {
    SeenSurface nearest;
    const auto goesWith = [&](uint32_t collider) { return around.takenAlong(position, collider); };
    eachSurfaceSeen(goesWith, around.environment, floorInReach, [&](const SeenSurface& seen) {
        nearest = seen.distance - seen.clearance < nearest.distance - nearest.clearance ? seen : nearest;
    });
    const double clearance = nearest.clearance;
    if (!(nearest.distance - clearance < reach)) {
        return {};
    }
    const Vec3 beside = goesWith(nearest.collider);
    const Vec3 onSkin = beside - nearest.outward * nearest.distance;
    Plane plane{.normal = nearest.outward,
                .level = dot(nearest.outward, onSkin) + clearance,
                .friction = nearest.friction,
                .frictionAcross = nearest.friction,
                .collider = nearest.collider,
                .colliderAcross = nearest.collider};
    // The room is divided: where another surface faces this one, as an arm does that lies on the side, or the floor under a
    // heel, cloth keeps a quarter of the room from each, if that is less than it keeps from it elsewhere. Half of the room is
    // left for it, and for what it is worn with: several layers that all had to be in the middle would have no room there.
    // The two planes are the same from whichever of the two the particle is nearer to. The one across is looked for from two
    // places, as from too far out it may be asked from behind, through a finger. A particle inside is brought out first.
    for (double out = clearance; std::abs(nearest.distance - clearance) <= clearance && out <= 2.0 * clearance && !plane.betweenSkins();
         out += clearance) {
        const Vec3 from = onSkin + nearest.outward * out;
        SeenSurface across{.distance = out};
        eachSurfaceSeen([&](uint32_t) { return from; }, around.environment, floorInReach,
                        [&](const SeenSurface& seen) {
                            across = seen.distance < across.distance && dot(seen.outward, nearest.outward) < 0.0 ? seen : across;
                        });
        if (across.distance < out) {
            plane.normal = normalized(nearest.outward - across.outward);
            const double begins = dot(plane.normal, onSkin);
            const double ends = dot(plane.normal, from - across.outward * across.distance);
            const double quarter = std::max(0.0, ends - begins) / 4.0;
            plane.level = begins + std::min(clearance, quarter);
            plane.most = std::max(plane.level, ends - std::min(across.clearance, quarter));
            plane.frictionAcross = across.friction;
            plane.colliderAcross = across.collider;
        }
    }
    return dot(plane.normal, beside) - plane.level < reach ? plane : Plane{};
}

// A hand does not take cloth into the floor or the avatar: where it would, its particle stays on the plane, and goes
// along it after the hand.
Vec3 keptOutByPlane(Vec3 position,
                    const Plane& plane) {
    const double height = dot(plane.normal, position);
    return position + plane.normal * (std::clamp(height, plane.level, plane.most) - height);
}

// How far under the floor or inside the avatar a point is; 0 or less outside. O(1).
double depthUnder(Vec3 position,
                  const Surroundings& around) {
    const Plane plane = nearestPlane(position, around, around.environment.ground.enabled, 0.0);
    return plane.level - dot(plane.normal, around.takenAlong(position, plane.collider));
}

// The way from a point straight along `direction` until it is out of the floor and the avatar, `longest` at most.
// O(way / depth).
double wayOutAlong(Vec3 from,
                   Vec3 direction,
                   const Surroundings& around,
                   double tolerance,
                   double longest) {
    double way = 0.0;
    for (double depth = depthUnder(from, around); depth > tolerance && way < longest; depth = depthUnder(from + direction * way, around)) {
        way += depth;  // nothing nearer than its depth is outside
    }
    return std::min(way, longest);
}

// A repair, not physics: the way that cloth goes which is under the floor or inside the avatar, as cloth is that was
// arranged there. Its planes bring it out (findNearestPlanes).
// A particle goes straight to its nearest way out, unless that takes it through the cloth to the other side than the
// rest of its piece leaves by: a shoulder that starts inside an arm would end on both sides of the arm, round it. A
// piece is the cloth under that hangs together, and it leaves by the side its particles have the shorter way to, each
// along the way the cloth faces there.
// How many particles are under. O(particles), and O(triangles) while cloth is under.
std::size_t findWaysOut(BroughtOut& broughtOutInOut,
                        std::span<const Vec3> positions,
                        std::span<const double> inverseMasses,
                        std::span<const std::array<uint32_t, 3>> triangles,
                        const Surroundings& around,
                        double tolerance) {
    constexpr uint32_t none = std::numeric_limits<uint32_t>::max();
    constexpr double longest = 100.0_cm;  // no body is thicker
    const std::size_t count = positions.size();
    auto& [leavesBy, nearest, pieceOf, faces, byFront, byBack] = broughtOutInOut;
    nearest.assign(count, {});
    pieceOf.assign(count, none);
    std::size_t under = 0;
    for (std::size_t k = 0; k < count; ++k) {
        if (inverseMasses[k] <= 0.0) {
            continue;
        }
        nearest[k] = nearestPlane(positions[k], around, around.environment.ground.enabled, 0.0);
        if (nearest[k].level - dot(nearest[k].normal, positions[k]) > tolerance) {
            pieceOf[k] = static_cast<uint32_t>(k);
            ++under;
        }
    }
    leavesBy.clear();
    if (under == 0) {
        return 0;
    }
    leavesBy.resize(count);
    const auto pieceNow = [&](uint32_t k) {
        while (pieceOf[k] != k) {
            pieceOf[k] = pieceOf[pieceOf[k]];
            k = pieceOf[k];
        }
        return k;
    };
    faces.assign(count, {});
    for (const std::array<uint32_t, 3>& t : triangles) {
        const Vec3 facing = cross(positions[t[1]] - positions[t[0]], positions[t[2]] - positions[t[0]]);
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
    byFront.assign(count, 0.0);
    byBack.assign(count, 0.0);
    for (std::size_t k = 0; k < count; ++k) {
        if (pieceOf[k] == none) {
            continue;
        }
        const double area = length(faces[k]);
        faces[k] = area > 0.0 ? faces[k] * (1.0 / area) : Vec3{};
        const uint32_t piece = pieceNow(static_cast<uint32_t>(k));
        byFront[piece] += wayOutAlong(positions[k], faces[k], around, tolerance, longest);
        byBack[piece] += wayOutAlong(positions[k], faces[k] * -1.0, around, tolerance, longest);
    }
    for (std::size_t k = 0; k < count; ++k) {
        if (pieceOf[k] == none) {
            continue;
        }
        const uint32_t piece = pieceNow(static_cast<uint32_t>(k));
        const Vec3 out = byFront[piece] <= byBack[piece] ? faces[k] : faces[k] * -1.0;
        if (dot(nearest[k].normal, out) < 0.0) {
            leavesBy[k] = out;
        }
    }
    return under;
}

// The plane that a particle on its way in a part of a step comes to. Farther from the avatar than its distances are known
// (DistanceField::band) there is none, and cloth at 10 m/s goes as far in one part: then it is asked again along the way, each
// time as far on as no skin can be. O(1), and O(way / band) for one that is so fast.
Plane planeOnTheWay(Vec3 from,
                    Vec3 to,
                    const Surroundings& around,
                    bool floorInReach,
                    double reach) {
    double noSkinWithin = std::numeric_limits<double>::infinity();
    for (const Collider& collider : around.environment.colliders) {
        if (collider.enabled && collider.geometry) {
            noSkinWithin = std::min(noSkinWithin, collider.geometry->band() - collider.clearance);
        }
    }
    const double way = length(to - from);
    Plane plane = nearestPlane(from, around, floorInReach, reach);
    for (double gone = noSkinWithin; gone < way && !plane.isThere() && noSkinWithin > 0.0; gone += noSkinWithin) {
        plane = nearestPlane(from + (to - from) * (gone / way), around, floorInReach, reach);
    }
    return plane;
}

// The nearest plane of each particle that is within `reach` of one. Whether any particle is through its plane already, as
// cloth is that was arranged in the avatar. Such a particle is brought out by its plane, which is not where the skin is but
// where the particle is, and goes out with it, at `comesOutAt`. So the cloth comes out as it would on a
// body that grows: it takes along what lies on it, and goes through no other cloth.
// Where the cloth can be out as the step ends, and change its speed by no more than that, it goes evenly in the `partsLeft`:
// if the body itself moved into cloth that lay on it, that is the body's own speed. At another the cloth would be thrown off
// it, or be left behind in it.
// That plane faces the way the whole piece goes (`leavesBy`, findWaysOut): the cloth may pull the particle on that way and
// not back.
// O(particles), and O(way / depth) for one that is under.
bool findNearestPlanes(std::span<Plane> planesOut,
                       std::span<const Vec3> positions,
                       std::span<const Vec3> goTo,
                       std::span<const Vec3> velocitiesBefore,
                       std::span<const Vec3> leavesBy,
                       const Surroundings& around,
                       bool floorInReach,
                       double reach,
                       double comesOutAt,
                       double part,
                       int partsLeft,
                       double tolerance) {
    bool someAreUnder = false;
    for (std::size_t k = 0; k < positions.size(); ++k) {
        Plane& plane = planesOut[k];
        plane = planeOnTheWay(positions[k], goTo[k], around, floorInReach, reach);
        const Vec3 takenAlong = around.takenAlong(positions[k], plane.collider);
        const double at = dot(plane.normal, takenAlong);
        if (at >= plane.level) {
            continue;
        }
        someAreUnder = someAreUnder || at < plane.level - tolerance;
        const bool leavesByAnother = k < leavesBy.size() && dot(leavesBy[k], leavesBy[k]) > 0.0;
        const Vec3 out = leavesByAnother ? leavesBy[k] : plane.normal;
        const double left = part * partsLeft;
        const double mostSpeed = std::max(0.0, dot(out, velocitiesBefore[k] - (takenAlong - positions[k]) * (1.0 / part))) + comesOutAt;
        const double toGo = leavesByAnother ? wayOutAlong(positions[k], out, around, tolerance, 2.0 * mostSpeed * left) : plane.level - at;
        plane.normal = out;
        plane.level = dot(out, takenAlong) + (toGo <= mostSpeed * left ? toGo / partsLeft : comesOutAt * part);
    }
    return someAreUnder;
}

// A held particle is on the plane that is nearest to it now: the skin is round, and a particle that slides over it
// comes to another plane. Of two across a room it stays on the one it was on. One with no plane near is let go. Where it grips
// the skin is taken along by the skin. O(held).
void heldFollowPlanes(std::vector<HeldOnPlane>& heldInOut,
                      std::span<const Plane> nearest,
                      const Surroundings& around) {
    std::erase_if(heldInOut, [&](const HeldOnPlane& held) { return !std::isfinite(nearest[held.particle].level); });
    for (HeldOnPlane& held : heldInOut) {
        held.gripsAt = around.takenAlong(held.gripsAt, held.plane.collider);
        const Plane& plane = nearest[held.particle];
        held.plane = plane.betweenSkins() && dot(plane.normal, held.plane.normal) < 0.0 ? plane.across() : plane;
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
// O(particles + pairs) for each grid.
void makeGridsReady(JoinedPanels& cloth) {
    StretchSolve& solve = cloth.stretch;
    for (PatternGrid& grid : solve.grids) {
        if (&grid == &solve.grids.back() && !solve.coarsest.rows.empty()) {
            joinNodes(solve.coarsest, grid, cloth);
        } else {
            easeOfNodes(grid, cloth);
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
// Each iteration is O(particles + triangles + contacts).
struct LengthSolve {
    int iterations = 0;
    double farthestOff = 0.0_cm;  // of any particle, when it stopped
};

std::span<const Vec3> asPartBegan(const JoinedPanels& cloth,
                                  int part) {
    return part == 0 ? cloth.positionsBefore : cloth.positionsAsPartBegan;
}

// How far the two places of a contact are apart, less what their fabrics need: where the particles are with the moves
// of the solve so far. Under 0: nearer than they need. O(1).
double apartOf(const ClothContact& contact,
               std::span<const JoinedPanels> cloths) {
    double apart = contact.thinnerBy - contact.thicknessLessUnmoved;
    for (std::size_t i = 0; i < contact.shares.size(); ++i) {
        if (contact.cloths[i] != ClothContact::doesNotMove) {
            const JoinedPanels& cloth = cloths[contact.cloths[i]];
            const uint32_t k = contact.particles[i];
            apart += contact.shares[i] * dot(contact.fromBToA, cloth.positions[k] + cloth.stretch.moves[k]);
        }
    }
    return apart;
}

// Of a place of a bent thread: what its particles have in one of the vectors of the solve. Nothing where it does not move. O(1).
Vec3 atPlace(const BentThread::Place& place,
             std::span<const JoinedPanels> cloths,
             std::vector<Vec3> StretchSolve::* vectors) {
    if (place.cloth == ClothContact::doesNotMove) {
        return {};
    }
    const std::vector<Vec3>& of = cloths[place.cloth].stretch.*vectors;
    return of[place.particles[0]] * place.shares[0] + of[place.particles[1]] * place.shares[1];
}

void addToPlace(const BentThread::Place& place,
                std::span<JoinedPanels> cloths,
                Vec3 by,
                std::vector<Vec3> StretchSolve::* vectors) {
    if (place.cloth == ClothContact::doesNotMove) {
        return;
    }
    JoinedPanels& cloth = cloths[place.cloth];
    for (std::size_t i = 0; i < place.particles.size(); ++i) {
        if (const uint32_t k = place.particles[i]; cloth.inverseMasses[k] > 0.0) {
            (cloth.stretch.*vectors)[k] = (cloth.stretch.*vectors)[k] + by * place.shares[i];
        }
    }
}

// g: how hard the pull along one piece of a bent thread turns back, for each cm that its ends go across it. That is the second
// half of what its energy, pull times length, changes by; the first is the pull along it. Without it the ways of a hard pull
// would be wrong as soon as the cloth moved, and the thread would throw its ends from side to side.
double holdsAcross(const BentThread& thread,
                   std::size_t piece) {
    constexpr double shortest = 0.5_mm;
    return thread.pressure / std::max(thread.far[piece], shortest);
}

// Where a bent thread pulls one of its places when it pulls by 1. O(1).
Vec3 pullOnPlace(const BentThread& thread,
                 std::size_t place) {
    return (place + 1 < thread.count ? thread.ways[place] : Vec3{}) - (place > 0 ? thread.ways[place - 1] : Vec3{});
}

// cm, how much shorter a bent thread gets where its places go by what they have in `vectors`. O(1).
double shortensBy(const BentThread& thread,
                  std::span<const JoinedPanels> cloths,
                  std::vector<Vec3> StretchSolve::* vectors) {
    double shorter = 0.0;
    for (std::size_t i = 0; i + 1 < thread.count; ++i) {
        shorter += dot(thread.ways[i], atPlace(thread.places[i], cloths, vectors) - atPlace(thread.places[i + 1], cloths, vectors));
    }
    return shorter;
}

// cm, how much shorter a bent thread is than it is to be, with the moves of the solve so far: under 0, longer. O(1).
double apartOf(const BentThread& thread,
               std::span<const JoinedPanels> cloths) {
    return shortensBy(thread, cloths, &StretchSolve::moves) - thread.drawnInBy;
}

// Adds to the places of a bent thread a pull `along` it, and `times` what holdsAcross makes of `vectors`. O(1).
void pullOn(const BentThread& thread,
            std::span<JoinedPanels> cloths,
            double along,
            double times,
            std::vector<Vec3> StretchSolve::* vectors,
            std::vector<Vec3> StretchSolve::* sum) {
    std::array<Vec3, BentThread::mostPlaces> by{};
    for (std::size_t i = 0; i + 1 < thread.count; ++i) {
        const Vec3 apart = atPlace(thread.places[i], cloths, vectors) - atPlace(thread.places[i + 1], cloths, vectors);
        const Vec3 pull = thread.ways[i] * along + alongPlane(apart, thread.ways[i]) * (times * holdsAcross(thread, i));
        by[i] = by[i] + pull;
        by[i + 1] = by[i + 1] - pull;
    }
    for (std::size_t i = 0; i < thread.count; ++i) {
        addToPlace(thread.places[i], cloths, by[i], sum);
    }
}

// cm, how far A has slid over B from where they grip each other, with the moves of the solve so far. Both places are the
// same points of their cloths for the whole step. O(1).
Vec3 slidOf(const ClothContact& contact,
            std::span<const JoinedPanels> cloths,
            int part) {
    Vec3 slid = contact.slid;
    for (std::size_t i = 0; i < contact.shares.size(); ++i) {
        if (contact.cloths[i] != ClothContact::doesNotMove) {
            const JoinedPanels& cloth = cloths[contact.cloths[i]];
            const uint32_t k = contact.particles[i];
            slid = slid + (cloth.positions[k] + cloth.stretch.moves[k] - asPartBegan(cloth, part)[k]) * contact.shares[i];
        }
    }
    return alongPlane(slid, contact.fromBToA);
}

// The cloth that presses on a particle holds it too, along the way it presses and, by friction, across it: that is in how
// easily the particle is moved alone, for the contacts that press in this solve. O(those + particles that were or are in
// one).
void aloneInContact(std::span<JoinedPanels> cloths,
                    std::span<const uint32_t> group,
                    std::span<const ClothContact> pressing) {
    for (const uint32_t which : group) {
        StretchSolve& solve = cloths[which].stretch;
        for (const uint32_t k : solve.inContact) {
            solve.alone[k] = inverseOf(solve.holding[k]);
            solve.heldByContact[k] = {};
        }
        solve.inContact.clear();
    }
    // By `along` the way n and by `across` it.
    const auto hold = [&](uint32_t which, uint32_t k, Vec3 n, double along, double across) {
        StretchSolve& solve = cloths[which].stretch;
        Symmetric3& held = solve.heldByContact[k];
        if (held.xx + held.yy + held.zz <= 0.0) {
            solve.inContact.push_back(k);
        }
        held.xx += along * n.x * n.x, held.xy += along * n.x * n.y, held.xz += along * n.x * n.z;
        held.yy += along * n.y * n.y, held.yz += along * n.y * n.z, held.zz += along * n.z * n.z;
        held.xx += across * (1.0 - n.x * n.x), held.xy -= across * n.x * n.y, held.xz -= across * n.x * n.z;
        held.yy += across * (1.0 - n.y * n.y), held.yz -= across * n.y * n.z, held.zz += across * (1.0 - n.z * n.z);
    };
    for (const ClothContact& contact : pressing) {
        for (std::size_t i = 0; i < contact.shares.size(); ++i) {
            if (contact.cloths[i] != ClothContact::doesNotMove) {
                const double squared = contact.shares[i] * contact.shares[i];
                hold(contact.cloths[i], contact.particles[i], contact.fromBToA, contact.stiffness * squared, contact.grip * squared);
            }
        }
    }
    for (const uint32_t which : group) {
        for (const BentThread& thread : cloths[which].bentThreads) {
            for (std::size_t i = 0; thread.presses && i < thread.count; ++i) {
                const BentThread::Place& place = thread.places[i];
                for (std::size_t k = 0; place.cloth != ClothContact::doesNotMove && k < place.particles.size(); ++k) {
                    const double squared = place.shares[k] * place.shares[k];
                    for (std::size_t piece = i > 0 ? i - 1 : 0; piece < std::min<std::size_t>(i + 1, thread.count - 1); ++piece) {
                        if (squared > 0.0) {
                            hold(place.cloth, place.particles[k], thread.ways[piece], 0.0, holdsAcross(thread, piece) * squared);
                        }
                    }
                    const Vec3 way = pullOnPlace(thread, i);
                    if (const double size = length(way); squared * size > 0.0) {
                        hold(place.cloth, place.particles[k], way * (1.0 / size), thread.stiffness * size * size * squared, 0.0);
                    }
                }
            }
        }
    }
    for (const uint32_t which : group) {
        StretchSolve& solve = cloths[which].stretch;
        for (const uint32_t k : solve.inContact) {
            Symmetric3 all = solve.holding[k];
            const Symmetric3& held = solve.heldByContact[k];
            all.xx += held.xx, all.xy += held.xy, all.xz += held.xz, all.yy += held.yy, all.yz += held.yz, all.zz += held.zz;
            solve.alone[k] = inverseOf(all);
        }
    }
}

// What a contact adds to the vectors of its particles: `by`, to each by its share. Nothing to a particle that nothing
// moves. O(1).
void addToContact(std::span<JoinedPanels> cloths,
                  const ClothContact& contact,
                  Vec3 by,
                  std::vector<Vec3> StretchSolve::* vectors) {
    for (std::size_t i = 0; i < contact.shares.size(); ++i) {
        if (contact.cloths[i] != ClothContact::doesNotMove) {
            JoinedPanels& cloth = cloths[contact.cloths[i]];
            const uint32_t k = contact.particles[i];
            if (cloth.inverseMasses[k] > 0.0) {
                (cloth.stretch.*vectors)[k] = (cloth.stretch.*vectors)[k] + by * contact.shares[i];
            }
        }
    }
}

// g, what the cloths of `group` weigh together where nothing outside them holds any: no pin, no hand, no plane, no cloth
// that does not move. Nothing where something does. O(particles + contacts).
std::optional<double> weightOfFreeCloth(std::span<const JoinedPanels> cloths,
                                        std::span<const uint32_t> group,
                                        std::span<const ClothContact> pressing) {
    double weight = 0.0;
    for (const uint32_t which : group) {
        const JoinedPanels& cloth = cloths[which];
        if (std::ranges::any_of(cloth.bentThreads, [](const BentThread& thread) {
                return std::ranges::any_of(std::span(thread.places).first(thread.count),
                                           [](const BentThread::Place& place) { return place.cloth == ClothContact::doesNotMove; });
            })) {
            return std::nullopt;
        }
        if (!cloth.stretch.onPlanes.empty() || std::ranges::any_of(cloth.inverseMasses, [](double each) { return each <= 0.0; })) {
            return std::nullopt;
        }
        weight = std::reduce(cloth.masses.begin(), cloth.masses.end(), weight);
    }
    const bool held = std::ranges::any_of(pressing, [](const ClothContact& contact) {
        for (std::size_t i = 0; i < contact.shares.size(); ++i) {
            if (contact.shares[i] != 0.0 && contact.cloths[i] == ClothContact::doesNotMove) {
                return true;
            }
        }
        return false;
    });
    return held ? std::nullopt : std::optional(weight);
}

// The cloths of `group` are solved together, with the contacts between them and in them: a contact presses in this
// solve if it does with the moves the solve starts from. Then it holds its two places apart as a spring of its
// stiffness does, and pushes with its pressure besides; and friction pulls them back to where they grip each other. Which
// contacts press, how hard, which way and how they grip stays as it is until the solve ends: that is another only between
// two solves (pressuresChange, clothGripsChange).
LengthSolve keepLengths(std::span<JoinedPanels> cloths,
                        std::span<const uint32_t> group,
                        std::span<ClothContact> contacts,
                        int part,
                        int mostIterations,
                        const SolverSettings& settings) {
    for (const uint32_t which : group) {
        JoinedPanels& cloth = cloths[which];
        StretchSolve& solve = cloth.stretch;
        const std::span<const Vec3> lookedAt = solve.lookedAt;
        const std::size_t count = cloth.positions.size();
        // A particle on a plane is moved to it, and from there on only along it.
        for (HeldOnPlane& held : solve.onPlanes) {
            Vec3& move = solve.moves[held.particle];
            move = move + held.plane.normal * (held.plane.level - dot(held.plane.normal, cloth.positions[held.particle] + move));
            held.left = 0.0;
        }
        // What is left: the pulls of the cloth where it was looked at, and what a particle's weight times its fall asks for,
        // less what the fall and the moves so far change of the pulls. A held particle's fall is the way its hand takes it.
        for (std::size_t k = 0; k < count; ++k) {
            solve.direction[k] = cloth.positions[k] - lookedAt[k] + solve.moves[k];
        }
        changeOfPulls(solve.changed, solve.direction, cloth);
        addChangeOfGrips(solve.changed, solve.direction, solve.onPlanes);
        for (std::size_t k = 0; k < count; ++k) {
            solve.left[k] = solve.pulled[k] + (cloth.positions[k] - lookedAt[k]) * cloth.masses[k] - solve.changed[k];
        }
        for (const HeldOnPlane& held : solve.onPlanes) {
            solve.left[held.particle] =
                solve.left[held.particle] - alongPlane(lookedAt[held.particle] - held.gripsAt, held.plane.normal) * held.grip;
        }
        for (std::size_t k = 0; k < count; ++k) {
            if (cloth.inverseMasses[k] <= 0.0) {
                solve.left[k] = {};
            }
        }
    }
    // Those that press come first, so that an iteration goes over them alone.
    const auto pressing =
        std::span(contacts.begin(), std::partition(contacts.begin(), contacts.end(), [&](ClothContact& contact) {
                      if (contact.presses) {
                          const Vec3 pushed = contact.fromBToA * (contact.pressure - contact.stiffness * apartOf(contact, cloths));
                          addToContact(cloths, contact, pushed - slidOf(contact, cloths, part) * contact.grip, &StretchSolve::left);
                      }
                      return contact.presses;
                  }));
    for (const uint32_t which : group) {
        for (const BentThread& thread : cloths[which].bentThreads) {
            if (thread.presses) {
                pullOn(thread, cloths, thread.pressure - thread.stiffness * apartOf(thread, cloths), -1.0, &StretchSolve::moves,
                       &StretchSolve::left);
            }
        }
    }
    aloneInContact(cloths, group, pressing);
    // What cloth does to itself moves it nowhere as a whole. The iterations find that only as they end, and a solve that
    // stops at their limit would leave the cloth a speed that nothing gave it. So the way that all of it goes together,
    // which for cloth that nothing holds is known, is taken first, and no iteration takes another.
    const std::optional<double> weight = weightOfFreeCloth(cloths, group, pressing);
    if (weight) {
        Vec3 left;
        for (const uint32_t which : group) {
            left = std::reduce(cloths[which].stretch.left.begin(), cloths[which].stretch.left.end(), left);
        }
        const Vec3 together = left * (1.0 / *weight);
        for (const uint32_t which : group) {
            JoinedPanels& cloth = cloths[which];
            for (std::size_t k = 0; k < cloth.masses.size(); ++k) {
                cloth.stretch.moves[k] = cloth.stretch.moves[k] + together;
                cloth.stretch.left[k] = cloth.stretch.left[k] - together * cloth.masses[k];
            }
        }
    }
    const double tolerance = settings.lengthTolerance * settings.lengthTolerance;
    double before = 0.0;
    for (int iterations = 0;; ++iterations) {
        bool inBalance = iterations == 0;
        for (const uint32_t which : group) {
            JoinedPanels& cloth = cloths[which];
            leaveToPlanes(cloth.stretch.left, cloth.stretch.onPlanes);
            inBalance = inBalance && isInBalance(cloth, tolerance);
        }
        if (inBalance) {
            return {};
        }
        // cm²: how far what is left would still take a particle, as near as the preconditioner can tell. As if nothing but
        // its weight held it, it would be 20 to 60 times as far, and the solve would go on long after the cloth is where it
        // goes.
        double offMost = 0.0;
        double now = 0.0;
        Vec3 allTogether;  // g cm
        for (const uint32_t which : group) {
            JoinedPanels& cloth = cloths[which];
            StretchSolve& solve = cloth.stretch;
            if (settings.lengthPreconditioner == Preconditioner::Multigrid && !solve.gridsReady) {
                makeGridsReady(cloth);
            }
            precondition(cloth, settings.lengthPreconditioner);
            keepOnPlanes(solve.preconditioned, solve.onPlanes);
            for (std::size_t k = 0; weight && k < solve.left.size(); ++k) {
                allTogether = allTogether + solve.preconditioned[k] * cloth.masses[k];
            }
        }
        for (const uint32_t which : group) {
            StretchSolve& solve = cloths[which].stretch;
            for (std::size_t k = 0; k < solve.left.size(); ++k) {
                solve.preconditioned[k] = weight ? solve.preconditioned[k] - allTogether * (1.0 / *weight) : solve.preconditioned[k];
                now += dot(solve.left[k], solve.preconditioned[k]);
                offMost = std::max(offMost, dot(solve.preconditioned[k], solve.preconditioned[k]));
            }
        }
        if (offMost <= tolerance || iterations >= mostIterations || now <= 0.0) {
            return {iterations, std::sqrt(offMost)};
        }
        const double turn = iterations == 0 ? 0.0 : now / before;
        before = now;
        for (const uint32_t which : group) {
            JoinedPanels& cloth = cloths[which];
            StretchSolve& solve = cloth.stretch;
            for (std::size_t k = 0; k < solve.left.size(); ++k) {
                solve.direction[k] = solve.preconditioned[k] + solve.direction[k] * turn;
            }
            changeOfPulls(solve.changed, solve.direction, cloth);
            addChangeOfGrips(solve.changed, solve.direction, solve.onPlanes);
        }
        for (const ClothContact& contact : pressing) {
            Vec3 parts;
            for (std::size_t i = 0; i < contact.shares.size(); ++i) {
                if (contact.cloths[i] != ClothContact::doesNotMove) {
                    parts = parts + cloths[contact.cloths[i]].stretch.direction[contact.particles[i]] * contact.shares[i];
                }
            }
            const Vec3 apart = contact.fromBToA * dot(contact.fromBToA, parts);
            addToContact(cloths, contact, apart * contact.stiffness + (parts - apart) * contact.grip, &StretchSolve::changed);
        }
        for (const uint32_t which : group) {
            for (const BentThread& thread : cloths[which].bentThreads) {
                if (thread.presses) {
                    pullOn(thread, cloths, thread.stiffness * shortensBy(thread, cloths, &StretchSolve::direction), 1.0,
                           &StretchSolve::direction, &StretchSolve::changed);
                }
            }
        }
        double along = 0.0;
        for (const uint32_t which : group) {
            const StretchSolve& solve = cloths[which].stretch;
            for (std::size_t k = 0; k < solve.left.size(); ++k) {
                along += dot(solve.direction[k], solve.changed[k]);
            }
        }
        if (along <= 0.0) {
            return {iterations, std::sqrt(offMost)};
        }
        const double far = before / along;
        for (const uint32_t which : group) {
            StretchSolve& solve = cloths[which].stretch;
            for (std::size_t k = 0; k < solve.left.size(); ++k) {
                solve.moves[k] = solve.moves[k] + solve.direction[k] * far;
                solve.left[k] = solve.left[k] - solve.changed[k] * far;
            }
        }
    }
}

// Between two solves. A contact that pressed in the last solve held its two places as a spring does, so it may have
// pulled where it should let go: its pressure becomes what it pushed with, and nothing where it pulled. One that did not
// press had no part in the solve, so what it would push with now is no pressure yet: it presses in the next solve.
// Whether its pressure is another by more than moves the two places by `tolerance`, or it presses and did not, or
// pulled: then the lengths are solved again. A bent thread the same. O(1).
template <typename Pressing>
bool pressureChanges(Pressing& pressingInOut,
                     std::span<const JoinedPanels> cloths,
                     double seconds,
                     double tolerance) {
    bool changed = false;
    pressingInOut.solvedApart = apartOf(pressingInOut, cloths);
    const double most = pressingInOut.mostPushes * seconds * seconds;
    const double pushes = pressingInOut.pressure - pressingInOut.stiffness * pressingInOut.solvedApart;
    const double least = pressingInOut.stiffness * tolerance;
    if (pressingInOut.presses && pressingInOut.stiffness > 0.0 && pushes > most) {
        // As hard as it may be pushed: so it is, as long as that does not take it farther than it is to go.
        pressingInOut.pressure = most;
        pressingInOut.stiffness = 0.0;
        changed = true;
    } else if (pressingInOut.presses && pressingInOut.stiffness == 0.0 && pressingInOut.solvedApart > tolerance) {
        pressingInOut.stiffness = pressingInOut.stiffnessBelowMost;
        changed = true;
    } else if (pressingInOut.presses) {
        const double next = std::max(0.0, pushes);
        changed = std::abs(next - pressingInOut.pressure) > least || pushes < -least;
        pressingInOut.pressure = next;
    } else {
        changed = pushes > least;
    }
    pressingInOut.presses = pushes > 0.0;
    return changed;
}

// Of the contacts and the bent threads of a group. O(those).
bool pressuresChange(std::span<ClothContact> contactsInOut,
                     std::span<JoinedPanels> cloths,
                     std::span<const uint32_t> group,
                     double seconds,
                     double tolerance) {
    bool changed = false;
    for (ClothContact& contact : contactsInOut) {
        changed = pressureChanges(contact, cloths, seconds, tolerance) || changed;
    }
    for (const uint32_t which : group) {
        for (BentThread& thread : cloths[which].bentThreads) {
            changed = pressureChanges(thread, cloths, seconds, tolerance) || changed;
        }
    }
    return changed;
}

// How hard friction pulls the two places of a contact back for each cm: with the friction of their fabrics times what
// presses them together, and with less while they have slid less than `gives` (Coulomb; gripsChange does the same on a
// plane). Sliding, that holds only for as far as they slid: so it is worked out again until it pulls the two places by no
// more than `tolerance` otherwise. Whether any does. O(contacts).
bool clothGripsChange(std::span<ClothContact> contactsInOut,
                      std::span<const JoinedPanels> cloths,
                      int part,
                      double gives,
                      double tolerance) {
    bool changed = false;
    for (ClothContact& contact : contactsInOut) {
        if (!contact.presses) {
            contact.grip = 0.0;
            continue;
        }
        const double far = length(slidOf(contact, cloths, part));
        const double grip = contact.friction * contact.pressure / std::max(far, gives);
        double ease = 0.0;  // 1/g: by their weight alone, for friction takes whole sheets along
        for (std::size_t i = 0; i < contact.shares.size(); ++i) {
            if (contact.cloths[i] != ClothContact::doesNotMove) {
                ease += contact.shares[i] * contact.shares[i] * cloths[contact.cloths[i]].inverseMasses[contact.particles[i]];
            }
        }
        changed = changed || std::abs(grip - contact.grip) * far * ease > tolerance;
        contact.grip = grip;
    }
    return changed;
}

// Cloth that slid over cloth: where they grip each other follows, `gives` behind. Those that do not press hold nothing.
// O(contacts).
void clothGripsFollow(std::span<ClothContact> contactsInOut,
                      std::span<const JoinedPanels> cloths,
                      int part,
                      double gives) {
    for (ClothContact& contact : contactsInOut) {
        if (!(contact.pressure > 0.0)) {
            contact.slid = {};
            continue;
        }
        for (std::size_t i = 0; i < contact.shares.size(); ++i) {
            if (contact.cloths[i] != ClothContact::doesNotMove) {
                const JoinedPanels& cloth = cloths[contact.cloths[i]];
                const uint32_t k = contact.particles[i];
                contact.slid = contact.slid + (cloth.positions[k] - asPartBegan(cloth, part)[k]) * contact.shares[i];
            }
        }
        contact.slid = alongPlane(contact.slid, contact.fromBToA);
        contact.slid = contact.slid * (gives / std::max(length(contact.slid), gives));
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

// Cloth that is sewn to itself folds away between the two points. Where it folds in several places at once, some of it
// comes to lie between them: then a thread that pulls on holds it there, and the harder it pulls the less the cloth can
// slip out. So such a thread is drawn in slowly (SolverSettings::seamClosesOverItsFold), and the fold goes on turning to one
// side (beginFolds). It does not let go: the cloth would fall, wave round the thread, and be caught again. Only where its
// ends are nearly together it does for a moment, for the cloth between them to slip out.
// Other cloth does not slow a thread down: it is not of the fold, and would be waited for in vain. The thread lies over it
// (ThreadsOverCloth).
// O(open stitches x triangles of their folds).
std::size_t findCaught(JoinedPanels& cloth) {
    std::size_t caught = 0;
    for (OpenStitch& stitch : cloth.openStitches | std::views::take(cloth.closing)) {
        const Vec3 p = cloth.positions[stitch.a], q = cloth.positions[stitch.b];
        const auto isBetween = [&](uint32_t triangle) {
            const auto& [a, b, c] = cloth.triangles[triangle];
            const auto isAnEnd = [&](uint32_t corner) { return corner == stitch.a || corner == stitch.b; };
            return !isAnEnd(a) && !isAnEnd(b) && !isAnEnd(c) &&
                   shareOfWayThrough(p, q, {cloth.positions[a], cloth.positions[b], cloth.positions[c]});
        };
        stitch.foldIsCaught =
            std::ranges::any_of(std::span(cloth.trianglesOfFolds).subspan(stitch.firstOfFold, stitch.trianglesOfFold), isBetween);
        caught += stitch.foldIsCaught ? 1 : 0;
    }
    return caught;
}

// cm, of the fabric of a particle's panel: one of them, where it is sewn to others. O(panels of the cloth).
double thicknessAt(const JoinedPanels& cloth,
                   uint32_t particle) {
    const uint32_t point = cloth.aPointThere[particle];
    const auto its = std::ranges::find_if(cloth.panels, [&](const JoinedPanel& each) { return point < each.firstPoint + each.points; });
    return cloth.thicknessOfPanel[static_cast<std::size_t>(its - cloth.panels.begin())];
}

// The seam in the middle of a fold shuts first. Pulled before that, the cloth on both sides of it crumples.
bool waitsForSeam(const OpenStitch& stitch,
                  const JoinedPanels& cloth) {
    return stitch.waitsForThatSeam && !cloth.seamSides[stitch.throughSeamSide].bends;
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
        stitch.caughtNearShutFor =
            stitch.foldIsCaught && apart < settings.foldNearlyShut * stitch.clothBetween ? stitch.caughtNearShutFor + seconds : 0.0;
        const bool slipsOut = stitch.caughtNearShutFor > 0.0 && stitch.caughtNearShutFor < settings.foldSlipsOutFor;
        if (waitsForSeam(stitch, cloth) || slipsOut || stitch.liesOverCloth) {
            stitch.threadLength = apart;
            stitch.pull = {};
            stitch.drawnInWhole = false;
            stitch.holdsAlong = stitch.holdsAcross = 0.0;
            continue;
        }
        if (stitch.threadLength > 0.0 || apart > mostLonger) {
            stitch.fromAToB = apart > 0.0 ? between * (1.0 / apart) : Vec3{0, 1, 0};
            const double comesTogether = dot(stitch.fromAToB, cloth.velocities[stitch.a] - cloth.velocities[stitch.b]);
            const double atLeast = stitch.clothBetween > 0.0 ? settings.seamGathers * seconds : settings.seamClosesAt;
            const double speed =
                stitch.foldIsCaught ? settings.seamClosesOverItsFold : std::max(atLeast, comesTogether + settings.seamGathers * seconds);
            const double drawnIn = std::max(0.0, std::min(stitch.threadLength, apart) - speed * seconds);
            // As they go already they come nearer by themselves: the thread pulls for the rest.
            stitch.threadLength = std::max({drawnIn, apart - std::max(comesTogether, 0.0) * seconds - mostLonger, stitch.drawnFlatTo});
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
// What of the floor and the avatar a cloth can reach in a step.
struct Reach {
    double within = 0.0_cm;  // a plane that is farther meets no particle in the part
    bool floor = false, planes = false;
};
// The box of a collider's skin where it stands.
Bounds3 boxOf(const Collider& collider) {
    const Bounds3& box = collider.geometry->box();
    const Vec3 first = collider.pose(box.min);
    Bounds3 inSpace{.min = first, .max = first};
    for (const double x : {box.min.x, box.max.x}) {
        for (const double y : {box.min.y, box.max.y}) {
            for (const double z : {box.min.z, box.max.z}) {
                inSpace.include(collider.pose(Vec3{x, y, z}));
            }
        }
    }
    return inSpace;
}

// For colliders that came to where they stand in the environment by these ways.
Reach reachOf(const JoinedPanels& cloth,
              const Environment& environment,
              std::span<const Pose> waysOfColliders,
              double deltaTime) {
    // No particle comes further in a step than twice the way of the fastest one that also falls freely.
    const double mostFall = 2.0 * (cloth.fastestSpeed + length(environment.gravity) * deltaTime) * deltaTime;
    double mostWay = 0.0_cm;  // that a skin comes towards the cloth in the part
    bool someReach = false;
    for (uint32_t i = 0; i < environment.colliders.size(); ++i) {
        const Collider& each = environment.colliders[i];
        if (!each.enabled || !each.geometry) {
            continue;
        }
        const Bounds3 skin = boxOf(each);
        double way = 0.0_cm;
        if (waysOfColliders[i] != Pose{}) {
            // No point of the box has a longer way than one of its corners.
            const Pose back = waysOfColliders[i].back();
            for (const double x : {skin.min.x, skin.max.x}) {
                for (const double y : {skin.min.y, skin.max.y}) {
                    for (const double z : {skin.min.z, skin.max.z}) {
                        way = std::max(way, length(back(Vec3{x, y, z}) - Vec3{x, y, z}));
                    }
                }
            }
        }
        mostWay = std::max(mostWay, way);
        const double within = mostFall + way + each.clearance;
        const auto meet = [&](double low, double high, double lowOfSkin, double highOfSkin) {
            return low - within < highOfSkin && high + within > lowOfSkin;
        };
        someReach = someReach || !cloth.box ||
                    (meet(cloth.box->min.x, cloth.box->max.x, skin.min.x, skin.max.x) &&
                     meet(cloth.box->min.y, cloth.box->max.y, skin.min.y, skin.max.y) &&
                     meet(cloth.box->min.z, cloth.box->max.z, skin.min.z, skin.max.z));
    }
    const bool floor = environment.ground.enabled &&
                       (!cloth.box || cloth.box->min.y - mostFall < environment.ground.height + environment.ground.clearance);
    return {mostFall + mostWay, floor, floor || someReach};
}

// A part of a step begins for a cloth: its particles go as their speed, their weight and the air take them in `seconds`,
// by the midpoint rule: what works on them is looked at where they are half a part on, which is exact to a thousandth of
// a fall. Then the planes they may not go through are found, and the pulls of the cloth where it is as the part begins.
// It goes over the triangles twice for the air, once for how they are strained and once for how they pull (fillPulls),
// and over the particles twice.
void beginPart(JoinedPanels& cloth,
               int p,
               int parts,
               double seconds,
               const Surroundings& around,
               const SolverSettings& settings,
               const std::optional<Vec3>& handAt,
               Diagnostics& stepInOut,
               std::chrono::steady_clock::time_point& clock) {
    const std::size_t count = cloth.positions.size();
    const Vec3 gravity = around.environment.gravity;
    if (p > 0) {
        std::swap(cloth.positions, cloth.positionsAsPartBegan);  // no copy
    }
    const std::span<const Vec3> from = asPartBegan(cloth, p);
    const std::span<const Vec3> went = p == 0 ? cloth.velocitiesBefore : cloth.velocities;
    const bool led = cloth.inHand && handAt;
    gatherAirPushes(cloth.airPushes, from, went, cloth.triangles, around.environment.air);
    for (std::size_t k = 0; k < count; ++k) {
        cloth.midVelocities[k] =
            went[k] + accelerationOf(gravity, cloth.airPushes[k], cloth.inverseMasses[k], went[k], seconds / 2.0) * (seconds / 2.0);
        cloth.midPositions[k] = from[k] + went[k] * (seconds / 2.0);
    }
    if (led && p == 0) {
        // The particle in the hand goes to where the hand is, whatever speed it had. O(1).
        cloth.midVelocities[*cloth.inHand] = {};
        cloth.midPositions[*cloth.inHand] = from[*cloth.inHand];
    }
    gatherAirPushes(cloth.airPushes, cloth.midPositions, cloth.midVelocities, cloth.triangles, around.environment.air);
    for (std::size_t k = 0; k < count; ++k) {
        cloth.positions[k] = from[k] + cloth.midVelocities[k] * seconds;
        cloth.velocities[k] =
            went[k] + accelerationOf(gravity, cloth.airPushes[k], cloth.inverseMasses[k], cloth.midVelocities[k], seconds) * seconds;
    }
    if (led && p == 0) {
        cloth.velocities[*cloth.inHand] = {};
    }
    if (led) {
        // The hand goes its way evenly through the step, as far in each part as in any other: all of it in the
        // first part would be a jerk at several times its speed, which throws the cloth.
        const Vec3 began = cloth.positionsBefore[*cloth.inHand];
        cloth.positions[*cloth.inHand] = began + (*handAt - began) * (static_cast<double>(p + 1) / parts);
    }
    addTime(stepInOut, StepPart::WeightAndAir, clock);
    const Reach reach = reachOf(cloth, around.environment, around.waysOfColliders, settings.deltaTime);
    if (reach.planes) {
        const bool someAreUnder =
            findNearestPlanes(cloth.stretch.nearestPlanes, from, cloth.positions, cloth.velocitiesBefore, cloth.broughtOut.leavesBy, around,
                              reach.floor, reach.within, settings.comesOutAt, seconds, parts - p, settings.planeTolerance);
        cloth.someAreUnder = p == 0 ? someAreUnder : cloth.someAreUnder;
        heldFollowPlanes(cloth.stretch.onPlanes, cloth.stretch.nearestPlanes, around);
        if (led) {
            cloth.positions[*cloth.inHand] = keptOutByPlane(cloth.positions[*cloth.inHand], cloth.stretch.nearestPlanes[*cloth.inHand]);
        }
    } else {
        cloth.stretch.onPlanes.clear();
        cloth.someAreUnder = false;
        if (cloth.stretch.planesInReach) {
            std::ranges::fill(cloth.stretch.nearestPlanes, Plane{});
        }
    }
    cloth.stretch.planesInReach = reach.planes;
    addTime(stepInOut, StepPart::Ground, clock);
    // The cloth is looked at where it is as the part begins, not where its weight alone would take it: there its
    // pulls are known, and cloth that hangs at rest is in balance exactly, however long the part is. Where it would
    // fall to, the cloth beside a held particle is strained by the whole fall, far from anything the equations are
    // right for.
    // TODO(refactor/solver): the threads are not damped yet. Damped as the bends are, the solve of a large cloth
    // needs 260 iterations where it has 50, and the cloth never rests; it waits for a solve that ends sooner.
    giveInGathers(cloth, from);
    strainTriangles(cloth, from, seconds);
    bendSides(cloth.stretch.bent, cloth.turns, cloth.bendsAtRest.sides, from);
    beginGathers(cloth, settings);
    const std::size_t toBegin = beginFolds(cloth, from, seconds, settings);
    stepInOut.foldsToBegin = p == parts - 1 ? stepInOut.foldsToBegin + toBegin : 0;
    drawThreads(cloth, from, settings, seconds);
    std::ranges::copy(from, cloth.stretch.lookedAt.begin());
    std::ranges::copy(cloth.turns, cloth.stretch.turnsAsPartBegan.begin());
    for (std::size_t s = 0; s < cloth.turns.size(); ++s) {
        cloth.stretch.turnsGiven[s] = cloth.stretch.bent[s].turn - cloth.turns[s];
    }
    fillPulls(cloth, seconds);
    particlesAlone(cloth.stretch, cloth.masses);
    addTime(stepInOut, StepPart::Lengths, clock);
}

// Whether cloth turned so far, from where its pulls were worked out to where the solve took it, that a side of a triangle
// came out longer than the equations know by more than `within` of its length: they know how far its ends go along it, and not what
// they go across it. O(triangles).
bool turnedFartherThan(const JoinedPanels& cloth,
                       double within) {
    const std::vector<Vec3>& lookedAt = cloth.stretch.lookedAt;
    const auto wentTo = [&](uint32_t k) { return cloth.positions[k] + cloth.stretch.moves[k] - lookedAt[k]; };
    return std::ranges::any_of(cloth.triangles, [&](const std::array<uint32_t, 3>& corners) {
        for (std::size_t i = 0; i < 3; ++i) {
            const uint32_t a = corners[i];
            const uint32_t b = corners[(i + 1) % 3];
            const Vec3 side = lookedAt[b] - lookedAt[a];
            const Vec3 apart = wentTo(b) - wentTo(a);
            const double squared = dot(side, side);
            const double along = dot(apart, side);
            if (dot(apart, apart) * squared - along * along > 2.0 * within * squared * squared) {
                return true;
            }
        }
        return false;
    });
}

// The pulls of the cloth and of its threads once more, where the solve took it. What else the part began with stays: how
// fast the threads draw, and the folds that are begun. O(triangles + sides + threads).
void lookAgain(JoinedPanels& cloth,
               double seconds) {
    StretchSolve& solve = cloth.stretch;
    for (OpenStitch& stitch : cloth.openStitches | std::views::take(cloth.closing)) {
        const auto wentTo = [&](uint32_t k) { return cloth.positions[k] + solve.moves[k] - solve.lookedAt[k]; };
        const Vec3 apart = wentTo(stitch.b) - wentTo(stitch.a);
        stitch.pull = stitch.pull + threadHolds(stitch, apart);
        stitch.between = stitch.between + apart;
    }
    for (std::size_t k = 0; k < solve.lookedAt.size(); ++k) {
        solve.lookedAt[k] = cloth.positions[k] + solve.moves[k];
    }
    strainTriangles(cloth, solve.lookedAt, seconds);
    bendSides(solve.bent, cloth.turns, cloth.bendsAtRest.sides, solve.lookedAt);
    for (std::size_t s = 0; s < solve.bent.size(); ++s) {
        solve.bent[s].turn += solve.turnsGiven[s];
    }
    fillPulls(cloth, seconds);
    particlesAlone(solve, cloth.masses);
}

// After a solve: whether the floor, the avatar or their friction hold the cloth otherwise than the solve took them to.
bool planesChange(JoinedPanels& cloth,
                  const SolverSettings& settings) {
    std::vector<HeldOnPlane>& held = cloth.stretch.onPlanes;
    const bool letGo = planesLetGo(held, cloth.stretch.alone, settings.planeTolerance);
    const bool gripped = gripsChange(held, cloth.positions, cloth.stretch.moves, cloth.inverseMasses, cloth.frictions, cloth.drawn,
                                     settings.gripGives, settings.planeTolerance);
    const bool more = cloth.stretch.planesInReach && planesHoldMore(held, cloth.stretch.nearestPlanes, cloth.positions, cloth.stretch.moves,
                                                                    cloth.inverseMasses, settings.planeTolerance);
    return letGo || gripped || more;
}

// What a step leaves to be read of a cloth. O(particles).
void endStep(JoinedPanels& cloth,
             double seconds,
             int parts,
             Diagnostics& stepInOut) {
    const std::size_t count = cloth.positions.size();
    double fastestSquared = 0.0;
    double largestSquared = 0.0;
    double sum = 0.0;  // not finite if a position is not
    Bounds3 box = count > 0 ? Bounds3{.min = cloth.positions[0], .max = cloth.positions[0]} : Bounds3{};
    for (std::size_t k = 0; k < count; ++k) {
        const Vec3 position = cloth.positions[k];
        fastestSquared = std::max(fastestSquared, dot(cloth.velocities[k], cloth.velocities[k]));
        const Vec3 inTheStep = position - cloth.positionsBefore[k];
        largestSquared = std::max(largestSquared, dot(inTheStep, inTheStep));
        sum += position.x + position.y + position.z;
        box.include(position);
    }
    std::ranges::fill(cloth.pressedOn, 0.0F);
    std::ranges::fill(cloth.squeezed, std::uint8_t{0});
    for (const HeldOnPlane& held : cloth.stretch.onPlanes) {
        // What is left along the normal is the push times part²; 1 Pa is 10 dyn/cm².
        const double push = held.pressing() / (seconds * seconds);
        cloth.pressedOn[held.particle] = static_cast<float>(push / cloth.areas[held.particle] * 0.1);
        cloth.squeezed[held.particle] = held.plane.betweenSkins() ? 1 : 0;
        stepInOut.squeezed += held.plane.betweenSkins() ? 1 : 0;
    }
    cloth.box = box;
    cloth.fastestSpeed = std::sqrt(fastestSquared);
    ++stepInOut.cloths;
    stepInOut.particles += count;
    stepInOut.smallSteps = std::max(stepInOut.smallSteps, parts);
    stepInOut.largestMove = std::max(stepInOut.largestMove, std::sqrt(largestSquared));
    stepInOut.finite = stepInOut.finite && std::isfinite(sum);
}

// 1/g, how easily the two places of a contact come nearer, as if the particles beside theirs stood still: so with what
// the cloth and the threads there hold them by. At least one of its particles is free to move. O(1).
double easeOf(const ClothContact& contact,
              std::span<const JoinedPanels> cloths) {
    double ease = 0.0;
    for (std::size_t i = 0; i < contact.shares.size(); ++i) {
        if (contact.cloths[i] != ClothContact::doesNotMove) {
            const JoinedPanels& cloth = cloths[contact.cloths[i]];
            const uint32_t k = contact.particles[i];
            if (cloth.inverseMasses[k] > 0.0) {
                ease += contact.shares[i] * contact.shares[i] * dot(contact.fromBToA, cloth.stretch.alone[k] * contact.fromBToA);
            }
        }
    }
    return ease;
}

// cm, how much less room the two fabrics of a contact get than they need. Where two parts of the skin leave cloth little room
// (Plane::betweenSkins), as under an arm that lies on the side, fabrics are as thin as five layers have to be to fit in it: else
// the skin would push them together and they each other apart, as hard as it takes and with no end. O(1).
double thinnerBetweenSkins(const ClothContact& contact,
                           std::span<const JoinedPanels> cloths) {
    double room = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < contact.shares.size(); ++i) {
        if (contact.cloths[i] != ClothContact::doesNotMove && contact.shares[i] != 0.0) {
            const Plane& plane = cloths[contact.cloths[i]].stretch.nearestPlanes[contact.particles[i]];
            room = std::min(room, plane.most - plane.level);
        }
    }
    constexpr double gapsBetweenLayers = 4.0;
    return std::max(0.0, contact.thickness - room / gapsBetweenLayers);
}

// The lengths are solved, and solved again each time the floor, the avatar or the pressure between two cloths come out
// otherwise than the solve took them to be (SolverSettings::mostPlaneRounds, mostPressureRounds). Where cloth presses
// on cloth, in short solves until they do not, and then to the end. Not while a seam is being shut: the cloth between its
// threads would be left further from where it belongs, and a stitch stays open more often.
void solvePart(std::span<JoinedPanels> cloths,
               std::span<const uint32_t> group,
               std::span<ClothContact> contacts,
               int p,
               double seconds,
               const SolverSettings& settings,
               Diagnostics& stepInOut,
               std::chrono::steady_clock::time_point& clock) {
    bool clothPresses = std::ranges::any_of(contacts, &ClothContact::presses);
    const bool sewing = std::ranges::any_of(group, [&](uint32_t which) { return cloths[which].closing > 0; });
    bool toTheEnd = sewing || !clothPresses;
    int iterations = 0;
    for (int round = 0;; ++round) {
        const int most =
            toTheEnd ? settings.mostLengthIterations : std::min(settings.mostIterationsWhileHeldOtherwise, settings.mostLengthIterations);
        const LengthSolve solved = keepLengths(cloths, group, contacts, p, most, settings);
        iterations += solved.iterations;
        ++stepInOut.lengthSolves;
        stepInOut.lengthIterations += solved.iterations;
        addTime(stepInOut, StepPart::Lengths, clock);
        bool others = false;
        for (const uint32_t which : group) {
            others = planesChange(cloths[which], settings) || others;
        }
        addTime(stepInOut, StepPart::Ground, clock);
        const bool pressed = pressuresChange(contacts, cloths, group, seconds, settings.thicknessTolerance);
        others = clothGripsChange(contacts, cloths, p, settings.gripGives, settings.planeTolerance) || others;
        stepInOut.solvesForPressure += pressed ? 1 : 0;
        addTime(stepInOut, StepPart::ClothOnCloth, clock);
        clothPresses = clothPresses || pressed;
        const bool sameAgain = !others && !pressed;
        const bool finished = solved.farthestOff <= settings.lengthTolerance;
        if ((sameAgain && (finished || toTheEnd)) || (!sewing && iterations >= settings.mostIterationsInAPart) ||
            round + 1 >= (clothPresses ? settings.mostPressureRounds : settings.mostPlaneRounds)) {
            stepInOut.partsWithPressureUnsettled += pressed ? 1 : 0;
            stepInOut.lengthSolvesAtLimit += finished ? 0 : 1;
            stepInOut.farthestOffAtLimit = std::max(stepInOut.farthestOffAtLimit, finished ? 0.0_cm : solved.farthestOff);
            break;
        }
        toTheEnd = sewing || sameAgain || !clothPresses;
    }
}

// The edge or corner of a body that cloth lies on goes where the part takes the body, and the cloth has slid over it by as much
// less. O(1).
void goWithSkin(ClothContact& contactInOut,
                const Surroundings& around) {
    if (contactInOut.collider == ClothContact::ofNoBody || !around.moves(contactInOut.collider)) {
        return;
    }
    const Pose& way = around.waysOfColliders[contactInOut.collider];
    const Vec3 went = way(contactInOut.onSkin) - contactInOut.onSkin;
    contactInOut.onSkin = contactInOut.onSkin + went;
    contactInOut.skinWent = contactInOut.skinWent + went;
    contactInOut.fromBToA = way.turn(contactInOut.fromBToA);
    contactInOut.slid = way.turn(contactInOut.slid) - went;
    contactInOut.passesUntil = contactInOut.thickness + dot(contactInOut.fromBToA, contactInOut.onSkin);
}

// A bent thread as a part of the step begins: it is to be drawn in from as long as it is now. It begins with the pull that the
// last part ended with. O(1).
void beginPull(BentThread& threadInOut,
               double pullsSoFar,
               std::span<const JoinedPanels> cloths,
               int p,
               double part,
               const SolverSettings& settings) {
    double longAsBegan = 0.0;
    const auto began = [&](const BentThread::Place& place) {
        Vec3 at = place.beside;
        for (std::size_t k = 0; place.cloth != ClothContact::doesNotMove && k < place.particles.size(); ++k) {
            at = at + asPartBegan(cloths[place.cloth], p)[place.particles[k]] * place.shares[k];
        }
        return at;
    };
    for (std::size_t i = 0; i + 1 < threadInOut.count; ++i) {
        const Vec3 way = began(threadInOut.places[i + 1]) - began(threadInOut.places[i]);
        threadInOut.far[i] = length(way);
        threadInOut.ways[i] = threadInOut.far[i] > 0.0 ? way * (1.0 / threadInOut.far[i]) : Vec3{};
        longAsBegan += threadInOut.far[i];
    }
    threadInOut.drawnInBy = std::min(threadInOut.drawnInAt * part, longAsBegan);
    for (std::size_t i = 0; i < threadInOut.count; ++i) {
        // What its places go by themselves shortens it already.
        const BentThread::Place& place = threadInOut.places[i];
        if (place.cloth != ClothContact::doesNotMove) {
            const std::span<const Vec3> goes = cloths[place.cloth].positions;
            const Vec3 by =
                place.beside + goes[place.particles[0]] * place.shares[0] + goes[place.particles[1]] * place.shares[1] - began(place);
            threadInOut.drawnInBy -= dot(pullOnPlace(threadInOut, i), by);
        }
    }
    double ease = 0.0;  // 1/g, as easeOf
    for (std::size_t i = 0; i < threadInOut.count; ++i) {
        const BentThread::Place& place = threadInOut.places[i];
        const Vec3 pulled = pullOnPlace(threadInOut, i);
        for (std::size_t k = 0; place.cloth != ClothContact::doesNotMove && k < place.particles.size(); ++k) {
            const JoinedPanels& cloth = cloths[place.cloth];
            if (const uint32_t particle = place.particles[k]; cloth.inverseMasses[particle] > 0.0) {
                ease += place.shares[k] * place.shares[k] * dot(pulled, cloth.stretch.alone[particle] * pulled);
            }
        }
    }
    threadInOut.stiffness = threadInOut.stiffnessBelowMost = ease > 0.0 ? settings.clothPushesBack / ease : 0.0;
    threadInOut.pressure = pullsSoFar * part * part;
    threadInOut.presses = threadInOut.stiffness > 0.0 && threadInOut.pressure + threadInOut.stiffness * threadInOut.drawnInBy > 0.0;
    threadInOut.pressure = threadInOut.presses ? threadInOut.pressure : 0.0;
}

// A part of a step for the cloths of a group: where their speed, their weight and the air take them (JoinedPanels::
// positions), and what keeping their lengths moves them by from there (Stretch::moves), with the particles that reach the
// floor held on it and the cloth that is on cloth held off it. Nothing is moved by the solve yet: the group proposes.
void proposePart(std::span<JoinedPanels> cloths,
                 std::span<const uint32_t> group,
                 std::span<ClothContact> contacts,
                 int p,
                 int parts,
                 const Surroundings& around,
                 const SolverSettings& settings,
                 const std::optional<Vec3>& handAt,
                 Diagnostics& stepInOut) {
    const double part = settings.deltaTime / parts;
    auto clock = std::chrono::steady_clock::now();
    for (const uint32_t which : group) {
        beginPart(cloths[which], p, parts, part, around, settings, handAt, stepInOut, clock);
    }
    for (ClothContact& contact : contacts) {
        goWithSkin(contact, around);
        contact.stiffness = contact.stiffnessBelowMost = settings.clothPushesBack / easeOf(contact, cloths);
        contact.thinnerBy = thinnerBetweenSkins(contact, cloths);
        if (contact.passesAt) {
            Vec3 at{};
            for (std::size_t i = 0; i < contact.shares.size(); ++i) {
                if (contact.cloths[i] != ClothContact::doesNotMove) {
                    at = at + asPartBegan(cloths[contact.cloths[i]], p)[contact.particles[i]] * contact.shares[i];
                }
            }
            // On a skin that goes, how fast the cloth comes out is how fast it goes otherwise than the skin.
            const double began =
                dot(contact.fromBToA, contact.collider == ClothContact::ofNoBody ? at : around.takenAlong(at, contact.collider));
            contact.thicknessLessUnmoved = std::min(contact.passesUntil, began + *contact.passesAt * part);
        }
    }
    for (ClothContact& contact : contacts) {
        if (!contact.isNew) {
            continue;
        }
        contact.isNew = false;
        contact.pressure = contact.pushes * part * part;
        contact.presses = contact.pressure - contact.stiffness * apartOf(contact, cloths) > 0.0;
        if (!contact.presses) {
            contact.pressure = 0.0;  // the two places part: what pressed between them is gone
        }
    }
    for (const uint32_t which : group) {
        for (BentThread& thread : cloths[which].bentThreads) {
            beginPull(thread, cloths[which].openStitches[thread.stitch].pullsOverCloth, cloths, p, part, settings);
        }
    }
    clothGripsChange(contacts, cloths, p, settings.gripGives, settings.planeTolerance);
    solvePart(cloths, group, contacts, p, part, settings, stepInOut, clock);
    for (int look = 0; look < settings.mostLooksAgain; ++look) {
        bool looked = false;
        for (const uint32_t which : group) {
            if (turnedFartherThan(cloths[which], settings.lengthsTurnWithin)) {
                lookAgain(cloths[which], part);
                looked = true;
            }
        }
        if (!looked) {
            break;
        }
        ++stepInOut.looksAgain;
        solvePart(cloths, group, contacts, p, part, settings, stepInOut, clock);
    }
}

// The pressure of a contact is what the solve found where it took the cloth. Two places that are farther apart than they
// need to be, where the cloth is now, press less. Where a way was shortened the cloth did not come where the solve took
// it: they do not press at all. Where the solve itself left them apart, as it ended before all pressures were settled,
// they press as much less as it takes to bring them so near: to take all of it from places that are a hair apart has a
// pile sink and rise again for good. How hard those press that are near enough the next solve finds.
// Returns how many press no more. O(contacts).
std::size_t letGoOfPressure(std::span<ClothContact> contactsInOut,
                            std::span<const JoinedPanels> cloths,
                            const SolverSettings& settings) {
    std::size_t letGo = 0;
    for (ClothContact& contact : contactsInOut) {
        if (!(contact.pressure > 0.0)) {
            continue;
        }
        double apart = contact.thinnerBy - contact.thicknessLessUnmoved;
        for (std::size_t i = 0; i < contact.shares.size(); ++i) {
            if (contact.cloths[i] != ClothContact::doesNotMove) {
                apart += contact.shares[i] * dot(contact.fromBToA, cloths[contact.cloths[i]].positions[contact.particles[i]]);
            }
        }
        if (apart > settings.thicknessTolerance) {
            const bool asSolved = apart - contact.solvedApart <= settings.thicknessTolerance;
            contact.pressure = asSolved ? std::max(0.0, contact.pressure - contact.stiffness / settings.clothPushesBack * apart) : 0.0;
            contact.presses = contact.pressure > 0.0;
            letGo += contact.presses ? 0 : 1;
        }
    }
    return letGo;
}

// What the contacts of a step leave to be read, and to the next step. O(contacts).
void endContacts(std::span<JoinedPanels> cloths,
                 std::span<ClothContact> contacts,
                 double part,
                 Diagnostics& stepInOut) {
    for (ClothContact& contact : contacts) {
        contact.pushes = contact.pressure / (part * part);
        if (contact.pressure > 0.0) {
            const double push = contact.pushes;
            ++stepInOut.contactsPressing;
            stepInOut.clothPressesOnCloth += push;
            for (std::size_t i = 0; i < contact.shares.size(); ++i) {
                if (contact.cloths[i] != ClothContact::doesNotMove) {
                    JoinedPanels& cloth = cloths[contact.cloths[i]];
                    const uint32_t k = contact.particles[i];
                    cloth.pressedOn[k] += static_cast<float>(push * std::abs(contact.shares[i]) / cloth.areas[k] * 0.1);
                }
            }
        }
    }
}

// Whether a thread between two particles has anything to pull. O(1).
bool pulls(const JoinedPanels& cloth,
           const OpenStitch& stitch) {
    return cloth.inverseMasses[stitch.a] > 0.0 || cloth.inverseMasses[stitch.b] > 0.0;
}

// A panel's pattern laid flat beside another's, where a seam joins them.
struct LaidBeside {
    Vec2 middle, along, inwards;           // of the side of the seam: in the other's pattern, 1 long
    Vec2 itsMiddle, itsAlong, itsInwards;  // in its own
    double halfLength = 0.0_cm;

    Vec2 lay(Vec2 point) const {
        const Vec2 off = point - itsMiddle;
        return middle + along * dot(off, itsAlong) - inwards * dot(off, itsInwards);
    }
    Vec2 wayInIts(Vec2 way) const { return itsAlong * dot(way, along) - itsInwards * dot(way, inwards); }
};

LaidBeside layBeside(const JoinedPanels& cloth,
                     const SeamSide::Half& there,
                     const SeamSide::Half& its) {
    const auto inPattern = [&](const SeamSide::Half& half, uint32_t point) {
        return half.at.mesh->points[point - cloth.panels[cloth.panelOfTriangle[half.triangle]].firstPoint];
    };
    const auto unit = [](Vec2 each) { return each * (1.0 / length(each)); };
    const auto inwardsOf = [&](const SeamSide::Half& half, Vec2 along) {
        const Vec2 square{-along.y, along.x};
        return dot(square, inPattern(half, half.farCorner) - inPattern(half, half.a)) < 0.0 ? square * -1.0 : square;
    };
    LaidBeside laid;
    const Vec2 a = inPattern(there, there.a), b = inPattern(there, there.b);
    const Vec2 itsA = inPattern(its, its.a), itsB = inPattern(its, its.b);
    laid.middle = (a + b) * 0.5, laid.along = unit(b - a), laid.inwards = inwardsOf(there, laid.along);
    laid.itsMiddle = (itsA + itsB) * 0.5, laid.itsAlong = unit(itsB - itsA), laid.itsInwards = inwardsOf(its, laid.itsAlong);
    laid.halfLength = length(b - a) / 2.0;
    return laid;
}

// The cloth on the straight way from the one point of a stitch to the other: of one panel, or of two (or of one that is
// sewn to itself) where the way goes through a seam between them.
struct ClothBetween {
    uint32_t from = 0, to = 0;  // in JoinedPanels::panels
    Vec2 begins, way;           // in the pattern of `from`
    uint32_t throughSeamSide = OpenStitch::none;
    LaidBeside beside;   // the pattern of `to`, where it goes through a seam
    double share = 1.0;  // of the way, that lies in `from`
};

// The shortest way. A seam that the stitch is of itself is not one it folds about. O(sides of seams).
std::optional<ClothBetween> clothBetween(const JoinedPanels& cloth,
                                         const ClothRestShape& restShape,
                                         const Stitch& stitch) {
    const auto placeOf = [&](uint32_t panel) {
        return static_cast<uint32_t>(std::ranges::find(cloth.panels, panel, &JoinedPanel::panel) - cloth.panels.begin());
    };
    const uint32_t from = placeOf(stitch.panelA), to = placeOf(stitch.panelB);
    const Vec2 begins = restShape.panels[stitch.panelA].mesh->points[stitch.pointA];
    const Vec2 ends = restShape.panels[stitch.panelB].mesh->points[stitch.pointB];
    std::optional<ClothBetween> shortest;
    if (from == to && length(ends - begins) > 0.0) {
        shortest = {.from = from, .to = to, .begins = begins, .way = ends - begins, .beside = {}};
    }
    for (uint32_t s = 0; s < cloth.seamSides.size(); ++s) {
        const SeamSide& seamSide = cloth.seamSides[s];
        if (seamSide.left.triangle == TriangleBendAtRest::noSide || seamSide.right.triangle == TriangleBendAtRest::noSide ||
            (stitch.seam != SeamId{} && seamSide.seam == stitch.seam)) {
            continue;
        }
        for (const auto& [here, beyond] : {std::pair{&seamSide.left, &seamSide.right}, std::pair{&seamSide.right, &seamSide.left}}) {
            if (cloth.panelOfTriangle[here->triangle] != from || cloth.panelOfTriangle[beyond->triangle] != to) {
                continue;
            }
            const LaidBeside beside = layBeside(cloth, *here, *beyond);
            const Vec2 way = beside.lay(ends) - begins;
            const double before = dot(begins - beside.middle, beside.inwards), after = before + dot(way, beside.inwards);
            if (before <= 0.0 || after >= 0.0 || (shortest && length(way) >= length(shortest->way))) {
                continue;
            }
            const double share = before / (before - after);
            constexpr double rounding = 1e-6_cm;
            if (std::abs(dot(begins + way * share - beside.middle, beside.along)) <= beside.halfLength + rounding) {
                shortest = {.from = from, .to = to, .begins = begins, .way = way, .throughSeamSide = s, .beside = beside, .share = share};
            }
        }
    }
    return shortest;
}

// The sides of the cloth that lie between the two points a stitch joins: in the circle that has both on its rim, or that
// reaches the next particles around where that is larger. It is asked before any particle became another's.
// O(sides of the panels + open stitches).
void findSidesToFold(JoinedPanels& cloth,
                     const ClothRestShape& restShape,
                     const Stitch& stitch) {
    const std::optional<ClothBetween> between = clothBetween(cloth, restShape, stitch);
    if (!between) {
        return;
    }
    const uint32_t a = cloth.panels[between->from].firstPoint + stitch.pointA;
    const uint32_t b = cloth.panels[between->to].firstPoint + stitch.pointB;
    const auto open = std::ranges::find_if(cloth.openStitches, [&](const OpenStitch& each) { return each.a == a && each.b == b; });
    if (open == cloth.openStitches.end()) {
        return;
    }
    const bool throughSeam = between->throughSeamSide != OpenStitch::none;
    const auto meshOf = [&](uint32_t panel) -> const PanelMesh& { return *restShape.panels[cloth.panels[panel].panel].mesh; };
    const double far = length(between->way);
    const double particles = std::max(meshOf(between->from).particleDistance, meshOf(between->to).particleDistance);
    open->clothBetween = far;
    open->areNeighbours = far < 1.5 * particles;
    open->throughSeamSide = between->throughSeamSide;
    const bool isOfASeam = std::ranges::any_of(cloth.seamSides, [&](const SeamSide& side) {
        const auto joins = [&](uint32_t left, uint32_t right) { return (left == a && right == b) || (left == b && right == a); };
        return joins(side.left.a, side.right.a) || joins(side.left.b, side.right.b);
    });
    open->waitsForThatSeam = throughSeam && !isOfASeam;
    open->firstToFold = static_cast<uint32_t>(cloth.sidesToFold.size());
    const auto isBetween = [&](Vec2 middle) {
        return length(middle - (between->begins + between->way * 0.5)) <= std::max(far / 2.0, 1.5 * particles);
    };
    // Bent alike, both fabrics carry the same moment, so the softer one curves more, as at any seam (responseAtSeam).
    struct Goes {
        Vec2 way;  // 1 long, as the warp and the weft go
        double stiffness;
    };
    const auto goesIn = [&](uint32_t panel, Vec2 way) {
        const PanelMesh& mesh = meshOf(panel);
        const auto [warp, weft] = threadsOfPattern(mesh);
        const Vec2 unit = way * (1.0 / length(way));
        return Goes{{dot(unit, warp), dot(unit, weft)}, stiffnessAcross(bendStiffnessOf(mesh), unit, warp, weft)};
    };
    const Goes here = goesIn(between->from, between->way);
    const Goes beyond = throughSeam ? goesIn(between->to, between->beside.wayInIts(between->way)) : here;
    const auto curveOf = [&](const Goes& goes, double by) {
        return std::array{goes.way.x * goes.way.x * by, goes.way.y * goes.way.y * by, goes.way.x * goes.way.y * by};
    };
    const double hardest = here.stiffness * (1.0 - between->share) + beyond.stiffness * between->share;
    const double curvesHere = hardest > 0.0 ? beyond.stiffness / hardest / far : 1.0 / far;
    if (hardest > 0.0) {
        open->shareThatFolds =
            hardest * hardest /
            (between->share * beyond.stiffness * beyond.stiffness + (1.0 - between->share) * here.stiffness * here.stiffness);
    }
    const double curvesBeyond = hardest > 0.0 ? here.stiffness / hardest / far : 1.0 / far;
    const auto takeSides = [&](uint32_t index, const std::array<double, 3>& curve, const auto& laid) {
        const JoinedPanel& panel = cloth.panels[index];
        const PanelMesh& mesh = meshOf(index);
        for (uint32_t s = panel.firstSide; s < panel.firstSide + panel.sides; ++s) {
            if (cloth.seamSideOf[s] == JoinedPanels::notOfASeam) {
                const SideAtRest& side = cloth.bendsAtRest.sides[s];
                const Vec2 middle = (mesh.points[side.a - panel.firstPoint] + mesh.points[side.b - panel.firstPoint]) * 0.5;
                if (isBetween(laid(middle))) {
                    cloth.sidesToFold.push_back({s, curve});
                }
            }
        }
    };
    // The cloth of the fold: what lies between the two ends of the way, and no farther beside it than the way is long.
    const auto takeTriangles = [&](uint32_t index, const auto& laid) {
        const JoinedPanel& panel = cloth.panels[index];
        for (uint32_t t = panel.firstTriangle; t < panel.firstTriangle + panel.triangles; ++t) {
            const auto& [first, second, third] = cloth.cornersInPattern[t];
            const Vec2 off = laid((first + second + third) * (1.0 / 3.0)) - between->begins;
            const double along = dot(off, between->way) / far;
            if (along > 0.0 && along < far && std::abs(cross(between->way, off)) < far * far) {
                cloth.trianglesOfFolds.push_back(t);
            }
        }
    };
    open->firstOfFold = static_cast<uint32_t>(cloth.trianglesOfFolds.size());
    takeTriangles(between->from, std::identity{});
    takeSides(between->from, curveOf(here, curvesHere), std::identity{});
    if (throughSeam) {
        // A turn has its sign by the front of the cloth at the stitch's first point.
        const SeamSide& through = cloth.seamSides[between->throughSeamSide];
        const double facesAsHere = through.run == SidesRun::AlongEachOther ? -1.0 : 1.0;
        const auto laidBeside = [&](Vec2 each) { return between->beside.lay(each); };
        takeTriangles(between->to, laidBeside);
        takeSides(between->to, curveOf(beyond, facesAsHere * curvesBeyond), laidBeside);
        for (const SeamSide& each : cloth.seamSides) {
            if (each.left.triangle == TriangleBendAtRest::noSide || each.right.triangle == TriangleBendAtRest::noSide ||
                each.seam != through.seam) {
                continue;
            }
            const uint32_t left = cloth.panelOfTriangle[each.left.triangle], right = cloth.panelOfTriangle[each.right.triangle];
            const bool leftIsHere = left == between->from && right == between->to &&
                                    (left != right || dot(layBeside(cloth, each.left, each.right).inwards, between->beside.inwards) > 0.0);
            if (!leftIsHere && !(right == between->from && left == between->to)) {
                continue;
            }
            const LaidBeside beside = leftIsHere ? layBeside(cloth, each.left, each.right) : layBeside(cloth, each.right, each.left);
            if (isBetween(beside.middle)) {
                cloth.sidesToFold.push_back(
                    {each.side, leftIsHere ? curveOf(here, curvesHere) : curveOf(beyond, facesAsHere * curvesBeyond)});
            }
        }
    }
    open->sidesToFold = static_cast<uint32_t>(cloth.sidesToFold.size()) - open->firstToFold;
    open->trianglesOfFold = static_cast<uint32_t>(cloth.trianglesOfFolds.size()) - open->firstOfFold;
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
    cloth.bendsAtRest.responses[side.side] = responseAtSeam(side.left.at, side.right.at, side.run);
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
    cloth.positionsBefore[one] = mean(cloth.positionsBefore[one], cloth.positionsBefore[other], share);
    cloth.velocitiesBefore[one] = mean(cloth.velocitiesBefore[one], cloth.velocitiesBefore[other], share);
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
        move(cloth.positions, cloth.velocities, cloth.positionsBefore, cloth.velocitiesBefore, cloth.aPointThere, cloth.masses,
             cloth.inverseMasses, cloth.pinned, cloth.areas, cloth.frictions, cloth.pressedOn, cloth.squeezed, cloth.stretch.moves);
        newNumber[k] = kept++;
    }
    const auto shorten = [&](auto&... ofEach) { (ofEach.resize(kept), ...); };
    shorten(cloth.positions, cloth.velocities, cloth.aPointThere, cloth.shareOfPoint, cloth.masses, cloth.inverseMasses, cloth.pinned,
            cloth.areas, cloth.frictions, cloth.pressedOn, cloth.squeezed, cloth.positionsBefore, cloth.velocitiesBefore,
            cloth.positionsAsPartBegan, cloth.midPositions, cloth.midVelocities, cloth.airPushes, cloth.stretch.moves, cloth.stretch.pulled,
            cloth.stretch.holding, cloth.stretch.alone, cloth.stretch.left, cloth.stretch.preconditioned, cloth.stretch.direction,
            cloth.stretch.changed, cloth.stretch.nearestPlanes);
    cloth.stretch.inContact.clear();
    cloth.stretch.heldByContact.assign(kept, {});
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

// The cloth without the particles that became others (newNumber, for its open stitches too), and without the stitches
// between two that are one now. O(open stitches + particles + triangles).
void leaveOutShutStitches(JoinedPanels& cloth) {
    for (OpenStitch& stitch : cloth.openStitches) {
        stitch.a = oneOf(cloth, stitch.a), stitch.b = oneOf(cloth, stitch.b);
    }
    for (uint32_t& number : cloth.newNumber) {
        number = oneOf(cloth, number);
    }
    leaveOutParticles(cloth);
    std::erase_if(cloth.openStitches, [](const OpenStitch& stitch) { return stitch.a == stitch.b; });
    sortStitches(cloth);
}

// Two particles of a stitch that are at one place, as in a drape that was sewn, are one. Nothing moves, so nothing goes
// through anything. Stitches that are open, however little, are for the step to shut. O(open stitches), and O(particles +
// triangles) where there is one.
void takeUpWhatIsSewn(JoinedPanels& cloth) {
    bool any = false;
    std::ranges::iota(cloth.newNumber, 0U);
    for (const OpenStitch& stitch : cloth.openStitches) {
        const auto [one, other] = std::minmax({oneOf(cloth, stitch.a), oneOf(cloth, stitch.b)});
        if (one != other && pulls(cloth, stitch) && cloth.positions[one] == cloth.positions[other]) {
            becomeOne(cloth, one, other);
            cloth.newNumber[other] = one;
            any = true;
        }
    }
    if (any) {
        leaveOutShutStitches(cloth);
    }
}

}  // namespace

std::string_view nameOf(StepPart part) {
    switch (part) {
    case StepPart::WeightAndAir: return "Weight and air";
    case StepPart::Lengths: return "Lengths and bends";
    case StepPart::Ground: return "Floor and avatar";
    case StepPart::Sewing: return "Seams: sides that met become one";
    case StepPart::Repair: return "Repair: cloth out of the floor and the avatar";
    case StepPart::NearCloth: return "Cloth near cloth: found";
    case StepPart::ClothOnCloth: return "Cloth on cloth: its pressure";
    case StepPart::Protection: return "Cloth kept from going through cloth";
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

Pose between(const Pose& from,
             const Pose& to,
             double share) {
    if (from == to || share >= 1.0) {
        return to;
    }
    Turn whole = to.turn.after(from.turn.back());
    if (whole.cosOfHalf < 0.0) {
        whole = {-whole.cosOfHalf, whole.axisTimesSinOfHalf * -1.0};
    }
    const double angle = 2.0 * std::atan2(length(whole.axisTimesSinOfHalf), whole.cosOfHalf);
    return {Turn::about(whole.axisTimesSinOfHalf, angle * share).after(from.turn), from.origin + (to.origin - from.origin) * share};
}

// The colliders of the scene stand where it has them, and nothing is under way.
void SimulationWorld::surroundByScene() {
    m_surroundings.environment = m_scene.environment;
    m_surroundings.waysOfColliders.assign(m_scene.environment.colliders.size(), Pose{});
}

void SimulationWorld::apply(Scene next) {
    const std::vector<Collider> stood = std::move(m_surroundings.environment.colliders);
    const auto surround = [&] {
        surroundByScene();
        std::vector<Collider>& colliders = m_surroundings.environment.colliders;
        for (std::size_t i = 0; i < std::min(stood.size(), colliders.size()); ++i) {
            if (stood[i].geometry == colliders[i].geometry && stood[i].enabled) {
                colliders[i].pose = stood[i].pose;
            }
        }
    };
    if (next.restShape != m_scene.restShape) {
        ClothMotion carried = transferMotion(*m_scene.restShape, motion(), *next.restShape);
        m_pins.clear();
        if (m_grab && !next.restShape->find(m_grab->panel)) {
            m_grab.reset();
        }
        m_scene = std::move(next);
        surround();
        prepare(std::move(carried));
    } else {
        m_scene = std::move(next);
        surround();
        m_crossed.tryAgain();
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
    surroundByScene();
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
    m_crossed.tryAgain();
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
    SeamId seam;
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
                             .seam = stitch.seam,
                             .run = corner(right, 0) == rightA ? SidesRun::AlongEachOther : SidesRun::AgainstEachOther,
                             .turn = radians((stitch.fold + next.fold) / 2.0)});
        }
    }
    return found;
}

// The cloth of a panel that is sewn to a shorter edge `beside` it gives along the seam: at the seam down to the length of
// that edge, and less the farther it is from it, up to SolverSettings::gathersWithin. The side is the triangle's of the
// panel. Adds to the triangles of the cloth that has the panel. O(triangles of the panel).
void gatherBeside(JoinedPanels& cloth,
                  const JoinedPanel& panel,
                  const PanelMesh& mesh,
                  const OutlineTriangle& side,
                  double shortest,
                  const SolverSettings& settings) {
    const Vec2 from = mesh.points[mesh.triangles[side.triangle][side.side]];
    const Vec2 to = mesh.points[mesh.triangles[side.triangle][(side.side + 1) % 3]];
    const double isLong = length(to - from);
    const Vec2 along = (to - from) * (1.0 / isLong);
    const auto [warp, weft] = threadsOfPattern(mesh);
    const double ofWarp = dot(along, warp) * dot(along, warp);
    const double ofWeft = dot(along, weft) * dot(along, weft);
    const StretchStiffness& stretch = panel.stretchStiffness;
    const double holds = std::min(stretch.warp, stiffest) * ofWarp * ofWarp + std::min(stretch.weft, stiffest) * ofWeft * ofWeft +
                         4.0 * std::min(stretch.shear, stiffest) * ofWarp * ofWeft;  // dyn on each cm, for a strain of 1 along the seam
    const double turnsPerCm = 2.0 * std::numbers::pi / settings.gatherWidth;
    const double toFold = stiffnessAcross(panel.bendStiffness, along, warp, weft) * turnsPerCm * turnsPerCm;  // dyn on each cm
    const double foldsAt = holds > 0.0 ? toFold / holds : 0.0;
    for (uint32_t t = 0; t < mesh.triangles.size(); ++t) {
        const auto& [a, b, c] = mesh.triangles[t];
        const Vec2 middle = (mesh.points[a] + mesh.points[b] + mesh.points[c]) * (1.0 / 3.0);
        const Vec2 nearest = from + along * std::clamp(dot(middle - from, along), 0.0, isLong);
        const double far = t == side.triangle ? 0.0 : length(middle - nearest) / settings.gathersWithin;
        const uint32_t triangle = panel.firstTriangle + t;
        if (far < 1.0 && cloth.trianglesAtRest[triangle].area > 0.0) {
            cloth.trianglesInGathers.push_back({.triangle = triangle,
                                                .asCut = cloth.trianglesAtRest[triangle],
                                                .warp = dot(along, warp),
                                                .weft = dot(along, weft),
                                                .shortest = shortest + (1.0 - shortest) * far,
                                                .foldsAt = foldsAt});
        }
    }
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
    m_mayBeCrossed = true;
    m_crossed.forget();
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
        cloth.thicknessOfPanel.push_back(mesh.thickness);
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
            cloth.cornersInPattern.push_back({mesh.points[a], mesh.points[b], mesh.points[c]});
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
        side.seam = found.seam;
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
        const auto lengthOf = [&](const OutlineTriangle& at) {
            const std::array<uint32_t, 3>& corners = at.mesh->triangles[at.triangle];
            return length(at.mesh->points[corners[at.side]] - at.mesh->points[corners[(at.side + 1) % 3]]);
        };
        const std::array<double, 2> lengths{lengthOf(found.at[0]), lengthOf(found.at[1])};
        const std::size_t longer = lengths[0] > lengths[1] ? 0 : 1;
        constexpr double asLong = 1e-3;  // two edges that the mesher cut alike, but for its rounding
        if (const double shortest = lengths[1 - longer] / lengths[longer];
            shortest < 1.0 - asLong && m_places[found.panels[longer]].cloth == which) {
            gatherBeside(cloth, cloth.panels[m_places[found.panels[longer]].index], *panels[found.panels[longer]].mesh, found.at[longer],
                         shortest, SolverSettings{});
        }
    }
    for (JoinedPanels& cloth : m_cloths) {  // beside two sides, as much as the one that gathers it more
        std::ranges::sort(cloth.trianglesInGathers, {},
                          [](const TriangleInGathers& each) { return std::pair{each.triangle, each.shortest}; });
        const auto twice = std::ranges::unique(cloth.trianglesInGathers, {}, &TriangleInGathers::triangle);
        cloth.trianglesInGathers.erase(twice.begin(), twice.end());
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
             {&cloth.positionsBefore, &cloth.velocitiesBefore, &cloth.positionsAsPartBegan, &cloth.midPositions, &cloth.midVelocities,
              &cloth.airPushes, &cloth.stretch.moves, &cloth.stretch.left, &cloth.stretch.preconditioned, &cloth.stretch.direction,
              &cloth.stretch.changed, &cloth.stretch.lookedAt}) {
            each->resize(count);
        }
        cloth.pressedOn.resize(count);
        cloth.squeezed.resize(count);
        cloth.stretch.pulled.resize(count);
        cloth.stretch.holding.resize(count);
        cloth.stretch.alone.resize(count);
        cloth.stretch.heldByContact.assign(count, {});
        cloth.stretch.nearestPlanes.resize(count);
        cloth.stretch.onPlanes.reserve(count);
        cloth.stretch.inContact.reserve(count);
        cloth.stretch.strained.resize(cloth.triangles.size());
        cloth.broughtOut.leavesBy.reserve(count);
        cloth.broughtOut.nearest.reserve(count);
        cloth.broughtOut.pieceOf.reserve(count);
        cloth.broughtOut.faces.reserve(count);
        cloth.broughtOut.byFront.reserve(count);
        cloth.broughtOut.byBack.reserve(count);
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
    for (const Stitch& stitch : m_scene.restShape->stitches) {
        if (m_places[stitch.panelA].cloth != Place::none && m_places[stitch.panelB].cloth != Place::none) {
            findSidesToFold(m_cloths[m_places[stitch.panelA].cloth], *m_scene.restShape, stitch);
        }
    }
    // The turns of the drape, and of cloth that has none yet as it is seen now.
    for (JoinedPanels& cloth : m_cloths) {
        giveUpTrianglesSewnAway(cloth);
        takeUpWhatIsSewn(cloth);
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
    m_unmovedSurfaces.clear();
    m_unmovedCornersInPattern.clear();
    m_surfaces.clear();
    for (uint32_t i = 0; i < panels.size(); ++i) {
        if (there(i) && !moves(i) && !panels[i].mesh->triangles.empty()) {
            m_unmovedSurfaces.push_back(i);
            std::vector<std::array<Vec2, 3>>& corners = m_unmovedCornersInPattern.emplace_back();
            for (const auto& [a, b, c] : panels[i].mesh->triangles) {
                corners.push_back({panels[i].mesh->points[a], panels[i].mesh->points[b], panels[i].mesh->points[c]});
            }
        }
    }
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
        cloth.stretch.turnsAsPartBegan.resize(bends.sides.size());
        cloth.stretch.turnsGiven.resize(bends.sides.size());
        if (first) {
            cloth.turns.assign(bends.sides.size(), 0.0);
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
    if (m_surfaces.empty()) {
        findNearCloth(Foreseen::BySpeedAndWeight, settings, diagnostics);  // cloth that is new: what it is near is not known yet
    }
    for (JoinedPanels& cloth : m_cloths) {
        if (cloth.someAreUnder) {
            auto clock = std::chrono::steady_clock::now();
            diagnostics.broughtOut += findWaysOut(cloth.broughtOut, cloth.positions, cloth.inverseMasses, cloth.triangles, m_surroundings,
                                                  settings.planeTolerance);
            addTime(diagnostics, StepPart::Repair, clock);
        } else {
            cloth.broughtOut.leavesBy.clear();
        }
    }
    for (JoinedPanels& cloth : m_cloths) {
        diagnostics.foldsCaught += findCaught(cloth);
        std::swap(cloth.positions, cloth.positionsBefore);    // no copy: where the particles are becomes where they were
        std::swap(cloth.velocities, cloth.velocitiesBefore);  // the same: the first part works out the new ones from these
    }
    auto clock = std::chrono::steady_clock::now();
    m_waysOfStep.resize(m_scene.environment.colliders.size());
    for (std::size_t i = 0; i < m_waysOfStep.size(); ++i) {
        const Pose &stands = m_surroundings.environment.colliders[i].pose, &arrives = m_scene.environment.colliders[i].pose;
        m_waysOfStep[i] = arrives == stands ? Pose{} : arrives.after(stands.back());
    }
    makeContacts(settings, diagnostics);
    addTime(diagnostics, StepPart::ClothOnCloth, clock);
    // All cloths take the step in the same parts, as many as the one that needs the most: so every cloth is at the same
    // time as a part ends. In a part each group solves by itself and proposes; then cloth is kept from going through
    // cloth, of another group too; and only then is any of it moved.
    int parts = 1;
    for (JoinedPanels& cloth : m_cloths) {
        parts = std::max(parts, partsOfAStep(cloth.fastestSpeed, cloth.lightestFabric, m_scene.environment, settings));
        cloth.stretch.gridsReady = false;
    }
    const double part = settings.deltaTime / parts;
    for (int p = 0; p < parts; ++p) {
        if (p > 0 && contactsSlidAway()) {
            findContactsAgain(p, parts, settings, diagnostics);
        }
        for (uint32_t i = 0; i < m_surroundings.waysOfColliders.size(); ++i) {
            Pose& pose = m_surroundings.environment.colliders[i].pose;
            const Pose ends = between(pose, m_scene.environment.colliders[i].pose, 1.0 / (parts - p));
            m_surroundings.waysOfColliders[i] = ends == pose ? Pose{} : ends.after(pose.back());
            pose = ends;
        }
        for (const ClothsTogether& group : m_groups) {
            proposePart(m_cloths, std::span(m_clothsByGroup).subspan(group.firstCloth, group.cloths),
                        std::span(m_contacts).subspan(group.firstContact, group.contacts), p, parts, m_surroundings, settings,
                        m_grab ? std::optional(m_grab->target) : std::nullopt, diagnostics);
        }
        clock = std::chrono::steady_clock::now();
        keepClothFromCloth(p, parts, settings, diagnostics);
        diagnostics.pressuresLetGo += letGoOfPressure(m_contacts, m_cloths, settings);
        for (JoinedPanels& cloth : m_cloths) {
            for (const BentThread& thread : cloth.bentThreads) {
                cloth.openStitches[thread.stitch].pullsOverCloth = thread.pressure / (part * part);
            }
        }
        addTime(diagnostics, StepPart::Protection, clock);
        if (m_watcher) {
            m_watcher(Moved::ByAPart);
        }
        for (JoinedPanels& cloth : m_cloths) {
            gripsFollow(cloth.stretch.onPlanes, cloth.positions, settings.gripGives);
        }
        clothGripsFollow(m_contacts, m_cloths, p, settings.gripGives);
        addTime(diagnostics, StepPart::Lengths, clock);
    }
    std::ranges::fill(m_surroundings.waysOfColliders, Pose{});
    for (JoinedPanels& cloth : m_cloths) {
        endStep(cloth, part, parts, diagnostics);
    }
    clock = std::chrono::steady_clock::now();
    endContacts(m_cloths, m_contacts, part, diagnostics);
    addTime(diagnostics, StepPart::ClothOnCloth, clock);
    clock = std::chrono::steady_clock::now();
    for (JoinedPanels& cloth : m_cloths) {
        if (!cloth.openStitches.empty() && bendAcrossNearSeams(cloth)) {
            findPairs(cloth);
        }
    }
    addTime(diagnostics, StepPart::Sewing, clock);
    findNearCloth(Foreseen::AsItWent, settings, diagnostics);
    clock = std::chrono::steady_clock::now();
    const bool shut = shutStitchesThatMet(settings, diagnostics);
    addTime(diagnostics, StepPart::Sewing, clock);
    if (shut) {
        if (m_watcher) {
            m_watcher(Moved::ByBecomingOne);
        }
        m_contacts.clear();  // the triangles are others: no place is known again
        m_mayBeCrossed = true;
        findNearCloth(Foreseen::AsItWent, settings, diagnostics);
    }
    for (const JoinedPanels& cloth : m_cloths) {
        diagnostics.stitchesClosing += cloth.closing;
        diagnostics.stitchesWaiting += cloth.openStitches.size() - cloth.closing;
    }
    diagnostics.stitchesShut -= diagnostics.stitchesClosing + diagnostics.stitchesWaiting;
    if (m_grab || shut) {
        m_crossed.tryAgain();
    }
    m_crossed.stepEnded(m_surfaces, settings.deltaTime, settings.comesApartWithin);
    m_seconds += settings.deltaTime;
    diagnostics.seconds = m_seconds;
    const double whole = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    diagnostics.milliseconds[static_cast<std::size_t>(StepPart::Rest)] = std::max(0.0, whole - diagnostics.whole());
    return diagnostics;
}

// One touch is one contact. The search gives a pair for every triangle that a particle or an inner point is near, and
// where the nearest point of one triangle is on a side or a corner that another triangle has too, the other is at least
// as near: the first says nothing that the other does not say. Six pairs for a particle that lies over a particle are
// one touch. Left in, each would press by itself; and one whose nearest point is beside the particle leans, and pushes
// the cloth sideways with what it still carries.
// The nearest is found among all pairs, and whether it presses is asked after (NearPair::pressesApart): beside an open
// edge the nearest pair presses nothing, and no farther one presses in its place.
// Of two that have each other's nearest point, which is then one point, the lower pair stays.
// O(pairs + particles + triangles), and for each particle the square of the triangles it is near.
void SimulationWorld::findPairsThatSayTheSame() {
    const std::vector<NearPair>& pairs = m_nearCloth.pairs();
    m_pairSaysTheSame.assign(pairs.size(), 0);
    // Each particle and each inner point of each surface has a number, and its pairs are put together by counting them.
    m_firstOfPoint.assign(1, 0);
    for (const ClothSurface& surface : m_surfaces) {
        m_firstOfPoint.push_back(m_firstOfPoint.back() + static_cast<uint32_t>(surface.positions.size() + 3 * surface.triangles.size()));
    }
    const auto pointOf = [&](const NearPair& pair) {
        const bool inner = pair.kind == NearPair::Kind::PointAndTriangle;
        return m_firstOfPoint[pair.surfaceA] + (inner ? static_cast<uint32_t>(m_surfaces[pair.surfaceA].positions.size()) : 0U) +
               pair.featureA;
    };
    m_firstNearestOfPoint.assign(m_firstOfPoint.back() + 1, 0);
    for (const NearPair& pair : pairs) {
        if (pair.kind != NearPair::Kind::SideAndSide) {
            ++m_firstNearestOfPoint[pointOf(pair) + 1];
        }
    }
    std::partial_sum(m_firstNearestOfPoint.begin(), m_firstNearestOfPoint.end(), m_firstNearestOfPoint.begin());
    m_nearestOnTriangles.resize(m_firstNearestOfPoint.back());
    m_nextNearestOfPoint.assign(m_firstNearestOfPoint.begin(), m_firstNearestOfPoint.end() - 1);
    for (uint32_t i = 0; i < pairs.size(); ++i) {
        const NearPair& pair = pairs[i];
        if (pair.kind != NearPair::Kind::SideAndSide) {
            const std::size_t b = pair.particlesOfA();
            m_nearestOnTriangles[m_nextNearestOfPoint[pointOf(pair)]++] = {
                .pair = i,
                .surfaceB = pair.surfaceB,
                .corners = {pair.particles[b], pair.particles[b + 1], pair.particles[b + 2]},
                .made = static_cast<std::uint8_t>((pair.shares[b] > 0.0 ? 1 : 0) | (pair.shares[b + 1] > 0.0 ? 2 : 0) |
                                                  (pair.shares[b + 2] > 0.0 ? 4 : 0))};
        }
    }
    // Whether `other` has every particle that the nearest point of `one` is made of.
    const auto hasNearestOf = [](const NearestOnTriangle& other, const NearestOnTriangle& one) {
        for (std::size_t k = 0; k < 3; ++k) {
            if ((one.made >> k & 1U) && other.corners[0] != one.corners[k] && other.corners[1] != one.corners[k] &&
                other.corners[2] != one.corners[k]) {
                return false;
            }
        }
        return true;
    };
    for (std::size_t point = 0; point + 1 < m_firstNearestOfPoint.size(); ++point) {
        const auto first = m_nearestOnTriangles.begin() + m_firstNearestOfPoint[point];
        const auto last = m_nearestOnTriangles.begin() + m_firstNearestOfPoint[point + 1];
        for (auto one = first; one != last; ++one) {
            for (auto other = first; other != last; ++other) {
                if (other != one && other->surfaceB == one->surfaceB && hasNearestOf(*other, *one) &&
                    !(hasNearestOf(*one, *other) && one->pair < other->pair)) {
                    m_pairSaysTheSame[one->pair] = 1;
                    break;
                }
            }
        }
    }
}

namespace {

// The particles of the triangle that a particle or an inner point presses on.
std::array<uint32_t, 3> triangleOfB(const ClothContact& contact) {
    const std::size_t first = contact.kind == NearPair::Kind::ParticleAndTriangle ? 1 : 3;
    return {contact.particles[first], contact.particles[first + 1], contact.particles[first + 2]};
}

}  // namespace

std::size_t PressureFromBefore::pressOn(std::span<const ClothContact> before,
                                        std::span<ClothContact> nowInOut) {
    const auto numberOf = [](const ClothContact& contact) {
        std::uint64_t number = static_cast<std::uint64_t>(contact.kind);
        for (const uint32_t place : contact.places) {
            number = (number ^ place) * 0x9E3779B97F4A7C15ULL;
            number ^= number >> 32U;
        }
        return number;
    };
    m_pressed.clear();
    for (uint32_t i = 0; i < before.size(); ++i) {
        if (before[i].pushes > 0.0) {
            m_pressed.push_back({numberOf(before[i]), i});
        }
    }
    std::ranges::sort(m_pressed);
    std::size_t goOn = 0;
    // First every contact has what it had on the triangle it is still on, then what has come over the next triangle.
    for (const bool onTheSameTriangle : {true, false}) {
        for (ClothContact& contact : nowInOut) {
            const bool ofSides = contact.kind == NearPair::Kind::SideAndSide;
            if (contact.pushes > 0.0 || (ofSides && !onTheSameTriangle)) {
                continue;
            }
            const std::array<uint32_t, 3> triangle = triangleOfB(contact);
            for (Pressed& each : std::ranges::equal_range(m_pressed, numberOf(contact), {}, &Pressed::number)) {
                const ClothContact& was = before[each.contact];
                if (each.given || was.places != contact.places || was.kind != contact.kind || dot(was.fromBToA, contact.fromBToA) <= 0.0) {
                    continue;
                }
                const auto particlesOfBoth = ofSides ? 3 : std::ranges::count_if(triangleOfB(was), [&](uint32_t particle) {
                    return std::ranges::find(triangle, particle) != triangle.end();
                });
                if (particlesOfBoth >= (onTheSameTriangle ? 3 : 1)) {
                    contact.pushes = was.pushes;
                    contact.slid = was.slid;
                    each.given = true;
                    ++goOn;
                    break;
                }
            }
        }
    }
    return goOn;
}

// A place of cloth that is brought somewhere near particles that are held has its others as on a lever: they would go many times as
// far as it goes. So it goes by this part of the speed, which lets none of them go faster than that. O(1).
double SimulationWorld::slowedBesideHeld(const ClothContact& contact) const {
    double most = 0.0;
    double squares = 0.0;
    for (std::size_t i = 0; i < contact.shares.size(); ++i) {
        if (contact.cloths[i] != ClothContact::doesNotMove && m_cloths[contact.cloths[i]].inverseMasses[contact.particles[i]] > 0.0) {
            most = std::max(most, std::abs(contact.shares[i]));
            squares += contact.shares[i] * contact.shares[i];
        }
    }
    return std::min(1.0, most > 0.0 ? squares / most : 0.0);
}

// Where an edge or a corner of a body is under a cloth between its particles, the cloth presses on it as on other cloth, with half
// of its thickness between: the skin has none. So much is enough for no skin to show; the particles keep more (Collider::clearance).
// Skin that comes through is let out no faster than cloth that starts in the body comes out.
// O(triangles) where the cloth can reach the body, and nothing where it cannot.
void SimulationWorld::keepSkinUnder(uint32_t which,
                                    uint32_t collider,
                                    const SolverSettings& settings) {
    const Collider& body = m_surroundings.environment.colliders[collider];
    const JoinedPanels& cloth = m_cloths[which];
    const double thickest = std::ranges::max(cloth.thicknessOfPanel);
    for (const OverSkin& over :
         m_nearSkin.find(m_surfaces[which], m_nearCloth.sidesByTriangle(which), *body.geometry, std::min(thickest, body.clearance),
                         body.pose, m_scene.environment.colliders[collider].pose)) {
        const bool isSide = over.kind == OverSkin::Kind::SideOverEdge;
        const double thickness = cloth.thicknessOfPanel[cloth.panelOfTriangle[isSide ? over.feature / 3 : over.feature]];
        const double apart = std::min(thickness / 2.0, body.clearance);
        ClothContact contact{.fromBToA = over.outward,
                             .thicknessLessUnmoved = apart + dot(over.outward, over.onSkin),
                             .thickness = apart,
                             // What it is over is left out: it is known again on the next edge that it comes to.
                             .places = {which, static_cast<uint32_t>(m_surfaces.size()) + collider, over.feature, 0},
                             .kind = NearPair::Kind::SideAndSide,
                             .collider = collider,
                             .onSkin = over.onSkin};
        contact.cloths.fill(ClothContact::doesNotMove);
        contact.shares.back() = -1.0;  // the skin
        double sharesThatMove = 0.0;
        double friction = 0.0;
        bool drawn = false;
        for (std::size_t i = 0; i < over.particles.size(); ++i) {
            const uint32_t k = over.particles[i];
            contact.cloths[i] = which;
            contact.particles[i] = k;
            contact.shares[i] = over.shares[i];
            sharesThatMove += cloth.inverseMasses[k] > 0.0 ? over.shares[i] : 0.0;
            friction += over.shares[i] * cloth.frictions[k];
            drawn = drawn || (over.shares[i] > 0.0 && cloth.drawn[k] != 0);
        }
        const bool leavesByTheOtherSide = !cloth.broughtOut.leavesBy.empty() && std::ranges::any_of(over.particles, [&](uint32_t k) {
            return dot(cloth.broughtOut.leavesBy[k], over.outward) < 0.0;
        });
        if (sharesThatMove < ClothContact::leastThatMoves || leavesByTheOtherSide) {
            continue;
        }
        contact.passesAt = settings.comesOutAt * slowedBesideHeld(contact);
        contact.passesUntil = contact.thicknessLessUnmoved;
        contact.friction = drawn ? 0.0 : std::sqrt(friction * body.friction);
        const std::span<const Vec3> at = m_surfaces[which].positions;
        contact.holdsFor = length(at[over.particles[1]] - at[over.particles[0]]);
        m_contacts.push_back(contact);
    }
}

// How the threads that are drawn in lie over other cloth, where the last search found all of it.
// O(open stitches + ThreadsOverCloth::find).
void SimulationWorld::layThreadsOverCloth(const SolverSettings& settings) {
    m_endsOfThreads.clear();
    m_drawnInOf.clear();
    for (uint32_t c = 0; c < m_cloths.size(); ++c) {
        JoinedPanels& cloth = m_cloths[c];
        cloth.bentThreads.clear();
        for (uint32_t i = 0; i < cloth.closing; ++i) {
            OpenStitch& stitch = cloth.openStitches[i];
            stitch.liesOverCloth = false;
            if (!waitsForSeam(stitch, cloth)) {
                m_endsOfThreads.push_back({.surface = c, .from = stitch.a, .to = stitch.b, .thickness = thicknessAt(cloth, stitch.a)});
                m_drawnInOf.push_back({c, i});
            }
        }
    }
    m_threadsOverCloth.find(m_surfaces, m_nearCloth, m_endsOfThreads);
    for (const ThreadOverCloth& bent : m_threadsOverCloth.bent()) {
        const auto& [which, number] = m_drawnInOf[bent.thread];
        JoinedPanels& cloth = m_cloths[which];
        OpenStitch& stitch = cloth.openStitches[number];
        stitch.liesOverCloth = true;
        BentThread& thread = cloth.bentThreads.emplace_back(
            BentThread{.stitch = number, .count = bent.crests + 2, .mostPushes = stitch.mostPull * settings.seamStretchesAtMost});
        thread.places[0] = {.cloth = which, .particles = {stitch.a, stitch.a}};
        thread.places[thread.count - 1] = {.cloth = which, .particles = {stitch.b, stitch.b}};
        for (std::size_t i = 0; i < bent.crests; ++i) {
            const ThreadCrest& crest = bent.crest[i];
            BentThread::Place& place = thread.places[i + 1];
            place = {.particles = crest.particles,
                     .shares = {1.0 - crest.shareOfSecond, crest.shareOfSecond},
                     .beside = bent.outward * crest.thickness};
            if (crest.surface < m_cloths.size()) {
                place.cloth = crest.surface;
            } else {
                const std::span<const Vec3> positions = m_surfaces[crest.surface].positions;
                place.beside =
                    place.beside + positions[crest.particles[0]] * place.shares[0] + positions[crest.particles[1]] * place.shares[1];
            }
        }
        const auto at = [&](const BentThread::Place& place, std::span<const Vec3> of) {
            return of[place.particles[0]] * place.shares[0] + of[place.particles[1]] * place.shares[1];
        };
        const auto stands = [&](const BentThread::Place& place) {
            return place.cloth == ClothContact::doesNotMove ? place.beside : place.beside + at(place, m_surfaces[place.cloth].positions);
        };
        const auto goes = [&](const BentThread::Place& place) {
            return place.cloth == ClothContact::doesNotMove ? Vec3{} : at(place, m_cloths[place.cloth].velocities);
        };
        double shortens = 0.0;
        for (std::size_t i = 0; i + 1 < thread.count; ++i) {
            const Vec3 way = stands(thread.places[i + 1]) - stands(thread.places[i]);
            if (const double far = length(way); far > 0.0) {
                shortens += dot(way, goes(thread.places[i]) - goes(thread.places[i + 1])) / far;
            }
        }
        // As the thread of any stitch (drawThreads): as fast as it gets shorter already, and faster by what a seam gathers.
        thread.drawnInAt = std::max(settings.seamClosesAt, shortens + settings.seamGathers * settings.deltaTime);
    }
    for (JoinedPanels& cloth : m_cloths) {
        for (OpenStitch& stitch : cloth.openStitches) {
            stitch.pullsOverCloth = stitch.liesOverCloth ? stitch.pullsOverCloth : 0.0;
        }
    }
}

// The pairs of the last search become the contacts of this step, each with the pressure it ended the step before with
// where it is known again (SolverSettings::pressureBegins), and the cloths that have one between them a group
// that is solved together. Which way a contact presses, and where on its triangle or its sides, stays as the search found
// it until the next search. A thread that lies over other cloth has all its cloths solved together too.
// No contact between two places that a thread of an open seam draws together: there the cloths are to meet.
// O(pairs x log contacts that pressed + cloths), and O(open stitches x log) for the threads.
void SimulationWorld::makeContacts(const SolverSettings& settings,
                                   Diagnostics& stepInOut) {
    const auto cloths = static_cast<uint32_t>(m_cloths.size());
    m_groupOfCloth.resize(cloths);
    std::iota(m_groupOfCloth.begin(), m_groupOfCloth.end(), 0U);
    const auto groupOf = [&](uint32_t cloth) {
        while (m_groupOfCloth[cloth] != cloth) {
            cloth = m_groupOfCloth[cloth] = m_groupOfCloth[m_groupOfCloth[cloth]];
        }
        return cloth;
    };
    m_threads.clear();
    for (uint32_t which = 0; which < cloths; ++which) {
        for (const OpenStitch& stitch : m_cloths[which].openStitches) {
            m_threads.push_back({which, std::min(stitch.a, stitch.b), std::max(stitch.a, stitch.b)});
        }
    }
    std::ranges::sort(m_threads);
    std::swap(m_contacts, m_contactsBefore);
    m_contacts.clear();
    findPairsThatSayTheSame();
    const auto thicknessThere = [&](uint32_t surface, uint32_t particle) {
        if (surface >= cloths) {
            return m_scene.restShape->panels[m_unmovedSurfaces[surface - cloths]].mesh->thickness;
        }
        return thicknessAt(m_cloths[surface], particle);
    };
    const auto addContact = [&](const NearPair& pair, std::optional<double> passesAt, double mostPushes) {
        const std::size_t ofA = pair.particlesOfA();
        ClothContact contact{
            .particles = pair.particles,
            .fromBToA = pair.fromBToA,
            .thicknessLessUnmoved = pair.thickness,
            .thickness = pair.thickness,
            // What presses on a triangle is known again without it: it goes from one to the next.
            .places = {pair.surfaceA, pair.surfaceB, pair.featureA, pair.kind == NearPair::Kind::SideAndSide ? pair.featureB : 0},
            .kind = pair.kind};
        double sharesThatMove = 0.0;
        bool drawn = false;                              // by a thread: then it slides, as on a plane (gripsChange)
        std::array<double, 2> frictions{};               // of the fabrics of A and of B
        contact.cloths.fill(ClothContact::doesNotMove);  // those past the pair's particles take no part
        for (std::size_t i = 0; i < ofA + pair.particlesOfB(); ++i) {
            const uint32_t surface = i < ofA ? pair.surfaceA : pair.surfaceB;
            contact.shares[i] = i < ofA ? pair.shares[i] : -pair.shares[i];
            if (surface < cloths) {
                contact.cloths[i] = surface;
                sharesThatMove += m_cloths[surface].inverseMasses[pair.particles[i]] > 0.0 ? pair.shares[i] : 0.0;
                drawn = drawn || (contact.shares[i] != 0.0 && m_cloths[surface].drawn[pair.particles[i]] != 0);
                frictions[i < ofA ? 0 : 1] += m_cloths[surface].frictions[pair.particles[i]] * pair.shares[i];
            } else {
                contact.cloths[i] = ClothContact::doesNotMove;
                const uint32_t panel = m_unmovedSurfaces[surface - cloths];
                const Vec3 at = m_unmoved.panels[panel].positions[pair.particles[i]];
                frictions[i < ofA ? 0 : 1] += m_scene.restShape->panels[panel].mesh->friction * pair.shares[i];
                contact.thicknessLessUnmoved -= contact.shares[i] * dot(pair.fromBToA, at);
            }
        }
        // A place that only fixed particles carry can't give way. One that they nearly carry can, but the free particle beside
        // it would be thrown for it: a hundred times as far as the place is to go.
        if (sharesThatMove < ClothContact::leastThatMoves) {
            return;
        }
        if (passesAt) {
            contact.passesAt = *passesAt * slowedBesideHeld(contact);
            contact.passesUntil = contact.thicknessLessUnmoved;
            contact.mostPushes = mostPushes;
            drawn = true;
        }
        const auto cornerOfB = [&](std::size_t corner) {
            const uint32_t particle = pair.particles[ofA + corner];
            return pair.surfaceB < cloths ? m_cloths[pair.surfaceB].positions[particle]
                                          : m_unmoved.panels[m_unmovedSurfaces[pair.surfaceB - cloths]].positions[particle];
        };
        // An open edge is a line, as round as half of what the fabrics are thick: what slid farther lies over it no more, and
        // pressed on along the old way it hangs there, held up where there is nothing under it. Not where a cloth whose seam
        // is being shut lies on itself: its edges come together, slide that far in each part, and would never settle.
        const bool closesOnItself = pair.surfaceA == pair.surfaceB && pair.surfaceA < cloths && m_cloths[pair.surfaceA].closing > 0;
        contact.holdsFor = pair.onAnOpenEdge && !closesOnItself ? pair.thickness / 2.0 : length(cornerOfB(1) - cornerOfB(0));
        // Between the two fabrics, and none where one of them has none.
        contact.friction = drawn ? 0.0 : std::sqrt(frictions[0] * frictions[1]);
        bool sewn = false;
        if (pair.surfaceA == pair.surfaceB && pair.surfaceA < cloths && !m_cloths[pair.surfaceA].openStitches.empty()) {
            for (std::size_t a = 0; a < ofA && !sewn; ++a) {
                for (std::size_t b = ofA; b < ofA + pair.particlesOfB() && !sewn; ++b) {
                    sewn = std::ranges::binary_search(m_threads, std::array{pair.surfaceA, std::min(pair.particles[a], pair.particles[b]),
                                                                            std::max(pair.particles[a], pair.particles[b])});
                }
            }
        }
        if (sewn) {
            return;
        }
        m_contacts.push_back(contact);
        if (pair.surfaceA < cloths && pair.surfaceB < cloths) {
            m_groupOfCloth[std::max(groupOf(pair.surfaceA), groupOf(pair.surfaceB))] =
                std::min(groupOf(pair.surfaceA), groupOf(pair.surfaceB));
        }
    };
    for (std::size_t each = 0; each < m_nearCloth.pairs().size(); ++each) {
        if (const NearPair& pair = m_nearCloth.pairs()[each]; pair.pressesApart && m_pairSaysTheSame[each]) {
            ++stepInOut.pairsThatSayTheSame;
        } else if (pair.pressesApart) {
            addContact(pair, std::nullopt, std::numeric_limits<double>::infinity());
        }
    }
    const auto holdsOf = [&](uint32_t surface) {  // dyn/cm
        const auto ofPanel = [](const JoinedPanel& panel) { return stiffestThread(panel.stretchStiffness); };
        return surface < cloths ? std::ranges::min(m_cloths[surface].panels | std::views::transform(ofPanel))
                                : std::numeric_limits<double>::infinity();
    };
    for (const PlacesToPass& places : m_crossed.places()) {
        const CrossingLine& line = m_crossed.lines()[places.line];
        NearPair pair = places.pair;
        pair.thickness =
            (thicknessThere(pair.surfaceA, pair.particles[0]) + thicknessThere(pair.surfaceB, pair.particles[pair.particlesOfA()])) / 2.0;
        // One that is let be is held where it is, and goes no deeper by the weight of its cloth.
        addContact(pair, line.isLetBe ? 0.0 : settings.comesApartAt,
                   (line.isLetBe ? settings.letBeStretchesAtMost : settings.comesApartStretchesAtMost) *
                       std::min(holdsOf(pair.surfaceA), holdsOf(pair.surfaceB)) * std::max(line.length, settings.seamMeets) /
                       static_cast<double>(line.places));
    }
    for (uint32_t which = 0; which < cloths; ++which) {
        for (uint32_t collider = 0; collider < m_scene.environment.colliders.size(); ++collider) {
            const Collider& body = m_scene.environment.colliders[collider];
            if (reachOf(m_cloths[which], m_scene.environment, m_waysOfStep, settings.deltaTime).planes && body.enabled && body.geometry) {
                keepSkinUnder(which, collider, settings);
            }
        }
    }
    layThreadsOverCloth(settings);
    stepInOut.threadsOverCloth = m_threadsOverCloth.bent().size();
    for (uint32_t which = 0; which < cloths; ++which) {
        for (const BentThread& thread : m_cloths[which].bentThreads) {
            for (const BentThread::Place& place : std::span(thread.places).first(thread.count)) {
                if (place.cloth != ClothContact::doesNotMove) {
                    const auto [lower, higher] = std::minmax({groupOf(which), groupOf(place.cloth)});
                    m_groupOfCloth[higher] = lower;
                }
            }
        }
    }
    if (settings.pressureBegins == SolverSettings::PressureBegins::AsItEnded) {
        stepInOut.contactsKnownAgain = m_pressureFromBefore.pressOn(m_contactsBefore, m_contacts);
    }
    // A group is named by its lowest cloth, so the groups and the cloths in them are in the cloths' order.
    const auto groupOfContact = [&](const ClothContact& contact) {
        return groupOf(*std::ranges::find_if(contact.cloths, [](uint32_t cloth) { return cloth != ClothContact::doesNotMove; }));
    };
    m_nextContactOfGroup.assign(cloths, 0);
    for (const ClothContact& contact : m_contacts) {
        ++m_nextContactOfGroup[groupOfContact(contact)];
    }
    m_clothsByGroup.resize(cloths);
    std::iota(m_clothsByGroup.begin(), m_clothsByGroup.end(), 0U);
    std::ranges::sort(m_clothsByGroup, {}, [&](uint32_t cloth) { return std::pair{groupOf(cloth), cloth}; });
    m_groups.clear();
    uint32_t contactsBefore = 0;
    for (uint32_t first = 0; first < cloths;) {
        const uint32_t group = groupOf(m_clothsByGroup[first]);
        ClothsTogether together{.firstCloth = first, .firstContact = contactsBefore, .contacts = m_nextContactOfGroup[group]};
        for (; first < cloths && groupOf(m_clothsByGroup[first]) == group; ++first) {
            ++together.cloths;
        }
        m_nextContactOfGroup[group] = contactsBefore;
        contactsBefore += together.contacts;
        m_groups.push_back(together);
    }
    // Put in order where those of the step before were: nobody asks for these any more.
    m_contactsBefore.resize(m_contacts.size());
    for (const ClothContact& contact : m_contacts) {
        m_contactsBefore[m_nextContactOfGroup[groupOfContact(contact)]++] = contact;
    }
    std::swap(m_contacts, m_contactsBefore);
}

// Where the cloth is near other cloth or itself as the step leaves it, or comes near it in the next step as far as its
// speed and its weight let foresee. It moves nothing. O(particles) and what the search takes.
// The cloths go where the part takes them, but no two places of cloth through each other: where the ways of a part would
// bring them nearer than is safe they are shortened (Protection), and a particle whose way is shortened for that loses
// the speed that the rest of the way was.
// The pairs that Protection keeps apart are those the search gave, and the search gave all that can meet while every
// particle stays near where it was foreseen. So the ways are accepted only if they do; otherwise cloth near cloth is
// looked for again first, of every group, with these ways as what is foreseen.
// O(pairs to protect + particles), and a search each time it is looked for again.
void SimulationWorld::keepClothFromCloth(int p,
                                         int parts,
                                         const SolverSettings& settings,
                                         Diagnostics& stepInOut) {
    const double seconds = settings.deltaTime / parts;
    const double mayBeOff = settings.shareOfRoomTaken * settings.clothSeenBeyondThickness / 2.0;
    m_unmovedStand.resize(m_unmovedSurfaces.size());
    bool held = false;
    MovesShortened shortened;
    for (int searches = 0;; ++searches) {
        m_moving.clear();
        for (JoinedPanels& cloth : m_cloths) {
            const std::span<const Vec3> from = asPartBegan(cloth, p);
            cloth.wayOfPart.resize(from.size());
            cloth.farFromSearched.resize(from.size());
            for (std::size_t k = 0; k < from.size(); ++k) {
                const Vec3 asSolved = cloth.positions[k] + cloth.stretch.moves[k] - from[k];
                const double far = held ? length(asSolved) : 0.0;
                cloth.wayOfPart[k] = far > mayBeOff ? asSolved * (mayBeOff / far) : asSolved;
                cloth.farFromSearched[k] = length(from[k] - cloth.positionsAsSearched[k]);
            }
            // A push may take cloth farther than the search looked: once the ways are held to that, they are only shortened.
            m_moving.push_back(
                {from, cloth.wayOfPart, cloth.farFromSearched,
                 held ? std::span<const double>{} : std::span<const double>(cloth.inverseMasses),
                 cloth.stretch.planesInReach ? std::span<const Plane>(cloth.stretch.nearestPlanes) : std::span<const Plane>{}});
        }
        for (std::size_t i = 0; i < m_unmovedSurfaces.size(); ++i) {
            const std::vector<Vec3>& positions = m_unmoved.panels[m_unmovedSurfaces[i]].positions;
            m_unmovedStand[i].assign(positions.size(), Vec3{});
            m_moving.push_back({.positions = positions, .movesInOut = m_unmovedStand[i], .farFromSearched = {}});
        }
        shortened = m_protection.shorten(m_nearCloth.pairsToProtect(), m_moving, settings.clothNeverNearerThan, settings.shareOfRoomTaken,
                                         settings.mostProtectionRounds);
        const double farthest = farthestFromForeseen(p, parts);
        stepInOut.farthestFromForeseen = std::max(stepInOut.farthestFromForeseen, farthest);
        if (held || farthest <= mayBeOff) {
            break;
        }
        // What was just shortened is the best that is known of where the cloth goes.
        held = searches >= settings.mostSearchesInAPart;
        findNearClothInPart(p, parts, held ? Foreseen::Nothing : Foreseen::TheWaysOfThePart, settings, stepInOut);
        ++stepInOut.searchesInParts;
        stepInOut.partsHeldToTheSearch += held ? 1 : 0;
    }
    stepInOut.shortened.particlesPushed += shortened.particlesPushed;
    stepInOut.shortened.particlesTogether += shortened.particlesTogether;
    stepInOut.shortened.pairsThatHold += shortened.pairsThatHold;
    stepInOut.shortened.particlesShortened += shortened.particlesShortened;
    stepInOut.shortened.cutOfAll += shortened.cutOfAll;
    stepInOut.shortened.pairsThatTouch += shortened.pairsThatTouch;
    stepInOut.shortened.pairsLookedAt += shortened.pairsLookedAt;
    stepInOut.shortened.largestCut = std::max(stepInOut.shortened.largestCut, shortened.largestCut);
    for (JoinedPanels& cloth : m_cloths) {
        moveBySolve(cloth, cloth.stretch.moves, seconds);
    }
    const auto arrive = [&](JoinedPanels& cloth, std::size_t particle) {
        const Vec3 arrives = asPartBegan(cloth, p)[particle] + cloth.wayOfPart[particle];
        cloth.velocities[particle] = cloth.velocities[particle] + (arrives - cloth.positions[particle]) * (1.0 / seconds);
        cloth.positions[particle] = arrives;
    };
    if (held) {
        for (JoinedPanels& cloth : m_cloths) {
            const std::span<const Vec3> from = asPartBegan(cloth, p);
            for (std::size_t k = 0; k < cloth.positions.size(); ++k) {
                const Vec3 asSolved = cloth.positions[k] - from[k];
                arrive(cloth, k);
                // What the search could not look at is a part of the way that is still to go, and not a push: the speed stays.
                const double far = length(asSolved);
                cloth.velocities[k] = cloth.velocities[k] + asSolved * (std::max(0.0, 1.0 - mayBeOff / std::max(far, mayBeOff)) / seconds);
            }
        }
    } else {
        for (const auto& [surface, particle] : m_protection.particlesShortened()) {
            arrive(m_cloths[surface], particle);
        }
    }
}

// Whether particles of a cloth can become one without cloth going through cloth. Each goes straight to where the one will
// be, and takes the triangles and sides it is a corner of with it: those are checked, not the way between the ends alone,
// as cloth beside that way may lie in theirs. Two that have one of them each meet there, as they are to; and two that
// touch already tell nothing. The pairs are those the search gave where the cloth is now: no end that is let become one
// goes a quarter as far as cloth is seen. O(pairs of the particles).
bool SimulationWorld::becomeOneFreely(std::size_t cloth,
                                      std::span<const uint32_t> together,
                                      const SolverSettings& settings) const {
    const JoinedPanels& its = m_cloths[cloth];
    constexpr uint32_t ofAnother = 0xffffffff;
    // Two places nearer than that touch. At a shut seam of held cloth its two edges do, and stay two.
    constexpr double butForRounding = 1e-9_cm;
    // Where becomeOne puts them, one after the other.
    Vec3 becomes{};
    double mass = 0.0;
    uint32_t held = ofAnother;
    for (const uint32_t each : together) {
        becomes = becomes + its.positions[each] * its.masses[each];
        mass += its.masses[each];
        if (its.inverseMasses[each] <= 0.0) {
            if (held != ofAnother && length(its.positions[each] - its.positions[held]) > butForRounding) {
                return false;  // nothing moves either of the two
            }
            held = held == ofAnother ? each : held;
        }
    }
    becomes = held != ofAnother ? its.positions[held] : becomes * (1.0 / mass);
    if (std::ranges::any_of(
            together, [&](uint32_t each) { return length(its.positions[each] - becomes) > settings.clothSeenBeyondThickness / 4.0; })) {
        return false;
    }
    // A corner of a pair, as a particle of this cloth: of a panel that does not move it is the one sewn to that point.
    const std::size_t firstUnmoved = its.particleOfPoint.size() - its.unmovedPoints.size();
    const auto inThisCloth = [&](uint32_t surface, uint32_t particle) {
        if (surface == cloth) {
            return oneOf(its, particle);
        }
        if (surface >= m_cloths.size()) {
            const uint32_t panel = m_unmovedSurfaces[surface - m_cloths.size()];
            const auto known = std::ranges::find_if(
                its.unmovedPoints, [&](const JoinedPanels::UnmovedPoint& each) { return each.panel == panel && each.point == particle; });
            if (known != its.unmovedPoints.end()) {
                return oneOf(its, its.particleOfPoint[firstUnmoved + static_cast<std::size_t>(known - its.unmovedPoints.begin())]);
            }
        }
        return ofAnother;
    };
    for (const uint32_t end : together) {
        for (uint32_t at = m_firstPairOfEnd[cloth][end]; at != noPair; at = m_pairsOfEnds[at][1]) {
            const PairToProtect& pair = m_nearCloth.pairsToProtect()[m_pairsOfEnds[at][0]];
            const std::size_t ofA = pair.kind == PairToProtect::Kind::ParticleAndTriangle ? 1 : 2;
            std::array<uint32_t, 4> here{};
            std::array<bool, 4> isOne{};
            std::array<Vec3, 4> begins{}, ends{};
            for (std::size_t i = 0; i < here.size(); ++i) {
                const uint32_t surface = i < ofA ? pair.surfaceA : pair.surfaceB;
                here[i] = inThisCloth(surface, pair.particles[i]);
                isOne[i] = here[i] != ofAnother && std::ranges::contains(together, here[i]);
                begins[i] = surface < m_cloths.size()
                                ? m_cloths[surface].positions[oneOf(m_cloths[surface], pair.particles[i])]
                                : m_unmoved.panels[m_unmovedSurfaces[surface - m_cloths.size()]].positions[pair.particles[i]];
                ends[i] = isOne[i] ? becomes : begins[i];
            }
            bool tellsNothing = false;
            for (std::size_t i = 0; i < here.size(); ++i) {
                for (std::size_t j = i + 1; j < here.size(); ++j) {
                    // Of the two they meet there; of one of the two, it has become a side or a point, which others tell of.
                    const bool same = here[i] != ofAnother && here[i] == here[j];
                    tellsNothing = tellsNothing || same || (i < ofA && j >= ofA && isOne[i] && isOne[j]);
                }
            }
            const double apart = tellsNothing ? 0.0 : distanceBetween(pair.kind, begins);
            if (!(apart > butForRounding)) {
                continue;
            }
            // As much of the room is left as Protection leaves of it.
            const double safe = std::min(settings.clothNeverNearerThan, 0.1 * pair.thickness);
            if (!goFreely(pair.kind, begins, ends, (1.0 - settings.shareOfRoomTaken) * std::min(safe, apart))) {
                return false;
            }
        }
    }
    return true;
}

// The first of them is all of them from now on, with the pairs of all. O(pairs of the particles).
void SimulationWorld::sewTogether(std::size_t cloth,
                                  std::span<const uint32_t> together) {
    JoinedPanels& its = m_cloths[cloth];
    const uint32_t one = std::ranges::min(together);
    for (const uint32_t other : together) {
        if (other == one) {
            continue;
        }
        becomeOne(its, one, other);
        its.newNumber[other] = one;
        uint32_t* last = &m_firstPairOfEnd[cloth][one];
        while (*last != noPair) {
            last = &m_pairsOfEnds[*last][1];
        }
        *last = m_firstPairOfEnd[cloth][other];
    }
}

// Sewing ends here: the particles of open stitches that met become one, for good, and the stitches are gone. Of two that
// nothing moves none is moved: they stay two, unless they are at one place and a third is sewn to both, as at the corner of a
// sleeve whose armhole is held. So do those that cannot become one without cloth going through cloth
// (becomeOneFreely): their stitch stays open, and is tried again after every step.
// Particles that several stitches join, as where seams cross and at a dart, become one together: two of them alone would
// have to pass the third. Where not all can, each stitch is tried by itself.
// O(open stitches), and where any met O(pairs to protect + particles + triangles).
bool SimulationWorld::shutStitchesThatMet(const SolverSettings& settings,
                                          Diagnostics& stepInOut) {
    const auto met = [&](const JoinedPanels& cloth, const OpenStitch& stitch) {
        const uint32_t a = oneOf(cloth, stitch.a), b = oneOf(cloth, stitch.b);
        return a != b && (cloth.inverseMasses[a] > 0.0 || cloth.inverseMasses[b] > 0.0) &&
               length(cloth.positions[b] - cloth.positions[a]) <= settings.seamMeets;
    };
    constexpr uint32_t noEnd = noPair - 1;
    bool any = false;
    m_firstPairOfEnd.resize(m_cloths.size());
    for (std::size_t c = 0; c < m_cloths.size(); ++c) {
        JoinedPanels& cloth = m_cloths[c];
        std::ranges::iota(cloth.newNumber, 0U);
        m_firstPairOfEnd[c].assign(cloth.positions.size(), noEnd);
        for (const OpenStitch& stitch : cloth.openStitches) {
            if (met(cloth, stitch)) {
                m_firstPairOfEnd[c][stitch.a] = m_firstPairOfEnd[c][stitch.b] = noPair;
                any = true;
            }
        }
    }
    if (!any) {
        return false;
    }
    m_pairsOfEnds.clear();
    const std::vector<PairToProtect>& pairs = m_nearCloth.pairsToProtect();
    for (uint32_t p = 0; p < pairs.size(); ++p) {
        for (std::size_t i = 0; i < pairs[p].particles.size(); ++i) {
            const bool isOfA = i < (pairs[p].kind == PairToProtect::Kind::ParticleAndTriangle ? 1U : 2U);
            const uint32_t surface = isOfA ? pairs[p].surfaceA : pairs[p].surfaceB;
            if (surface < m_cloths.size() && m_firstPairOfEnd[surface][pairs[p].particles[i]] != noEnd) {
                uint32_t& first = m_firstPairOfEnd[surface][pairs[p].particles[i]];
                m_pairsOfEnds.push_back({p, first});
                first = static_cast<uint32_t>(m_pairsOfEnds.size()) - 1;
            }
        }
    }
    for (std::size_t c = 0; c < m_cloths.size(); ++c) {
        JoinedPanels& cloth = m_cloths[c];
        m_togetherWith.resize(cloth.positions.size());
        std::ranges::iota(m_togetherWith, 0U);
        const auto lastOf = [&](uint32_t particle) {
            while (m_togetherWith[particle] != particle) {
                particle = m_togetherWith[particle];
            }
            return particle;
        };
        for (const OpenStitch& stitch : cloth.openStitches) {
            if (met(cloth, stitch)) {
                m_togetherWith[lastOf(stitch.a)] = lastOf(stitch.b);
            }
        }
        m_endsTogether.clear();
        for (uint32_t k = 0; k < cloth.positions.size(); ++k) {
            if (m_firstPairOfEnd[c][k] != noEnd) {
                m_endsTogether.push_back({lastOf(k), k});
            }
        }
        std::ranges::sort(m_endsTogether);
        for (std::size_t first = 0, end = 0; first < m_endsTogether.size(); first = end) {
            m_endsOfOne.clear();
            for (; end < m_endsTogether.size() && m_endsTogether[end][0] == m_endsTogether[first][0]; ++end) {
                m_endsOfOne.push_back(m_endsTogether[end][1]);
            }
            if (becomeOneFreely(c, m_endsOfOne, settings)) {
                sewTogether(c, m_endsOfOne);
            }
        }
        for (const OpenStitch& stitch : cloth.openStitches) {
            if (met(cloth, stitch)) {
                const std::array<uint32_t, 2> ends{oneOf(cloth, stitch.a), oneOf(cloth, stitch.b)};
                // Ends that met only as others were sewn have no pairs here: they are for the next step.
                const bool known = std::ranges::none_of(ends, [&](uint32_t each) { return m_firstPairOfEnd[c][each] == noEnd; });
                if (known && becomeOneFreely(c, ends, settings)) {
                    sewTogether(c, ends);
                }
            }
        }
    }
    bool shut = false;
    for (JoinedPanels& cloth : m_cloths) {  // after all of them: a pair names particles of two cloths
        const std::size_t before = cloth.openStitches.size();
        stepInOut.stitchesWithClothBetween +=
            static_cast<std::size_t>(std::ranges::count_if(cloth.openStitches, [&](const OpenStitch& each) { return met(cloth, each); }));
        if (std::ranges::any_of(cloth.openStitches, [&](const OpenStitch& each) { return oneOf(cloth, each.a) == oneOf(cloth, each.b); })) {
            // By the points meanwhile, which keep their numbers.
            m_crossed.rename(static_cast<uint32_t>(&cloth - m_cloths.data()), cloth.aPointThere);
            leaveOutShutStitches(cloth);
            m_crossed.rename(static_cast<uint32_t>(&cloth - m_cloths.data()), cloth.particleOfPoint);
            findPairs(cloth);
        }
        shut = shut || cloth.openStitches.size() < before;
    }
    return shut;
}

// How far the ways of a part take a particle from where the search foresaw it as that part ends, at most. The search
// foresaw each particle going evenly, from the part it was made before to the end of the step. O(particles).
double SimulationWorld::farthestFromForeseen(int p,
                                             int parts) const {
    const double gone = static_cast<double>(p + 1 - m_partOfSearch) / (parts - m_partOfSearch);
    double farthestSquared = 0.0;
    for (const JoinedPanels& cloth : m_cloths) {
        const std::span<const Vec3> from = asPartBegan(cloth, p);
        for (std::size_t k = 0; k < from.size(); ++k) {
            const Vec3 off = from[k] + cloth.wayOfPart[k] - cloth.positionsAsSearched[k] - cloth.movesUntilNextSearch[k] * gone;
            farthestSquared = std::max(farthestSquared, dot(off, off));
        }
    }
    return std::sqrt(farthestSquared);
}

// All that a step keeps for each pair has as much room as the pairs have: it asks for memory only when they did. O(cloths).
void SimulationWorld::makeRoomForNearCloth() {
    for (JoinedPanels& cloth : m_cloths) {
        cloth.bentThreads.reserve(cloth.openStitches.size());
    }
    const std::size_t pairs = m_nearCloth.pairs().capacity() + m_crossed.places().size();
    m_contacts.reserve(pairs);
    m_contactsBefore.reserve(pairs);
    m_pressureFromBefore.makeRoom(pairs);
    m_pairSaysTheSame.reserve(pairs);
    m_nearestOnTriangles.reserve(pairs);
    const std::size_t toProtect = m_nearCloth.pairsToProtect().capacity();
    m_pairsOfEnds.reserve(std::tuple_size_v<decltype(PairToProtect::particles)> * toProtect);
    std::size_t particles = 0;
    std::size_t mostOfACloth = 0;
    for (const JoinedPanels& cloth : m_cloths) {
        particles += cloth.positions.size();
        mostOfACloth = std::max(mostOfACloth, cloth.positions.size());
    }
    m_protection.makeRoom(toProtect, particles);
    m_togetherWith.reserve(mostOfACloth);
    m_endsTogether.reserve(mostOfACloth);
    m_endsOfOne.reserve(mostOfACloth);
}

// Cloth near cloth where it is, for the step that comes. Cloth that took a step is foreseen to go on as it went in it,
// and to change its speed again as it did: so cloth that lies is foreseen to lie, and cloth that falls to fall, each as
// they do. By its speed and weight alone, cloth that lies would be foreseen to fall, step after step.
void SimulationWorld::findNearCloth(Foreseen foreseen,
                                    const SolverSettings& settings,
                                    Diagnostics& stepInOut) {
    m_surfaces.clear();
    m_partOfSearch = 0;
    const Vec3 falls = m_scene.environment.gravity * (settings.deltaTime * settings.deltaTime);
    for (JoinedPanels& cloth : m_cloths) {
        cloth.movesUntilNextSearch.resize(cloth.positions.size());
        for (std::size_t k = 0; k < cloth.positions.size(); ++k) {
            cloth.movesUntilNextSearch[k] =
                foreseen == Foreseen::AsItWent
                    ? cloth.positions[k] - cloth.positionsBefore[k] + (cloth.velocities[k] - cloth.velocitiesBefore[k]) * settings.deltaTime
                    : cloth.velocities[k] * settings.deltaTime + (cloth.inverseMasses[k] > 0.0 ? falls : Vec3{});
        }
        cloth.positionsAsSearched = cloth.positions;
        m_surfaces.push_back({cloth.positions, cloth.triangles, cloth.panelOfTriangle, cloth.thicknessOfPanel, cloth.cornersInPattern,
                              cloth.movesUntilNextSearch, cloth.pressedOn});
        if (foreseen == Foreseen::AsItWent) {
            m_surfaces.back().positionsBefore = cloth.positionsBefore;
        }
    }
    measureSurfaces(settings, stepInOut);
    findCrossedCloth(stepInOut);
}

// O(1) while no cloth is through cloth.
void SimulationWorld::findCrossedCloth(Diagnostics& stepInOut) {
    if (m_mayBeCrossed) {
        auto clock = std::chrono::steady_clock::now();
        m_crossed.find(m_surfaces, m_nearCloth);
        m_mayBeCrossed = m_crossed.any();
        m_nearCloth.leaveOutWhatPasses(m_crossed);
        makeRoomForNearCloth();
        addTime(stepInOut, StepPart::Repair, clock);
    }
    stepInOut.crossingLines = m_crossed.lines().size();
    stepInOut.placesToPass = m_crossed.places().size();
}

// Whether two places that press on each other have slid past each other, since they were found, by the length of a triangle's
// side, or off an open edge: there is other cloth by now, and it may face another way. Pressed on along the old way, cloth that
// slides at 3 m a second or more begins to ripple, until a ripple stops it. O(contacts).
bool SimulationWorld::contactsSlidAway() const {
    return std::ranges::any_of(m_contacts, [&](const ClothContact& contact) {
        Vec3 slid = contact.skinWent * -1.0;
        for (std::size_t i = 0; i < contact.shares.size(); ++i) {
            if (contact.cloths[i] != ClothContact::doesNotMove) {
                const JoinedPanels& cloth = m_cloths[contact.cloths[i]];
                const uint32_t k = contact.particles[i];
                slid = slid + (cloth.positions[k] - cloth.positionsAsSearched[k]) * contact.shares[i];
            }
        }
        return contact.pressure > 0.0 && length(alongPlane(slid, contact.fromBToA)) > contact.holdsFor;
    });
}

// The contacts for the rest of a step, before its part p: looked for where the cloth is now, and foreseen to go on by its
// speed. They begin with what pressed there until now. O(a search + makeContacts).
void SimulationWorld::findContactsAgain(int p,
                                        int parts,
                                        const SolverSettings& settings,
                                        Diagnostics& stepInOut) {
    const double part = settings.deltaTime / parts;
    for (ClothContact& contact : m_contacts) {
        contact.pushes = contact.pressure / (part * part);
    }
    m_surfaces.clear();
    m_partOfSearch = p;
    for (JoinedPanels& cloth : m_cloths) {
        for (std::size_t k = 0; k < cloth.positions.size(); ++k) {
            cloth.movesUntilNextSearch[k] = cloth.velocities[k] * (part * (parts - p));
        }
        cloth.positionsAsSearched = cloth.positions;
        m_surfaces.push_back({cloth.positions, cloth.triangles, cloth.panelOfTriangle, cloth.thicknessOfPanel, cloth.cornersInPattern,
                              cloth.movesUntilNextSearch, cloth.pressedOn, cloth.positionsBefore});
    }
    measureSurfaces(settings, stepInOut);
    findCrossedCloth(stepInOut);
    ++stepInOut.searchesInParts;
    auto clock = std::chrono::steady_clock::now();
    makeContacts(settings, stepInOut);
    addTime(stepInOut, StepPart::ClothOnCloth, clock);
}

// Cloth near cloth where a part of a step began, for the rest of the step: each particle is foreseen to go on as the
// part takes it, or to stay where it is. The contacts of the step stay as they are: what is found now is kept apart by
// Protection alone until the step ends.
void SimulationWorld::findNearClothInPart(int p,
                                          int parts,
                                          Foreseen foreseen,
                                          const SolverSettings& settings,
                                          Diagnostics& stepInOut) {
    m_surfaces.clear();
    m_partOfSearch = p;
    for (JoinedPanels& cloth : m_cloths) {
        const std::span<const Vec3> from = asPartBegan(cloth, p);
        for (std::size_t k = 0; k < from.size(); ++k) {
            cloth.movesUntilNextSearch[k] = foreseen == Foreseen::Nothing ? Vec3{} : cloth.wayOfPart[k] * static_cast<double>(parts - p);
        }
        cloth.positionsAsSearched.assign(from.begin(), from.end());
        m_surfaces.push_back({from, cloth.triangles, cloth.panelOfTriangle, cloth.thicknessOfPanel, cloth.cornersInPattern,
                              cloth.movesUntilNextSearch, cloth.pressedOn});
    }
    measureSurfaces(settings, stepInOut);
    if (m_crossed.any()) {
        m_nearCloth.leaveOutWhatPasses(m_crossed);
    }
}

// The search itself, over the cloths that are in m_surfaces and the panels that do not move.
void SimulationWorld::measureSurfaces(const SolverSettings& settings,
                                      Diagnostics& stepInOut) {
    auto clock = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < m_unmovedSurfaces.size(); ++i) {
        const uint32_t panel = m_unmovedSurfaces[i];
        const PanelMesh& mesh = *m_scene.restShape->panels[panel].mesh;
        const std::span<const Vec3> stands = m_unmoved.panels[panel].positions;
        m_surfaces.push_back({.positions = stands,
                              .triangles = mesh.triangles,
                              .pieceOfTriangle = {},
                              .thicknessOfPiece = {&mesh.thickness, 1},
                              .cornersOfTriangleInPattern = m_unmovedCornersInPattern[i],
                              .positionsBefore = stands});
    }
    m_nearCloth.find(m_surfaces, settings.clothSeenBeyondThickness);
    makeRoomForNearCloth();
    stepInOut.pairsMeasured = m_nearCloth.measured();
    stepInOut.pairsNear = m_nearCloth.pairs().size();
    stepInOut.pairsToProtect = m_nearCloth.pairsToProtect().size();
    stepInOut.trianglesMet = m_nearCloth.trianglesMet();
    stepInOut.trianglesInOpenCloth = m_nearCloth.trianglesInOpenCloth();
    stepInOut.searchMilliseconds = m_nearCloth.milliseconds();
    stepInOut.pairsTooNear = 0;
    stepInOut.deepestInThickness = 0.0;
    for (const NearPair& pair : m_nearCloth.pairs()) {
        if (pair.distance < pair.thickness - settings.thicknessTolerance) {
            ++stepInOut.pairsTooNear;
            stepInOut.deepestInThickness = std::max(stepInOut.deepestInThickness, pair.thickness - pair.distance);
        }
    }
    addTime(stepInOut, StepPart::NearCloth, clock);
}

// Where every point of every panel is: at its particle. O(points).
ClothMotion SimulationWorld::motion() const {
    ClothMotion made = m_unmoved;
    made.seconds = m_seconds;
    // Before the first step nothing was looked for.
    const bool looked = m_surfaces.size() == m_cloths.size() + m_unmovedSurfaces.size() && !m_surfaces.empty();
    for (std::size_t i = 0; looked && i < m_unmovedSurfaces.size(); ++i) {
        if (const std::span<const float> rooms = m_nearCloth.roomOfParticles(m_cloths.size() + i);
            rooms.size() == made.panels[m_unmovedSurfaces[i]].positions.size()) {
            made.panels[m_unmovedSurfaces[i]].roomToCloth.assign(rooms.begin(), rooms.end());
        }
    }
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
            if (const auto which = static_cast<std::size_t>(&cloth - m_cloths.data());
                looked && m_nearCloth.roomOfParticles(which).size() == cloth.positions.size()) {
                ofEach(m_nearCloth.roomOfParticles(which), its.roomToCloth);
            }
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
