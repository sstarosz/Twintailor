#include "twintailor/cloth/SimulationWorld.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include "../Arranging.h"
#include "../Locator.h"
#include "../SpotsBefore.h"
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
void gatherAirPushes(std::vector<Vec3>& pushes,
                     std::span<const Vec3> positions,
                     std::span<const Vec3> velocities,
                     std::span<const std::array<uint32_t, 3>> triangles,
                     const Air& air) {
    std::ranges::fill(pushes, Vec3{});
    for (const auto& [a, b, c] : triangles) {
        const Vec3 twiceArea = cross(positions[b] - positions[a], positions[c] - positions[a]);
        const double twice = length(twiceArea);
        if (twice <= 0.0) {
            continue;
        }
        const Vec3 normal = twiceArea * (1.0 / twice);
        const double third = twice / 6.0;
        pushes[a] = pushes[a] + airPushOn(normal, third, velocities[a], air);
        pushes[b] = pushes[b] + airPushOn(normal, third, velocities[b], air);
        pushes[c] = pushes[c] + airPushOn(normal, third, velocities[c], air);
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

// TODO(refactor/solver): cloth that reaches the ground stops dead. Sliding comes with friction.
void keepAboveGround(Vec3& position,
                     Vec3& velocity,
                     Vec3 before,
                     double lowest) {
    if (position.y < lowest) {
        position.y = std::min(before.y, lowest);
        velocity = {};
    }
}

// In how many parts a step is taken: as many as the settings ask for, and more where the air, which pushes harder the
// faster cloth is, would take of a speed more than a part in one of them. O(1).
int partsOfAStep(double fastestSpeed,
                 double weight,
                 const Environment& environment,
                 const SolverSettings& settings) {
    constexpr double gPerCm2 = 1e-4;  // of a g/m²
    constexpr double mostTakenInAPart = 0.25;
    constexpr int mostParts = 32;
    const double fastest = fastestSpeed + length(environment.gravity) * settings.deltaTime;
    const double takenEachSecond = environment.air.density * environment.air.dragOnFace * fastest / (weight * gPerCm2);
    const int forTheAir = std::min(static_cast<int>(std::ceil(takenEachSecond * settings.deltaTime / mostTakenInAPart)), mostParts);
    return std::max({1, settings.smallSteps, forTheAir});
}

// One strain of a triangle as a constraint: by how much it is off, and how it grows as the corners b and c move
// (a's is what is left, as a triangle moved as a whole keeps its strain).
void ask(StretchSolve& solve,
         std::size_t constraint,
         double strain,
         Vec3 towardsB,
         Vec3 towardsC,
         double stiffnessTimesArea,
         double seconds) {
    solve.strains[constraint] = strain;
    solve.towardsB[constraint] = towardsB;
    solve.towardsC[constraint] = towardsC;
    solve.compliances[constraint] = 1.0 / (stiffnessTimesArea * seconds * seconds);  // 0 for cloth that does not give
}

// The strains of every triangle where the particles are now: along its warp, along its weft, and sheared (the sine of
// the angle its warp and weft turned against each other). O(triangles).
void askStrains(StretchSolve& solve,
                const PanelWork& work,
                std::span<const Vec3> positions,
                std::span<const std::array<uint32_t, 3>> triangles,
                double seconds) {
    const StretchStiffness& stiffness = work.stretchStiffness;
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        const TriangleAtRest& rest = work.trianglesAtRest[t];
        const auto& [a, b, c] = triangles[t];
        const Threads threads = threadsOf(rest, positions[a], positions[b], positions[c]);
        const double warp = length(threads.warp);
        const double weft = length(threads.weft);
        if (rest.area <= 0.0 || warp <= 0.0 || weft <= 0.0) {
            for (std::size_t k = 0; k < 3; ++k) {
                ask(solve, 3 * t + k, 0.0, {}, {}, 1.0, seconds);  // no cloth: nothing to keep
            }
            continue;
        }
        const Vec3 alongWarp = threads.warp * (1.0 / warp);
        const Vec3 alongWeft = threads.weft * (1.0 / weft);
        const double sine = dot(alongWarp, alongWeft);
        const Vec3 byWarp = (alongWeft - alongWarp * sine) * (1.0 / warp);  // how the sine grows as the warp thread moves
        const Vec3 byWeft = (alongWarp - alongWeft * sine) * (1.0 / weft);
        ask(solve, 3 * t, warp - 1.0, alongWarp * rest.warpB, alongWarp * rest.warpC, stiffness.warp * rest.area, seconds);
        ask(solve, 3 * t + 1, weft - 1.0, alongWeft * rest.weftB, alongWeft * rest.weftC, stiffness.weft * rest.area, seconds);
        ask(solve, 3 * t + 2, sine, byWarp * rest.warpB + byWeft * rest.weftB, byWarp * rest.warpC + byWeft * rest.weftC,
            stiffness.shear * rest.area, seconds);
    }
}

// How far each particle goes for these pulls. O(particles + triangles).
void movedBy(std::vector<Vec3>& moved,
             std::span<const double> pulls,
             const StretchSolve& solve,
             std::span<const double> inverseMasses,
             std::span<const std::array<uint32_t, 3>> triangles) {
    std::ranges::fill(moved, Vec3{});
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        const auto& [a, b, c] = triangles[t];
        Vec3 onB{};
        Vec3 onC{};
        for (std::size_t k = 3 * t; k < 3 * t + 3; ++k) {
            onB = onB + solve.towardsB[k] * pulls[k];
            onC = onC + solve.towardsC[k] * pulls[k];
        }
        moved[a] = moved[a] - onB - onC;
        moved[b] = moved[b] + onB;
        moved[c] = moved[c] + onC;
    }
    for (std::size_t k = 0; k < moved.size(); ++k) {
        moved[k] = moved[k] * inverseMasses[k];
    }
}

