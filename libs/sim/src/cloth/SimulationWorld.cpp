#include "twintailor/cloth/SimulationWorld.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace twintailor::cloth {

namespace {

const Panel* panelOf(const ClothModel& model,
                     PanelId id) {
    const auto found = std::ranges::find(model.panels, id, &Panel::id);
    return found == model.panels.end() ? nullptr : &*found;
}

PanelState arrangedPanel(const Panel& panel) {
    PanelState state{.id = panel.id};
    if (!panel.mesh) {
        return state;
    }
    const std::vector<Vec2>& rest = panel.mesh->restPositions;
    Vec2 anchor{};
    if (panel.arrangement.anchor) {
        anchor = *panel.arrangement.anchor;
    } else if (!rest.empty()) {
        const auto [left, right] = std::ranges::minmax(rest, {}, &Vec2::x);
        const auto [low, high] = std::ranges::minmax(rest, {}, &Vec2::y);
        anchor = {(left.x + right.x) / 2.0, (low.y + high.y) / 2.0};
    }
    // TODO(refactor/solver): turn, tilt, roll and wrap of the arrangement.
    state.positions.reserve(rest.size());
    for (const Vec2 point : rest) {
        state.positions.push_back(panel.arrangement.at + Vec3{point.x - anchor.x, point.y - anchor.y, 0.0});
    }
    state.velocities.assign(rest.size(), Vec3{});
    return state;
}

bool isFinite(const ClothState& state) {
    const auto finite = [](Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    return std::ranges::all_of(state.panels, [&](const PanelState& panel) { return std::ranges::all_of(panel.positions, finite); });
}

}  // namespace

ClothState arranged(const ClothModel& model) {
    ClothState state;
    state.panels.reserve(model.panels.size());
    for (const Panel& panel : model.panels) {
        state.panels.push_back(arrangedPanel(panel));
    }
    return state;
}

ClothState transferState(const ClothModel& before,
                         const ClothState& state,
                         const ClothModel& after) {
    ClothState next{.seconds = state.seconds};
    next.panels.reserve(after.panels.size());
    for (const Panel& panel : after.panels) {
        const Panel* const was = panelOf(before, panel.id);
        const auto had = std::ranges::find(state.panels, panel.id, &PanelState::id);
        // TODO(refactor/solver): a changed mesh keeps its drape, and a moved panel carries it along.
        if (was && had != state.panels.end() && was->mesh == panel.mesh) {
            next.panels.push_back(*had);
        } else {
            next.panels.push_back(arrangedPanel(panel));
        }
    }
    return next;
}

void SimulationWorld::apply(Scene next) {
    m_state = empty() ? arranged(*next.model) : transferState(*m_scene.model, m_state, *next.model);
    m_scene = std::move(next);
    if (m_grab && !panelOf(*m_scene.model, m_grab->panel)) {
        m_grab.reset();
    }
}

void SimulationWorld::restore(Scene next,
                              const Shared<ClothSnapshot>& source) {
    m_grab.reset();
    m_state = source && source->model ? transferState(*source->model, source->state, *next.model) : arranged(*next.model);
    m_scene = std::move(next);
}

void SimulationWorld::resetAll() {
    m_grab.reset();
    m_state = arranged(*m_scene.model);
}

void SimulationWorld::resetPanels(std::span<const PanelId> panels) {
    for (PanelState& state : m_state.panels) {
        const Panel* const panel = panelOf(*m_scene.model, state.id);
        if (panel && std::ranges::contains(panels, state.id)) {
            state = arrangedPanel(*panel);
        }
    }
}

void SimulationWorld::beginGrab(const Grab& grab) {
    if (panelOf(*m_scene.model, grab.panel)) {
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
    // TODO(refactor/solver): the parts of the solver come here, one by one, each with its physics rating.
    m_state.seconds += settings.stepSeconds;
    return {.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count(),
            .finite = isFinite(m_state)};
}

Shared<ClothSnapshot> SimulationWorld::snapshot() const {
    return empty() ? nullptr : std::make_shared<const ClothSnapshot>(m_scene.model, m_state);
}

}  // namespace twintailor::cloth
