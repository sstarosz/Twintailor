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

namespace {

// A panel's cloth as it was, to take a spot of the flat panel from.
struct ClothBefore {
    const Panel* panel = nullptr;
    const PanelState* state = nullptr;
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
PanelState carriedOver(const Panel& panel,
                       const std::vector<bool>& sewn,
                       std::optional<ClothBefore> was,
                       std::vector<ClothBefore>& pieces) {
    const PanelMesh& mesh = *panel.mesh;
    PanelState next{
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

ClothState transferState(const ClothModel& before,
                         const ClothState& state,
                         const ClothModel& after) {
    if (!state.draped()) {
        return arranged(after);
    }
    const auto clothOf = [&](const Panel& panel) -> std::optional<ClothBefore> {
        const auto had = std::ranges::find(state.panels, panel.id, &PanelState::id);
        if (had == state.panels.end() || had->positions.empty()) {
            return std::nullopt;
        }
        return ClothBefore{.panel = &panel, .state = &*had};
    };
    std::vector<std::vector<bool>> sewn;
    for (const Panel& panel : after.panels) {
        sewn.emplace_back(panel.mesh->points.size());
    }
    for (const Stitch& stitch : after.stitches) {
        sewn[stitch.panelA][stitch.pointA] = sewn[stitch.panelB][stitch.pointB] = true;
    }
    ClothState next{.seconds = state.seconds};
    std::optional<ClothState> flat;  // worked out only for a panel that needs it
    for (std::size_t i = 0; i < after.panels.size(); ++i) {
        const Panel& panel = after.panels[i];
        const Panel* const same = before.find(panel.id);
        std::optional<ClothBefore> was = same ? clothOf(*same) : std::nullopt;
        if (was && was->panel->arrangement == panel.arrangement && sameParticles(*was->panel->mesh, *panel.mesh)) {
            next.panels.push_back(*was->state);
            continue;
        }
        // The other pieces of its whole. A panel that was moved is carried by itself.
        std::vector<ClothBefore> pieces;
        if (!was || was->panel->arrangement == panel.arrangement) {
            for (const Panel& other : before.panels) {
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
        m_pins.clear();
    }
    m_scene = std::move(next);
    if (m_grab && !m_scene.model->find(m_grab->panel)) {
        m_grab.reset();
    }
}

void SimulationWorld::restore(Scene next,
                              const Shared<ClothSnapshot>& source) {
    m_grab.reset();
    m_pins.clear();
    if (source && source->model == next.model) {
        m_state = source->state;
    } else {
        m_state = source ? transferState(*source->model, source->state, *next.model) : arranged(*next.model);
    }
    m_scene = std::move(next);
}

void SimulationWorld::resetAll() {
    m_grab.reset();
    m_pins.clear();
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

void SimulationWorld::pin(const Pin& pin) {
    const Panel* const panel = m_scene.model->find(pin.panel);
    if (panel && pin.particle < panel->mesh->points.size() && !std::ranges::contains(m_pins, pin)) {
        m_pins.push_back(pin);
    }
}

Diagnostics SimulationWorld::step(const SolverSettings& settings) {
    if (empty()) {
        return {};
    }
    const auto began = std::chrono::steady_clock::now();
    // TODO(refactor/solver): the parts of the solver come here, one by one, each with its physics rating. Until the first
    // one there is only a fall to the ground, so that Play, Pause, Reset, undo and a file have something to show: no
    // stretch, no bend, no avatar, no seam, and it is not rated. A pin holds its particle, a grab takes the nearest one.
    const Environment& environment = m_scene.environment;
    const double seconds = settings.stepSeconds;
    const double floor = environment.ground.height + environment.ground.clearance;
    double largestMove = 0.0_cm;
    for (std::size_t i = 0; i < m_state.panels.size(); ++i) {
        if (m_scene.model->panels[i].mobility != Mobility::Dynamic) {
            continue;
        }
        PanelState& panel = m_state.panels[i];
        const PanelMesh& mesh = *m_scene.model->panels[i].mesh;
        std::size_t grabbed = panel.positions.size();
        if (m_grab && m_grab->panel == panel.id) {
            grabbed = static_cast<std::size_t>(
                std::ranges::min_element(mesh.points, {}, [&](Vec2 point) { return length(point - m_grab->materialPoint); }) -
                mesh.points.begin());
        }
        for (std::size_t k = 0; k < panel.positions.size(); ++k) {
            if (std::ranges::contains(m_pins, Pin{panel.id, static_cast<uint32_t>(k)})) {
                panel.velocities[k] = {};
                continue;
            }
            if (k == grabbed) {
                largestMove = std::max(largestMove, length(m_grab->target - panel.positions[k]));
                panel.positions[k] = m_grab->target;
                panel.velocities[k] = {};
                continue;
            }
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