// Cloth keeps its lengths: the pulls of all strains of a panel that take every one back as far as its fabric's
// stiffness lets it, found together (XPBD's equations for all constraints at once, by conjugate gradients with each
// constraint's own stiffness as preconditioner). Together, because a pull has to go from one end of the cloth to the
// other in one step: taken one by one it goes only from a particle to the next, and stiff cloth comes out soft.
// It starts from the pulls of the step before, and goes on until no strain is off by more than the tolerance.
// Each iteration is O(particles + triangles); it returns how many it took.
int keepLengths(PanelMotion& motion,
                PanelWork& work,
                std::span<const std::array<uint32_t, 3>> triangles,
                const SolverSettings& settings,
                double seconds) {
    StretchSolve& solve = work.stretch;
    const std::size_t count = solve.strains.size();
    askStrains(solve, work, motion.positions, triangles, seconds);
    // What the pulls `of` leave of each strain, into `left`: (J W Jt + compliance) of - (-strain), negated.
    const auto apply = [&](std::span<const double> of, std::vector<double>& into) {
        movedBy(work.movedByPulls, of, solve, work.inverseMasses, triangles);
        for (std::size_t t = 0; t < triangles.size(); ++t) {
            const auto& [a, b, c] = triangles[t];
            const Vec3 ab = work.movedByPulls[b] - work.movedByPulls[a];
            const Vec3 ac = work.movedByPulls[c] - work.movedByPulls[a];
            for (std::size_t k = 3 * t; k < 3 * t + 3; ++k) {
                into[k] = dot(solve.towardsB[k], ab) + dot(solve.towardsC[k], ac) + solve.compliances[k] * of[k];
            }
        }
    };
    for (std::size_t t = 0; t < triangles.size(); ++t) {
        const auto& [a, b, c] = triangles[t];
        for (std::size_t k = 3 * t; k < 3 * t + 3; ++k) {
            const Vec3 towardsA = (solve.towardsB[k] + solve.towardsC[k]) * -1.0;
            const double moves = work.inverseMasses[a] * dot(towardsA, towardsA) +
                                 work.inverseMasses[b] * dot(solve.towardsB[k], solve.towardsB[k]) +
                                 work.inverseMasses[c] * dot(solve.towardsC[k], solve.towardsC[k]) + solve.compliances[k];
            solve.preconditioner[k] = moves > 0.0 ? 1.0 / moves : 0.0;
        }
    }
    apply(solve.pulls, solve.applied);
    double largest = 0.0;
    double before = 0.0;
    for (std::size_t k = 0; k < count; ++k) {
        solve.left[k] = -solve.strains[k] - solve.applied[k];
        solve.direction[k] = solve.left[k] * solve.preconditioner[k];
        before += solve.left[k] * solve.direction[k];
        largest = std::max(largest, std::abs(solve.left[k]));
    }
    int iterations = 0;
    while (largest > settings.strainTolerance && iterations < settings.mostStretchIterations && before > 0.0) {
        apply(solve.direction, solve.applied);
        double along = 0.0;
        for (std::size_t k = 0; k < count; ++k) {
            along += solve.direction[k] * solve.applied[k];
        }
        if (along <= 0.0) {
            break;
        }
        const double far = before / along;
        double now = 0.0;
        largest = 0.0;
        for (std::size_t k = 0; k < count; ++k) {
            solve.pulls[k] += far * solve.direction[k];
            solve.left[k] -= far * solve.applied[k];
            now += solve.left[k] * solve.left[k] * solve.preconditioner[k];
            largest = std::max(largest, std::abs(solve.left[k]));
        }
        const double turn = now / before;
        for (std::size_t k = 0; k < count; ++k) {
            solve.direction[k] = solve.left[k] * solve.preconditioner[k] + turn * solve.direction[k];
        }
        before = now;
        ++iterations;
    }
    // What a particle is moved by, its speed gains too.
    movedBy(work.movedByPulls, solve.pulls, solve, work.inverseMasses, triangles);
    for (std::size_t k = 0; k < motion.positions.size(); ++k) {
        motion.positions[k] = motion.positions[k] + work.movedByPulls[k];
        motion.velocities[k] = motion.velocities[k] + work.movedByPulls[k] * (1.0 / seconds);
    }
    return iterations;
}

