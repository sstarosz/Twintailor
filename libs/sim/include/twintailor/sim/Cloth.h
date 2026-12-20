#pragma once
// Cloth in motion: the meshes' particles fall under gravity, hold their
// shape, are pulled together along seams and rest on the body and the floor.
//
//   sim::ClothMesh mesh = sim::meshOf(doc, shapes);
//   sim::Cloth cloth(mesh, sim::arranged(doc, mesh));
//   cloth.step(body);            // one sixtieth of a second later
//   cloth.positions()            // where every particle is now
//   cloth.lastStep().of(sim::StepPart::Search)  // how long that step's search took, in ms
//   cloth.step(body, sim::Solver::Triangles, sim::Watched::PairsLookedAt);
//   cloth.watched()[panel][point]  // how many pairs of cloth near cloth that particle was in
//
// The method is XPBD with small steps: every step is cut into short
// sub-steps, and in each the particles move freely and are then corrected so
// that triangles keep their shape as far as their fabric does not stretch, the cloth resists bending, stitches close and
// nothing is inside the body. It is stable for any setting, and the same
// input always gives the same motion.
//
// Finer cloth takes more sub-steps (substeps()): each sub-step corrects a
// length only once or twice, and a correction reaches one particle further
// each time, so a mesh with more particles across the same cloth would hold
// its lengths less well and be stretchier. With sub-steps in proportion to
// how many particles there are along a length, cloth at 0.5 cm stretches as
// little as at 2 cm, at four times the work per particle.
//
// Bending is resisted twice over. Cloth is cut flat and is as hard to bend out
// of that as its fabric is stiff (Fabric::stiffnessWarp): a box pleat's
// face stands flat, and a flap held at one end sags as a beam of that
// stiffness does. That push is weak where the cloth is folded right back, so
// the far corners of two triangles are kept apart too (Behaviour::bend), which
// is strong on a sharp fold and nothing near flat.
//
// A crease held all the way is pressed sharp: the cloth turns along its line.
// One held less in thick cloth is round (PanelMesh::roundOf): the cloth turns
// over a band beside the line, and its two layers stand apart at the fold.
//
// Cloth is kept from passing through cloth triangle against triangle
// (Solver::Triangles): two layers rest as far apart as the cloth is thick
// (PanelMesh::thickness) and 1 mm, whatever the particles' distance, held back
// sideways by friction; and what the lengths, the stitches and the hand ask
// for moves no particle further at a time than part of the way to the nearest
// cloth, so that cloth which is not through cloth does not go through it.
// What a stitch holds, and a particle's neighbours in its panel, are passed by.
//
// The first way is beside it (Solver::Particles), to compare: particles are
// kept about six tenths of the particle distance apart, and a thicker cloth
// further by as much as it is thicker. That stops cloth only where the mesh's
// triangles are about equal, and cloth that is stretched open or moving very
// fast slips through.
//
// Lengths are cm, time is seconds, weight is grams.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "twintailor/core/Units.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim {

struct Body;
class DistanceField;

// How a step is worked out. A cloth can change from one to the other between any two steps.
enum class Solver : char {
    Particles,  // particles kept apart from particles, as far as their distance asks; the first way, to compare
    Triangles,  // triangles kept apart from triangles, as far as the cloth is thick
};

// How the cloth behaves beyond what the document says of each panel's fabric (Fabric, PanelMesh).
struct Behaviour {
    double stretch = 1e-7;     // how easily cloth stretches that is being sewn, or whose fabric does not: 0 not at all
    double bend = 5e-3;        // how easily a new document's fabric folds: smaller is stiffer, like card; a stiffer fabric folds less easily
    double fromBody = 0.3_cm;  // how far its particles stay from the body and the floor; half the cloth's thickness if that is more
    double airDrag = 1.5;      // how quickly motion dies away, per second
    bool collidesWithItself = true;  // whether cloth is kept from passing through cloth
};

// A seam the cloth gave up on and that is open still.
struct OpenSeam {
    SeamId seam;
    double widest = 0.0;  // its longest stitch: how far apart it stayed, in cm
    friend bool operator==(const OpenSeam&, const OpenSeam&) = default;
};

