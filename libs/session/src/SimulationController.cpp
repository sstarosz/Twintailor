#include "twintailor/session/SimulationController.h"
#include "twintailor/session/Editor.h"
#include "twintailor/sim/Environment.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <future>
#include <utility>

namespace twintailor::session {

SimulationController::SimulationController(Threading threading) : m_threading(threading), m_mesher(threading) {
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

void SimulationController::setDocument(const Editor& editor) {
    const KeptPanels kept = keptPanels(editor);
    remesh(editor, Meshing::InBackground, kept);
    giveToCloth(editor, kept);
}

void SimulationController::setDocumentNow(const Editor& editor) {
    const KeptPanels kept = keptPanels(editor);
    remesh(editor, Meshing::Now, kept);
    giveToCloth(editor, kept);
}

void SimulationController::setDocument(const Editor& editor,
                                       std::shared_ptr<const ClothSnapshot> snapshot) {
    // It is put on a mesh of the same outlines: made now, not in the background.
    const KeptPanels kept{.panels = editor.document().panels(SimulationMode::Frozen), .before = snapshot->mesh};
    remesh(editor, Meshing::Now, kept);
    setSnapshot(std::move(snapshot));
    giveToCloth(editor, kept);
}

void SimulationController::makeMesh(const Editor& editor,
                                    std::shared_ptr<const ClothMesh> before) {
    m_mesher.make(editor, {.panels = editor.document().panels(SimulationMode::Frozen), .before = std::move(before)});
    m_mesher.arrange(editor.document(), true);
}

bool SimulationController::setAvatar(const std::shared_ptr<const Avatar>& avatar) {
    const bool another = m_body.follow(avatar);
    if (std::optional<std::string> failed = m_body.takeIfReady()) {
        m_problemForUser = std::move(failed);
    }
    return another;
}

// A frozen panel keeps the particles that its cloth is made of.
KeptPanels SimulationController::keptPanels(const Editor& editor) const {
    return m_started ? KeptPanels{.panels = editor.document().panels(SimulationMode::Frozen)} : KeptPanels{};
}

void SimulationController::remesh(const Editor& editor,
                                  Meshing when,
                                  const KeptPanels& kept) {
    const bool remeshed = m_mesher.remesh(editor, when, kept);
    if (std::optional<std::string> failed = m_mesher.takeProblem()) {
        m_problemForUser = std::move(failed);
    }
    m_mesher.arrange(editor.document(), remeshed);
}

void SimulationController::giveToCloth(const Editor& editor,
                                       const KeptPanels& kept) {
    // Cloth is not started on a mesh that another is about to replace: the drape would hang on how fast the computer
    // makes that one.
    const bool meshed = !m_mesher.behind(editor.meshVersion()) && !m_mesher.keepsMoreThan(kept);
    // Before Play the cloth is made once the document stands still, not for every place a drag passes: it is there then
    // when it begins.
    const bool still = !editor.unfinished() && m_mesher.mesh() != m_clothFailedOn;
    if (!m_started && !(meshed && (m_playing || still))) {
        return;
    }

    const Document& document = editor.document();
    sim::Environment environment{.body = document.bodyHidden() ? sim::Body{} : m_body.prepared(), .ground = document.ground()};
    std::vector<PanelId> deactivated = document.panels(SimulationMode::Deactivated);
    std::vector<PanelId> frozen = document.panels(SimulationMode::Frozen);
    if (environment != m_given.environment || deactivated != m_given.deactivated || frozen != m_given.frozen) {
        hand([this, environment, deactivated, frozen] {
            m_input.environment = environment;
            m_input.deactivated = deactivated;
            m_input.frozen = frozen;
        });
    }

    const std::shared_ptr<const ClothMesh>& mesh = m_mesher.mesh();
    std::vector<sim::Moved> moved;
    for (const Placed& panel : m_mesher.places()) {
        const auto was = std::ranges::find(m_given.places, panel.panel, &Placed::panel);
        if (was != m_given.places.end() && *was != panel) {
            moved.push_back({panel.panel, sim::Motion{.before = was->arrangement, .after = panel.arrangement}});
        }
    }
    if (mesh != m_given.mesh) {
        stopPulling();  // the particles are numbered anew
    }
    if (mesh != m_given.mesh || !moved.empty()) {
        setModel(mesh, arranged()->positions, std::move(moved));
    }
    m_given.mesh = mesh;
    m_given.places = m_mesher.places();
    m_given.environment = std::move(environment);
    m_given.deactivated = std::move(deactivated);
    m_given.frozen = std::move(frozen);

    if (m_playing && meshed && m_body.ready()) {
        m_started = true;
    }
}

// TODO: a cloth being made cannot be called off: Play, another pattern and closing the program wait for it.
void SimulationController::setModel(std::shared_ptr<const ClothMesh> mesh,
                                    Placement arranged,
                                    std::vector<sim::Moved> moved) {
    const Kind kind = moved.empty() ? Kind::Model : Kind::ModelMoving;
    hand(
        [this, mesh = std::move(mesh), arranged = std::move(arranged), moved = std::move(moved)]() mutable {
            if (m_failed) {
                return;  // the interface has yet to hear of it, and clears it then
            }
            m_simulator.setModel(std::move(mesh), arranged, moved);
            publish();
        },
        kind);
}

void SimulationController::setSnapshot(std::shared_ptr<const ClothSnapshot> snapshot) {
    stopPulling();
    m_started = true;
    m_given.mesh = snapshot->mesh;
    m_given.places.clear();  // the cloth hangs where its panels are placed now
    hand([this, asked = ++m_asked, snapshot = std::move(snapshot)] {
        m_made = asked;
        m_simulator.setSnapshot(*snapshot);
        m_failed = false;
        m_problem.clear();
        publish();
    });
}

void SimulationController::clear() {
    setSnapshot(noCloth);
    m_started = false;
    m_playing = false;
}

void SimulationController::forget() {
    clear();
    m_mesher.forget();
}

// It must not fail: it is how a failure on the cloth's thread is told.
void SimulationController::fail(const char* why) {
    m_simulator.clear();
    m_input.pulledParticle.reset();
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

void SimulationController::play() { m_playing = true; }

void SimulationController::pause() {
    m_playing = false;
    suspend();
}

void SimulationController::suspend() {
    const std::scoped_lock hold(m_lock);
    m_running = false;
}

void SimulationController::advance() {
    const bool running = m_playing && m_started && m_body.ready();
    {
        const std::scoped_lock hold(m_lock);
        m_running = running;
    }
    if (m_threading == Threading::OwnThread) {
        m_news.notify_all();
    } else if (running || m_input.pulledParticle) {
        stepOnce();  // pulled cloth runs, told to or not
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

void SimulationController::hand(std::function<void()> work,
                                Kind kind) {
    if (m_threading == Threading::OneStepPerAdvance) {
        carryOut(work);
        return;
    }
    {
        const std::scoped_lock hold(m_lock);
        m_changes.push_back({std::move(work), kind});
    }
    m_news.notify_all();
}

// Whether there is cloth.
bool SimulationController::stepOnce() {
    if (m_simulator.empty()) {
        return false;
    }
    carryOut([this] {
        if (!m_simulator.step(m_input)) {
            return;  // it rests: there is nothing to tell
        }
        ++m_steps;
        if (!m_simulator.sound()) {
            fail("");
            return;
        }
        publish();
    });
    return true;
}

// The cloth's thread: take what the interface handed over, then a step, at
// most sixty of them a second so that the cloth's time keeps pace with the
// clock. Pulled cloth runs, told to or not, so that a paused cloth moves as
// soon as it is pulled. What is handed over between two steps is taken
// at once, but the next step still waits its turn: a hand that moves every
// few milliseconds must not make the cloth run ahead of the clock (#107).
void SimulationController::work() {
    auto next = std::chrono::steady_clock::now();
    while (true) {
        std::vector<Change> changes;
        bool running = false;
        {
            std::unique_lock<std::mutex> hold(m_lock);
            m_news.wait(hold, [&] { return m_quit || !m_changes.empty() || m_running || m_input.pulledParticle; });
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
        running = running || m_input.pulledParticle;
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

void SimulationController::pullParticle(const sim::PulledParticle& pulled) {
    m_given.pulledParticle = pulled;
    hand([this, pulled] {
        if (!m_simulator.empty()) {
            m_input.pulledParticle = pulled;
        }
    });
}

void SimulationController::stopPulling() {
    if (!pulling()) {
        return;  // work for nothing between two setModel() would have the cloth take both
    }
    m_given.pulledParticle.reset();
    hand([this] { m_input.pulledParticle.reset(); });
}

// ---- Results and diagnostics ---------------------------------------------------------------------------------------

bool SimulationController::fetch(ClothNews& into) {
    const std::scoped_lock hold(m_lock);
    if (m_latest.version == into.version || m_latest.cloth != m_asked) {
        return false;
    }
    into = m_latest;
    if (into.failed) {
        m_clothFailedOn = m_mesher.mesh();
    }
    return true;
}

bool SimulationController::meshFailed(const Editor& editor) const { return m_mesher.failed(editor.meshVersion()); }

std::optional<std::string> SimulationController::takeProblem() { return std::exchange(m_problemForUser, std::nullopt); }

void SimulationController::setWatched(sim::Watched watched) {
    hand([this, watched] {
        m_watched = watched;
        publish();  // of the latest step: the cloth may be paused
    });
}

// The cloth as it is now, written into one of the states that nobody else holds.
std::shared_ptr<const ClothSnapshot> SimulationController::newSnapshot() {
    if (m_simulator.empty()) {
        return noCloth;
    }
    for (const std::shared_ptr<ClothSnapshot>& snapshot : m_snapshots) {
        if (snapshot.use_count() == 1) {
            std::atomic_thread_fence(std::memory_order_acquire);  // whoever held it has read it by now
            m_simulator.copySnapshot(*snapshot);
            return snapshot;
        }
    }
    const auto snapshot = std::make_shared<ClothSnapshot>();
    m_simulator.copySnapshot(*snapshot);
    m_snapshots[m_nextSnapshot] = snapshot;
    m_nextSnapshot = (m_nextSnapshot + 1) % m_snapshots.size();
    return snapshot;
}

// Tells the interface where everything is now.
void SimulationController::publish() {
    ClothNews news{.cloth = m_made, .snapshot = newSnapshot(), .failed = m_failed, .problem = m_problem, .steps = m_steps};
    if (!m_simulator.empty()) {
        news.step = m_simulator.lastStep();
        news.watching = m_watched;
        news.watched = m_simulator.watched(m_watched);
        news.open = m_simulator.openSeams();
        news.resting = m_simulator.resting();
    }
    const std::scoped_lock hold(m_lock);
    news.version = m_latest.version + 1;
    m_latest = std::move(news);
}

}  // namespace twintailor::session