struct Moved {
    double largestMove = 0.0_cm;
    bool finite = true;
    int stretchIterations = 0;
};

// Moves the particles of a panel as their speed, their weight and the air take them in deltaTime, keeps the cloth's
// lengths, and keeps the particles above the ground. It reads where they were (`work.positionsBefore`) and writes
// where they are: nothing is copied.
// Weight and air by the midpoint rule: what works on them is looked at where they are half a part on, which is exact
// to a thousandth of a fall. In each part of the step (SolverSettings::smallSteps) it goes
//   over the triangles twice for the air, where the particles are and where they are half a part on, and twice in each
//                                   iteration of the cloth's lengths (keepLengths),
//   over the particles three times: to half a part on, to the end, and the ground.
Moved moveParticles(PanelMotion& motion,
                    PanelWork& work,
                    const PanelMesh& mesh,
                    const Environment& environment,
                    const SolverSettings& settings) {
    const double deltaTime = settings.deltaTime;
    const std::size_t count = motion.positions.size();
    const int parts = partsOfAStep(work.fastestSpeed, mesh.weight, environment, settings);
    const double part = deltaTime / parts;
    const double lowest =
        environment.ground.enabled ? environment.ground.height + environment.ground.clearance : -std::numeric_limits<double>::infinity();
    const Vec3 gravity = environment.gravity;
    double fastestSquared = 0.0;
    double largestSquared = 0.0;
    double sum = 0.0;  // not finite if a position is not
    int stretchIterations = 0;
    for (int p = 0; p < parts; ++p) {
        if (p > 0) {
            std::swap(motion.positions, work.positionsAsPartBegan);  // no copy
        }
        const std::span<const Vec3> from = p == 0 ? work.positionsBefore : work.positionsAsPartBegan;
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
            motion.velocities[k] = motion.velocities[k] +
                                   accelerationOf(gravity, work.airPushes[k], work.inverseMasses[k], work.midVelocities[k], part) * part;
        }
        stretchIterations += keepLengths(motion, work, mesh.triangles, settings, part);
        const bool last = p + 1 == parts;
        for (std::size_t k = 0; k < count; ++k) {
            Vec3& position = motion.positions[k];
            Vec3& velocity = motion.velocities[k];
            keepAboveGround(position, velocity, from[k], lowest);
            if (last) {
                fastestSquared = std::max(fastestSquared, dot(velocity, velocity));
                const Vec3 moved = position - work.positionsBefore[k];
                largestSquared = std::max(largestSquared, dot(moved, moved));
                sum += position.x + position.y + position.z;
            }
        }
    }
    work.fastestSpeed = std::sqrt(fastestSquared);
    return {.largestMove = std::sqrt(largestSquared), .finite = std::isfinite(sum), .stretchIterations = stretchIterations};
}

}  // namespace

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
    double& inverseMass = m_work[static_cast<std::size_t>(panel - m_scene.restShape->panels.data())].inverseMasses[*m_grabbedParticle];
    m_grabbedInverseMass = inverseMass;
    inverseMass = 0.0;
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
        // Nothing moves it from now on. O(1).
        const auto index = static_cast<std::size_t>(panel - m_scene.restShape->panels.data());
        m_work[index].inverseMasses[pin.particle] = 0.0;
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
        trianglesAtRest(work.trianglesAtRest, mesh);
        work.movedByPulls.resize(count);
        const std::size_t strains = 3 * mesh.triangles.size();
        for (std::vector<double>* const each : {&work.stretch.strains, &work.stretch.compliances, &work.stretch.preconditioner,
                                                &work.stretch.left, &work.stretch.direction, &work.stretch.applied}) {
            each->resize(strains);
        }
        work.stretch.towardsB.resize(strains);
        work.stretch.towardsC.resize(strains);
        work.stretch.pulls.assign(strains, 0.0);
        // g of cloth at each particle: a third of every triangle it is a corner of.
        work.inverseMasses.assign(count, 0.0);
        for (const auto& [a, b, c] : mesh.triangles) {
            const double third =
                std::abs(cross(mesh.points[b] - mesh.points[a], mesh.points[c] - mesh.points[a])) / 6.0 * mesh.weight * gPerCm2;
            work.inverseMasses[a] += third, work.inverseMasses[b] += third, work.inverseMasses[c] += third;
        }
        double fastestSquared = 0.0;
        for (std::size_t k = 0; k < count; ++k) {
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
    if (m_grab) {
        takeInHand();
    }
}