// The parts a step is worked out in, for finding what is slow (Cloth::lastStep).
enum class StepPart : std::uint8_t {
    Start,       // the body's distance to each particle, what was put inside it brought out, each length's share
    Search,      // which cloth could come near which: the pairs looked at in the sub-steps
    Untangle,    // cloth that went through cloth is moved back out of it
    Move,        // the particles move freely, and the hand leads the one it holds
    Bends,       // flat cloth resists bending
    Edges,       // the lengths of the triangles' sides
    Folds,       // sharp folds, creases and seams' folds
    Stitches,    // the seams' threads, and layers sewn through each other kept in their order
    ClothApart,  // cloth is kept off cloth
    Body,        // cloth is kept out of the body and off the floor, and held back by friction
    Speed,       // the speed each particle is left with
    Seams,       // which seams have closed, and the positions handed out
};
inline constexpr std::size_t stepParts = 12;
std::string_view nameOf(StepPart part);  // in words, for a person

// What a step can tell of each particle, to see where on the cloth its work is (Cloth::watched).
enum class Watched : std::uint8_t {
    Nothing,
    PairsLookedAt,    // how many pairs of cloth near cloth the latest search put it in: where the search is slow
    PushedOffCloth,   // cm: how far cloth pushed it off cloth, over the step's sub-steps (Solver::Triangles only)
    PushedOutOfBody,  // cm: how far the body and the floor pushed it out, over the step's sub-steps
    Stretch,          // how much longer than cut its most stretched side of a triangle is: 0.1 is 10 %
    Tangled,          // 1 where its cloth goes through other cloth, else 0
};
inline constexpr std::size_t watchedKinds = 6;
std::string_view nameOf(Watched what);  // in words, for a person
// What the hottest colour on the cloth stands for: the most any particle has, with the stretch from 0 to
// 10 % and tangled from 0 to 1, so that their colours mean the same from step to step.
double topOf(Watched what, const std::vector<std::vector<float>>& values);

// How long the latest step took, part by part, and how much it had to look at.
struct StepTimes {
    std::array<double, stepParts> milliseconds{};  // by StepPart
    std::size_t particles = 0;
    int substeps = 0;
    std::size_t pairsLookedAt = 0;  // the pairs of cloth near cloth the latest search found (Solver::Triangles: a particle and a triangle, or two sides)
    std::size_t tangled = 0;        // particles in cloth that goes through cloth
    double of(StepPart part) const { return milliseconds[static_cast<std::size_t>(part)]; }
    double whole() const;
};

class Cloth {
public:
    // `start` runs parallel to mesh.panels, as sim::arranged() gives it.
    // Panels whose list is missing or the wrong length are left out.
    Cloth(const ClothMesh& mesh, const Placement& start, Behaviour behaviour = {});

    // A cloth draped before, back as it was (undo brings a drape back): its
    // particles where `positions` puts them, at rest, `time` seconds on. With
    // `sewn` its seams count as closed already, and all of it as draped; else
    // they are drawn in again, and the panels in `draped` (see draped()) keep
    // their weight and friction meanwhile.
    static Cloth resumed(const ClothMesh& mesh, const Placement& positions, double time, bool sewn, const std::vector<uint32_t>& draped = {});

    // The cloth carried over to a pattern that has changed, so that it stays
    // draped instead of starting again; seams closed there stay closed.
    // `mesh` and `arrangedNow` describe the pattern as it is now; `before` is
    // the cloth so far and `beforeMesh` the mesh it was made from. Each particle takes the place the same spot of
    // its panel had before (panels are matched by id, spots by the panel's own
    // flat coordinates measured from its anchor); cloth that is new, because a panel grew or was just
    // added, continues from the nearest cloth there was, or starts where it
    // is arranged. Panels listed in `moved` were carried through space: their
    // cloth goes with them, drape and all. One whose wrap changed is bent too:
    // each particle goes where `arrangedNow` puts its spot, as far from it (and
    // turned with it) as it hung from the old arrangement. A seam whose two
    // sides are apart is drawn closed from wherever they are. Pins and a hold
    // are not carried over.
    //
    // A panel that has no cloth just now (PanelMesh::problem: its outline
    // crosses itself, or it is too large) keeps what it last had, through any
    // number of changes, moved along if the panel is, and takes it back, at
    // rest, when it has a mesh again.
    static Cloth continued(const ClothMesh& mesh, const Placement& arrangedNow, const Cloth& before, const ClothMesh& beforeMesh,
                           const std::vector<Moved>& moved = {});

