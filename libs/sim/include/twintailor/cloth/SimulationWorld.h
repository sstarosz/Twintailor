#pragma once
// Only the physics: no playback, no document, no thread, no lock.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "twintailor/cloth/CrossedCloth.h"
#include "twintailor/cloth/Material.h"
#include "twintailor/cloth/NearCloth.h"
#include "twintailor/cloth/NearSkin.h"
#include "twintailor/cloth/Protection.h"
#include "twintailor/cloth/Scene.h"
#include "twintailor/cloth/ThreadsOverCloth.h"

namespace twintailor::cloth {

// What its seams do with a particle.
enum class Sewing : std::uint8_t {
    None,     // it is in no seam
    Shut,     // it is one with the particle it is sewn to
    Waiting,  // it is sewn to a particle that nothing moves, and nothing moves it either: no thread pulls
    Closing,  // a thread draws it to the particle it is sewn to
};

struct PanelMotion {
    PanelId id;
    std::vector<Vec3> positions, velocities;  // indexed as PanelMesh::points
    // How far each side inside the panel is turned from how it was cut, indexed as BendsAtRest::sides, and after them
    // those of its seams (SeamSide). Where the particles are says a turn only up to a whole one round, so it is part of
    // the drape. None: not looked at yet.
    std::vector<double> turns{};
    // How hard the floor or the avatar presses on the cloth at each particle after the last step, in Pa; 0 where
    // nothing carries it. Not part of the drape: it is found again by the next step.
    std::vector<float> pressedOn{};
    // 1 for each particle that is held between two parts of the skin (Plane::betweenSkins) after the last step. As pressedOn.
    std::vector<std::uint8_t> squeezed{};
    // The room between each particle and the nearest other cloth after the last step, less what their fabrics need
    // between them, in cm: under 0 where they are nearer than that, NearCloth::nothingNear where no cloth is near. As
    // pressedOn.
    std::vector<float> roomToCloth{};
    std::vector<Sewing> sewing{};  // of each particle, for showing it: whether a seam is shut is told by where its particles are
};

// Its panels are those of its rest shape, in the same order.
struct ClothMotion {
    std::vector<PanelMotion> panels{};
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
                           const ClothMotion& motion,
                           const ClothRestShape& after);

// Each panel's positions, for the functions that take them without their motion.
std::vector<std::span<const Vec3>> positionsOf(const ClothMotion& motion);

// A seam with stitches that wait (Sewing::Waiting).
struct WaitingSeam {
    SeamId seam;
    double widest = 0.0_cm;  // of its stitches that wait
    friend bool operator==(const WaitingSeam&,
                           const WaitingSeam&) = default;
};
// O(stitches).
std::vector<WaitingSeam> waitingSeams(const ClothSnapshot& cloth);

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
    double lengthTolerance = 3e-6_cm;
    int mostLengthIterations = 50;
    // Where cloth presses on cloth, what holds it is another after each solve, and a solve worked out to the end is thrown
    // away. So while that changes a solve ends after this many iterations; once it does not, the cloth is solved to the
    // end. Ended sooner, cloth that lands skids. Cloth that only the floor or the avatar holds is solved to the end each
    // time: in short solves it slides down a slope otherwise than friction lets it.
    int mostIterationsWhileHeldOtherwise = 20;
    // After this many iterations in a part of a step the cloth is left as it is, whatever still changes.
    int mostIterationsInAPart = 200;
    Preconditioner lengthPreconditioner = Preconditioner::Multigrid;
    // How the cloth pulls is worked out for the way its threads go as a part of a step begins. Cloth that turns in the
    // part comes out longer than it is for that, and would lose speed as it is pulled back: over the edge of a table it
    // slid five times as slowly as it should. So where a length comes out otherwise by more than this, the pulls are
    // worked out again where the solve took the cloth, up to this many times in a part.
    double lengthsTurnWithin = 1e-4;
    int mostLooksAgain = 1;
    // A plane lets go of a particle that the cloth lifts off it, and holds one that the solve of the lengths put through
    // it. The lengths are then solved again, up to this many times in a part of a step.
    int mostPlaneRounds = 4;
    double planeTolerance = 1e-4_cm;  // what a plane or friction changes by less than this is let be
    // How far friction lets a particle be pulled from where it grips before it slides. Smaller holds cloth at rest
    // more exactly, and takes more rounds.
    double gripGives = 0.005_cm;
    // A repair, not physics: how fast cloth that is under the floor or inside the avatar is brought out, more than it goes that
    // way by itself.
    double comesOutAt = 20.0_cm_per_s;
    // A repair as well: how fast cloth that is through cloth is brought past it at least (CrossedCloth), and how hard: as what
    // stretches the softer of the two, as wide as they go through each other, by this part of its length. Cloth that is
    // held on both sides does not come apart: where a crossing won nothing for so long it is let be, and lies still, until
    // something moves it again, or cloth is laid anew, sewn, pinned or taken in hand, or the scene is another.
    double comesApartAt = 20.0_cm_per_s;
    double comesApartStretchesAtMost = 0.05;
    double letBeStretchesAtMost = 0.002;  // enough for its weight: cloth held stretched is thrown when it is let go
    double comesApartWithin = 1.0_s;
    // Sewing. A thread draws the two sides of an open seam together: at this speed at least, and faster by so much each
    // second. One that closes a fold of its own cloth pushes that cloth together, and begins from rest: at a speed from the
    // start it would crumple a fold that has only begun.
    double seamClosesAt = 25.0_cm_per_s;
    double seamGathers = 1000.0_cm_per_s2;
    // The speed while cloth of the fold that the thread closes lies between its ends (findCaught).
    double seamClosesOverItsFold = 3.0_cm_per_s;
    // Where the ends are nearer than this part of the cloth between them, the thread first lets go for so long.
    double foldNearlyShut = 0.25;
    double foldSlipsOutFor = 0.3_s;
    // Its thread pulls no harder than would stretch the softer of the two cloths by this part of its length. Where that
    // does not bring the sides together the seam stays open, and goes on pulling.
    double seamStretchesAtMost = 0.5;
    // Two particles nearer than this are sewn: from then on they are one. It is less than a cloth is thick, and more than
    // a solve that stops at its limit of iterations leaves undone in cloth that lies in creases (about 0.03 cm).
    double seamMeets = 0.05_cm;
    // Cloth that lies exactly flat has no way to begin a fold, however hard it is squeezed in its plane. Where a thread
    // draws two points of a panel together, the cloth between them bends as if it had been cut with foldAsCut of turn from
    // the one to the other, until it is turned by foldBegun (beginFolds). From a shallow fold it goes on in several at
    // once, and its own layers come to lie between the two points.
    double foldAsCut = 2.5_rad;
    double foldBegun = 0.25_rad;
    // It folds the way its creases go. Cloth without them goes on the way it is turned by more than this already, and
    // else to its back. At 0.1 rad a tuck of 4 cm stands 0.05 cm out, half of a usual fabric.
    double foldLeans = 0.1_rad;
    // Until then the thread draws that cloth taut and no more: squeezed hard it would crumple before it folds, and be in
    // its own way. Cloth that is still flat after bendsAloneFor, as its weight holds it so, is squeezed too: by
    // squeezesToFold of its length each second, down to squeezedToFold of it. Cloth that has no room to fold stays so.
    double bendsAloneFor = 0.2_s;
    double squeezesToFold = 0.05;
    double squeezedToFold = 0.98;
    // A longer edge that is sewn to a shorter one lies there in folds finer than the particles can show: along the seam
    // that cloth gives as far as the shorter edge is long, and less farther from it, until here (TriangleInGathers).
    // It is taken when the cloth is laid, not in a step.
    double gathersWithin = 2.0_cm;
    // How wide such a fold is, from crest to crest. Cloth holds against being laid in folds: with its bending stiffness
    // times (2 pi / width)² on each cm, the load a strip so long between its ends buckles under. Cotton hardly feels it; a
    // stiff fabric stays as long as it was cut, and a stretchy one that it is sewn to gives instead.
    double gatherWidth = 1.0_cm;
    // No cloth is flat to the last digit, and only so flat would it be squeezed in its plane and never fold. Its sides
    // beside such a seam are bent by this much to and fro, far too little to see: the squeeze makes folds of it.
    double gathersBegin = 1e-6_rad;
    // Cloth is seen by other cloth from this far beyond what their fabrics need between them.
    double clothSeenBeyondThickness = 0.5_cm;
    // Two cloths that are this much nearer than their fabrics need, or less, are as near as they need to be: the
    // pressure between them is worked out no finer.
    double thicknessTolerance = 1e-4_cm;
    // Cloth that is nearer to cloth than their fabrics need is pushed back as by a spring: as stiff as this many times
    // what holds the two places back, which is their weight and the cloth and threads around them. The pressure between
    // them is then worked out anew, solve after solve, until they are as far apart as they need (Augmented Lagrangian).
    // Stiffer takes fewer solves and makes each of them longer. By their weight alone it is far too soft where a seam
    // pulls; and at 8 a tight fold is so stiff that the solves do not end, and it trembles.
    double clothPushesBack = 1.0;
    // While the pressure between cloths still comes out otherwise, the lengths are solved again up to this many times in
    // a part of a step. A pile needs more the more sheets it has: each solve takes the weight one sheet further down.
    int mostPressureRounds = 12;
    // What the pressure of a contact is taken to be before the first solve of a step. Experimental: for measuring what
    // keeping it is worth.
    enum class PressureBegins : std::uint8_t {
        AtNothing,
        AsItEnded,  // in the step before, where the same two places are still near and face the same way
    };
    PressureBegins pressureBegins = PressureBegins::AsItEnded;
    // No two places of cloth are let nearer than this, or than a tenth of what their fabrics need between them where
    // that is less, however fast they go: with nothing between them they could go through each other (Protection).
    double clothNeverNearerThan = 0.01_cm;
    // Of the room that two places still have between them, this much may be gone in a part of a step. Under 1: all of
    // it would have them touch.
    double shareOfRoomTaken = 0.9;
    // How often in a part of a step the pairs that would meet push each other apart, and how often after that a pair of
    // places that stays apart is asked again when another pair shortens a way of it. Then every pair gets its plane, which
    // holds whatever the others do.
    int mostProtectionRounds = 64;
    // Where a part of a step would take a particle farther from where the search foresaw it than the search allows for,
    // cloth near cloth is looked for again, from where the part began and with the ways of the part as what is
    // foreseen: up to this many times in a part. After that it is looked for once more with nothing foreseen, and no
    // particle goes farther in the part than that search allows for.
    int mostSearchesInAPart = 2;
    friend bool operator==(const SolverSettings&,
                           const SolverSettings&) = default;
};