// TODO(refactor/solver): the parts of the solver come into step(), each with its physics rating. Until then cloth
// falls through the air to the ground and keeps its lengths: no bend, no avatar, no seam.
// O(particles + triangles) of the panels that move. It asks for no memory and copies no particle data.
Diagnostics SimulationWorld::step(const SolverSettings& settings) {
    if (empty()) {
        return {};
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
        std::swap(motion.positions, work.positionsBefore);  // no copy: where the particles are becomes where they were
        // The hand: the particle it took is where the hand is, through all of the step, and the cloth follows it. O(1).
        if (m_grab && m_grab->panel == motion.id) {
            diagnostics.largestMove = std::max(diagnostics.largestMove, length(m_grab->target - work.positionsBefore[*m_grabbedParticle]));
            work.positionsBefore[*m_grabbedParticle] = m_grab->target;
            motion.velocities[*m_grabbedParticle] = {};
        }
        const Moved moved = moveParticles(motion, work, *restShape.mesh, m_scene.environment, settings);
        diagnostics.largestMove = std::max(diagnostics.largestMove, moved.largestMove);
        diagnostics.finite = diagnostics.finite && moved.finite;
        diagnostics.stretchIterations += moved.stretchIterations;
    }
    m_motion.seconds += settings.deltaTime;
    diagnostics.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    return diagnostics;
}

Shared<ClothSnapshot> SimulationWorld::snapshot() const {
    return empty() ? nullptr : std::make_shared<const ClothSnapshot>(m_scene.restShape, m_motion);
}

}  // namespace twintailor::cloth