    // Holds a particle where it is now, for good; a hand that has hold of it
    // lets go. `panel` indexes the mesh's panels.
    void pin(uint32_t panel, uint32_t point);

    // Takes hold of a particle and leads it to `to`, as a hand pulling the
    // cloth: it goes there at no more than 3 m a second, and the cloth follows.
    // The cloth under the hand, a few centimetres round the particle, is led
    // through other cloth while it is held: so cloth that lies on the wrong
    // side of other cloth is brought back. Let go, it keeps clear of cloth.
    // One particle at a time; holding another lets go of the first. `panel`
    // indexes the mesh's panels; a particle that is not there is ignored, and
    // so is a place that is no number.
    void hold(uint32_t panel, uint32_t point, Vec3 to);
    void letGo();
    bool holding() const { return held_.has_value(); }

    // Which panels take no part, by their index in the mesh; all the others
    // do. A panel left out stays exactly where it is: it does not move,
    // nothing touches it and its seams hold nothing. Taken back, it carries on
    // from there, and its seams are drawn closed again. A new cloth leaves
    // none out. A hold on a panel that is left out ends.
    void leaveOut(const std::vector<uint32_t>& panels);

    // Moves time on by a sixtieth of a second. A panel that was put under the
    // floor (arranged, carried or brought back there) is first lifted as a
    // whole, at rest, to stand on it, unless some of it is pinned or held.
    // Cloth under the floor, or carried or brought back into the body, is put
    // outside without gaining speed from it. A panel arranged inside the body
    // is pushed out as it falls.
    // With `watch`, what it tells of each particle is kept for watched(); it costs a little more.
    void step(const Body& body, Solver solver = Solver::Triangles, Watched watch = Watched::Nothing);

