#pragma once
// Cloth in motion: the meshes' particles fall under gravity, hold their
// shape, are pulled together along seams and rest on the body and the floor.
//
//   sim::ClothMesh mesh = sim::meshOf(doc, shapes);
//   sim::Cloth cloth(mesh, sim::arranged(doc, mesh));
//   cloth.step(body);            // one sixtieth of a second later
//   cloth.positions()            // where every particle is now
//
// The method is XPBD with small steps: every step is cut into short
// sub-steps, and in each the particles move freely and are then corrected so
// that edges keep their length, folds resist bending, stitches close and
// nothing is inside the body. It is stable for any setting, and the same
// input always gives the same motion.
//
// Cloth is kept from passing through cloth by keeping its particles apart:
// no two may come closer than about six tenths of the mesh's particle
// distance, unless they are that close in the flat pattern or sewn together.
// That holds a cloth 1 mm thick; a thicker cloth (PanelMesh::thickness) is
// kept further apart by as much as it is thicker, a thinner one nearer. Layers therefore
// rest that far apart, and cloth that is stretched open or moving very fast
// can still slip through.
//
// Pleats fitted to the hips by a hip line are pressed: the cloth hidden under a
// pleat's face lies against it, a layer as thick as the cloth, and goes
// where the face goes, carrying its weight with it; the cloth joined to it pulls
// on that face, and the cloth where the pleat ends is held under its fold. What is
// hidden takes no part on its own: it does not meet the body or other cloth, and a
// hand that takes hold of it holds the face over it. It lies at least 1 cm in from
// a side of its panel, where the cloth sewn there bends in behind the face; a hem, however
// it is cut, is not a side. As the cloth is shown
// (positions()), the cloth between two pleats rises from where it comes out under one's
// fold to two layers at the next one's fold, each as thick as the cloth but at least 2.25 mm,
// and from a side to the fold nearest it: each fold stands over the cloth beside it, the cloth
// at a side meets the panel sewn there, and nothing shown goes further in. The pleats lie flat
// at the pleated edge, sewn into what holds them there, and rise to that within 2 cm. What is
// hidden is lifted with the face over it, its layers as far apart as the fold's: from the fold it
// turns round to lie flat one layer behind the face, at the inner fold turns round again to lie flat
// two layers behind, and goes forward to where the cloth comes out. It lies behind the face the way
// the face faces, smoothly from one of its triangles to the next.
//
// The layers of pleated cloth rub: its particles soon stop moving against one another, while it falls and
// swings as fast as any cloth.
//
// Lengths are cm, time is seconds, weight is grams.

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "twintailor/core/Units.h"
#include "twintailor/sim/Body.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"

namespace twintailor::sim {

// How the cloth behaves beyond what the document says of its fabric (Fabric, PanelMesh::thickness).
struct Behaviour {
    double weight = 0.02;      // grams per square cm; 0.02 is a 200 g/m2 cotton
    double stretch = 1e-7;     // how easily it stretches: 0 not at all, larger is stretchier
    double bend = 5e-3;        // how easily a cloth 1 mm thick folds: smaller is stiffer, like card; a thicker fabric bends less easily
    double friction = 0.35;    // against the body and the floor: 0 slides freely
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
    void step(const Body& body);

