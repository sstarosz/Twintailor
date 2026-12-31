#pragma once
// Only the physics: no playback, no document, no thread, no lock. A test makes one, applies a scene and calls step().
//
//   cloth::SimulationWorld world;
//   world.apply(scene);
//   const cloth::Diagnostics diagnostics = world.step({});
//   const cloth::Shared<cloth::ClothSnapshot> snapshot = world.snapshot();

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "twintailor/cloth/Material.h"
#include "twintailor/cloth/Scene.h"

namespace twintailor::cloth {

struct PanelMotion {
    PanelId id;
    std::vector<Vec3> positions, velocities;  // indexed as PanelMesh::points
    // How far each side inside the panel is turned from how it was cut, indexed as BendsAtRest::sides. Where the
    // particles are says a turn only up to a whole one round, so it is part of the drape. None: not looked at yet.
    std::vector<double> turns{};
    // How hard the floor or the avatar presses on the cloth at each particle after the last step, in Pa; 0 where
    // nothing carries it. Not part of the drape: it is found again by the next step.
    std::vector<float> pressedOn{};
    // 1 for each particle that is held between two parts of the skin (Plane::squeezed) after the last step. As pressedOn.
    std::vector<std::uint8_t> squeezed{};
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

// One particle of the cloth: its panel's place in ClothRestShape::panels, and its own in the panel.
struct ParticleOfCloth {
    uint32_t panel = 0, particle = 0;

    friend bool operator==(const ParticleOfCloth&,
                           const ParticleOfCloth&) = default;
};

// What makes the solve of the cloth's lengths need fewer iterations (keepLengths).
enum class Preconditioner : std::uint8_t {
    ParticlesAlone,  // every particle as if its neighbours stood still: a pull crosses one particle in an iteration
    Multigrid,       // and grids over the pattern, each twice as coarse as the last: a pull crosses the panel in one
};

struct SolverSettings {
    double deltaTime = 1.0_s / 60.0;
    int smallSteps = 4;  // in how many parts a step is taken, at least
    // Fast cloth is taken in more parts, so that the air takes no more than this part of its speed in one of them, up to
    // this many.
    double mostAirTakesInASmallStep = 0.25;
    int mostSmallSteps = 32;
    // The lengths of cloth are worked out until what is left would move no particle by more than this in a part of a
    // step, or for this many iterations.
    double lengthTolerance = 1e-4_cm;
    int mostLengthIterations = 50;
    Preconditioner lengthPreconditioner = Preconditioner::Multigrid;
    // A plane lets go of a particle that the cloth lifts off it, and holds one that the solve of the lengths put through
    // it. The lengths are then solved again, up to this many times in a part of a step.
    int mostPlaneRounds = 4;
    // How far friction lets a particle be pulled from where it grips before it slides. Smaller holds cloth at rest
    // more exactly, and takes more rounds.
    double gripGives = 0.005_cm;
    // A repair, not physics: how fast cloth that is under the floor or inside the avatar is brought out.
    double comesOutAt = 20.0_cm_per_s;
    // Sewing: the thread of each open stitch pulls its two particles together with this force for each cm of the seam,
    // in g/s² (dyn/cm), however far apart they are. 10000 is the weight of 10 g on each cm.
    double seamPull = 10000.0;
    friend bool operator==(const SolverSettings&,
                           const SolverSettings&) = default;
};

// What a step is made of, for finding what is slow (Diagnostics::milliseconds).
enum class StepPart : std::uint8_t {
    WeightAndAir,  // the particles go as their speed, their weight and the air take them
    Lengths,       // the cloth keeps its lengths
    Ground,        // the particles stay above the floor and outside the avatar
    Repair,        // not physics: cloth that is under the floor or inside the avatar is brought out
    Sewing,        // the open stitches are looked at, and those whose particles met are shut
    Rest,          // the hand, and what is between the others
};
inline constexpr std::size_t stepParts = 6;
std::string_view nameOf(StepPart part);  // in words, for a person

struct Diagnostics {
    std::array<double, stepParts> milliseconds{};  // by StepPart
    double seconds = 0.0_s;                        // the cloth's time after the step (ClothMotion::seconds)
    double largestMove = 0.0_cm;                   // of any particle in the step
    std::size_t particles = 0;                     // that the step moved
    int smallSteps = 0;                            // the parts the step was taken in
    // The lengths are solved for all the cloth together in each part of the step, and again when what the floor and
    // the avatar hold changes.
    int lengthSolves = 0;
    int lengthIterations = 0;       // of all those solves together
    int lengthSolvesAtLimit = 0;    // that stopped at SolverSettings::mostLengthIterations, short of the tolerance
    std::size_t broughtOut = 0;     // particles that the repair moved out of the floor or the avatar
    std::size_t squeezed = 0;       // particles held between two parts of the skin after the step (Plane::squeezed)
    std::size_t openStitches = 0;   // that still pull after the step
    std::size_t sewnParticles = 0;  // that shut stitches have made one with another
    bool finite = true;