    // Where the cloth is. resumed() takes such positions back.
    const Placement& positions() const { return positions_; }
    double time() const { return time_; }
    // How fast the fastest particle went over the last step, in cm per second, from where it was to where
    // it is: near zero once the cloth has come to rest.
    double fastest() const { return fastest_; }
    // Whether the seams are still closing. Until they have, cloth that is not
    // draped yet is held nearly weightless and slides freely on the body, so
    // that it meets where it was arranged and nothing holds a seam open. Sewing
    // ends when every stitch has closed, or a few seconds after its thread was
    // drawn in if one cannot close (the pieces do not fit).
    bool sewing() const { return !seamsClosed_; }
    // The panels, by their index in the mesh, whose cloth is draped: it took
    // part when a sewing ended. Draped cloth keeps its weight and friction,
    // also while a new seam is drawn closed; continued() carries it over.
    std::vector<uint32_t> draped() const;
    // The seams that could not close: those wider than joinedWithin (Mesh.h) when
    // sewing gave up on them, each listed for as long as it stays that wide
    // (it can close later: its threads keep pulling). Empty while sewing.
    // Seams are drawn in, and listed, anew by continued() and when a panel is
    // taken back into the cloth.
    const std::vector<OpenSeam>& openSeams() const { return open_; }
    // False if any position has stopped being a number.
    bool sound() const;
    // How many sub-steps a step is cut into: 30 for cloth whose finest panel has particles 2 cm apart
    // (defaultParticleDistance), and more for finer cloth, in proportion, up to 960.
    int substeps() const { return substeps_; }
    // How long the latest step took, part by part, on the clock. All zero before the first.
    const StepTimes& lastStep() const { return lastStep_; }
    // What the latest step was told to watch, of each panel's particles as positions() has them; empty when
    // it watched nothing.
    const std::vector<std::vector<float>>& watched() const { return watched_; }

private:
    struct Link {
        uint32_t a = 0, b = 0;
        double rest = 0.0;
        double shareA = 0.0, shareB = 0.0;  // how much of a correction each end takes; set at the start of every step
    };
    // Four triangles with no particle in common, worked out at once, kept as they were cut as far as their
    // fabric does not stretch: 1 cm along the warp and 1 cm along the weft stay that long and square to each
    // other. Where 1 cm of warp now leads is the sides from the first corner to the second and to the third,
    // each times its `warp`, and so for the weft. What gives is one over how hard a triangle is to stretch; the
    // shares, and the two sums for the bias, are set at the start of every step.
    struct Weave {
        static constexpr std::size_t lanes = 4;
        using Four = std::array<float, lanes>;
        std::array<std::array<uint32_t, lanes>, 3> particles{};
        std::size_t used = 0;  // the last may hold fewer than four; the rest repeat its first and are not written
        std::array<Four, 2> warp{}, weft{};
        Four warpGives{}, weftGives{}, biasGives{};
        std::array<Four, 3> warpShare{}, weftShare{}, light{};
        Four square{}, sheared{};
    };
    // The two triangles beside a side of the cloth that is no crease, brought back into one plane as they
    // were cut, as hard to bend as the fabric is: the side's two particles and the two far corners. The sum
    // of their places, each by its `curve`, is nothing while they lie flat, however stretched or turned, and
    // points out of the bend when they do not. `area` is that of the two triangles; `share` is how much of a
    // correction each particle takes, set at the start of every step.
    struct Bend {
        std::array<uint32_t, 4> particles{};
        std::array<double, 4> curve{};
        std::array<double, 4> share{};
        double area = 0.0;
    };
    // A Bend whose fabric slows it as it bends (Fabric::damping), kept small: it is gone through in every
    // sub-step. `share` is how much of the speed it bends with each particle loses.
    struct Slowed {
        std::array<uint32_t, 4> particles{};
        std::array<float, 4> curve{}, share{};
    };
    void findSlowed(double h);  // those of bends_, at the start of every step
    void slowBending(std::size_t panel);  // takes from the cloth's speed what the friction of its threads does as it bends
    // The Bend of two triangles with a side in common, as they were cut: `left` is the side's two ends and
    // the far corner of one, `right` the same ends and the far corner of the other, each in its own panel's
    // flat pattern.
    static Bend bendOf(const std::array<uint32_t, 4>& particles, const std::array<Vec2, 3>& left, const std::array<Vec2, 3>& right);
    // A crease's stretch: the two triangles that share the side a-b, whose far corners are `left` and `right`
    // looking from a to b, are turned `turn` radians (positive towards the front) and held as firmly as
    // `hold` says. `give` is how much the hinge gives, worked out at the start of every step.
    // A seam's fold is a hinge too: the triangle on the left is one panel's, the one on the right the other's,
    // whose particles `sewnA` and `sewnB` are sewn to a and b. It turns the cloth as far as both stitches are shut.
    struct Hinge {
        uint32_t a = 0, b = 0, left = 0, right = 0;
        double turn = 0.0;
        double hold = 1.0;
        double give = 0.0;
        uint32_t sewnA = 0xFFFFFFFFU, sewnB = 0xFFFFFFFFU;  // none: a crease in one panel
        bool beside = false;  // of a round fold: a side beside its line, which turns a share of the fold
    };
    struct Thread {
        uint32_t a = 0, b = 0;
        double left = 0.0;  // how much thread is still to be drawn in
        SeamId seam;
        bool holds = true;  // false while a panel it sews is left out
        // A stitch through layers (Stitch::under): b is held behind the back of the cloth at a, `under` cm,
        // as many layers as that is fabric thicknesses; negative, in front of it. The thread pulls b towards
        // a, to no nearer than `apart`, the layers between: what keeps it on its side is keepLayersInOrder,
        // by `front`, the way the cloth at a faces (shorter the nearer a is to a fold), from the triangles at
        // a, `faces` of throughFaces_ from `firstFace`. A thread pulls only along itself: one that held b at a
        // place off the cloth would pull the cloth sideways with nothing pulling back, and turn it. Drawn in,
        // one sewn in from the edge, or one that holds b behind the cloth, lies straight across the cloth.
        double under = 0.0;
        double apart = 0.0;
        // Where on the cloth b is sewn to: a, or a place in from the edge at a (Stitch::lap), as shares of the
        // corners of the triangle it is in.
        std::array<uint32_t, 3> on{};
        std::array<double, 3> share{1.0, 0.0, 0.0};
        uint32_t firstFace = 0, faces = 0;
        Vec3 front{};
    };
    // Cloth beside a particle that a stitch through layers holds under other cloth: `particle`, a neighbour of
    // the stitch's second particle, stays on that side of `face`, a triangle near its first.
    struct Layered {
        uint32_t particle = 0;
        std::array<uint32_t, 3> face{};
        uint32_t thread = 0;
    };
    // And a side of a triangle beside the second particle stays on that side of a side near the first.
    struct LayeredSides {
        std::array<uint32_t, 2> under{}, over{};
        uint32_t thread = 0;
    };
    struct Pair {
        uint32_t a, b;
    };
    struct Held {
        uint32_t particle;
        double lightness;  // what it had before it was taken hold of
        Vec3 to;
    };
    // A panel with no cloth just now, with the mesh and the places it had when
    // it last had some: continued() carries it over from these.
    struct Waiting {
        PanelMesh mesh;
        std::vector<Vec3> at;
        bool draped = false;
    };

