#include "twintailor/cloth/SimulationWorld.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>

#include "../Arranging.h"
#include "../Locator.h"
#include "../SpotsBefore.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Normals.h"

namespace twintailor::cloth {

namespace {

bool isFinite(const ClothMotion& state) {
    const auto finite = [](Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    return std::ranges::all_of(state.panels, [&](const PanelMotion& panel) { return std::ranges::all_of(panel.positions, finite); });
}

bool sameParticles(const PanelMesh& a,
                   const PanelMesh& b) {
    return &a == &b || (a.triangles == b.triangles && a.points == b.points);
}

// Weight and air together, as only together they are exact for a particle with nothing else on it, whatever deltaTime is.
// Weight alone would give it gravity * deltaTime more speed. The air alone would leave it `kept` of its speed. Together its
// speed goes to the terminal velocity, where the two balance, and what it has above that fades by `kept`.
void fallThroughAir(PanelMotion& panel,
                    const Environment& environment,
                    double deltaTime) {
    const double drag = environment.airDragPerSecond;
    if (drag <= 0.0) {
        for (std::size_t k = 0; k < panel.positions.size(); ++k) {
            panel.positions[k] = panel.positions[k] + panel.velocities[k] * deltaTime + environment.gravity * (deltaTime * deltaTime / 2.0);
            panel.velocities[k] = panel.velocities[k] + environment.gravity * deltaTime;
        }
        return;
    }
    const Vec3 terminalVelocity = environment.gravity * (1.0 / drag);  // weight against air
    const double kept = std::exp(-drag * deltaTime);                   // air
    for (std::size_t k = 0; k < panel.positions.size(); ++k) {
        const Vec3 aboveTerminal = panel.velocities[k] - terminalVelocity;
        panel.positions[k] = panel.positions[k] + terminalVelocity * deltaTime + aboveTerminal * ((1.0 - kept) / drag);
        panel.velocities[k] = terminalVelocity + aboveTerminal * kept;
    }
}

// TODO(refactor/solver): cloth that reaches the ground stops dead. Sliding comes with friction.
void stayAboveGround(PanelMotion& panel,
                     std::span<const Vec3> before,
                     const Ground& ground) {
    const double lowest = ground.height + ground.clearance;
    for (std::size_t k = 0; k < panel.positions.size(); ++k) {
        if (panel.positions[k].y < lowest) {
            panel.positions[k].y = std::min(before[k].y, lowest);
            panel.velocities[k] = {};
        }
    }
}

void holdPins(PanelMotion& panel,
              std::span<const Vec3> before,
              std::span<const Pin> pins) {
    for (const Pin& pin : pins) {
        if (pin.panel == panel.id) {
            panel.positions[pin.particle] = before[pin.particle];
            panel.velocities[pin.particle] = {};
        }
    }
}

// The particle nearest to where the cloth was taken goes with the hand.
void followGrab(PanelMotion& panel,
                const PanelMesh& mesh,
                const Grab& grab) {
    const auto nearest = std::ranges::min_element(mesh.points, {}, [&](Vec2 point) { return length(point - grab.materialPoint); });
    const auto particle = static_cast<std::size_t>(nearest - mesh.points.begin());
    panel.positions[particle] = grab.target;
    panel.velocities[particle] = {};
}

double largestMoveOf(const PanelMotion& panel,
                     std::span<const Vec3> before) {
    double largest = 0.0_cm;
    for (std::size_t k = 0; k < before.size(); ++k) {
        largest = std::max(largest, length(panel.positions[k] - before[k]));
    }
    return largest;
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
    }
    m_scene = std::move(next);
    if (m_grab && !m_scene.restShape->find(m_grab->panel)) {
        m_grab.reset();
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
}

void SimulationWorld::resetAll() {
    m_grab.reset();
    m_pins.clear();
    m_motion = arranged(*m_scene.restShape);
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
    if (m_scene.restShape->find(grab.panel)) {
        m_grab = grab;
    }
}

void SimulationWorld::moveGrab(Vec3 target) {
    if (m_grab) {
        m_grab->target = target;
    }
}

void SimulationWorld::endGrab() { m_grab.reset(); }

void SimulationWorld::pin(const Pin& pin) {
    const PanelRestShape* const panel = m_scene.restShape->find(pin.panel);
    if (panel && pin.particle < panel->mesh->points.size() && !std::ranges::contains(m_pins, pin)) {
        m_pins.push_back(pin);
    }
}

// TODO(refactor/solver): the parts of the solver come into step(), one function each, each with its physics rating. Until
// then cloth only falls through the air to the ground: no stretch, no bend, no avatar, no seam.
Diagnostics SimulationWorld::step(const SolverSettings& settings) {
    if (empty()) {
        return {};
    }
    const auto began = std::chrono::steady_clock::now();
    const Environment& environment = m_scene.environment;
    double largestMove = 0.0_cm;
    for (std::size_t i = 0; i < m_motion.panels.size(); ++i) {
        const PanelRestShape& restShape = m_scene.restShape->panels[i];
        if (restShape.mobility != Mobility::Dynamic) {
            continue;
        }
        PanelMotion& motion = m_motion.panels[i];
        // Copied into memory that is kept from step to step.
        m_positionsBefore = motion.positions;
        const std::span<const Vec3> before = m_positionsBefore;
        fallThroughAir(motion, environment, settings.deltaTime);
        if (environment.ground.enabled) {
            stayAboveGround(motion, before, environment.ground);
        }
        holdPins(motion, before, m_pins);
        if (m_grab && m_grab->panel == motion.id) {
            followGrab(motion, *restShape.mesh, *m_grab);
        }
        largestMove = std::max(largestMove, largestMoveOf(motion, before));
    }
    m_motion.seconds += settings.deltaTime;
    return {.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(),
            .largestMove = largestMove,
            .finite = isFinite(m_motion)};
}

Shared<ClothSnapshot> SimulationWorld::snapshot() const {
    return empty() ? nullptr : std::make_shared<const ClothSnapshot>(m_scene.restShape, m_motion);
}

}  // namespace twintailor::cloth