// What a step is made of, for finding what is slow (Diagnostics::milliseconds).
enum class StepPart : std::uint8_t {
    WeightAndAir,  // the particles go as their speed, their weight and the air take them
    Lengths,       // the cloth keeps its lengths
    Ground,        // the particles stay above the floor and outside the avatar
    Sewing,        // the sides of a seam that met become one cloth
    Repair,        // not physics: cloth that is under the floor or inside the avatar is brought out
    NearCloth,     // the cloth that is near other cloth or itself is found
    ClothOnCloth,  // what presses cloth on cloth is worked out; keeping them apart is in Lengths, with all else that is solved
    Protection,    // the ways of the particles are shortened where cloth would go through cloth
    Rest,          // the hand, and what is between the others
};
inline constexpr std::size_t stepParts = 9;
std::string_view nameOf(StepPart part);  // in words, for a person

struct Diagnostics {
    std::array<double, stepParts> milliseconds{};  // by StepPart
    double seconds = 0.0_s;                        // the cloth's time after the step (ClothMotion::seconds)
    double largestMove = 0.0_cm;                   // of any particle in the step
    std::size_t particles = 0;                     // that the step moved
    int smallSteps = 0;                            // the most parts a cloth's step was taken in
    // The lengths are solved for each cloth (JoinedPanels) in each part of the step.
    std::size_t cloths = 0;
    int lengthSolves = 0;
    int looksAgain = 0;           // at cloth that turned in a part (SolverSettings::lengthsTurnWithin)
    int lengthIterations = 0;     // of all those solves together
    int lengthSolvesAtLimit = 0;  // the last of a part of a step, that stopped short of SolverSettings::lengthTolerance
    // The farthest that any of those left a particle from where the equations put it, as near as the preconditioner
    // can tell. SolverSettings::lengthTolerance is what a solve that ends by itself leaves.
    double farthestOffAtLimit = 0.0_cm;
    std::size_t broughtOut = 0;        // particles that began the step under the floor or inside the avatar: their planes bring them out
    std::size_t crossingLines = 0;     // along which cloth goes through cloth after the step
    std::size_t placesToPass = 0;      // of cloth on the wrong side of other cloth
    std::size_t squeezed = 0;          // particles held between two parts of the skin after the step (Plane::betweenSkins)
    std::size_t stitchesClosing = 0;   // whose thread pulls, after the step
    std::size_t foldsToBegin = 0;      // of those closing: between them the cloth lies flat still (SolverSettings::foldAsCut)
    std::size_t foldsCaught = 0;       // of those closing: the cloth of their own fold lies between them, and they close slowly
    std::size_t threadsOverCloth = 0;  // of those closing: other cloth stands between their ends, and their threads lie over it
    std::size_t stitchesWaiting = 0;   // between cloth that nothing moves
    std::size_t stitchesShut = 0;      // whose particles are one: nothing of the step is for them
    // Of those closing: near enough to shut, and open because cloth would go through cloth as their two particles become one.
    std::size_t stitchesWithClothBetween = 0;
    // Cloth near cloth after the step (NearCloth): the pairs that were measured because their boxes met, those of them
    // that see each other, and those of them that are nearer than their fabrics need.
    std::size_t pairsMeasured = 0, pairsNear = 0, pairsTooNear = 0;
    std::size_t pairsToProtect = 0;  // NearCloth::pairsToProtect: what may not go through each other
    // What kept cloth from going through cloth, in all parts of the step together (Protection); the largest of any part.
    MovesShortened shortened{};
    double deepestInThickness = 0.0_cm;  // the most any pair is nearer than its fabrics need
    // The most that a part of the step was to take a particle from where the search foresaw it at the end of that part.
    // Up to SolverSettings::shareOfRoomTaken of half of clothSeenBeyondThickness, no cloth can meet cloth that the search
    // did not give; beyond it cloth near cloth is looked for again in the part (searchesInParts), and at last the ways
    // of a part are held to it (partsHeldToTheSearch).
    double farthestFromForeseen = 0.0_cm;
    int searchesInParts = 0;
    int partsHeldToTheSearch = 0;
    std::size_t trianglesMet = 0;          // pairs of triangles whose boxes met
    std::size_t trianglesInOpenCloth = 0;  // in parts of a panel that cannot be near themselves, and were not looked at
    std::array<double, NearCloth::stages> searchMilliseconds{};  // by NearCloth::Stage
    // Cloth on cloth, of the pairs the step began with (ClothContact).
    std::size_t contactsPressing = 0;     // that press as the step ends
    double clothPressesOnCloth = 0.0;     // dyn: all of them together, as the step ends
    std::size_t pressuresLetGo = 0;       // in parts of the step: of places that a shortened way kept from each other
    int solvesForPressure = 0;            // solves of the lengths after which a pressure was still another
    std::size_t pairsThatSayTheSame = 0;  // near pairs that were no contact, because another pair stands for the same touch
    std::size_t contactsKnownAgain = 0;   // that began with the pressure they ended the step before with
    int partsWithPressureUnsettled = 0;   // small steps that ended so, at SolverSettings::mostPressureRounds
    bool finite = true;

