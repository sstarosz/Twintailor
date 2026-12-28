#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/Environment.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <future>
#include <utility>

namespace twintailor::session {

SimulationController::SimulationController(Threading threading) : m_threading(threading) {
    if (m_threading == Threading::OwnThread) {
        m_thread = std::thread([this] { work(); });
    }
}

SimulationController::~SimulationController() {
    if (m_threading != Threading::OwnThread) {
        return;
    }
    {
        const std::scoped_lock hold(m_lock);
        m_quit = true;
    }
    m_news.notify_all();
    m_thread.join();
}

// ---- Simulation lifecycle ------------------------------------------------------------------------------------------

// TODO: Play begins late on a fine mesh. The cloth and its first step were made ready while the artist was still
// drawing; that is switched off until the simulator is given its model and its state apart.
void SimulationController::start(std::shared_ptr<const sim::ClothMesh> mesh,
                                 sim::Placement arranged,
                                 sim::Environment environment) {
    m_exists = true;
    hand([this, asked = ++m_asked, mesh = std::move(mesh), arranged = std::move(arranged), environment = std::move(environment)]() mutable {
        m_made = asked;
        m_environment = std::move(environment);
        sim::Simulator cloth(*mesh, arranged);
        take(std::move(cloth), std::move(mesh));
    });
}

void SimulationController::resume(std::shared_ptr<const sim::ClothMesh> mesh,
                                  sim::Placement positions,
                                  double time,
                                  bool sewing,
                                  sim::Environment environment,
                                  std::optional<std::vector<std::uint32_t>> draped,
                                  sim::Going going) {
    m_exists = true;
    hand([this, asked = ++m_asked, mesh = std::move(mesh), positions = std::move(positions), time, sewing,
          environment = std::move(environment), draped = std::move(draped), going = std::move(going)]() mutable {
        m_made = asked;
        m_environment = std::move(environment);
        sim::Simulator cloth = draped ? sim::Simulator::resumed(*mesh, positions, time, !sewing, *draped, going)
                                      : sim::Simulator::resumed(*mesh, positions, time, !sewing, going);
        take(std::move(cloth), std::move(mesh));
    });
}

void SimulationController::restore(std::shared_ptr<const sim::ClothMesh> mesh,
                                   sim::Placement positions,
                                   double time,
                                   bool sewing,
                                   std::optional<std::vector<std::uint32_t>> draped,
                                   sim::Going going) {
    hand([this, asked = ++m_asked, mesh = std::move(mesh), positions = std::move(positions), time, sewing, draped = std::move(draped),
          going = std::move(going)]() mutable {
        m_made = asked;
        if (m_simulator.empty()) {
            publish();  // it failed before this was taken: told of under the new number, or never heard
            return;
        }
        sim::Simulator cloth = draped ? sim::Simulator::resumed(*mesh, positions, time, !sewing, *draped, going)
                                      : sim::Simulator::resumed(*mesh, positions, time, !sewing, going);
        take(std::move(cloth), std::move(mesh));
    });
}

void SimulationController::follow(std::shared_ptr<const sim::ClothMesh> mesh,
                                  sim::Placement arranged,
                                  std::vector<sim::Moved> moved) {
    const Kind kind = moved.empty() ? Kind::Follow : Kind::FollowMoving;
    hand(
        [this, mesh = std::move(mesh), arranged = std::move(arranged), moved = std::move(moved)]() mutable {
            if (m_simulator.empty()) {
                return;
            }
            // The same mesh, its panels only carried: the same particle can be held still.
            const std::optional<Held> held = mesh == m_mesh ? m_held : std::nullopt;
            sim::Simulator cloth = sim::Simulator::continued(*mesh, arranged, m_simulator, *m_mesh, moved);
            take(std::move(cloth), std::move(mesh), held);
        },
        kind);
}

void SimulationController::stop() {
    m_exists = false;
    hand([this, asked = ++m_asked] {
        m_made = asked;
        forget();
        m_failed = false;  // said, if it had: this is news of there being no cloth
        m_problem.clear();
        publish();
    });
}

void SimulationController::take(sim::Simulator cloth,
                                std::shared_ptr<const sim::ClothMesh> mesh,
                                std::optional<Held> held) {
    m_simulator = std::move(cloth);
    m_mesh = std::move(mesh);
    m_held = held;
    if (m_held) {
        m_simulator.hold(m_held->panel, m_held->point, m_held->to);
    }
    leaveThemOut();
    m_failed = false;
    m_problem.clear();
    publish();
}

void SimulationController::forget() {
    m_simulator.clear();
    m_mesh.reset();
    m_held.reset();
}

// It must not fail: it is how a failure on the cloth's thread is told.
void SimulationController::drop(const char* why) {
    forget();
    m_failed = true;
    try {
        m_problem = why;
        publish();  // with no cloth, nothing large is copied
    } catch (const std::exception&) {
        m_problem = "out of memory";  // short enough for a string to hold without asking for any
        publish();
    }
}

// ---- Execution control ---------------------------------------------------------------------------------------------

void SimulationController::play() {
    {
        const std::scoped_lock hold(m_lock);
        if (m_running) {
            return;
        }
        m_running = true;
    }
    hand([] {});  // wakes a cloth that rests
}

void SimulationController::pause() {
    const std::scoped_lock hold(m_lock);
    m_running = false;
}

void SimulationController::advance() {
    if (m_threading == Threading::OwnThread) {
        return;
    }
    bool running = false;
    {
        const std::scoped_lock hold(m_lock);
        running = m_running;
    }
    if (running || m_held) {
        stepOnce();  // a held cloth runs, told to or not
    }
}

void SimulationController::waitForChanges() {
    if (m_threading == Threading::OneStepPerAdvance) {
        return;  // taken as they were handed over
    }
    // Changes are taken in the order they came: when this one runs, so has all before it.
    const auto taken = std::make_shared<std::promise<void>>();
    const std::future<void> done = taken->get_future();
    hand([taken] { taken->set_value(); });
    done.wait();
}

template <class Work>
void SimulationController::carryOut(const Work& work) {
    try {
        work();
    } catch (const std::exception& problem) {
        drop(problem.what());
    }
}

// Whatever is handed to the cloth may set it moving: it is stepped again.
void SimulationController::hand(std::function<void()> work,
                                Kind kind) {
    if (m_threading == Threading::OneStepPerAdvance) {
        wake();
        carryOut(work);
        return;
    }
    {
        const std::scoped_lock hold(m_lock);
        m_changes.push_back({[this, work = std::move(work)] {
                                 wake();
                                 work();
                             },
                             kind});
    }
    m_news.notify_all();
}

void SimulationController::wake() {
    m_resting = false;
    m_knowsSecondAgo = false;
    m_stepsOfSecond = 0;
}

// After a step: the cloth rests when a second of steps ends with none of it further than stillWithin from
// where it began. Where it is in between does not count: a hem that twitches and comes back is still.
void SimulationController::restIfStill() {
    if (m_simulator.sewing() || m_held) {
        wake();
        return;
    }
    if (++m_stepsOfSecond < 60 && m_knowsSecondAgo) {
        return;
    }
    const sim::Placement& now = m_simulator.positions();
    bool still = m_knowsSecondAgo && m_stepsOfSecond >= 60 && m_secondAgo.size() == now.size();
    for (std::size_t panel = 0; still && panel < now.size(); ++panel) {
        still = m_secondAgo[panel].size() == now[panel].size();
        for (std::size_t i = 0; still && i < now[panel].size(); ++i) {
            still = length(now[panel][i] - m_secondAgo[panel][i]) <= stillWithin;
        }
    }
    m_resting = still;
    m_secondAgo = now;
    m_knowsSecondAgo = true;
    m_stepsOfSecond = 0;
}

// A cloth that rests is not stepped: nothing is worked out and nothing told until it is woken.
bool SimulationController::stepOnce() {
    if (m_simulator.empty()) {
        return false;
    }
    if (m_resting) {
        return true;
    }
    carryOut([this] {
        m_simulator.step(m_environment);
        ++m_steps;
        if (!m_simulator.sound()) {
            drop("");  // failed, with no error's words
            return;
        }
        restIfStill();
        publish();
    });
    return true;
}

// The cloth's thread: take what the interface handed over, then a step, at
// most sixty of them a second so that the cloth's time keeps pace with the
// clock. A held cloth runs, told to or not, so that a paused cloth moves as
// soon as it is taken hold of. What is handed over between two steps is taken
// at once, but the next step still waits its turn: a hand that moves every
// few milliseconds must not make the cloth run ahead of the clock (#107).
void SimulationController::work() {
    auto next = std::chrono::steady_clock::now();
    while (true) {
        std::vector<Change> changes;
        bool running = false;
        {
            std::unique_lock<std::mutex> hold(m_lock);
            m_news.wait(hold, [&] { return m_quit || !m_changes.empty() || m_running || m_held; });
            if (m_quit) {
                return;
            }
            changes.swap(m_changes);
            running = m_running;
        }
        for (std::size_t i = 0; i < changes.size(); ++i) {
            const Kind after = i + 1 < changes.size() ? changes[i + 1].kind : Kind::Other;
            if (changes[i].kind == Kind::Follow && (after == Kind::Follow || after == Kind::FollowMoving)) {
                continue;  // it carries the cloth on from here
            }
            carryOut(changes[i].work);
        }
        running = running || m_held;
        if (!running) {
            next = std::chrono::steady_clock::now();  // started again, the first step comes at once
            continue;
        }
        if (std::chrono::steady_clock::now() < next) {
            std::unique_lock<std::mutex> hold(m_lock);
            // Something handed over first: it is taken, and the step waits on.
            // Otherwise the step is due (or as near as the clock's waits get).
            if (m_news.wait_until(hold, next, [&] { return m_quit || !m_changes.empty(); })) {
                continue;
            }
        }
        if (!stepOnce()) {
            // Nothing to step yet: wait for a change instead of spinning.
            std::unique_lock<std::mutex> hold(m_lock);
            m_news.wait_for(hold, std::chrono::milliseconds(5), [&] { return m_quit || !m_changes.empty(); });
            next = std::chrono::steady_clock::now();
            continue;
        }
        next += std::chrono::microseconds(16667);
        const auto now = std::chrono::steady_clock::now();
        if (next < now) {
            next = now;  // running behind: no catching up, just carry on
        }
    }
}

// ---- Scene interaction ---------------------------------------------------------------------------------------------

void SimulationController::hold(std::uint32_t panel,
                                std::uint32_t point,
                                Vec3 to) {
    hand([this, panel, point, to] {
        if (m_simulator.empty()) {
            return;
        }
        m_held = Held{panel, point, to};
        m_simulator.hold(panel, point, to);
    });
}

void SimulationController::letGo() {
    hand([this] {
        m_held.reset();
        m_simulator.letGo();
    });
}

void SimulationController::leaveOut(std::vector<PanelId> panels,
                                    std::vector<PanelId> frozen) {
    hand([this, panels = std::move(panels), frozen = std::move(frozen)]() mutable {
        m_leftOut = std::move(panels);
        m_frozen = std::move(frozen);
        if (m_simulator.empty()) {
            return;
        }
        leaveThemOut();
        if (!m_simulator.holding()) {
            m_held.reset();
        }
        publish();
    });
}

// Tells the simulator which of the mesh's panels take no part, and which are frozen.
void SimulationController::leaveThemOut() {
    const auto inMesh = [&mesh = *m_mesh](const std::vector<PanelId>& panels) {
        std::vector<std::uint32_t> found;
        for (std::size_t i = 0; i < mesh.panels.size(); ++i) {
            if (std::ranges::contains(panels, mesh.panels[i].panel)) {
                found.push_back(static_cast<std::uint32_t>(i));
            }
        }
        return found;
    };
    m_simulator.leaveOut(inMesh(m_leftOut), inMesh(m_frozen));
}

void SimulationController::setEnvironment(sim::Environment environment) {
    hand([this, environment = std::move(environment)]() mutable { m_environment = std::move(environment); });
}

// ---- Results and diagnostics ---------------------------------------------------------------------------------------

bool SimulationController::fetch(ClothNews& into) {
    const std::scoped_lock hold(m_lock);
    if (m_latest.version == into.version || m_latest.cloth != m_asked) {
        return false;
    }
    into = m_latest;
    return true;
}

void SimulationController::setWatched(sim::Watched watched) {
    hand([this, watched] {
        m_watched = watched;
        publish();  // of the latest step: the cloth may be paused
    });
}

void SimulationController::tell(ClothNews& into) const {
    into.positions = m_simulator.positions();
    m_simulator.going(into.going);
    into.time = m_simulator.time();
    into.sewing = m_simulator.sewing();
    into.draped.clear();
    for (uint32_t panel = 0; panel < into.positions.size(); ++panel) {
        if (m_simulator.isDraped(panel)) {
            into.draped.push_back(panel);
        }
    }
    into.step = m_simulator.lastStep();
    into.watching = m_watched;
    into.watched = m_simulator.watched(m_watched);
    into.open = m_simulator.openSeams();
}

// Tells the interface where everything is now.
void SimulationController::publish() {
    const std::scoped_lock hold(m_lock);
    const std::uint64_t version = m_latest.version + 1;
    m_latest.cloth = 0;  // of no cloth, so not handed out, until all of it is here: copying may fail
    if (m_simulator.empty()) {
        m_latest = {};
    } else {
        m_latest.mesh = m_mesh;
        tell(m_latest);
    }
    m_latest.failed = m_failed;
    m_latest.problem = m_problem;
    m_latest.steps = m_steps;
    m_latest.resting = m_resting && !m_simulator.empty();
    m_latest.cloth = m_made;
    m_latest.version = version;
}

}  // namespace twintailor::session
