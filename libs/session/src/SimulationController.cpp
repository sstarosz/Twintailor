#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/Environment.h"

#include <algorithm>
#include <atomic>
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

// TODO: a cloth being made cannot be called off: Play, another pattern and closing the program wait for it.
void SimulationController::setModel(std::shared_ptr<const sim::ClothMesh> mesh,
                                    sim::Placement arranged,
                                    std::vector<sim::Moved> moved) {
    const Kind kind = moved.empty() ? Kind::Model : Kind::ModelMoving;
    hand(
        [this, mesh = std::move(mesh), arranged = std::move(arranged), moved = std::move(moved)]() mutable {
            if (m_failed) {
                return;  // the interface has yet to hear of it, and clears it then
            }
            // The same mesh, its panels only carried: the same particle can be held still.
            const std::optional<Held> held = mesh == m_simulator.mesh() ? m_held : std::nullopt;
            m_simulator.setModel(std::move(mesh), arranged, moved);
            goOn(held);
        },
        kind);
}

void SimulationController::setState(std::shared_ptr<const sim::State> state) {
    hand([this, asked = ++m_asked, state = std::move(state)] {
        m_made = asked;
        m_simulator.setState(*state);
        goOn();
    });
}

void SimulationController::clear() { setState(sim::noState); }

void SimulationController::goOn(std::optional<Held> held) {
    m_held = held;
    if (m_held) {
        m_simulator.hold(m_held->panel, m_held->point, m_held->to);
    }
    leaveThemOut();
    m_failed = false;
    m_problem.clear();
    publish(newState());
}

// It must not fail: it is how a failure on the cloth's thread is told.
void SimulationController::fail(const char* why) {
    m_simulator.clear();
    m_held.reset();
    m_failed = true;
    try {
        m_problem = why;
        publish(newState());  // with no cloth, nothing large is copied
    } catch (const std::exception&) {
        m_problem = "out of memory";  // short enough for a string to hold without asking for any
        publish(newState());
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
        fail(problem.what());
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
    m_secondAgo.reset();
    m_stepsOfSecond = 0;
}

// After a step: the cloth rests when a second of steps ends with none of it further than stillWithin from
// where it began. Where it is in between does not count: a hem that twitches and comes back is still.
void SimulationController::restIfStill(const std::shared_ptr<const sim::State>& now) {
    if (now->sewing || m_held) {
        wake();
        return;
    }
    if (++m_stepsOfSecond < 60 && m_secondAgo) {
        return;
    }
    const auto near = [](Vec3 a, Vec3 b) { return length(a - b) <= stillWithin; };
    m_resting = m_secondAgo && std::ranges::equal(now->positions, m_secondAgo->positions,
                                                  [&](const auto& a, const auto& b) { return std::ranges::equal(a, b, near); });
    m_secondAgo = now;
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
            fail("");
            return;
        }
        const std::shared_ptr<const sim::State> now = newState();
        restIfStill(now);
        publish(now);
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
            if (changes[i].kind == Kind::Model && (after == Kind::Model || after == Kind::ModelMoving)) {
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
        leaveThemOut();
        if (!m_simulator.holding()) {
            m_held.reset();
        }
        publish(newState());
    });
}

// Tells the simulator which of the mesh's panels take no part, and which are frozen.
void SimulationController::leaveThemOut() {
    if (m_simulator.empty()) {
        return;
    }
    const auto inMesh = [&mesh = *m_simulator.mesh()](const std::vector<PanelId>& panels) {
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
        publish(newState());  // of the latest step: the cloth may be paused
    });
}

// The cloth as it is now, written into one of the states that nobody else holds.
std::shared_ptr<const sim::State> SimulationController::newState() {
    if (m_simulator.empty()) {
        return sim::noState;
    }
    for (const std::shared_ptr<sim::State>& state : m_states) {
        if (state.use_count() == 1) {
            std::atomic_thread_fence(std::memory_order_acquire);  // whoever held it has read it by now
            m_simulator.copyState(*state);
            return state;
        }
    }
    const auto state = std::make_shared<sim::State>();
    m_simulator.copyState(*state);
    m_states[m_nextState] = state;
    m_nextState = (m_nextState + 1) % m_states.size();
    return state;
}

// Tells the interface where everything is now.
void SimulationController::publish(std::shared_ptr<const sim::State> state) {
    ClothNews news{.cloth = m_made, .state = std::move(state), .failed = m_failed, .problem = m_problem, .steps = m_steps};
    if (!m_simulator.empty()) {
        news.step = m_simulator.lastStep();
        news.watching = m_watched;
        news.watched = m_simulator.watched(m_watched);
        news.open = m_simulator.openSeams();
        news.resting = m_resting;
    }
    const std::scoped_lock hold(m_lock);
    news.version = m_latest.version + 1;
    m_latest = std::move(news);
}

}  // namespace twintailor::session