    double whole() const { return std::accumulate(milliseconds.begin(), milliseconds.end(), 0.0); }
};

// A triangle where its corners are now, and what it holds in a part of a step, in g: its fabric's stiffness times its area
// and the square of the time. All 0 for one that has no cloth.
struct StrainedTriangle {
    Vec3 alongWarp, alongWeft;      // 1 long
    Vec3 shearByWarp, shearByWeft;  // how the shear grows as the warp thread moves, and as the weft thread does
    Strain strain;
    double warp = 0.0, weft = 0.0, shear = 0.0;  // against more of each strain
    double pullsBack = 0.0;                      // from the shear it has, g: with what it locks (StretchStiffness::locked)
    // Against a move across a thread that is under pull: that is what lets a wave run across pulled cloth. None for a
    // thread that is pushed.
    double acrossWarp = 0.0, acrossWeft = 0.0;
};

// A side inside a panel where its particles are now (SideAtRest).
struct BentSide {
    std::array<Vec3, 4> turnsBy{};  // how its turn grows as its a, b, left and right move, in rad/cm
    double turn = 0.0_rad;          // more than it was cut with
};

// A symmetric 3 by 3 matrix.
struct Symmetric3 {
    double xx = 0.0, xy = 0.0, xz = 0.0, yy = 0.0, yz = 0.0, zz = 0.0;
};

// How the nodes of a grid pull at one particle and its higher neighbours (PullTable): worked out for one particle after the
// other.
struct PullsOnNodes {
    std::vector<std::array<double, 9>> ofNode;  // nothing but at `met`
    std::vector<uint32_t> met;                  // nodes
    std::vector<std::uint8_t> isMet;            // of each node
};

