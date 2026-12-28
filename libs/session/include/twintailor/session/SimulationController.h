#pragma once
// Every function here is for the thread that owns it. With
// Threading::OneStepPerAdvance nothing runs in the background: advance()
// takes one step, so the motion repeats exactly, frame for frame.

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "twintailor/session/Threading.h"
#include "twintailor/sim/Environment.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/core/Units.h"

namespace twintailor::session {

// What is told of the cloth (SimulationController::fetch).
struct ClothNews {
    std::uint64_t version = 0;                   // goes up with every piece of news
    std::uint64_t cloth = 0;                     // goes up with every start(), resume(), restore() and stop()
    std::shared_ptr<const sim::ClothMesh> mesh;  // what the positions are positions of; empty when there is no cloth
    sim::Placement positions;
    sim::Going going;     // what it goes on with (sim::Simulator::going)
    double time = 0.0_s;  // cloth time so far
    bool sewing = false;
    std::vector<std::uint32_t> draped;  // the mesh's panels whose cloth is draped (sim::Simulator::draped)
    std::vector<sim::OpenSeam> open;    // the seams that could not close (sim::Simulator::openSeams)
    bool failed = false;                // the cloth was dropped: it stopped being numbers (should never happen), or an error stopped it
    std::string problem;                // that error's words, if it was one (out of memory)
    sim::StepTimes step;                // how long the latest step took to work out, part by part
    std::uint64_t steps = 0;            // goes up with every step, of any cloth
    sim::Watched watching = sim::Watched::Nothing;  // as set by SimulationController::setWatched
    std::vector<std::vector<float>> watched;        // and what the latest step tells of it (sim::Simulator::watched); empty when nothing
    // The cloth hangs still, and no step is worked out for it until something is handed to it: through a
    // second none of it ended further than SimulationController::stillWithin from where it was. Never while seams are
    // drawn shut or the cloth is held.
    bool resting = false;
};

class SimulationController {
public:
    explicit SimulationController(Threading threading = Threading::OwnThread);
    ~SimulationController();
    SimulationController(const SimulationController&) = delete;
    SimulationController& operator=(const SimulationController&) = delete;

    // ---- Simulation lifecycle ----

    // A new cloth, starting where it is arranged.
    void start(std::shared_ptr<const sim::ClothMesh> mesh,
               sim::Placement arranged,
               sim::Environment environment);
    // A new cloth that is one draped before, as restore() puts it back: where
    // there is no cloth to put it back into.
    void resume(std::shared_ptr<const sim::ClothMesh> mesh,
                sim::Placement positions,
                double time,
                bool sewing,
                sim::Environment environment,
                std::optional<std::vector<std::uint32_t>> draped = std::nullopt,
                sim::Going going = {});
    // The cloth as it was before (undo and redo): `positions` on `mesh`,
    // `time` seconds on; `sewing`, `draped` and `going` (ClothNews) as they were then.
    void restore(std::shared_ptr<const sim::ClothMesh> mesh,
                 sim::Placement positions,
                 double time,
                 bool sewing,
                 std::optional<std::vector<std::uint32_t>> draped = std::nullopt,
                 sim::Going going = {});
    // The pattern changed, or panels were carried through space: the cloth is
    // carried over to the new mesh and stays draped; the panels in `moved` go
    // where they were carried, drape and all. One with nothing in `moved` that
    // the cloth has not taken yet when the next follow() comes is left out:
    // the next one carries the cloth over from where it is, so a drag does not
    // leave the cloth working through every pattern it passed.
    void follow(std::shared_ptr<const sim::ClothMesh> mesh,
                sim::Placement arranged,
                std::vector<sim::Moved> moved);
    // Forgets the cloth.
    void stop();
    bool exists() const { return m_exists; }

    // ---- Execution control ----

    // Lets time pass; a cloth that rests is stepped again.
    void play();
    // The cloth stands still, unless a particle is held.
    void pause();
    // cm: cloth that ends a second no further than this from where it began it rests (ClothNews::resting).
    static constexpr double stillWithin = 0.05;
    // With Threading::OneStepPerAdvance: one step, if playing. Otherwise nothing.
    void advance();
    // Waits until the cloth has taken everything handed to it, so that fetch()
    // hands out news of it. It does not wait for a step.
    void waitForChanges();

    // ---- Scene interaction ----

    // Takes hold of a particle and leads it to `to` (see sim::Simulator::hold);
    // called again, leads it somewhere else. A new mesh ends the hold. While
    // it is held the cloth runs, also while paused.
    void hold(std::uint32_t panel,
              std::uint32_t point,
              Vec3 to);
    void letGo();
    // The panels that take no part and those that are frozen (see sim::Simulator::leaveOut); the others move.
    // Kept for every cloth from now on, until told otherwise.
    void leaveOut(std::vector<PanelId> panels,
                  std::vector<PanelId> frozen = {});
    void setEnvironment(sim::Environment environment);

