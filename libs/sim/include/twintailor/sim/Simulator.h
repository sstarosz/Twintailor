#pragma once
// Cloth in motion: the meshes' particles fall under gravity, hold their
// shape, are pulled together along seams and rest on the body and the floor.
//
//   sim::ClothMesh mesh = sim::meshOf(doc, shapes);
//   sim::Simulator cloth(mesh, sim::arranged(doc, mesh));
//   cloth.step(environment);          // one sixtieth of a second later
//   cloth.positions()            // where every particle is now
//   cloth.lastStep().of(sim::StepPart::Search)  // how long that step's search took, in ms
//   cloth.watched(sim::Watched::PairsLookedAt)[panel][point]  // how many pairs of cloth near cloth that particle was in
//
// How a step is worked out is a solver's (src/xpbd/Solver.h).
//
//
// Lengths are cm, time is seconds, weight is grams.

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/core/SceneState.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/Step.h"

namespace twintailor::sim {

struct Environment;
namespace xpbd {
class Solver;
}

// What cloth has beside its places, without which it would slip as it is played on.
struct Going {
    // How fast each particle goes, in cm per second, panel by panel; none: at rest. Cloth that hangs still has speeds
    // too: what pulls and what holds it push a particle to and fro between sub-steps.
    std::vector<std::vector<Vec3>> speeds;
    // How much of its way out cloth that goes through cloth is moved, 1 at first: less and less while it does not come out.
    double eagerness = 1.0;  // of a panel through itself; the rest of what came of it:
    PushedOut pushedOut{};
    // The same, panel by panel, of a part of it that is known to be on the wrong side; none: 1.
    std::vector<double> eagernessOfParts{};
    // Panel by panel, the least of it that was ever found on the wrong side, in square cm; infinite: none was. And how many
    // times such a part was looked for in vain, was passed by since, and is still not looked for by several lines together.
    std::vector<double> leastOfParts{};
    std::array<int, 3> lookedForParts{};
    // Where each particle was when near cloth was last searched for, and how many cm round all of them: how far a particle may go in
    // a sub-step is known from that, and a tight seam goes as far as it may. None: it is searched for anew.
    std::vector<std::vector<SearchedFrom>> searchedAt{};
    double searchedWithin = 0.0;
    // Panel by panel, the particles that their room beside other cloth stopped last: they go on as fast as the cloth beside them.
    std::vector<std::vector<StoppedParticle>> stopped{};
    // Of each panel, the one that names those it goes on with, as they go through each other; none: it goes on alone.
    std::vector<std::optional<uint32_t>> goesWith{};
    // Panel by panel, where each particle was when the skin under the cloth was last looked for. Cloth rests on what was found
    // there: a tight skirt that finds it anew a little further on slips. None: it is looked for where the cloth is.
    std::vector<std::vector<Vec3>> skinFoundAt{};
};

class Simulator {
public:
    // With no cloth: a step does nothing, and there is nothing to tell.
    Simulator();
    // `start` runs parallel to mesh.panels, as sim::arranged() gives it.
    // Panels whose list is missing or the wrong length are left out.
    // Any thread may set `stop`, as for step(): it is soon over then too, and the cloth good for nothing but to be thrown away.
    Simulator(const ClothMesh& mesh,
              const Placement& start,
              const std::atomic<bool>* stop = nullptr);
    Simulator(const Simulator& other);
    Simulator& operator=(const Simulator& other);
    Simulator(Simulator&&) noexcept;
    Simulator& operator=(Simulator&&) noexcept;
    ~Simulator();

    bool empty() const { return m_solver == nullptr; }
    void clear();

    // A cloth draped before, back as it was (undo brings a drape back): its
    // particles where `positions` puts them, going on as `going` says, `time` seconds on. With
    // `sewn` its seams count as closed already; else they are drawn in again,
    // and the panels in `draped` (see draped()) keep their weight and friction
    // meanwhile. Sewn, and with no list given, all of it counts as draped; one
    // that a list leaves out never hung, and is sewn when it first takes part.
    static Simulator resumed(const ClothMesh& mesh,
                             const Placement& positions,
                             double time,
                             bool sewn,
                             const std::vector<uint32_t>& draped,
                             const Going& going = {});
    static Simulator resumed(const ClothMesh& mesh,
                             const Placement& positions,
                             double time,
                             bool sewn,
                             const Going& going = {});

    // The cloth carried over to a pattern that has changed, so that it stays
    // draped instead of starting again; seams closed there stay closed.
    // `mesh` and `arrangedNow` describe the pattern as it is now; `before` is
    // the cloth so far and `beforeMesh` the mesh it was made from. Each particle takes the place the same spot of
    // its panel had before (panels are matched by id, spots by the panel's own
    // flat coordinates measured from its anchor). A sewn edge or a crease that the change moved in the panel
    // keeps its place in the drape, and the cloth between shares the new width. Cloth beyond a free edge
    // goes on from the nearest cloth there was, and a new panel starts where it is arranged. Panels listed in `moved` were carried through space: their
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
    static Simulator continued(const ClothMesh& mesh,
                               const Placement& arrangedNow,
                               const Simulator& before,
                               const ClothMesh& beforeMesh,
                               const std::vector<Moved>& moved = {});