    // The particle at a point of a panel; empty if the cloth has none there.
    std::optional<uint32_t> particleAt(uint32_t panel, uint32_t point) const;
    // continued() for the mesh this cloth was made of, its panels only carried through space.
    Cloth carried(const ClothMesh& mesh, const std::vector<Moved>& moved) const;

    // How a panel came to be where it is, if no step has moved it since.
    enum class Put : char {
        No,        // the last step left it there
        Arranged,  // where its arrangement has it
        Carried,   // moved through space, or brought back: it comes with its drape
    };

    // The particles of one panel: from the first up to the last.
    struct Particles {
        std::size_t first = 0, last = 0;
    };

    // The step.
    // How far the cloth keeps from the floor and from the body:
    // Behaviour::fromBody, or half its thickness if that is more.
    double fromBody() const { return std::max(behaviour_.fromBody, thickness_ / 2.0); }
    // How much thicker the cloth is than what its particles' distance apart holds: a new document's fabric.
    double thickerThanHeld() const { return thickness_ - Fabric{}.thickness; }
    // How stiff the cloth is, in g cm2/s2, bent so that the way from one particle to the other curves: its
    // panel's fabric's along that way, and across a seam what two fabrics in a row are together.
    double stiffnessBetween(uint32_t a, uint32_t b) const;
    // How easily it folds there: Behaviour::bend, for its stiffness.
    double bendsBetween(uint32_t a, uint32_t b) const { return behaviour_.bend / (stiffnessBetween(a, b) / stiffnessOf(Fabric{}.stiffnessWarp)); }
    static constexpr double stiffnessOf(double microNewtonMetres) { return microNewtonMetres * 10.0; }
    void liftPlacedPanels(double floor);  // those put under the floor since the last step
    void share(std::vector<Link>& links, double stepSquared, bool bending) const;
    void share(std::vector<Weave>& weaves, double stepSquared) const;
    void solve(std::span<const Weave> weaves);
    void solve(std::span<const Link> links);
    void share(std::vector<Bend>& bends, double stepSquared) const;
    void solve(std::span<const Bend> bends);  // brings each pair of triangles nearer to one plane
    void solve(std::span<const Hinge> hinges);  // turns each crease's two sides towards its angle
    void solveSeamFolds();  // resists bending across a shut seam where its fold has opened to nothing, as inside a panel
    // Puts what is inside the body or under the floor outside, held back sideways by friction (of cloth not draped, and draped).
    void restOnBody(Particles of, const DistanceField* field, double nearing, double standing);

    // Cloth against cloth by triangles (Solver::Triangles).
    void findRoom(double touching, double reach);   // how far each particle may go for now, and what could touch
    void keepTrianglesApart();
    void keepInRoom();
    void untangle();  // moves cloth that goes through cloth back out of it, a little
    void show();  // positions_ from at_

    // Cloth against cloth.
    void findAlone();
    void findClosePairs(double fastestNow);

    // The seams.
    Vec3 sewnTo(const Thread& thread) const;  // the place on the cloth its second particle is sewn to
    double gapOf(const Thread& thread) const;  // how much further the second of the two it sews is from there than the layers between
    void findFront();  // the way the cloth faces at each stitch through layers
    // Puts the cloth beside the stitches through layers back on its side of the cloth it is sewn under or
    // over. Every pair is looked at once a step (`lookAtAll`), then only those that lay over each other.
    void keepLayersInOrder(bool lookAtAll);
    void keepFromTurning();
    std::vector<Layered> layered_;
    std::vector<LayeredSides> layeredSides_;
    std::vector<uint32_t> layeredNow_, layeredSidesNow_;  // those of the two that lie over each other, or nearly, this step
    std::vector<std::array<uint32_t, 3>> throughFaces_;  // the triangles at the first particle of each stitch through layers
    void checkTheSeams();
    void sewAgain();             // some threads are to be drawn in: sewing begins again
    double closedAfterAChange() const;  // how open a stitch carried over from this cloth may be and still count as closed
    void keepClosedSeams(double within);  // a stitch whose two sides are this near is closed already
    void markDraped();           // what takes part is draped
    void drape(uint32_t panel);  // one panel's cloth is draped
    void listOpenSeams();     // when sewing ends: those that are open now
    void measureOpenSeams();  // the listed ones again; those that have closed leave the list