// Square grids laid over the patterns of the panels, one over each, for the multigrid preconditioner. A point of a panel
// moves with the four nodes of the cell it lies in, by its shares of them (bilinear). The grids are each twice as coarse
// as the last.
struct PatternGrid {
    std::vector<std::array<uint32_t, 4>> nodesOfPoint;
    std::vector<std::array<float, 4>> sharesOfPoint;
    // The same for the nodes of the grid before, which is twice as fine; none for the finest grid.
    std::vector<std::array<uint32_t, 4>> nodesOfFinerNode;
    std::vector<std::array<float, 4>> sharesOfFinerNode;
    std::vector<Symmetric3> easeOfNode;  // how easily the cloth that moves with a node is moved, each way
    std::vector<Vec3> ofNode;            // what the solve gathers at the nodes
    PullsOnNodes pulls;
};

// A particle that a plane holds: it stays on the plane. A plane pushes and never pulls,
// so it holds a particle only while the cloth presses the particle on it.
// Friction holds the particle where it grips the plane, as a spring that gives a little: it pulls the particle back by
// `grip` for each cm, and never with more than the fabric's friction times what presses the particle on (Coulomb).
// Pulled harder the particle slides, and where it grips follows it. Where it grips is a place of the skin, and goes with it.
struct HeldOnPlane {
    uint32_t particle = 0;
    Plane plane;        // of two across a room, the one that the particle is on
    double left = 0.0;  // of the equations along the normal, in g cm: under 0 while the cloth presses the particle on
    Vec3 gripsAt;       // on the plane
    double grip = 0.0;  // g: as a weight in the equations

    // How hard the particle is pressed on the plane, in g cm.
    double pressing() const { return std::max(0.0, -left); }
};

// The nodes of the coarsest grid as they move each other, three numbers for each: a triangular matrix, row by row, with one
// over what is on its diagonal. Empty where a garment has more pieces than that is worth: then each node moves alone.
struct NodesTogether {
    static constexpr std::size_t most = 200;  // nodes, as of 50 pieces: 15 ms in a step
    std::vector<double> rows;
    std::vector<double> moves;
    std::vector<Vec3> normals;  // of each particle: of the plane it is held on, or nothing
};

// How the pulls of the cloth change as its particles move: of each two particles that are of one triangle, or of the
// triangles on both sides of a side, or at the two ends of a seam's thread, how hard one is pulled as the other moves away
// from it. The solve of the lengths reads this once in each iteration, row after row, where it would go over the triangles,
// their sides and their particles.
struct PullTable {
    // What the pulls on the lower particle change by, in g, as the higher one moves away from it along x, y and z: row by
    // row. The pulls on the higher one change by the same turned about its diagonal, the other way.
    using Block = std::array<double, 9>;
    std::vector<uint32_t> firstPair;  // of each particle: where its pairs with higher particles begin; one more for the end
    std::vector<uint32_t> higher;     // of each pair
    std::vector<Block> blocks;        // of each pair, and one more that nobody reads
    // Where the pairs of a triangle are: its corners 0 1, 1 2 and 2 0; then of each of its sides the far corner of the
    // triangle beyond with its own three corners; then the far corners of its sides 0 1, 1 2 and 2 0.
    struct OfTriangle {
        std::array<uint32_t, 15> pairs{};
        std::uint16_t firstIsHigher = 0;  // a bit for each pair: the first of the two as they are named above
        std::uint8_t sideRunsBack = 0;    // a bit for each side: its a is the triangle's second corner there
        std::uint8_t isOnTheRight = 0;    // and: the triangle is the side's right one
        // A side of it is at a seam that bends before it is shut: the side's ends are the other panel's particles.
        bool beforeShut = false;
    };
    std::vector<OfTriangle> ofTriangles;
};

// What the solve of the lengths works in (keepLengths).
struct StretchSolve {
    std::vector<StrainedTriangle> strained;  // indexed as JoinedPanels::triangles
    std::vector<BentSide> bent;              // indexed as BendsAtRest::sides
    std::vector<Vec3> moves;                 // of each particle; kept from step to step, to start the next one from
    std::vector<Vec3> pulled;                // of each particle: the cloth's pull on it at `lookedAt`, times the part's length², in g cm
    std::vector<Symmetric3> holding;         // of each particle, in g: what holds it each way as if its neighbours stood still
    std::vector<Symmetric3> alone;           // how easily it is moved then: one over that
    // Of each particle, in g: what the cloth that presses on it in the solve that runs holds it by, along the way it
    // presses. It is in `alone` and in the grids. Nothing but for the particles of `inContact`.
    std::vector<Symmetric3> heldByContact;
    std::vector<uint32_t> inContact;
    std::vector<Vec3> left, preconditioned, direction, changed;
    std::vector<Vec3> lookedAt;            // of each particle: where the cloth was as its pulls were worked out (lookAt)
    std::vector<double> turnsAsPartBegan;  // indexed as JoinedPanels::turns
    std::vector<double> turnsGiven;        // of each side: what begins a fold or the gathers gives it beyond its turn
    std::vector<PatternGrid> grids;        // from the finest, twice the particle distance, to one with few nodes
    NodesTogether coarsest;                // the last of them
    PullTable pulls;                       // at `lookedAt`
    bool gridsReady = false;               // in this step (makeGridsReady)
    // Kept from part to part and from step to step: cloth that lies on the floor or on the avatar is held by it from
    // the start of a solve, and the solve does not have to find that out again.
    std::vector<HeldOnPlane> onPlanes;
    std::vector<Plane> nearestPlanes;  // of each particle, as the part of the step begins
    bool planesInReach = false;        // otherwise none of those is there
};