    double whole() const { return milliseconds[0] + milliseconds[1] + milliseconds[2] + milliseconds[3] + milliseconds[4]; }
};

// A triangle's threads where its corners are now.
struct StrainedTriangle {
    Vec3 alongWarp, alongWeft;      // 1 long
    Vec3 shearByWarp, shearByWeft;  // how the shear grows as the warp thread moves, and as the weft thread does
    Strain strain;
    double warpLength = 0.0, weftLength = 0.0;  // over what it was cut; 0: it has no cloth
};

// A side inside a panel where its particles are now (SideAtRest).
struct BentSide {
    std::array<Vec3, 4> turnsBy;  // how its turn grows as its a, b, left and right move, in rad/cm
    double turn = 0.0_rad;        // more than it was cut with
    // What the solve works in: how its turn changes by the moves in hand, and what its triangles hold against a turn.
    double change = 0.0, moment = 0.0;
};

// A symmetric 3 by 3 matrix.
struct Symmetric3 {
    double xx = 0.0, xy = 0.0, xz = 0.0, yy = 0.0, yz = 0.0, zz = 0.0;
};

// A square grid laid over a panel's pattern, for the multigrid preconditioner. A particle moves with the four nodes of
// the cell it lies in, by its shares of them (bilinear). The grids of a panel are each twice as coarse as the last.
struct PatternGrid {
    std::vector<std::array<uint32_t, 4>> nodesOfParticle;
    std::vector<std::array<float, 4>> sharesOfParticle;
    // The same for the nodes of the grid before, which is twice as fine; none for the finest grid.
    std::vector<std::array<uint32_t, 4>> nodesOfFinerNode;
    std::vector<std::array<float, 4>> sharesOfFinerNode;
    std::vector<Symmetric3> easeOfNode;  // how easily the cloth that moves with a node is moved, each way
    std::vector<Vec3> ofNode;            // what the solve gathers at the nodes
};

// What a particle may not go through, where the particle is: it stays where dot(normal, its position) is `level` or
// more. The floor is one plane for all particles. The avatar's skin gives each particle near it the plane that lies on
// the skin where the particle is nearest to it (Divide and Truncate, with planes: the avatar stands still, so all the
// room between it and the cloth is the cloth's). With nothing near, the level is far away.
struct Plane {
    Vec3 normal{0, 1, 0};  // 1 long, to the side the particle stays on
    double level = -std::numeric_limits<double>::infinity();
    // Between two parts of the skin that leave the cloth less room than it keeps from both: the plane is in the middle
    // of the room, and the particle may leave it to neither side.
    bool squeezed = false;
};

// A particle that a plane holds: it stays where dot(normal, its position) is `level`. A plane pushes and never pulls,
// so it holds a particle only while the cloth presses the particle on it.
// Friction holds the particle where it grips the plane, as a spring that gives a little: it pulls the particle back by
// `grip` for each cm, and never with more than the fabric's friction times what presses the particle on (Coulomb).
// Pulled harder the particle slides, and where it grips follows it.
struct HeldOnPlane {
    uint32_t particle = 0;
    Vec3 normal;  // 1 long, to the side the particle stays on
    double level = 0.0_cm;
    bool squeezed = false;  // Plane::squeezed: it is not let go
    double left = 0.0;      // of the equations along the normal, in g cm: under 0 while the cloth presses the particle on
    Vec3 gripsAt;           // on the plane
    double grip = 0.0;      // g: as a weight in the equations
};

// A stitch that is not shut yet: a thread from particle a to particle b, which pulls them together as hard however
// far apart they are. Sewing is a process: it brings the pieces of a garment together round the avatar. When the two
// particles meet the stitch is shut for good, and is no stitch any more (SimulationWorld::m_sewn).
struct OpenStitch {
    ParticleOfCloth a, b;
    bool bMoves = true;      // false: b is of a panel that does not move, and only a is pulled
    double ofSeam = 0.0_cm;  // the length of seam this stitch holds
    Vec3 fromBToA;           // 1 long, as the part of the step begins
    double apart = 0.0_cm;   // as the part of the step begins
};

// What the solve of a panel's lengths works in (keepLengths).
struct StretchSolve {
    std::vector<StrainedTriangle> strained;  // indexed as PanelMesh::triangles
    std::vector<BentSide> bent;              // indexed as BendsAtRest::sides
    std::vector<Vec3> moves;                 // of each particle; kept from step to step, to start the next one from
    std::vector<Symmetric3> alone;           // how easily each particle is moved, each way, as if its neighbours stood still
    std::vector<Vec3> left, preconditioned, direction, changed;
    std::vector<PatternGrid> grids;  // from the finest, twice the particle distance, to one cell over the whole pattern
    // Kept from part to part and from step to step: cloth that lies on the floor or on the avatar is held by it from
    // the start of a solve, and the solve does not have to find that out again.
    std::vector<HeldOnPlane> onPlanes;
    std::vector<Plane> nearestPlanes;  // of each particle, as the part of the step begins
};

// What a step works in for one panel. Made before the step (SimulationWorld::prepare), never inside it.
struct PanelWork {
    std::vector<Vec3> positionsBefore;       // swapped with the panel's positions as a step begins
    std::vector<double> masses;              // g
    std::vector<double> inverseMasses;       // 1/g; 0 for a pinned particle: nothing moves it
    std::vector<Vec3> positionsAsPartBegan;  // swapped with the panel's positions as a later part of a step begins
    std::vector<Vec3> midPositions, midVelocities;
    StretchStiffness stretchStiffness;
    double dampingTime = 0.0_s;
    std::vector<TriangleAtRest> trianglesAtRest;  // indexed as PanelMesh::triangles
    BendsAtRest bendsAtRest;
    std::vector<double> stiffnessOfSideAlone;  // erg for each rad²: what its triangles hold when it alone is turned
    StretchSolve stretch;
    std::span<const Vec3> asPartBegan;  // where the particles are as the part of the step in hand begins
    // Shut stitches make particles one (SimulationWorld::m_sewn). Of each particle: which of those it is, none for a
    // particle by itself; and 1 by how many it is one with, so that what is added up over all particles counts it once.
    std::vector<uint32_t> sewnIn;
    std::vector<double> countsAs;
    std::vector<Vec3> airPushes;         // g cm/s², on each particle
    double fastestSpeed = 0.0_cm_per_s;  // of any particle, after the last step
    // Of the lowest particle after the last step; not known before the first one. A step that cannot bring it down to
    // the floor does nothing for the floor.
    double lowestHeight = -std::numeric_limits<double>::infinity();
    // Whether any particle was under the floor or inside the avatar when it was last looked at: only then the repair
    // looks at the cloth.
    bool someAreUnder = true;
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
    // The weight and the air of the scene as it is. A scene applied later has its own.
    void setWeightAndAir(Vec3 gravity,
                         const Air& air) {
        m_scene.environment.gravity = gravity;
        m_scene.environment.air = air;
    }

