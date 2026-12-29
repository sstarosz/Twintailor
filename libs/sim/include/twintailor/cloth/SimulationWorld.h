#pragma once
// Only the physics: no playback, no document, no thread, no lock. A test makes one, applies a scene and calls step().
//
//   cloth::SimulationWorld world;
//   world.apply(scene);
//   const cloth::Diagnostics diagnostics = world.step({});
//   const cloth::Shared<cloth::ClothSnapshot> snapshot = world.snapshot();

#include <optional>
#include <span>
#include <vector>

#include "twintailor/cloth/Scene.h"

namespace twintailor::cloth {

struct PanelState {
    PanelId id;
    std::vector<Vec3> positions, velocities;  // indexed as PanelMesh::points
};

// Its panels are those of its model, in the same order.
struct ClothState {
    std::vector<PanelState> panels;
    double seconds = 0.0_s;  // simulated since the cloth stood as it is arranged

    bool draped() const { return seconds > 0.0_s; }
};

// For drawing, export, undo and files alike. It keeps the model its positions are of.
struct ClothSnapshot {
    Shared<ClothModel> model;
    ClothState state;
};

// Every panel where its arrangement puts it, at rest.
ClothState arranged(const ClothModel& model);

// A panel that has the same particles and triangles keeps its positions and velocities, moved along when its arrangement
// changed; another starts arranged. A state that is not draped is arranged anew.
ClothState transferState(const ClothModel& before,
                         const ClothState& state,
                         const ClothModel& after);

// Each panel's positions, for the functions that take them without their state.
std::vector<std::span<const Vec3>> positionsOf(const ClothState& state);

struct Grab {
    PanelId panel;
    Vec2 materialPoint;
    Vec3 target;
};

// A particle that stays where it is.
struct Pin {
    PanelId panel;
    uint32_t particle = 0;

    friend bool operator==(const Pin&,
                           const Pin&) = default;
};

struct SolverSettings {
    double stepSeconds = 1.0_s / 60.0;
};

struct Diagnostics {
    double milliseconds = 0.0;
    double largestMove = 0.0_cm;  // of any particle in the step
    bool finite = true;
};

class SimulationWorld {
public:
    const Scene& scene() const { return m_scene; }
    bool empty() const { return m_state.panels.empty(); }
    bool grabbed() const { return m_grab.has_value(); }

    // The first model starts arranged; a later one takes the state over (transferState).
    void apply(Scene next);
    // The state of `source`, taken over to `next`'s model; as it is when it is of that very model. None: arranged.
    void restore(Scene next,
                 const Shared<ClothSnapshot>& source);
    void resetAll();
    void resetPanels(std::span<const PanelId> panels);
    void beginGrab(const Grab& grab);
    void moveGrab(Vec3 target);
    void endGrab();
    // Until the cloth is restored or reset, or its model is another.
    void pin(const Pin& pin);

    Diagnostics step(const SolverSettings& settings);
    Shared<ClothSnapshot> snapshot() const;  // null for an empty world

private:
    Scene m_scene;
    ClothState m_state;
    std::optional<Grab> m_grab;
    std::vector<Pin> m_pins;
};

}  // namespace twintailor::cloth
