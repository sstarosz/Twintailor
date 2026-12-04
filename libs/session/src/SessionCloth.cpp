#include "twintailor/session/Session.h"

#include <algorithm>
#include <format>
#include <numeric>

#include "twintailor/core/Find.h"
#include "SessionState.h"

namespace twintailor::session {

// A cloth handed to the thread is the cloth there is from that moment, before the thread has told of
// it: a state of the history left in between keeps it, and a file holds it.
void Session::holdAsTold(std::shared_ptr<const sim::ClothMesh> mesh, sim::Placement positions, double time, bool sewing,
                         std::vector<std::uint32_t> draped) {
    Simulation::News& cloth = state_->cloth;
    cloth.mesh = std::move(mesh);
    cloth.positions = std::move(positions);
    cloth.time = time;
    cloth.sewing = sewing;
    cloth.draped = std::move(draped);
    cloth.open.clear();
    cloth.failed = false;
    state_->clothMoved = state_->saved.cloth && !clothAsSaved();
    ++state_->sceneVersion;
}

void Session::simulate(bool on) {
    if (on != state_->simulating) note(on ? "Play" : "Pause");
    if (on && !state_->simulating && !editor_.unfinished()) keepForPlay();
    state_->simulating = on;
}

// Playing is an undo step: the drape as it hangs now, or none, is kept for the state before it, and undo puts
// the cloth back so. In the middle of a change (a drag) it is not: that change is the step. Played again with
// nothing done since the last Play, it goes on in that step: paused and played again, it is one run of the cloth.
void Session::keepForPlay() {
    if (state_->playedAt == editor_.step()) return;
    catchUp();  // the cloth kept is that of the state being left
    if (clothShown()) keepDrape();
    else state_->drapes.keep(editor_, state_->shownStep, std::nullopt);
    const Edit play = begin();
    editor_.addStep(play);
    editor_.commit(play);  // not commit(): the log has the Play already
    state_->shownStep = editor_.step();
    state_->playedAt = editor_.step();
}

bool Session::simulating() const { return state_->simulating; }

// With no cloth yet there is nothing a change could disturb, and Play stays as it was told.
void Session::pauseForChange() {
    if (!state_->simulation->exists()) return;
    simulate(false);
    state_->simulation->run(false);  // now: its thread must not step a cloth the change is handed to
}
bool Session::pulling() const { return state_->held.has_value(); }
bool Session::clothShown() const { return state_->simulation->exists() && state_->cloth.mesh != nullptr; }
const Simulation::News& Session::cloth() const { return state_->cloth; }
const std::shared_ptr<const sim::ClothMesh>& Session::mesh() const { return state_->mesher.mesh(); }
std::uint64_t Session::meshesMade() const { return state_->mesher.made(); }
const sim::ClothMesh& Session::shownMesh() const { return clothShown() ? *state_->cloth.mesh : *mesh(); }
const sim::Placement& Session::shownPositions() const { return clothShown() ? state_->cloth.positions : state_->mesher.arranged(); }
std::uint64_t Session::sceneVersion() const { return state_->sceneVersion; }

bool Session::run(const ResetCloth& command) {
    noteCommand(ResetCloth::logName);
    catchUp();  // the cloth kept is that of the state being left
    const bool there = clothShown();
    // Naming every panel the cloth has is the Reset of all of it.
    const auto named = [&](const sim::PanelMesh& made) { return std::ranges::contains(command.panels, made.panel); };
    if (there && !command.panels.empty() && !std::ranges::all_of(state_->cloth.mesh->panels, named)) return resetPanels(command.panels);
    if (there) {
        keepDrape();
        const Edit reset = begin();
        editor_.addStep(reset);
        editor_.commit(reset);  // not commit(): the log has the Reset already
        state_->shownStep = editor_.step();
        state_->drapes.keep(editor_, state_->shownStep, std::nullopt);
    }
    dropCloth();
    return there;
}

// The named panels go back where they are arranged; the others keep their positions, at rest. The cloth is at
// rest from here, and the seams are drawn closed again: those of the panels reset, to the ones that keep their drape.
bool Session::resetPanels(const std::vector<PanelId>& panels) {
    const Simulation::News& cloth = state_->cloth;
    const std::vector<sim::PanelMesh>& made = cloth.mesh->panels;
    // Only a cloth made of the mesh that is arranged now can be set back by place.
    if (cloth.mesh != state_->mesher.mesh()) return false;
    const sim::Placement& arranged = state_->mesher.arranged();
    std::vector<std::uint32_t> reset;
    for (std::uint32_t i = 0; i < made.size(); ++i)
        if (std::ranges::contains(panels, made[i].panel) && i < arranged.size() && i < cloth.positions.size() && arranged[i].size() == cloth.positions[i].size())
            reset.push_back(i);
    if (reset.empty()) return false;

    keepDrape();
    sim::Placement positions = cloth.positions;
    for (const std::uint32_t i : reset) positions[i] = arranged[i];
    std::vector<std::uint32_t> draped = cloth.draped;
    if (!cloth.sewing) {  // seams closed: all of it counted as draped
        draped.resize(made.size());
        std::ranges::iota(draped, 0U);
    }
    std::erase_if(draped, [&](std::uint32_t i) { return std::ranges::contains(reset, i); });

    const Edit step = begin();
    editor_.addStep(step);
    editor_.commit(step);  // not commit(): the log has the Reset already
    state_->shownStep = editor_.step();
    std::shared_ptr<const sim::ClothMesh> mesh = cloth.mesh;
    const double time = cloth.time;
    state_->drapes.keep(editor_, state_->shownStep, Drape{mesh, positions, time, true, draped, state_->scene.frozen});

    state_->held.reset();
    state_->pull.reset();
    pauseForChange();  // now: a cloth that still runs would step on from the place it is put, and the panel would not be flat
    state_->simulation->restore(mesh, positions, time, true, draped);
    state_->clothPlaced = state_->mesher.places();
    holdAsTold(std::move(mesh), std::move(positions), time, true, std::move(draped));
    return true;
}

void Session::dropCloth() {
    state_->held.reset();
    state_->pull.reset();
    state_->simulation->stop();
    state_->cloth.mesh.reset();  // a cloth started next must not be taken for this one
    state_->cloth.positions.clear();
    state_->cloth.open.clear();
    state_->simulating = false;
    state_->clothMoved = false;
    state_->clothPlaced.clear();
    ++state_->sceneVersion;
}

bool Session::preview(Edit edit, const PullCloth& pull) {
    if (!editor_.editing(edit)) return false;
    if (state_->pull == edit) {
        if (state_->held) state_->simulation->hold(state_->held->panel, state_->held->point, pull.to);
        return pulling();
    }
    // An undo or redo that no frame has shown yet may bring another drape, or none.
    if (editor_.step() != state_->shownStep) catchUp();
    // While a body is being worked out there is nothing under the cloth yet: pulled, it would fall through.
    if (!clothShown() || !panelActive(pull.panel) || !bodyReady()) return false;
    const std::vector<sim::PanelMesh>& panels = state_->cloth.mesh->panels;
    const auto found = std::ranges::find(panels, pull.panel, &sim::PanelMesh::panel);
    if (found == panels.end() || pull.point >= found->points.size()) return false;
    noteCommand(PullCloth::logName);
    // The pull is an undo step: the drape as it is now is kept for the state before it.
    keepDrape();
    editor_.addStep(edit);
    state_->shownStep = editor_.step();
    state_->pull = edit;
    state_->held = State::Held{static_cast<std::uint32_t>(found - panels.begin()), pull.point};
    state_->simulation->hold(state_->held->panel, state_->held->point, pull.to);
    return true;
}

void Session::catchUp() {
    followBody();
    if (editor_.step() != state_->shownStep) followShapes(false);
    state_->simulation->waitForChanges();
    if (std::optional<std::string> problem = takeNews()) state_->toTell = std::move(problem);
}

void Session::release() {
    if (!state_->held) return;
    state_->held.reset();
    state_->simulation->letGo();
}

void Session::letGoAfterThePull() {
    if (!state_->pull || editor_.editing(*state_->pull)) return;
    state_->pull.reset();
    release();
}

void Session::setThreading(Threading threading) {
    dropCloth();
    state_->mesher.setThreading(threading);
    state_->simulation = std::make_unique<Simulation>(threading);
    state_->simulation->leaveOut(state_->scene.frozen);
    state_->cloth = {};
}

void Session::keepDrape() {
    if (!clothShown()) return;
    const Simulation::News& cloth = state_->cloth;
    state_->drapes.keep(editor_, state_->shownStep, Drape{cloth.mesh, cloth.positions, cloth.time, cloth.sewing, cloth.draped, state_->scene.frozen});
}

void Session::followShapes(bool now) {
    // Undo and redo bring the drape back: the cloth is kept for each state of
    // the history as it was left, and put back when that state comes back. A
    // state a Reset left with no cloth comes back with none; one that nothing is
    // kept for keeps the cloth there is.
    std::optional<Drape> drapeBack;
    if (editor_.step() != state_->shownStep) {
        keepDrape();
        if (const std::optional<Drape>* kept = state_->drapes.of(editor_.step())) {
            if (*kept) drapeBack = *kept;
            else dropCloth();
        }
        state_->shownStep = editor_.step();
    }
    // The tapes on the body are part of the scene. They change only with the document.
    if (editor_.version() != state_->measuredAt) {
        state_->measuredAt = editor_.version();
        std::vector<Measurement> measured;
        for (const MeasurementId id : document().measurements()) measured.push_back(document().get(id));
        if (measured != state_->measured) {
            state_->measured = std::move(measured);
            ++state_->sceneVersion;
        }
    }
    // A drape brought back is put on a mesh of the same outlines: made now, not in the background.
    ClothMesher& mesher = state_->mesher;
    const bool remeshed = mesher.remesh(editor_, now || drapeBack.has_value());
    if (std::optional<std::string> failed = mesher.takeProblem()) state_->toTell = std::move(failed);
    // Where its particles are arranged is worked out again only when the mesh or a placement changed.
    if (mesher.arrange(document(), remeshed)) ++state_->sceneVersion;
    const std::vector<Placed>& placed = mesher.places();
    Simulation& simulation = *state_->simulation;

    if (drapeBack) {
        state_->held.reset();
        // With other panels taking part than took part in it, its seams may stand open: drawn in again.
        const bool sewing = drapeBack->sewing || !std::ranges::is_permutation(state_->scene.frozen, drapeBack->inactive);
        if (simulation.exists()) {
            simulation.restore(drapeBack->mesh, drapeBack->positions, drapeBack->time, sewing, drapeBack->draped);
        } else {  // a Reset or another body ended the cloth
            simulation.resume(drapeBack->mesh, drapeBack->positions, drapeBack->time, sewing, state_->bodyForCloth(), drapeBack->draped);
            state_->bodyInUse = state_->bodyNow();
        }
        state_->clothPlaced = placed;  // placed as it was then
        holdAsTold(drapeBack->mesh, std::move(drapeBack->positions), drapeBack->time, sewing, std::move(drapeBack->draped));
    }

    // The cloth follows the pattern: when the mesh has changed it is carried
    // over and stays draped; a panel placed somewhere else is carried there,
    // drape and all. Nothing here starts a panel again.
    if (simulation.exists()) {
        std::vector<sim::Moved> moved;
        for (const Placed& panel : placed) {
            const Placed* was = findBy(state_->clothPlaced, panel.panel, &Placed::panel);
            if (was && !(*was == panel)) moved.push_back({panel.panel, sim::Motion{.before = was->arrangement, .after = panel.arrangement}});
        }
        if (remeshed || !moved.empty()) {
            if (remeshed) state_->held.reset();  // the simulation lets go too: its particles are numbered anew
            simulation.follow(mesher.mesh(), mesher.arranged(), std::move(moved));
            state_->clothPlaced = placed;
        }
    }
    // The body the cloth meets: none while it is hidden.
    const BodyInUse bodyNow = state_->bodyNow();
    if (simulation.exists() && !(bodyNow == state_->bodyInUse)) {
        simulation.setBody(state_->bodyForCloth());
        state_->bodyInUse = bodyNow;
    }
    if (simulating() && bodyReady() && !simulation.exists()) {
        simulation.start(mesher.mesh(), mesher.arranged(), state_->bodyForCloth());
        state_->clothPlaced = placed;
        state_->bodyInUse = bodyNow;
    }
}

std::optional<std::string> Session::takeNews() {
    if (!state_->simulation->fetch(state_->cloth)) return std::nullopt;
    ++state_->sceneVersion;
    state_->clothMoved = state_->saved.cloth && !clothAsSaved();
    if (!state_->cloth.failed) return std::nullopt;
    const std::string error = state_->cloth.problem;
    dropCloth();  // should never happen; if it does, stop instead of drawing nonsense
    if (error.empty()) return "The simulation went wrong and was reset.";
    return std::format("The simulation stopped ({}) and was reset. Save your work before you play it again.", error);
}

} // namespace twintailor::session