    // Where the cloth is, as it is shown: with pressed pleats' layers as thick as they show (see above).
    // resumed() takes such positions back.
    const Placement& positions() const { return positions_; }
    double time() const { return time_; }
    // The speed of the fastest particle, in cm per second: near zero once
    // the cloth has come to rest.
    double fastest() const;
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

private:
    struct Link {
        uint32_t a = 0, b = 0;
        double rest = 0.0;
        double shareA = 0.0, shareB = 0.0;  // how much of a correction each end takes; set at the start of every step
    };
    // A crease's stretch: the two triangles that share the side a-b, whose far corners are `left` and `right`
    // looking from a to b, are turned `turn` radians (positive towards the front) and held as firmly as
    // `hold` says. `give` is how much the hinge gives, worked out at the start of every step.
    struct Hinge {
        uint32_t a = 0, b = 0, left = 0, right = 0;
        double turn = 0.0;
        double hold = 1.0;
        double give = 0.0;
    };
    struct Thread {
        uint32_t a = 0, b = 0;
        double left = 0.0;  // how much thread is still to be drawn in
        SeamId seam;
        bool holds = true;  // false while a panel it sews is left out
    };
    struct Pair {
        uint32_t a, b;
    };
    // A particle hidden in a pressed pleat: where it is follows from the face it lies
    // under, a triangle's corners shared out, and `behind` it along the triangle's normal.
    struct Hidden {
        uint32_t particle = 0;
        std::array<uint32_t, 3> under{};
        std::array<double, 3> share{};
        double behind = 0.0;
        double shown = 1.0;  // `behind` times this as the cloth is shown (positions()): see Cloth::show
    };
    // A particle in a layer folded under a pleat, which is cloth of its own: the cloth over it (`under.under`, shared
    // out as `under.share`) and how far behind that it lies (`under.behind`). It never comes in front of that, while it
    // is still within `near` of its place there. Where the cloth comes out from under a fold it is also drawn back
    // there, as firmly as `press` says: Pleats::hold, a tenth of it for a pleat with no hip line.
    struct Layer {
        Hidden under;
        double near = 0.0;
        double press = 0.0;
    };
    // A link from a particle to one hidden in a pressed pleat (an index of hiddenIn_),
    // measured to where that is in the face it follows: what puts it right moves the
    // face too, so the pleat carries what hangs from it.
    struct Tie {
        uint32_t free = 0;
        uint32_t hidden = 0;
        double rest = 0.0;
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

    // The step (ClothStep.cpp).
    // How far the cloth keeps from the floor, and from the body where nothing is pressed under it:
    // Behaviour::fromBody, or half its thickness if that is more.
    double fromBody() const { return std::max(behaviour_.fromBody, thickness_ / 2.0); }
    // How much thicker the cloth is than what its particles' distance apart holds: a new document's fabric.
    double thickerThanHeld() const { return thickness_ - Fabric{}.thickness; }
    // How easily the cloth folds: Behaviour::bend for a new document's fabric; a thicker fabric bends less
    // easily by the square of how much thicker it is, a thinner one more easily.
    double bends() const {
        const double thicker = std::max(thickness_, thinnestFabric) / Fabric{}.thickness;
        return behaviour_.bend / (thicker * thicker);
    }
    void liftPlacedPanels(double floor);  // those put under the floor since the last step
    void share(std::vector<Link>& links, double compliance, double stepSquared) const;
    void solve(const std::vector<Link>& links);
    void solve(const std::vector<Hinge>& hinges);  // turns each crease's two sides towards its angle
    void keepBehind();   // each layer of layers_ behind the cloth over it
    void rub(const std::vector<Link>& links);  // takes from the speed pleated cloth's links' ends have against each other
    void findFacing();   // facing_ from at_
    void pressPleats();  // what is hidden in pressed pleats goes under its face; and findFacing
    void show();         // positions_ from at_ and facing_, with the pressed layers as thick as they show
    void takeOffWhatIsShown();  // at_ handed in as shown, back to where the cloth is
    Vec3 underFace(const Hidden& hidden) const;  // where a hidden particle is in the face it follows
    // `give`: the ties' compliance over the sub-step squared; `faces`: what their `hidden` indexes.
    void solve(const std::vector<Tie>& ties, const std::vector<Hidden>& faces, double give);

    // Cloth against cloth (ClothAgainstCloth.cpp).
    void findAlone();
    void findClosePairs(double fastestNow);

    // The seams (ClothSeams.cpp).
    double gapOf(const Thread& thread) const;  // how far apart the two it sews are
    void checkTheSeams();
    void sewAgain();             // some threads are to be drawn in: sewing begins again
    void keepClosedSeams();      // a stitch whose two sides are together is closed already
    void markDraped();           // what takes part is draped
    void drape(uint32_t panel);  // one panel's cloth is draped
    void listOpenSeams();     // when sewing ends: those that are open now
    void measureOpenSeams();  // the listed ones again; those that have closed leave the list

