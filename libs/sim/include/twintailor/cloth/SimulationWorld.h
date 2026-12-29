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

#include "twintailor/cloth/Material.h"
#include "twintailor/cloth/Scene.h"

namespace twintailor::cloth {

struct PanelMotion {
    PanelId id;
    std::vector<Vec3> positions, velocities;  // indexed as PanelMesh::points
};

// Its panels are those of its rest shape, in the same order.
struct ClothMotion {
    std::vector<PanelMotion> panels;
    double seconds = 0.0_s;  // simulated since the cloth stood as it is arranged

    bool draped() const { return seconds > 0.0_s; }
};

// For drawing, export, undo and files alike. It keeps the rest shape its positions are of.
struct ClothSnapshot {
    Shared<ClothRestShape> restShape;
    ClothMotion motion;
};

// Every panel where its arrangement puts it, at rest.
ClothMotion arranged(const ClothRestShape& restShape);

// A panel that has the same particles and triangles keeps its positions and velocities, moved along when its arrangement
// changed; another starts arranged. A motion that is not draped is arranged anew.
ClothMotion transferMotion(const ClothRestShape& before,
                           const ClothMotion& state,
                           const ClothRestShape& after);

// Each panel's positions, for the functions that take them without their motion.
std::vector<std::span<const Vec3>> positionsOf(const ClothMotion& state);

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
    double deltaTime = 1.0_s / 60.0;
    int smallSteps = 4;  // in how many parts a step is taken, at least
    // The lengths of cloth are worked out until no strain is off by more than this, or for this many iterations.
    double strainTolerance = 1e-5;
    int mostStretchIterations = 1000;
};

struct Diagnostics {
    double milliseconds = 0.0;
    double largestMove = 0.0_cm;  // of any particle in the step
    int stretchIterations = 0;    // of all panels and all parts of the step
    bool finite = true;
};

// The strains of a panel's triangles as constraints, three for each triangle (warp, weft, shear), and what the solve of
// them works in.
struct StretchSolve {
    std::vector<double> strains, compliances;
    std::vector<Vec3> towardsB, towardsC;  // how a strain grows as the triangle's corners b and c move
    std::vector<double> pulls;             // XPBD's lambda of each; kept from step to step, to start the next one from
    std::vector<double> preconditioner, left, direction, applied;
};

// What a step works in for one panel. Made before the step (SimulationWorld::prepare), never inside it.
struct PanelWork {
    std::vector<Vec3> positionsBefore;       // swapped with the panel's positions as a step begins
    std::vector<double> inverseMasses;       // 1/g; 0 for a pinned particle: nothing moves it
    std::vector<Vec3> positionsAsPartBegan;  // swapped with the panel's positions as a later part of a step begins
    std::vector<Vec3> midPositions, midVelocities;
    StretchStiffness stretchStiffness;
    std::vector<TriangleAtRest> trianglesAtRest;  // indexed as PanelMesh::triangles
    StretchSolve stretch;
    std::vector<Vec3> movedByPulls;
    std::vector<Vec3> airPushes;         // g cm/s², on each particle
    double fastestSpeed = 0.0_cm_per_s;  // of any particle, after the last step
};

class SimulationWorld {
public:
    const Scene& scene() const { return m_scene; }
    bool empty() const { return m_motion.panels.empty(); }
    bool grabbed() const { return m_grab.has_value(); }

    // The first rest shape starts arranged; a later one takes the motion over (transferMotion).
    void apply(Scene next);
    // The motion of `source`, taken over to `next`'s rest shape; as it is when it is of that very rest shape. None: arranged.
    void restore(Scene next,
                 const Shared<ClothSnapshot>& source);
    void resetAll();
    void resetPanels(std::span<const PanelId> panels);
    void beginGrab(const Grab& grab);
    void moveGrab(Vec3 target);
    void endGrab();
    // Until the cloth is restored or reset, or its rest shape is another.
    void pin(const Pin& pin);

    Diagnostics step(const SolverSettings& settings);
    Shared<ClothSnapshot> snapshot() const;  // null for an empty world

private:
    Scene m_scene;
    ClothMotion m_motion;
    std::optional<Grab> m_grab;
    std::vector<Pin> m_pins;
    std::optional<uint32_t> m_grabbedParticle;
    double m_grabbedInverseMass = 0.0;  // what the particle in the hand weighs, which nothing but the hand moves
    std::vector<PanelWork> m_work;      // of each panel

    void prepare();
    void takeInHand();
    void letOutOfHand();
};

}  // namespace twintailor::cloth