// Cloth that is near cloth (NearPair), for a step or what is left of it: the two places keep what their fabrics need between
// them, and are pushed apart by no more than that takes. The same for cloth on itself, on another panel and on another garment.
struct ClothContact {
    static constexpr uint32_t doesNotMove = 0xffffffff;
    static constexpr double leastThatMoves = 0.01;              // of a place, by particles that are free to move
    std::array<uint32_t, NearPair::mostParticles> cloths{};     // of each particle: in SimulationWorld's cloths, or doesNotMove
    std::array<uint32_t, NearPair::mostParticles> particles{};  // as NearPair's
    std::array<double, NearPair::mostParticles> shares{};       // as NearPair's, those of B under 0
    Vec3 fromBToA{};
    double holdsFor = 0.0_cm;              // how far one may slide over the other until fromBToA is asked anew
    double thicknessLessUnmoved = 0.0_cm;  // what the fabrics need, less where the particles that do not move are along fromBToA
    double thickness = 0.0_cm;             // what the fabrics need
    double thinnerBy = 0.0_cm;             // how much less they need now, where two parts of the skin squeeze them
    double solvedApart = 0.0_cm;           // how far the last solve took them apart, beyond what their fabrics need
    double stiffness = 0.0;                // g: SolverSettings::clothPushesBack times what holds the two places back
    double stiffnessBelowMost = 0.0;       // g: as stiffness, which is 0 while it pushes as hard as it may (mostPushes)
    double pressure = 0.0;                 // g cm: what presses them apart, times the square of a small step's time
    bool isNew = true;                     // it has not taken part in a part of a step yet
    bool presses = false;                  // in the solve that runs
    // For cloth that is on the wrong side of the other (PlacesToPass), else nothing and without end: how fast the two go past each
    // other at least, until they are as far apart as they need, and how hard they are pushed at most.
    std::optional<double> passesAt{};  // cm/s
    double passesUntil = 0.0_cm;       // as thicknessLessUnmoved, which then is what this part of the step is to reach
    double mostPushes = std::numeric_limits<double>::infinity();  // dyn
    // Friction holds the two places where they grip each other, as it holds a particle on a plane (HeldOnPlane): each pulls
    // the other along with `grip` for each cm that one has slid over the other.
    double friction = 0.0;  // of the two fabrics; none where a thread draws one of the places (gripsChange)
    Vec3 slid{};            // cm, A over B from where they grip each other, as the part of the step begins
    double grip = 0.0;      // g: as a weight in the equations
    double pushes = 0.0;    // dyn: the pressure as the step before ended with it, and then as this one does
    // Which two places of the cloth it is between: the same from step to step until a seam shuts.
    // The surfaces of A and B, NearPair's featureA, and its featureB for two sides: 0 for what presses on a triangle.
    std::array<uint32_t, 4> places{};
    NearPair::Kind kind = NearPair::Kind::ParticleAndTriangle;
    // For cloth on an edge or a corner of a body (OverSkin), which goes with the body through the parts of a step.
    static constexpr uint32_t ofNoBody = 0xffffffff;
    uint32_t collider = ofNoBody;
    Vec3 onSkin{};    // as the part of the step begins
    Vec3 skinWent{};  // cm, since it was found
};

// Each contact of a step begins with the pressure (ClothContact::pushes) that the same two places ended the step before
// with, pressing the same way. A particle or an inner point presses on whichever triangle is nearest, so its pressure goes
// with it over the cloth: to the triangle it was on, or else to one that has a particle of that triangle. Not to another
// layer, and to one contact only.
class PressureFromBefore {
public:
    // Returns how many go on. O((before + now) x log before). Asks for no memory for as many as there was room made for.
    std::size_t pressOn(std::span<const ClothContact> before,
                        std::span<ClothContact> nowInOut);
    void makeRoom(std::size_t contacts) { m_pressed.reserve(contacts); }

private:
    struct Pressed {
        std::uint64_t number = 0;  // its places as one: contacts of other places may have the same, and are told apart after
        uint32_t contact = 0;      // in `before`: those of one number in their order
        bool given = false;
        auto operator<=>(const Pressed&) const = default;
    };
    std::vector<Pressed> m_pressed;
};

// Cloths that are near each other are solved together.
struct ClothsTogether {
    uint32_t firstCloth = 0, cloths = 0;      // in SimulationWorld::m_clothsByGroup
    uint32_t firstContact = 0, contacts = 0;  // in SimulationWorld::m_contacts
};

// A side that turns where the cloth between two points folds: by its BendResponse times `curve` for each radian of it.
struct SideToFold {
    uint32_t side = 0;
    std::array<double, 3> curve{};  // 1 / cm, of the warp, of the weft, and the twist
};

// A stitch whose two particles have not met: a thread between them, which is drawn in.
struct OpenStitch {
    uint32_t a = 0, b = 0;   // particles of its JoinedPanels
    double stiffness = 0.0;  // dyn for each cm the thread is pulled longer: as 1 cm of the softer of the two cloths
    double mostPull = 0.0;   // dyn, for a stretch of the softer of the two cloths of 1 (SolverSettings::seamStretchesAtMost)
    double threadLength = std::numeric_limits<double>::infinity();  // drawn in as far as this
    // The cloth that has to fold where both are points of one panel, or of two with one seam between them: how much of it
    // lies from the one to the other in the pattern, and which sides are there (JoinedPanels::sidesToFold).
    double clothBetween = 0.0_cm;
    double shareThatFolds = 1.0;  // of that cloth: where it is sewn to far stiffer cloth, as good as the soft part alone
    uint32_t firstToFold = 0, sidesToFold = 0;
    uint32_t throughSeamSide = none;  // in JoinedPanels::seamSides: it folds once the cloth bends there
    // The seam in the middle of a tuck shuts before the tuck. Of two seams between the same two pieces, as at the two sides of
    // a shirt, each has the other between its edges: they wait for nothing, or both would wait for good.
    bool waitsForThatSeam = false;
    static constexpr uint32_t none = 0xffffffff;
    bool areNeighbours = false;  // no particle is between them: the cloth folds around them, and nothing is in the way
    // The cloth that goes into that fold: in JoinedPanels::trianglesOfFolds. While any of it lies between the two
    // particles the thread would only press it together there, so it does not pull (findCaught).
    uint32_t firstOfFold = 0, trianglesOfFold = 0;
    bool foldIsCaught = false;
    double caughtNearShutFor = 0.0_s;  // SolverSettings::foldNearlyShut
    double foldsTo = 0.0;              // 1: to the back, -1: to the front, 0: not decided yet
    double flatFor = 0.0_s;            // how long that cloth lies flat while the thread pulls
    double drawnFlatTo = 0.0_cm;       // how near the thread draws them while it does; 0: as near as it can
    bool drawnInWhole = false;
    bool liesOverCloth = false;   // then it pulls as a BentThread does, and not straight
    double pullsOverCloth = 0.0;  // dyn, as the last part of a step ended
    // As a part of the step begins.
    Vec3 between{};                              // from a to b, once it is drawn in whole
    Vec3 fromAToB{};                             // 1 long
    Vec3 pull{};                                 // dyn, on a
    double holdsAlong = 0.0, holdsAcross = 0.0;  // dyn for each cm that b moves away from a, along the thread and across it
};