    // Adds the time since the last lap to `part`. One clock reading: a step has a few dozen a sub-step.
    void lap(StepPart part);
    // Panels are worked on side by side, each by itself: work(panel, times). Nothing in it touches another panel's
    // particles, so the cloth moves exactly as if they were worked on one after another.
    using PartTimes = std::array<double, stepParts>;
    template <class Work>
    void onEachPanel(const Work& work);
    // The time of work side by side, added to its parts as they shared it.
    void lapTogether();
    std::vector<uint32_t> clothPanels_;  // those that have cloth
    std::vector<PartTimes> partTimes_;   // of each of them
    StepTimes lastStep_;
    std::vector<std::vector<float>> watched_;
    std::vector<float> watching_;  // of each particle, while a step adds up what is watched
    void finishWatching(Watched watch, bool byTriangles);
    std::chrono::steady_clock::time_point lapFrom_;

    Behaviour behaviour_;
    int substeps_ = 30;  // substeps()
    double time_ = 0.0;

    // Per panel.
    std::vector<uint32_t> firstOf_;  // its first particle, or none
    std::vector<char> out_;          // whether it is left out
    std::vector<Put> put_;           // how it came to be where it is
    Placement positions_;            // at_, panel by panel, as it is handed out
    std::vector<Waiting> waiting_;

    // Per particle.
    std::vector<Vec3> at_, before_, speed_;
    std::vector<double> lightness_;  // one over its mass; zero when it stands still: pinned, held or left out
    std::vector<double> own_;        // its lightness while it takes part and is not held
    std::vector<double> clearance_;  // how far the body was when this step began, if within reach
    std::vector<Vec3> stepFrom_;     // where it was when this step began
    std::vector<uint32_t> panelOf_;  // its panel
    std::vector<double> friction_;   // its fabric's
    // Of each panel's fabric, in g cm2/s2: halfway between its warp's and its weft's, how much more its warp's
    // is than that, and which way its warp runs in the flat pattern.
    struct Stiffness {
        double middle = 0.0, lean = 0.0;
        Vec2 warp{};
    };
    std::vector<Stiffness> stiffness_;
    std::vector<double> slowness_;   // and its damping, in seconds: bending at one a second it pushes back as if bent by this much
    std::vector<Vec2> flat_;         // where it is in its panel's flat pattern
    std::vector<char> alone_;        // cloth against cloth passes it by (a stitch holds it, or its panel is left out)
    std::vector<uint8_t> draped_;    // one: it keeps its weight and friction while seams are drawn closed

    // What holds the particles together.
    std::vector<Link> edges_, folds_;
    std::vector<Weave> weaves_;  // every triangle of cloth that stretches, four at a time
    // Of each panel, where its edges_, weaves_, folds_, bends_ and hinges_ end (those of seams come after all). Its triangles are kept as they were cut by the one or the
    // other: cloth that is being sewn, or that does not stretch, keeps their sides as long as they were cut. The
    // threads pull far harder than anything does on cloth that is worn, and would distort it.
    struct Kept {
        std::size_t edges = 0, weaves = 0, folds = 0, bends = 0, hinges = 0;
        bool stretches = false;
    };
    std::vector<Kept> kept_;
    Kept keptBefore(std::size_t panel) const { return panel == 0 ? Kept{} : kept_[panel - 1]; }
    Particles particlesOf(std::size_t panel) const { return {firstOf_[panel], firstOf_[panel] + positions_[panel].size()}; }
    void keepShape(std::size_t panel);
    std::vector<Bend> bends_;    // the same sides as folds_
    std::vector<std::vector<Slowed>> slowed_;  // of each panel
    using Row = std::array<float, 4>;        // a place or a speed, and a zero
    std::vector<Row> placeRows_, speedRows_;  // slowBending's, kept so that it makes no new ones in every sub-step
    std::vector<Hinge> hinges_;  // creases: where the cloth is pressed, which folds_ and bends_ leave out
    // Across a seam whose fold has faded out, between two neighbouring stitches: the far corners of the
    // triangle on either side, kept apart as folds_ keeps those inside a panel, and the two triangles, kept
    // in one plane as bends_ keeps them; with the stitches' four particles (one side's and the particle it is
    // sewn to, twice) and how far the fold has faded, 0 to 1.
    struct SeamFoldEnds {
        std::array<uint32_t, 4> sewn{};
        double faded = 1.0;
    };
    std::vector<Link> seamFolds_;
    std::vector<Bend> seamBends_;
    std::vector<SeamFoldEnds> seamFoldEnds_;
    std::vector<Thread> threads_;
    std::optional<Held> held_;
    double fastest_ = 0.0;           // cm per second: the furthest a particle went over the last step, by that step's time
    std::vector<char> led_;          // of each particle, while a hand holds one: whether it is under the hand

