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
    std::vector<Vec3> positions, velocities;  // indexed as PanelMesh::restPositions
};

struct ClothState {
    std::vector<PanelState> panels;
    double seconds = 0.0_s;
};

// For drawing, export, undo and files alike. It keeps the model its positions are of.
struct ClothSnapshot {
    Shared<ClothModel> model;
    ClothState state;
};

// Every panel flat where its arrangement puts it, at rest.
ClothState arranged(const ClothModel& model);
// A panel whose mesh is the same object keeps its positions and velocities; another starts arranged.
ClothState transferState(const ClothModel& before,
                         const ClothState& state,
                         const ClothModel& after);

struct Grab {
    PanelId panel;
    Vec2 materialPoint;
    Vec3 target;
};

struct SolverSettings {
    double stepSeconds = 1.0_s / 60.0;
};

struct Diagnostics {
    double milliseconds = 0.0;
    bool finite = true;
};

class SimulationWorld {
public:
    const Scene& scene() const { return m_scene; }
    bool empty() const { return m_state.panels.empty(); }
    bool grabbed() const { return m_grab.has_value(); }

    // The first model starts arranged; a later one takes the state over (transferState).
    void apply(Scene next);
    // The state of `source` where its model is `next`'s, else taken over from it. None: arranged.
    void restore(Scene next,
                 const Shared<ClothSnapshot>& source);
    void resetAll();
    void resetPanels(std::span<const PanelId> panels);
    void beginGrab(const Grab& grab);
    void moveGrab(Vec3 target);
    void endGrab();

    Diagnostics step(const SolverSettings& settings);
    Shared<ClothSnapshot> snapshot() const;  // null for an empty world

private:
    Scene m_scene;
    ClothState m_state;
    std::optional<Grab> m_grab;
};

}  // namespace twintailor::cloth
