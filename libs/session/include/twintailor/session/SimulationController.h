#pragma once
// Every function here is for the thread that owns it. With
// Threading::OneStepPerAdvance nothing runs in the background: advance()
// takes one step, so the motion repeats exactly, frame for frame.

#include <array>
#include <condition_variable>
#include <cstddef>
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
    std::uint64_t version = 0;                               // goes up with every piece of news
    std::uint64_t cloth = 0;                                 // goes up with every setState() and clear()
    std::shared_ptr<const sim::State> state = sim::noState;  // never null, and never changed while it is held
    std::vector<sim::OpenSeam> open;                         // the seams that could not close (sim::Simulator::openSeams)
    bool failed = false;      // the cloth was cleared: it stopped being numbers (should never happen), or an error stopped it
    std::string problem;      // that error's words, if it was one (out of memory)
    sim::StepTimes step;      // how long the latest step took to work out, part by part
    std::uint64_t steps = 0;  // goes up with every step, of any cloth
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

    // The pattern as it is now, and where it is arranged (sim::Simulator::setModel): before the first step the
    // cloth starts there, later it is carried over, and the panels in `moved` go where they were carried, drape and all. One with nothing in
    // `moved` that the cloth has not taken yet when the next comes is left out: the next one carries the cloth over from
    // where it is, so a drag does not leave the cloth working through every pattern it passed.
    void setModel(std::shared_ptr<const sim::ClothMesh> mesh,
                  sim::Placement arranged,
                  std::vector<sim::Moved> moved = {});
    // The cloth as it was at another moment (undo, redo, a file just opened), also where there is none now.
    void setState(std::shared_ptr<const sim::State> state);
    // No cloth any more: the next setModel() starts a new one where it is arranged.
    void clear();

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

    // ---- Results and diagnostics ----

    // Copies the latest news into `into` if it is newer than what `into`
    // holds; returns whether it did. News of a cloth from before the latest
    // setState() or clear(), still on its way, is never handed out.
    bool fetch(ClothNews& into);
    // What the news tells of each particle from now on (sim::Watched), of this cloth and every later one. At once, of
    // the latest step, also while the cloth is paused.
    void setWatched(sim::Watched watched);

private:
    // What is handed to the cloth: its work, and whether it is a setModel(), which
    // one with nothing moved a later setModel() can stand in for.
    enum class Kind : uint8_t { Other, Model, ModelMoving };
    struct Change {
        std::function<void()> work;
        Kind kind = Kind::Other;
    };
    struct Held {
        std::uint32_t panel, point;
        Vec3 to;
    };

    // ---- Simulation lifecycle ----

    // The simulator was given other cloth: holds on to `held`, and tells of it.
    void goOn(std::optional<Held> held = std::nullopt);
    void fail(const char* why);  // no cloth any more, and the news says why

    // ---- Execution control ----

    void hand(std::function<void()> work,
              Kind kind = Kind::Other);  // runs it at once, or on the cloth's thread before its next step
    // Runs what touches the cloth. An error in it must not leave the cloth's
    // thread, which would end the program: the cloth is cleared and the news says why.
    template <class Work>
    void carryOut(const Work& work);
    bool stepOnce();
    void restIfStill(const std::shared_ptr<const sim::State>& now);
    void wake();
    void work();

    // ---- Scene interaction ----

    void leaveThemOut();

    // ---- Results and diagnostics ----

    std::shared_ptr<const sim::State> newState();
    void publish(std::shared_ptr<const sim::State> state);

    const Threading m_threading;
    std::uint64_t m_asked = 0;  // which cloth was asked for last: as ClothNews::cloth

    // The cloth's own things: touched only by whoever runs the cloth.
    sim::Simulator m_simulator;
    sim::Environment m_environment;
    sim::Watched m_watched = sim::Watched::Nothing;
    std::vector<PanelId> m_leftOut, m_frozen;
    std::optional<Held> m_held;
    bool m_failed = false;
    bool m_resting = false;
    int m_stepsOfSecond = 0;                        // steps since m_secondAgo
    std::string m_problem;                          // the error that failed it
    std::uint64_t m_steps = 0;                      // ClothNews::steps
    std::shared_ptr<const sim::State> m_secondAgo;  // the cloth when the second being looked through began; none: none has
    std::uint64_t m_made = 0;                       // which of the asked cloths this is
    // Written in turn: one is the latest news, one is being looked at, one is m_secondAgo, and one is free. One that undo keeps
    // is replaced.
    std::array<std::shared_ptr<sim::State>, 4> m_states;
    std::size_t m_nextState = 0;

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