// An open stitch's thread that lies over other cloth, bent over its crests (ThreadsOverCloth). It slides over them, so it has
// one pull T all along it: each of its places is drawn by T towards the place before it and by T towards the one after it. That
// presses the crests down, lifts the ends over them and brings them together, each by no more than it takes: an end that the
// fold holds back goes up along it, and nothing squeezes it against the fold.
// It is drawn in as a contact is pushed (ClothContact): as far as it is to go in this part of the step, by `mostPushes` at most.
struct BentThread {
    static constexpr std::size_t mostPlaces = ThreadOverCloth::mostCrests + 2;
    struct Place {
        uint32_t cloth = 0xffffffff;  // in SimulationWorld's cloths, or ClothContact::doesNotMove
        std::array<uint32_t, 2> particles{};
        std::array<double, 2> shares{1.0, 0.0};
        Vec3 beside{};  // cm, where the thread is from there; of a place that does not move: where it is
    };
    uint32_t stitch = 0;  // of its cloth's openStitches
    uint32_t count = 0;
    std::array<Place, mostPlaces> places{};
    double drawnInAt = 0.0_cm_per_s;
    double mostPushes = 0.0;  // dyn
    // Where its places go in this part of the step by themselves: from each to the next, 1 long and in cm.
    std::array<Vec3, mostPlaces - 1> ways{};
    std::array<double, mostPlaces - 1> far{};
    double drawnInBy = 0.0_cm;  // by so much it is to be shorter than that
    // As a contact's.
    double stiffness = 0.0, stiffnessBelowMost = 0.0, pressure = 0.0, solvedApart = 0.0_cm;
    bool presses = false;
};

// A side between two triangles of two panels (or of one that is sewn to itself), from one stitch of a seam to the next.
// Once they are near it bends as any other side of the cloth. `left` is the triangle of the stitches' first panel.
struct SeamSide {
    struct Half {
        OutlineTriangle at{};                  // in its panel's mesh
        uint32_t triangle = 0xffffffff;        // in JoinedPanels::triangles; 0xffffffff: of a panel that does not move
        uint32_t a = 0, b = 0, farCorner = 0;  // points of the JoinedPanels; a and b are sewn to the other half's a and b
    };
    Half left{}, right{};
    SeamId seam;
    SidesRun run = SidesRun::AgainstEachOther;
    double turn = 0.0_rad;  // as sewn: the seam's fold
    uint32_t side = 0;      // in BendsAtRest::sides, where it has no length until it bends
    bool bends = false;
};

// A triangle beside a seam that sews a longer edge to a shorter one. The cloth that is too much there lies in folds far
// finer than the particles can show: it gives when it is squeezed along the seam, down to as short as the other edge, and
// holds against that only what it takes to bend it into those folds (SolverSettings::gatherWidth). Past that, and pulled
// longer than it was cut, it holds as any cloth does (giveInGathers).
struct TriangleInGathers {
    uint32_t triangle = 0;  // in JoinedPanels::triangles
    TriangleAtRest asCut{};
    double warp = 0.0, weft = 0.0;  // the way the seam runs, 1 long, along its threads
    double shortest = 1.0;          // of its length as cut, along that way
    double foldsAt = 0.0;           // squeezed by this part of its length, its threads hold as hard as its folds do
};

// A panel among those it is joined to: where its points, triangles and sides begin, and its fabric.
struct JoinedPanel {
    uint32_t panel = 0;  // in ClothRestShape::panels
    uint32_t firstPoint = 0, firstTriangle = 0, firstSide = 0;
    uint32_t points = 0, triangles = 0, sides = 0;  // with those of its seams
    StretchStiffness stretchStiffness;
    BendStiffness bendStiffness;
    double dampingTime = 0.0_s;
};

// Of each particle, for the repair of cloth that is under the floor or inside the avatar: which way it leaves (findWaysOut).
struct BroughtOut {
    // Of each that is taken out another way than its nearest: that way, 1 long. Nothing for the others, and empty while
    // no cloth is under.
    std::vector<Vec3> leavesBy;
    std::vector<Plane> nearest;
    std::vector<uint32_t> pieceOf;        // of one that is under: the lowest particle of its piece
    std::vector<Vec3> faces;              // the way the cloth faces at one that is under
    std::vector<double> byFront, byBack;  // at the lowest particle of a piece: the ways of all of it out by its front and its back
};

// What cloth may not go through, as it is when a part of a step ends.
struct Surroundings {
    Environment environment;
    std::vector<Pose> waysOfColliders;  // of each collider: what the part takes its points through; none while nothing is under way

    bool moves(uint32_t collider) const { return collider < waysOfColliders.size() && waysOfColliders[collider] != Pose{}; }
    // Where a part takes a point of a collider's skin, or of the floor, which stands.
    Vec3 takenAlong(Vec3 point,
                    uint32_t collider) const {
        return moves(collider) ? waysOfColliders[collider](point) : point;
    }
};