    // ---- Performance optimization ----

    // Makes ready, in the background, the cloth that start() would make of these and the first step it would take, so
    // that it moves at once. Nothing with Threading::OneStepPerAdvance, and nothing while there is a cloth.
    void prepare(std::shared_ptr<const sim::ClothMesh> mesh,
                 sim::Placement arranged,
                 sim::Environment environment);
    // start() will be told something else: what is made ready is thrown away, and left if it is not done, so that nothing waits for it.
    void callOff();

    // ---- Results and diagnostics ----

    // Copies the latest news into `into` if it is newer than what `into`
    // holds; returns whether it did. News of a cloth from before the latest
    // start(), resume(), restore() or stop(), still on its way, is never handed out.
    bool fetch(ClothNews& into);
    // What the news tells of each particle from now on (sim::Watched), of this cloth and every later one. At once, of
    // the latest step, also while the cloth is paused.
    void setWatched(sim::Watched watched);

private:
    // What is handed to the cloth: its work, and whether it is a follow(), which
    // one with nothing moved a later follow() can stand in for.
    enum class Kind : uint8_t { Other, Follow, FollowMoving };
    struct Change {
        std::function<void()> work;
        Kind kind = Kind::Other;
    };
    struct Held {
        std::uint32_t panel, point;
        Vec3 to;
    };
    // Of a cloth that has taken its first step before it was to: where it started, and what is told of it until that step is due.
    struct Ahead {
        sim::Placement arranged;
        ClothNews told;
    };
    struct Ready {  // prepare()'s
        std::shared_ptr<const sim::ClothMesh> mesh;
        sim::Environment environment;
        sim::Simulator cloth;
        Ahead ahead;
    };

    // ---- Simulation lifecycle ----

    // Takes `cloth` on `mesh` as the cloth there is, holding on to `held`, and tells of it.
    void take(sim::Simulator cloth,
              std::shared_ptr<const sim::ClothMesh> mesh,
              std::optional<Held> held = std::nullopt,
              std::optional<Ahead> ahead = std::nullopt);
    void forget();  // no cloth, no mesh, nothing held
    void drop(const char* why);

    // ---- Execution control ----

    void hand(std::function<void()> work,
              Kind kind = Kind::Other);  // runs it at once, or on the cloth's thread before its next step
    // Runs what touches the cloth. An error in it must not leave the cloth's
    // thread, which would end the program: the cloth is dropped and the news says why.
    template <class Work>
    void carryOut(const Work& work);
    bool stepOnce();
    void restIfStill();
    void wake();
    void work();

    // ---- Scene interaction ----

    void leaveThemOut(sim::Simulator& cloth,
                      const sim::ClothMesh& mesh,
                      const std::atomic<bool>* stop = nullptr) const;

    // ---- Performance optimization ----

    void stepBack();

    // ---- Results and diagnostics ----

    void publish();
    void tell(ClothNews& into,
              const sim::Simulator& cloth) const;

    const Threading m_threading;
    bool m_exists = false;
    std::uint64_t m_asked = 0;                       // which cloth was asked for last: counted by start(), resume(), restore() and stop()
    std::shared_ptr<std::atomic<bool>> m_calledOff;  // whether the latest prepare() is

    // The cloth's own things: touched only by whoever runs the cloth.
    std::optional<sim::Simulator> m_cloth;
    std::optional<Ahead> m_ahead;  // of m_cloth, until its first step or until something else is to happen to it first
    std::optional<Ready> m_ready;
    std::shared_ptr<const sim::ClothMesh> m_mesh;
    sim::Environment m_environment;
    sim::Watched m_watched = sim::Watched::Nothing;
    std::vector<PanelId> m_leftOut, m_frozen;
    std::optional<Held> m_held;
    bool m_failed = false;
    bool m_resting = false;
    int m_stepsOfSecond = 0;        // steps since m_secondAgo
    std::string m_problem;          // the error that failed it
    std::uint64_t m_steps = 0;      // ClothNews::steps
    sim::Placement m_secondAgo;     // where the cloth was when the second being looked through began
    bool m_knowsSecondAgo = false;  // whether one has: m_secondAgo keeps its memory where not
    std::uint64_t m_made = 0;       // which of the asked cloths this is

    // Shared between the two threads, under the lock.
    std::mutex m_lock;
    std::condition_variable m_news;
    std::vector<Change> m_changes;
    bool m_running = false;
    bool m_quit = false;
    ClothNews m_latest;
    std::thread m_thread;
};

}  // namespace twintailor::session
