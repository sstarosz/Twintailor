#pragma once
// The only background thread of the program: it takes requests in the order they were made, builds the scene, steps the
// cloth and publishes what came of it. The window's thread never waits for it.
//
//   SimulationController controller;
//   controller.submit({generation, ApplyDocument{source}});
//   controller.submit({generation, Playback::Playing});
//   const cloth::Shared<SimulationSnapshot> latest = controller.latest();  // null before the first one

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "twintailor/cloth/BuildScene.h"
#include "twintailor/cloth/SimulationWorld.h"

namespace twintailor::session {

// Every change, reset, undo, redo and opened file advances it. What is published says which one it is of.
using Generation = std::uint64_t;

struct ApplyDocument {
    cloth::SceneSource source;
};
// The cloth as it was (null: as it is arranged), on the scene of `source`.
struct Restore {
    cloth::SceneSource source;
    cloth::Shared<cloth::ClothSnapshot> cloth;
};
struct ResetAll {};
struct ResetPanels {
    std::vector<PanelId> panels;
};
struct BeginGrab {
    cloth::Grab grab;
};
struct MoveGrab {
    Vec3 target;
};
struct EndGrab {};
enum class Playback : std::uint8_t { Paused, Playing };
// So many steps, and paused after them.
struct Advance {
    int steps = 1;
};
// What the cloth is stepped with: the solver's numbers, and the weight and the air of the world. Not a part of a garment.
struct SimulationSettings {
    cloth::SolverSettings solver;
    double gravity = 981.0_cm_per_s2;  // downward
    cloth::Air air;
    friend bool operator==(const SimulationSettings&,
                           const SimulationSettings&) = default;
};
using Action =
    std::variant<ApplyDocument, Restore, ResetAll, ResetPanels, BeginGrab, MoveGrab, EndGrab, Playback, Advance, SimulationSettings>;

struct Request {
    Generation generation = 0;
    Action action;
};

enum class Activity : std::uint8_t { Empty, Paused, Running, Resting, Failed };

struct SimulationSnapshot {
    Generation generation = 0;
    Activity activity = Activity::Empty;
    cloth::Shared<cloth::ClothSnapshot> cloth;  // null: there is none
    cloth::Diagnostics diagnostics;             // of the latest step
    std::uint64_t steps = 0;
    std::optional<std::string> problem;
};

struct SleepSettings {
    double displacement = 0.05_cm;      // the cloth rests when no particle moved further than this ...
    double observationSeconds = 1.0_s;  // ... in this long
};

class SimulationController {
public:
    SimulationController();
    ~SimulationController();
    SimulationController(const SimulationController&) = delete;
    SimulationController& operator=(const SimulationController&) = delete;

    void submit(Request request);

    // The collider being built for a request up to `upTo`, or one that has yet to begin, is given up: its request changes
    // nothing. Returns at once. A mesh is never given up: stopped at every move of a drag, none would ever be finished.
    void cancelColliderBuild(Generation upTo);
    cloth::Shared<SimulationSnapshot> latest() const { return m_latest.load(); }
    // From 0 to 1; none while no collider is being built.
    std::optional<double> colliderProgress() const {
        return m_progress.buildingCollider ? std::optional<double>(m_progress.collider.done) : std::nullopt;
    }

private:
    void run(const std::stop_token& stop);
    // Of ApplyDocument requests next to each other only the newest stays, and of MoveGrab requests too. Nothing moves past
    // another request, and nothing changes its order.
    static std::deque<Request> coalesced(std::deque<Request> drained);
    void apply(Request request);
    void rebuild(const cloth::SceneSource& source,
                 const cloth::Shared<cloth::ClothSnapshot>* restored);
    bool shouldAdvance() const;
    void advance();
    void wake();  // something physical changed: a cloth that rested moves again
    void publish();

    cloth::SimulationWorld m_world;
    cloth::SceneSource m_source;  // what the world's scene was built from
    SimulationSettings m_settings;
    int m_stepsLeft = 0;  // of an Advance
    SleepSettings m_sleep;
    Playback m_playback = Playback::Paused;
    Generation m_generation = 0;
    cloth::Diagnostics m_diagnostics;
    std::uint64_t m_steps = 0;
    std::optional<std::string> m_problem;
    bool m_resting = false;
    double m_observedSeconds = 0.0_s;
    double m_movedWhileObserved = 0.0_cm;
    cloth::Shared<cloth::ClothSnapshot> m_published;  // null: the cloth changed since it was published

    // Shared with the window's thread. m_mutex guards the queue and the two below it.
    std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::deque<Request> m_queue;
    std::stop_source m_buildStop;  // of the build that runs
    Generation m_cancelledUpTo = 0;
    cloth::BuildProgress m_progress;
    std::atomic<cloth::Shared<SimulationSnapshot>> m_latest;
    std::jthread m_worker;  // started last, joined first
};

}  // namespace twintailor::session