// Panels that seams join are one cloth: a pull goes through a seam as through any cloth, so they are solved together.
// A panel that is sewn to none is a cloth by itself.
// Its particles are what is simulated. Before anything is sewn each point of each panel has a particle of its own. When a
// stitch is shut its two particles become one: it has one place and one speed, weighs what both did, and the triangles
// of both panels hang on it, each with its own fabric. The other particle is gone, and with it the stitch: there is
// nothing left to sew, and nothing that could open.
struct JoinedPanels {
    std::vector<JoinedPanel> panels;
    std::vector<double> thicknessOfPanel;               // cm
    std::vector<std::array<Vec2, 3>> cornersInPattern;  // of each triangle, in its panel's flat pattern
    // The few points of panels that do not move which its own are sewn to.
    struct UnmovedPoint {
        uint32_t panel = 0;  // of the rest shape
        uint32_t point = 0;
    };
    std::vector<UnmovedPoint> unmovedPoints;
    // Of each point: first those of its panels, one panel after the other, then unmovedPoints.
    std::vector<uint32_t> particleOfPoint;
    std::vector<uint32_t> nextPointThere;  // the next point with the same particle, round and round

    // Of each particle.
    std::vector<Vec3> positions, velocities;
    std::vector<uint32_t> aPointThere;
    std::vector<double> shareOfPoint;   // 1 over how many points it is
    std::vector<double> masses;         // g
    std::vector<double> inverseMasses;  // 1/g; 0 for one that nothing moves: pinned, in the hand, or of a panel that does not move
    std::vector<std::uint8_t> pinned;   // 1: until the cloth is laid anew
    std::vector<double> areas;          // cm² of cloth
    std::vector<double> frictions;
    std::vector<std::uint8_t> drawn;         // 1: a thread draws it (openStitches), and it slides
    std::vector<float> pressedOn;            // as PanelMotion::pressedOn
    std::vector<std::uint8_t> squeezed;      // as PanelMotion::squeezed
    std::vector<Vec3> positionsBefore;       // swapped with the positions as a step begins
    std::vector<Vec3> velocitiesBefore;      // swapped with the velocities as a step begins
    std::vector<Vec3> movesUntilNextSearch;  // as its speed and its weight let foresee when cloth near it was looked for
    std::vector<Vec3> positionsAsPartBegan;  // swapped with the positions as a later part of a step begins
    std::vector<Vec3> wayOfPart;             // cm, from where a part began to where it is to end, for Protection
    std::vector<Vec3> positionsAsSearched;   // where the particles were when cloth near them was looked for
    std::vector<double> farFromSearched;     // cm, as a part begins
    std::vector<Vec3> midPositions, midVelocities;
    std::vector<Vec3> airPushes;      // g cm/s²
    std::vector<uint32_t> newNumber;  // while particles become one

    std::vector<std::array<uint32_t, 3>> triangles;  // by their particles
    std::vector<uint32_t> panelOfTriangle;           // in `panels`
    std::vector<TriangleAtRest> trianglesAtRest;
    std::vector<TriangleInGathers> trianglesInGathers;  // by their triangles
    BendsAtRest bendsAtRest;                            // its sides by their particles
    std::vector<double> turns;                          // of each side

    std::vector<SideToFold> sidesToFold;     // of one open stitch after the other: OpenStitch::firstToFold
    std::vector<uint32_t> trianglesOfFolds;  // the same: OpenStitch::firstOfFold
    std::vector<SeamSide> seamSides;
    std::vector<uint32_t> seamSideOf;  // of each side: its place in `seamSides`, or notOfASeam
    static constexpr uint32_t notOfASeam = 0xffffffff;
    std::vector<OpenStitch> openStitches;  // first those whose thread pulls, `closing` of them, then those that wait
    std::size_t closing = 0;
    std::vector<BentThread> bentThreads;

    StretchSolve stretch;
    std::optional<uint32_t> inHand;      // the particle a hand has taken
    double lightestFabric = 0.0;         // g/m²
    double fastestSpeed = 0.0_cm_per_s;  // of any particle, after the last step
    // Of all particles after the last step; none before the first one. A step that cannot bring the cloth to the floor or to
    // the avatar does nothing for them.
    std::optional<Bounds3> box;
    // Whether any particle was under the floor or inside the avatar when it was last looked at: only then the repair
    // looks at the cloth.
    bool someAreUnder = true;
    BroughtOut broughtOut;
};

class SimulationWorld {
public:
    // What moved the cloth last, in a step.
    enum class Moved : std::uint8_t {
        ByAPart,       // the ways of a part, as they were accepted
        ByBecomingOne  // particles of stitches that shut
    };

    const Scene& scene() const { return m_scene; }
    bool empty() const { return m_scene.restShape->panels.empty(); }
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
        m_scene.environment.gravity = m_surroundings.environment.gravity = gravity;
        m_scene.environment.air = m_surroundings.environment.air = air;
    }

    Diagnostics step(const SolverSettings& settings);
    // Of the last look at it.
    const CrossedCloth& crossedCloth() const { return m_crossed; }
    Shared<ClothSnapshot> snapshot() const;  // null for an empty world
    // For tests: called in a step each time cloth was moved, before anything else is worked out. snapshot() has where it is.
    void watch(std::function<void(Moved)> watcher) { m_watcher = std::move(watcher); }