    Behaviour behaviour_;
    double time_ = 0.0;

    // Per panel.
    std::vector<uint32_t> firstOf_;  // its first particle, or none
    std::vector<char> out_;          // whether it is left out
    std::vector<Put> put_;           // how it came to be where it is
    Placement positions_;            // at_, panel by panel, as it is handed out
    std::vector<Waiting> waiting_;
    // The first panel whose cloth folds with its own: cut from the same pleated panel, with the same pleats
    // and the same flat pattern, so that its particles' flat and worn places are those of one cloth.
    std::vector<uint32_t> foldsWith_;

    // Per particle.
    std::vector<Vec3> at_, before_, speed_;
    std::vector<double> lightness_;  // one over its mass; zero when it stands still: pinned, held or left out
    std::vector<double> own_;        // its lightness while it takes part and is not held
    std::vector<double> clearance_;  // how far the body was when this step began, if within reach
    // How far it keeps from the body: fromBody(), or further over the layers of a pressed pleat, which lie
    // between it and the body, by as far as they lie behind it and half the cloth's thickness.
    std::vector<double> offBody_;
    double offBodyMost_ = 0.0;
    std::vector<Vec3> stepFrom_;     // where it was when this step began
    std::vector<uint32_t> panelOf_;  // its panel
    std::vector<Vec2> flat_;         // where it is in its panel's flat pattern
    std::vector<Vec2> worn_;         // where it is in the pattern with its pressed pleats folded
    std::vector<char> hidden_;       // it is hidden in a pressed pleat
    std::vector<char> pressedUnder_; // it is folded under in a pleat
    std::vector<char> alone_;        // cloth against cloth passes it by (a stitch holds it, or its panel is left out)
    std::vector<uint8_t> draped_;    // one: it keeps its weight and friction while seams are drawn closed

    // What holds the particles together.
    std::vector<Link> edges_, folds_;
    std::vector<Hinge> hinges_;  // creases: where the cloth is pressed, which folds_ leaves out
    std::vector<Hidden> hiddenIn_;
    std::vector<Tie> edgeTies_, foldTies_;  // the edges and folds that reach a hidden particle
    // Where a pressed pleat's far side ends, the cloth is held against its face: each tie's `hidden` is a
    // place of shutAgainst_, whose `particle` is the one held there.
    std::vector<Tie> shutTies_;
    std::vector<Hidden> shutAgainst_;
    std::vector<Link> layeredFolds_;        // folds of cloth with a pressed pleat under it, which bend as its layers do
    // As it is shown: how far each particle stands out over the pressed layers under it (along its
    // triangles' normals), the triangles over pressed pleats, and which way each particle faces there.
    std::vector<std::uint8_t> pleated_;  // per panel: whether it has pleats
    // The layers folded under pleats where they are not sewn shut: each such point and the cloth over it with the
    // pleat shut, which it lies behind (keepBehind).
    std::vector<Layer> layers_;
    std::vector<double> lift_;
    std::vector<std::array<uint32_t, 3>> shownFaces_;
    std::vector<Vec3> facing_;
    std::vector<Thread> threads_;
    std::optional<Held> held_;

    // Cloth against cloth.
    double apart_ = 0.0;       // how far apart particles are kept
    double thickness_ = 0.0;   // how thick the cloth is (PanelMesh::thickness): its thickest panel's
    std::vector<Pair> close_;  // the pairs that could touch during this step
    // The search for them, kept from step to step: each particle's cell, the
    // first of each slot of the hashed table, the particles by slot, and the
    // last particle (plus one) whose search looked through each slot.
    std::vector<std::array<std::int64_t, 3>> cellOf_;
    std::vector<uint32_t> slotFirst_, bySlot_, lookedBy_;

    // The seams.
    bool seamsClosed_ = false;
    double drawnInAt_ = -1.0;  // when the last thread was drawn in; below zero while some still are
    std::vector<OpenSeam> open_;
};

} // namespace twintailor::sim