    // Holds a particle where it is now, for good; a hand that has hold of it
    // lets go. `panel` indexes the mesh's panels.
    void pin(uint32_t panel,
             uint32_t point);

    // Takes hold of a particle and leads it to `to`, as a hand pulling the
    // cloth: it goes there at no more than 3 m a second, and the cloth follows.
    // The cloth under the hand, a few centimetres round the particle, is led
    // through other cloth while it is held: so cloth that lies on the wrong
    // side of other cloth is brought back. Let go, it keeps clear of cloth.
    // One particle at a time; holding another lets go of the first. `panel`
    // indexes the mesh's panels; a particle that is not there is ignored, and
    // so is a place that is no number.
    void hold(uint32_t panel,
              uint32_t point,
              Vec3 to);
    void letGo();
    bool holding() const;

    // Which panels take no part, by their index in the mesh, and which are frozen; all the others
    // move. A panel left out stays exactly where it is: it does not move,
    // nothing touches it and its seams hold nothing. Taken back, it carries on
    // from there, and its seams are drawn closed again where they are open. A new cloth leaves
    // none out. A hold on a panel that is left out ends.
    // A frozen panel stands still in the same way, but other cloth rests on it and hangs from its seams.
    // `stop` is as for step().
    void leaveOut(const std::vector<uint32_t>& panels,
                  const std::vector<uint32_t>& frozen = {},
                  const std::atomic<bool>* stop = nullptr);

    // Moves time on by a sixtieth of a second. A panel that was put under the
    // floor (arranged, carried or brought back there) is first lifted as a
    // whole, at rest, to stand on it, unless some of it is pinned or held.
    // Cloth under the floor, or carried or brought back into the body, is put
    // outside without gaining speed from it. A panel arranged inside the body
    // is pushed out as it falls.
    // Any thread may set `stop`: the step is soon over then, half done, and the cloth good for nothing but to be thrown away.
    void step(const Environment& environment,
              const std::atomic<bool>* stop = nullptr);

    // Where the cloth is, and what it goes on with. resumed() takes both back.
    const Placement& positions() const;
    void going(Going& into) const;
    double time() const;
    // How fast the fastest particle went over the last step, in cm per second, from where it was to where
    // it is: near zero once the cloth has come to rest.
    double fastest() const;
    // Whether the seams are still closing. Pieces sewn to
    // each other that are not draped yet are held up where they were arranged
    // until their threads are drawn in; all other cloth has its weight. Sewing
    // ends when every stitch has closed, or a few seconds after its thread was
    // drawn in if one cannot close (the pieces do not fit).
    bool sewing() const;
    // The panels, by their index in the mesh, whose cloth is draped: it took
    // part when a sewing ended. Draped cloth keeps its weight and friction,
    // also while a new seam is drawn closed; continued() carries it over.
    std::vector<uint32_t> draped() const;
    bool isDraped(uint32_t panel) const;  // whether it is one of them
    // The seams that could not close: those wider than joinedWithin (Mesh.h) when
    // sewing gave up on them, each listed for as long as it stays that wide
    // (it can close later: its threads keep pulling). Empty while sewing.
    // Seams are drawn in, and listed, anew by continued() and when a panel is
    // taken back into the cloth.
    const std::vector<OpenSeam>& openSeams() const;
    // False if any position has stopped being a number.
    bool sound() const;
    // How many sub-steps the next step is cut into: 30 for cloth at 2 cm (defaultParticleDistance), and more for
    // finer cloth, in proportion, up to 960. The finest panel sets them while seams close and while cloth goes
    // through cloth; else the distance of most of the cloth does.
    int substeps() const;
    // How long the latest step took, part by part, on the clock. All zero before the first.
    const StepTimes& lastStep() const;
    // What the latest step tells of each panel's particles, as positions() has them; empty for Nothing.
    std::vector<std::vector<float>> watched(Watched what) const;

private:
    // A panel with no cloth just now, with the mesh and the places it had when
    // it last had some: continued() carries it over from these.
    struct Waiting {
        PanelMesh mesh;
        std::vector<Vec3> at;
        bool draped = false;
    };

    explicit Simulator(std::unique_ptr<xpbd::Solver> solver);
    // continued() for the mesh this cloth was made of, its panels only carried through space.
    Simulator carried(const ClothMesh& mesh,
                      const std::vector<Moved>& moved) const;

    std::unique_ptr<xpbd::Solver> m_solver;  // none while there is no cloth
    std::vector<Waiting> m_waiting;
};

}  // namespace twintailor::sim