    Diagnostics step(const SolverSettings& settings);
    Shared<ClothSnapshot> snapshot() const;  // null for an empty world

private:
    Scene m_scene;
    ClothMotion m_motion;
    std::optional<Grab> m_grab;
    std::vector<Pin> m_pins;
    bool m_bendsKnowThePins = true;  // false after a pin was added: the cloth beside held cloth bends otherwise
    // The particle the hand took, with those it is sewn to, and what each weighs: in the hand nothing else moves them.
    struct InHand {
        ParticleOfCloth particle;
        double inverseMass = 0.0;
    };
    std::vector<InHand> m_inHand;
    std::vector<PanelWork> m_work;  // of each panel
    std::vector<OpenStitch> m_openStitches;
    // The particles that shut stitches have made one, each group one particle of the cloth: they are at one place, move
    // as one, and are one unknown of the equations, with the weight and the cloth of all of them. Nothing opens it:
    // there is no stitch left that could give. Each keeps the fabric of its own panel.
    std::vector<std::vector<ParticleOfCloth>> m_sewn;

    void prepare();
    void prepareBends();
    void takeInHand();
    void letOutOfHand();
    void openAllStitches();
    void makeOne(ParticleOfCloth a,
                 ParticleOfCloth b);
    std::size_t shutStitchesThatMet(double within);
};

}  // namespace twintailor::cloth