    // Cloth against cloth.
    double apart_ = 0.0;       // how far apart particles are kept
    // Of each panel, its creases' lines in the flat pattern and how far from them a crease alone keeps its two
    // sides apart: particles there are not kept apart by their distance too (besideACrease in Cloth.cpp).
    struct Creases {
        std::vector<CreaseLine> lines;
        double reach = 0.0;
    };
    std::vector<Creases> creasesOf_;
    std::vector<char> onACrease_;  // of each particle: 0, or 1 or 2 on a crease turned forwards or back, the edge of a fold
    double thickness_ = 0.0;   // how thick the cloth is (PanelMesh::thickness): its thickest panel's
    std::vector<Pair> close_;  // the pairs that could touch during this step
    // The search for them, kept from step to step: each particle's cell, the
    // first of each slot of the hashed table, the particles by slot, and the
    // last particle (plus one) whose search looked through each slot.
    std::vector<std::array<std::int64_t, 3>> cellOf_;
    std::vector<uint32_t> slotFirst_, bySlot_, lookedBy_;

    // Cloth against cloth by triangles.
    std::vector<std::array<uint32_t, 3>> faces_;  // every triangle, by its particles
    std::vector<std::array<uint32_t, 2>> sides_;  // every side of a triangle
    std::vector<std::array<uint32_t, 4>> near_;   // the pairs within the search: a particle and a triangle, or two sides
    std::vector<char> nearSides_;                 // which of the two each is
    std::vector<std::array<uint32_t, 4>> nearFaces_;  // of two sides, the triangles of the first and of the second; `none` where there is none
    std::vector<double> nearApart_;               // how far apart each is now, as findRoom() measured it; less than 0: not measured
    std::vector<std::array<double, 4>> nearShare_;  // and where each is nearest (Touching.h)
    std::vector<double> nearTouching_;            // how near each may come: no nearer than the fabric is thick, or than the pair is in the flat pattern
    std::vector<Vec3> searchedAt_;                // where the particles were at the search
    double searchedWithin_ = 0.0;                 // how far it looked
    double typicalSide_ = 0.0;                    // how long a side of a triangle is in the pattern, on average
    std::vector<std::array<uint32_t, 2>> sideFaces_;  // of each side, the one or two triangles it is a side of
    double eagerness_ = 1.0;                      // how much of its way out tangled cloth is moved: less while it does not come out
    std::vector<char> tangled_;                   // of each particle: whether cloth it is part of goes through other cloth just now
    std::vector<std::array<uint32_t, 4>> touchWho_;  // the pairs that could touch before room is found again
    std::vector<std::array<double, 4>> touchShare_;  // where each of them is nearest (Touching.h)
    std::vector<double> touchTouching_;              // and how near it may come
    std::vector<double> room_;                    // how far each particle may go from where it was when room was found
    std::vector<Vec3> roomFrom_;
    std::vector<Vec3> untangledAt_;               // where the particles were when untangle() last looked
    std::vector<Vec3> pushedApart_;               // of each particle: how far cloth pushed it away from cloth in this sub-step
    std::vector<Vec3> pushedOut_;                 // and how far the body and the floor pushed it out
    std::vector<double> pressed_;                 // and how far in all, whichever way

    // The seams.
    bool seamsClosed_ = false;
    double drawnInAt_ = -1.0;  // when the last thread was drawn in; below zero while some still are
    std::vector<OpenSeam> open_;
};

} // namespace twintailor::sim