private:
    // Where a panel is simulated; no cloth: it does not move.
    struct Place {
        static constexpr uint32_t none = 0xffffffff;
        uint32_t cloth = none;
        uint32_t index = 0;  // in JoinedPanels::panels
    };

    Scene m_scene;
    std::vector<Pose> m_waysOfStep;  // of each collider: what the whole step takes its points through
    Surroundings m_surroundings;     // the colliders of m_scene, where the steps so far have taken them
    std::vector<JoinedPanels> m_cloths;
    std::vector<Place> m_places;  // of each panel of the rest shape
    ClothMotion m_unmoved;        // of the panels that do not move; the others have nothing there
    double m_seconds = 0.0_s;
    std::size_t m_stitches = 0;             // of the rest shape, between panels that are not left out
    std::size_t m_waitingBesideCloths = 0;  // of those, the open ones between two panels that do not move
    std::optional<Grab> m_grab;
    std::vector<Pin> m_pins;
    // Its surfaces are the cloths, and after them the panels that do not move but are there, in their order.
    NearCloth m_nearCloth;
    NearSkin m_nearSkin;
    Protection m_protection;
    CrossedCloth m_crossed;
    ThreadsOverCloth m_threadsOverCloth;
    // Cloth that is through nothing stays so (Protection). It is looked for where the cloth was laid, or its seams became
    // one, and until none is found.
    bool m_mayBeCrossed = true;
    int m_partOfSearch = 0;  // the part of the step that began where cloth near cloth was last looked for
    std::function<void(Moved)> m_watcher;
    std::vector<SurfaceThatMoves> m_moving;         // the surfaces of m_nearCloth, in a part of a step
    std::vector<std::vector<Vec3>> m_unmovedStand;  // of each panel that does not move: no way, for each particle
    // While stitches shut: of each particle of each cloth that is an end of one, the first of its pairs to protect in
    // m_pairsOfEnds, and the number of the next one; noPair after the last.
    static constexpr uint32_t noPair = 0xffffffff;
    std::vector<std::vector<uint32_t>> m_firstPairOfEnd;
    std::vector<std::array<uint32_t, 2>> m_pairsOfEnds;
    std::vector<uint32_t> m_togetherWith;                 // of each particle of a cloth: one that stitches that met join it to, or itself
    std::vector<std::array<uint32_t, 2>> m_endsTogether;  // the last of m_togetherWith, and an end that it stands for
    std::vector<uint32_t> m_endsOfOne;
    std::vector<ClothContact> m_contacts;  // of this step, one group after the other
    std::vector<ClothsTogether> m_groups;
    std::vector<uint32_t> m_clothsByGroup, m_groupOfCloth;
    std::vector<uint32_t> m_nextContactOfGroup;  // while the contacts are put in order, by the cloth a group is named by
    PressureFromBefore m_pressureFromBefore;
    std::vector<std::array<uint32_t, 3>> m_threads;    // cloth and the two particles of each open stitch, sorted
    std::vector<ThreadEnds> m_endsOfThreads;           // of the open stitches that are drawn in
    std::vector<std::array<uint32_t, 2>> m_drawnInOf;  // and for each of those: its cloth, and which of its openStitches
    std::vector<ClothSurface> m_surfaces;
    std::vector<uint32_t> m_unmovedSurfaces;                                  // panels of the rest shape
    std::vector<std::vector<std::array<Vec2, 3>>> m_unmovedCornersInPattern;  // of each of those, of its triangles
    bool m_bendsKnowThePins = true;  // false after a pin was added: the cloth beside held cloth bends otherwise

    ClothMotion motion() const;
    void surroundByScene();
    void prepare(ClothMotion motion);
    void prepareBends();
    void takeInHand();
    void letOutOfHand();
    // Where the search takes each particle to go until the step after it ends. It is only what makes the search find
    // the right pairs at once: where cloth goes otherwise, cloth near cloth is looked for again (keepClothFromCloth).
    enum class Foreseen : std::uint8_t {
        BySpeedAndWeight,  // as its speed takes it, and its weight: for cloth that has not taken a step
        AsItWent,          // as it went in the step that ended, and changed its speed in it
        TheWaysOfThePart,  // on as the part of the step takes it that is under way
        Nothing,           // it stays
    };
    void makeRoomForNearCloth();
    void findNearCloth(Foreseen foreseen,
                       const SolverSettings& settings,
                       Diagnostics& stepInOut);
    void measureSurfaces(const SolverSettings& settings,
                         Diagnostics& stepInOut);
    void findCrossedCloth(Diagnostics& stepInOut);
    bool contactsSlidAway() const;
    void findContactsAgain(int p,
                           int parts,
                           const SolverSettings& settings,
                           Diagnostics& stepInOut);
    void findNearClothInPart(int p,
                             int parts,
                             Foreseen foreseen,
                             const SolverSettings& settings,
                             Diagnostics& stepInOut);
    double farthestFromForeseen(int p,
                                int parts) const;
    bool shutStitchesThatMet(const SolverSettings& settings,
                             Diagnostics& stepInOut);
    bool becomeOneFreely(std::size_t cloth,
                         std::span<const uint32_t> particles,
                         const SolverSettings& settings) const;
    void sewTogether(std::size_t cloth,
                     std::span<const uint32_t> particles);
    void keepClothFromCloth(int p,
                            int parts,
                            const SolverSettings& settings,
                            Diagnostics& stepInOut);
    std::vector<ClothContact> m_contactsBefore;  // of the step before, until the new ones have their pressure
    // A particle near a triangle.
    struct NearestOnTriangle {
        uint32_t pair = 0;
        uint32_t surfaceB = 0;
        std::array<uint32_t, 3> corners{};  // of the triangle
        std::uint8_t made = 0;              // a bit for each of them that the nearest point is made of
    };
    std::vector<NearestOnTriangle> m_nearestOnTriangles;  // those of one particle or inner point together
    // The first number of each surface's particles and inner points, and where the pairs of each begin.
    std::vector<uint32_t> m_firstOfPoint, m_firstNearestOfPoint, m_nextNearestOfPoint;
    std::vector<std::uint8_t> m_pairSaysTheSame;  // of each pair of the search: another one stands for this touch
    void findPairsThatSayTheSame();
    void layThreadsOverCloth(const SolverSettings& settings);
    void makeContacts(const SolverSettings& settings,
                      Diagnostics& stepInOut);
    void keepSkinUnder(uint32_t which,
                       uint32_t collider,
                       const SolverSettings& settings);
    double slowedBesideHeld(const ClothContact& contact) const;
    Place placeOf(PanelId panel) const;
};

}  // namespace twintailor::cloth
