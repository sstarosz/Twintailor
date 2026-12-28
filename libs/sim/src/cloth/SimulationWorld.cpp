#include "twintailor/cloth/SimulationWorld.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>

#include "twintailor/sim/Layout.h"

namespace twintailor::cloth {

namespace {

bool isFinite(const ClothState& state) {
    const auto finite = [](Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    return std::ranges::all_of(state.panels, [&](const PanelState& panel) { return std::ranges::all_of(panel.positions, finite); });
}

bool sameParticles(const PanelMesh& a,
                   const PanelMesh& b) {
    return &a == &b || (a.triangles == b.triangles && a.points == b.points);
}

}  // namespace

const Panel* ClothModel::find(PanelId id) const {
    const auto found = std::ranges::find(panels, id, &Panel::id);
    return found == panels.end() ? nullptr : &*found;
}

ClothState arranged(const ClothModel& model) {
    std::vector<const PanelMesh*> meshes;
    std::vector<Arrangement> arrangements;
    std::vector<int> wearOrders;
    for (const Panel& panel : model.panels) {
        meshes.push_back(panel.mesh.get());
        arrangements.push_back(panel.arrangement);
        wearOrders.push_back(panel.wearOrder);
    }
    std::vector<std::vector<Vec3>> positions = sim::arranged(meshes, arrangements, wearOrders, model.stitches);
    ClothState state;
    state.panels.reserve(model.panels.size());
    for (std::size_t i = 0; i < model.panels.size(); ++i) {
        const std::size_t particles = positions[i].size();
        state.panels.push_back(
            {.id = model.panels[i].id, .positions = std::move(positions[i]), .velocities = std::vector<Vec3>(particles)});
    }
    return state;
}

ClothState transferState(const ClothModel& before,
                         const ClothState& state,
                         const ClothModel& after) {
    if (!state.draped()) {
        return arranged(after);
    }
    ClothState next{.seconds = state.seconds};
    std::optional<ClothState> flat;  // worked out only for a panel that needs it
    for (std::size_t i = 0; i < after.panels.size(); ++i) {
        const Panel& panel = after.panels[i];
        const Panel* const was = before.find(panel.id);
        const auto had = std::ranges::find(state.panels, panel.id, &PanelState::id);
        // TODO(refactor/solver): a panel that is meshed anew keeps its drape.
        if (!was || had == state.panels.end() || !sameParticles(*was->mesh, *panel.mesh)) {
            if (!flat) {
                flat = arranged(after);
            }
            next.panels.push_back(std::move(flat->panels[i]));
            continue;
        }
        next.panels.push_back(*had);
        if (was->arrangement != panel.arrangement) {
            const sim::Motion motion{.before = was->arrangement, .after = panel.arrangement};
            std::ranges::transform(next.panels[i].positions, next.panels[i].positions.begin(), motion);
            std::ranges::transform(next.panels[i].velocities, next.panels[i].velocities.begin(),
                                   [&](Vec3 velocity) { return motion.turned(velocity); });
        }
    }
    return next;
}

std::vector<std::span<const Vec3>> positionsOf(const ClothState& state) {
    std::vector<std::span<const Vec3>> positions;
    positions.reserve(state.panels.size());
    for (const PanelState& panel : state.panels) {
        positions.emplace_back(panel.positions);
    }
    return positions;
}

void SimulationWorld::apply(Scene next) {
    if (next.model != m_scene.model) {
        m_state = transferState(*m_scene.model, m_state, *next.model);
    }
    m_scene = std::move(next);
    if (m_grab && !m_scene.model->find(m_grab->panel)) {
        m_grab.reset();
    }
}

void SimulationWorld::restore(Scene next,
                              const Shared<ClothSnapshot>& source) {
    m_grab.reset();
    m_state = source ? transferState(*source->model, source->state, *next.model) : arranged(*next.model);
    m_scene = std::move(next);
}

void SimulationWorld::resetAll() {
    m_grab.reset();
    m_state = arranged(*m_scene.model);
}

void SimulationWorld::resetPanels(std::span<const PanelId> panels) {
    ClothState flat = arranged(*m_scene.model);
    for (std::size_t i = 0; i < m_state.panels.size(); ++i) {
        if (std::ranges::contains(panels, m_state.panels[i].id)) {
            m_state.panels[i] = std::move(flat.panels[i]);
        }
    }
}

void SimulationWorld::beginGrab(const Grab& grab) {
    if (m_scene.model->find(grab.panel)) {
        m_grab = grab;
    }
}

void SimulationWorld::moveGrab(Vec3 target) {
    if (m_grab) {
        m_grab->target = target;
    }
}

void SimulationWorld::endGrab() { m_grab.reset(); }

Diagnostics SimulationWorld::step(const SolverSettings& settings) {
    if (empty()) {
        return {};
    }
    const auto began = std::chrono::steady_clock::now();
    // TODO(refactor/solver): the parts of the solver come here, one by one, each with its physics rating. Until the first
    // one there is only a fall to the ground, so that Play, Pause, Reset, undo and a file have something to show: no
    // stretch, no bend, no avatar, no seam, no grab, and it is not rated.
    const Environment& environment = m_scene.environment;
    const double seconds = settings.stepSeconds;
    const double floor = environment.ground.height + environment.ground.clearance;
    double largestMove = 0.0_cm;
    for (std::size_t i = 0; i < m_state.panels.size(); ++i) {
        if (m_scene.model->panels[i].mobility != Mobility::Dynamic) {
            continue;
        }
        PanelState& panel = m_state.panels[i];
        for (std::size_t k = 0; k < panel.positions.size(); ++k) {
            Vec3& velocity = panel.velocities[k];
            Vec3& position = panel.positions[k];
            velocity = (velocity + environment.gravity * seconds) * std::max(0.0, 1.0 - environment.airDragPerSecond * seconds);
            Vec3 next = position + velocity * seconds;
            if (environment.ground.enabled && next.y < floor) {
                next.y = std::min(position.y, floor);
                velocity = {};
            }
            largestMove = std::max(largestMove, length(next - position));
            position = next;
        }
    }
    m_state.seconds += seconds;
    return {.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(),
            .largestMove = largestMove,
            .finite = isFinite(m_state)};
}

Shared<ClothSnapshot> SimulationWorld::snapshot() const {
    return empty() ? nullptr : std::make_shared<const ClothSnapshot>(m_scene.model, m_state);
}

}  // namespace twintailor::cloth
