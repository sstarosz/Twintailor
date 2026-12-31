#include "twintailor/session/SimulationController.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

namespace twintailor::session {

namespace {

constexpr std::chrono::microseconds betweenSteps{16667};  // the cloth's time keeps pace with the clock

template <class... Visitors>
struct Overloaded : Visitors... {
    using Visitors::operator()...;
};

}  // namespace

SimulationController::SimulationController() : m_worker([this](const std::stop_token& stop) { run(stop); }) {}

SimulationController::~SimulationController() {
    {
        const std::scoped_lock hold(m_mutex);
        m_worker.request_stop();
        m_buildStop.request_stop();
    }
    m_wake.notify_all();
}

void SimulationController::submit(Request request) {
    {
        const std::scoped_lock hold(m_mutex);
        m_queue.push_back(std::move(request));
    }
    m_wake.notify_all();
}

void SimulationController::cancelColliderBuild(Generation upTo) {
    const std::scoped_lock hold(m_mutex);
    m_cancelledUpTo = std::max(m_cancelledUpTo, upTo);
    m_buildStop.request_stop();
}

void SimulationController::run(const std::stop_token& stop) {
    auto nextStep = std::chrono::steady_clock::now();
    while (!stop.stop_requested()) {
        std::deque<Request> drained;
        {
            std::unique_lock hold(m_mutex);
            const auto somethingToDo = [&] { return !m_queue.empty(); };
            if (shouldAdvance()) {
                m_wake.wait_until(hold, stop, nextStep, somethingToDo);
            } else {
                m_wake.wait(hold, stop, somethingToDo);
                nextStep = std::chrono::steady_clock::now();  // started again, the first step comes at once
            }
            drained.swap(m_queue);
        }
        if (stop.stop_requested()) {
            return;
        }
        for (Request& request : coalesced(std::move(drained))) {
            apply(std::move(request));
        }
        if (shouldAdvance() && std::chrono::steady_clock::now() >= nextStep) {
            advance();
            nextStep = std::max(nextStep + betweenSteps, std::chrono::steady_clock::now());  // behind: no catching up
        }
    }
}

std::deque<Request> SimulationController::coalesced(std::deque<Request> drained) {
    std::deque<Request> kept;
    for (Request& request : drained) {
        const bool replacesLast =
            !kept.empty() && kept.back().action.index() == request.action.index() &&
            (std::holds_alternative<ApplyDocument>(request.action) || std::holds_alternative<MoveGrab>(request.action));
        if (replacesLast) {
            kept.back() = std::move(request);
        } else {
            kept.push_back(std::move(request));
        }
    }
    return kept;
}

void SimulationController::apply(Request request) {
    m_generation = request.generation;
    std::visit(Overloaded{[&](const ApplyDocument& document) { rebuild(document.source, nullptr); },
                          [&](const Restore& restore) { rebuild(restore.source, &restore.cloth); }, [&](ResetAll) { m_world.resetAll(); },
                          [&](const ResetPanels& reset) { m_world.resetPanels(reset.panels); },
                          [&](const BeginGrab& begin) { m_world.beginGrab(begin.grab); },
                          [&](MoveGrab move) { m_world.moveGrab(move.target); }, [&](EndGrab) { m_world.endGrab(); },
                          [&](Playback playback) {
                              m_playback = playback;
                              m_stepsLeft = 0;
                          },
                          [&](const SimulationSettings& settings) { m_settings = settings; },
                          [&](Advance advance) {
                              m_playback = Playback::Paused;
                              m_stepsLeft = advance.steps;
                          }},
               request.action);
    // After a rebuild too: a scene that is built has the weight and the air of every scene.
    m_world.setWeightAndAir({0.0, -m_settings.gravity, 0.0}, m_settings.air);
    if (!std::holds_alternative<Playback>(request.action)) {
        wake();
    }
    publish();
}

void SimulationController::rebuild(const cloth::SceneSource& source,
                                   const cloth::Shared<cloth::ClothSnapshot>* restored) {
    std::stop_token stop;
    {
        const std::scoped_lock hold(m_mutex);
        m_buildStop = {};
        if (m_generation <= m_cancelledUpTo) {
            m_buildStop.request_stop();
        }
        stop = m_buildStop.get_token();
    }
    cloth::BuildResult built = cloth::buildScene(source, m_source, m_world.scene(), stop, m_progress);
    if (cloth::BuildProblem* const problem = std::get_if<cloth::BuildProblem>(&built)) {
        m_problem = std::move(problem->message);
        return;
    }
    cloth::Scene* const scene = std::get_if<cloth::Scene>(&built);
    if (!scene) {
        return;  // stopped: the world is as it was
    }
    try {
        if (restored) {
            m_world.restore(std::move(*scene), *restored);
        } else {
            m_world.apply(std::move(*scene));
        }
        m_source = source;
        m_problem.reset();
    } catch (const std::exception& problem) {
        m_problem = problem.what();
    }
}

bool SimulationController::shouldAdvance() const {
    const bool asked = m_playback == Playback::Playing || m_world.grabbed();
    return (m_stepsLeft > 0 || (asked && !m_resting)) && !m_problem && !m_world.empty();
}

void SimulationController::advance() {
    m_diagnostics = m_world.step(m_settings.solver);
    m_stepsLeft = std::max(0, m_stepsLeft - 1);
    ++m_steps;
    m_published.reset();
    if (!m_diagnostics.finite) {
        m_world.resetAll();  // a state that is not finite is never published
        m_problem = "The simulation went wrong and was reset.";
        m_playback = Playback::Paused;
    }
    m_observedSeconds += m_settings.solver.deltaTime;
    m_movedWhileObserved = std::max(m_movedWhileObserved, m_diagnostics.largestMove);
    constexpr double looksFor = 1.0_s;
    constexpr double restsUnder = 0.05_cm;  // of every particle's move in one step
    if (m_observedSeconds >= looksFor) {
        m_resting = m_movedWhileObserved < restsUnder && !m_world.grabbed();
        m_observedSeconds = 0.0_s;
        m_movedWhileObserved = 0.0_cm;
    }
    publish();
}

void SimulationController::wake() {
    m_resting = false;
    m_observedSeconds = 0.0_s;
    m_movedWhileObserved = 0.0_cm;
    m_published.reset();
}

void SimulationController::publish() {
    if (!m_published) {
        m_published = m_world.snapshot();
    }
    Activity activity = Activity::Paused;
    if (m_problem) {
        activity = Activity::Failed;
    } else if (m_world.empty()) {
        activity = Activity::Empty;
    } else if (m_playback == Playback::Playing || m_world.grabbed()) {
        activity = m_resting ? Activity::Resting : Activity::Running;
    }
    m_latest.store(std::make_shared<const SimulationSnapshot>(SimulationSnapshot{.generation = m_generation,
                                                                                 .activity = activity,
                                                                                 .cloth = m_published,
                                                                                 .diagnostics = m_diagnostics,
                                                                                 .steps = m_steps,
                                                                                 .problem = m_problem}));
}

}  // namespace twintailor::session
