#include "twintailor/session/Session.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/core/Find.h"
#include "twintailor/session/CrashReport.h"
#include "twintailor/session/Simulation.h"
#include "twintailor/sim/Cloth.h"
#include "twintailor/sim/Export.h"
#include "AvatarBody.h"
#include "ClothMesher.h"
#include "Drapes.h"

namespace twintailor::session {

namespace {

// Takes out what names something the document no longer has; how many went.
template <class Id>
std::size_t eraseGone(std::vector<Id>& list, const Document& doc) {
    return std::erase_if(list, [&](Id id) { return !doc.contains(id); });
}


// The body the cloth meets, for telling whether it has been told of another.
struct BodyInUse {
    bool present = true;
    bool ground = true;
    const sim::DistanceField* field = nullptr;
    friend bool operator==(const BodyInUse&, const BodyInUse&) = default;
};

} // namespace

struct Session::State {
    explicit State(Threading threading) : mesher(threading), simulation(std::make_unique<Simulation>(threading)) {}

    std::optional<ActionLog> log;
    std::optional<std::pair<std::uint64_t, std::string_view>> previewed;  // the preview last noted: its edit and command

    AvatarBody body;
    ClothMesher mesher;
    Drapes drapes;
    std::uint64_t shownStep = 0;        // the state of the history that the cloth is of
    std::optional<std::string> toTell;  // a problem update() has still to hand out
    // What is hidden, deactivated and frozen, and the body's looks. Its drape stays empty: the cloth is below.
    SceneState scene;
    std::uint64_t sceneVersion = 1;
    std::vector<Measurement> measured;  // the measurements the scene was last of
    std::vector<std::pair<FabricColour, std::optional<FabricColour>>> coloured;  // and each panel's colours, front and back
    std::uint64_t measuredAt = 0;       // the document's version when they were looked at

    // The cloth in motion.
    std::unique_ptr<Simulation> simulation;
    ClothNews cloth;
    bool prepared = false;  // the simulation was told to make the cloth ready that Play would start
    struct Starting {       // what that cloth depends on, beside where its mesh is arranged
        std::uint64_t mesh = 0;  // ClothMesher::made
        BodyInUse body;
        std::vector<PanelId> inactive{}, frozen{};
        sim::Watched watched = sim::Watched::Nothing;
        friend bool operator==(const Starting&, const Starting&) = default;
    };
    Starting starting;
    std::chrono::steady_clock::time_point changedAt;  // when it last became another
    bool simulating = false;
    std::optional<std::uint64_t> playedAt;  // the state of the history that Play last made
    std::vector<Placed> clothPlaced;  // where each panel stood the last time the cloth was told
    BodyInUse bodyInUse;
    sim::Watched clothWatched = sim::Watched::Nothing;
    struct Held {
        std::uint32_t panel, point;  // panel indexes cloth.mesh's panels
    };
    std::optional<Held> held;
    std::optional<Edit> pull;  // the edit the cloth is being pulled in

    // The scene as it was last saved, to tell whether it has changed since.
    struct Saved {
        SceneState scene;
        bool cloth = false;  // whether there was cloth
        double time = 0.0;
        sim::Placement positions;
    };
    Saved saved;
    bool clothMoved = false;  // the cloth differs from the saved one: worked out when news of it comes

    BodyInUse bodyNow() const { return {!scene.bodyHidden, !scene.groundOff, body.prepared().field.get()}; }
    // The body to hand the cloth: none while it is hidden, and with the floor far below when the ground is off.
    sim::Body bodyForCloth() const {
        sim::Body made = scene.bodyHidden ? sim::Body{} : body.prepared();
        if (scene.groundOff) made.floor = sim::noGround;
        return made;
    }
};

Session::Session(Document document, Threading threading) : editor_(std::move(document)), state_(std::make_unique<State>(threading)) {
    followAvatar();
}

Session::~Session() = default;

// ---- The log -------------------------------------------------------------------------

void Session::keepLog(std::string file, std::string heading) { state_->log.emplace(std::move(file), std::move(heading)); }

void Session::note(std::string_view what) {
    if (state_->log) state_->log->note(what);
}

void Session::endLog() {
    if (!state_->log) return;
    const std::string file = state_->log->file();
    state_->log.reset();
    std::error_code ignored;
    std::filesystem::remove(filePath(file), ignored);
}

void Session::noteCommand(std::string_view name) { note(name); }

void Session::notePreview(Edit edit, std::string_view name) {
    const std::pair shown{edit.number, name};
    if (!state_->log || state_->previewed == shown) return;
    state_->previewed = shown;
    note(std::format("{}, previewed", name));
}

// ---- Commands, edits and the history -------------------------------------------------

Edit Session::begin() {
    const Edit edit = editor_.begin();
    letGoAfterThePull();
    return edit;
}

void Session::commit(Edit edit) {
    if (editor_.editing(edit) && editor_.unfinished()) note("Commit");
    editor_.commit(edit);
    letGoAfterThePull();
}

bool Session::cancel(Edit edit) {
    if (editor_.editing(edit) && editor_.unfinished()) note("Cancel");
    const bool taken = editor_.cancel(edit);  // the drape of the state before comes back at the next update
    letGoAfterThePull();
    return taken;
}

bool Session::undo() {
    if (editor_.canUndo()) note("Undo");
    const bool moved = editor_.undo();
    if (moved) pauseForChange();
    letGoAfterThePull();
    return moved;
}

bool Session::redo() {
    if (editor_.canRedo()) note("Redo");
    const bool moved = editor_.redo();
    if (moved) pauseForChange();
    letGoAfterThePull();
    return moved;
}

// ---- Following the document ----------------------------------------------------------

std::optional<std::string> Session::update(bool meshWanted) {
    followBody();
    std::optional<std::string> news;
    if (meshWanted) {
        followShapes(false);
        state_->simulation->run(simulating() && bodyReady());  // and while the cloth is held: the simulation sees to that
        state_->simulation->advance();
        news = takeNews();
    } else {
        state_->simulation->run(false);
        // An undo or redo brings its drape back all the same: a file holds the cloth there is.
        if (editor_.step() != state_->shownStep) followShapes(false);
        news = takeNews();
    }
    if (!news) news = std::exchange(state_->toTell, std::nullopt);  // anything else is told next time
    if (news) {
        note("A problem to tell:");  // two lines: nothing is put together while memory may be short
        note(*news);
    }
    return news;
}

void Session::followBody() {
    followAvatar();
    if (std::optional<std::string> failed = state_->body.takeIfReady()) state_->toTell = std::move(failed);
    forgetTheGone();
}

//----------------------------------------------------------------------------
// The cloth: pulled and reset, and its drapes in the history.

// A cloth handed to the thread is the cloth there is from that moment, before the thread has told of
// it: a state of the history left in between keeps it, and a file holds it.
void Session::holdAsTold(std::shared_ptr<const sim::ClothMesh> mesh, sim::Placement positions, double time, bool sewing,
                         std::vector<std::uint32_t> draped, sim::Going going) {
    ClothNews& cloth = state_->cloth;
    cloth.mesh = std::move(mesh);
    cloth.positions = std::move(positions);
    cloth.going = std::move(going);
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
    if (!on && state_->simulating) release();  // paused in the middle of a pull, the cloth stands still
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
const ClothNews& Session::cloth() const { return state_->cloth; }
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
    const ClothNews& cloth = state_->cloth;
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
    std::erase_if(draped, [&](std::uint32_t i) { return std::ranges::contains(reset, i); });

    const Edit step = begin();
    editor_.addStep(step);
    editor_.commit(step);  // not commit(): the log has the Reset already
    state_->shownStep = editor_.step();
    std::shared_ptr<const sim::ClothMesh> mesh = cloth.mesh;
    const double time = cloth.time;
    state_->drapes.keep(editor_, state_->shownStep, Drape{mesh, positions, {}, time, true, draped, state_->scene.inactive, state_->scene.frozen});

    state_->held.reset();
    state_->pull.reset();
    pauseForChange();  // now: a cloth that still runs would step on from the place it is put, and the panel would not be flat
    state_->simulation->restore(mesh, positions, time, true, draped);
    state_->clothPlaced = state_->mesher.places();
    holdAsTold(std::move(mesh), std::move(positions), time, true, std::move(draped), {});
    return true;
}

void Session::dropCloth() {
    state_->held.reset();
    state_->pull.reset();
    state_->simulation->stop();
    state_->cloth.mesh.reset();  // a cloth started next must not be taken for this one
    state_->cloth.positions.clear();
    state_->cloth.going = {};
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
    if (!clothShown() || !panelActive(pull.panel) || panelFrozen(pull.panel) || !bodyReady()) return false;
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
    // With no cloth there is only one being made ready, which is not waited for.
    if (state_->simulation->exists()) state_->simulation->waitForChanges();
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

void Session::keepDrape() {
    if (!clothShown()) return;
    const ClothNews& cloth = state_->cloth;
    state_->drapes.keep(editor_, state_->shownStep, Drape{cloth.mesh, cloth.positions, cloth.going, cloth.time, cloth.sewing, cloth.draped, state_->scene.inactive, state_->scene.frozen});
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
    // The tapes on the body and the fabrics' colours are part of the scene. They change only with the document.
    if (editor_.version() != state_->measuredAt) {
        state_->measuredAt = editor_.version();
        std::vector<Measurement> measured;
        for (const MeasurementId id : document().measurements()) measured.push_back(document().get(id));
        if (measured != state_->measured) {
            state_->measured = std::move(measured);
            ++state_->sceneVersion;
        }
        std::vector<std::pair<FabricColour, std::optional<FabricColour>>> coloured;
        for (const PanelId panel : document().panels()) {
            const Fabric& fabric = document().get(document().fabricOf(panel));
            coloured.emplace_back(fabric.front, fabric.back);
        }
        if (coloured != state_->coloured) {
            state_->coloured = std::move(coloured);
            ++state_->sceneVersion;
        }
    }
    // A drape brought back is put on a mesh of the same outlines: made now, not in the background.
    ClothMesher& mesher = state_->mesher;
    // A frozen panel keeps the particles that its cloth is made of.
    KeptPanels kept;
    if (drapeBack || state_->simulation->exists()) kept.panels = state_->scene.frozen;
    if (drapeBack) kept.before = drapeBack->mesh;
    const bool remeshed = mesher.remesh(editor_, now || drapeBack.has_value(), kept);
    if (std::optional<std::string> failed = mesher.takeProblem()) state_->toTell = std::move(failed);
    // Where its particles are arranged is worked out again only when the mesh or a placement changed.
    const bool rearranged = mesher.arrange(document(), remeshed);
    if (rearranged) ++state_->sceneVersion;
    const std::vector<Placed>& placed = mesher.places();
    Simulation& simulation = *state_->simulation;

    if (drapeBack) {
        state_->held.reset();
        // With other panels taking part than took part in it, its seams may stand open: drawn in again.
        const bool sewing = drapeBack->sewing || !std::ranges::is_permutation(state_->scene.inactive, drapeBack->inactive) ||
                            !std::ranges::all_of(drapeBack->frozen, [&](PanelId panel) { return panelFrozen(panel); });
        if (simulation.exists()) {
            simulation.restore(drapeBack->mesh, drapeBack->positions, drapeBack->time, sewing, drapeBack->draped, drapeBack->going);
        } else {  // a Reset or another body ended the cloth
            simulation.resume(drapeBack->mesh, drapeBack->positions, drapeBack->time, sewing, state_->bodyForCloth(), drapeBack->draped, drapeBack->going);
            state_->bodyInUse = state_->bodyNow();
        }
        state_->clothPlaced = placed;  // placed as it was then
        holdAsTold(drapeBack->mesh, std::move(drapeBack->positions), drapeBack->time, sewing, std::move(drapeBack->draped), std::move(drapeBack->going));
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
    // Not on a mesh that another is about to replace: the drape would hang on how fast the computer makes that one.
    const bool meshed = !mesher.behind(editor_.meshVersion()) && !mesher.keepsMoreThan(kept);
    State::Starting starting{mesher.made(), bodyNow, state_->scene.inactive, state_->scene.frozen, state_->clothWatched};
    const bool another = rearranged || !meshed || !bodyReady() || starting != state_->starting;
    if (another) {
        simulation.callOff();
        state_->starting = std::move(starting);
    }
    if (simulating() && bodyReady() && !simulation.exists() && meshed) {
        simulation.start(mesher.mesh(), mesher.arranged(), state_->bodyForCloth());
        state_->clothPlaced = placed;
        state_->bodyInUse = bodyNow;
    }
    // Made ready for Play once nothing has changed for a while: not for every place a drag passes.
    constexpr std::chrono::milliseconds aWhile{500};
    if (another || simulation.exists()) {
        state_->prepared = false;
        state_->changedAt = std::chrono::steady_clock::now();
    } else if (!state_->prepared && std::chrono::steady_clock::now() - state_->changedAt >= aWhile) {
        simulation.prepare(mesher.mesh(), mesher.arranged(), state_->bodyForCloth());
        state_->prepared = true;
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

//----------------------------------------------------------------------------
// The body, and what is hidden, deactivated and frozen.

namespace {

// Puts `id` into the list or takes it out; whether that changed anything.
template <class Id>
bool keep(std::vector<Id>& list, Id id, bool in) {
    if (std::ranges::contains(list, id) == in) return false;
    if (in) list.push_back(id);
    else std::erase(list, id);
    return true;
}

} // namespace

// ---- Panels hidden, deactivated and frozen, seams and measurements hidden ---------------------------------

void Session::setPanelShown(PanelId panel, bool shown) {
    if (!document().contains(panel) || !keep(state_->scene.hidden, panel, !shown)) return;
    note(shown ? "Show a panel" : "Hide a panel");
    ++state_->sceneVersion;
}

bool Session::panelShown(PanelId panel) const { return !std::ranges::contains(state_->scene.hidden, panel); }
const std::vector<PanelId>& Session::hiddenPanels() const { return state_->scene.hidden; }

void Session::setPanelActive(PanelId panel, bool active) {
    if (!document().contains(panel) || !keep(state_->scene.inactive, panel, !active)) return;
    note(active ? "Activate a panel" : "Deactivate a panel");
    if (!active) keep(state_->scene.frozen, panel, false);
    tellWhatTakesPart(panel);
}

void Session::setPanelFrozen(PanelId panel, bool frozen) {
    if (!document().contains(panel) || !keep(state_->scene.frozen, panel, frozen)) return;
    note(frozen ? "Freeze a panel" : "Unfreeze a panel");
    if (frozen) keep(state_->scene.inactive, panel, false);
    tellWhatTakesPart(panel);
}

void Session::tellWhatTakesPart(PanelId changed) {
    pauseForChange();
    if ((!panelActive(changed) || panelFrozen(changed)) && state_->held && state_->cloth.mesh->panels[state_->held->panel].panel == changed) release();
    state_->simulation->leaveOut(state_->scene.inactive, state_->scene.frozen);
    ++state_->sceneVersion;
}

bool Session::panelActive(PanelId panel) const { return !std::ranges::contains(state_->scene.inactive, panel); }
const std::vector<PanelId>& Session::inactivePanels() const { return state_->scene.inactive; }
bool Session::panelFrozen(PanelId panel) const { return std::ranges::contains(state_->scene.frozen, panel); }
const std::vector<PanelId>& Session::frozenPanels() const { return state_->scene.frozen; }

void Session::setSeamShown(SeamId seam, bool shown) {
    if (!document().contains(seam) || !keep(state_->scene.hiddenSeams, seam, !shown)) return;
    note(shown ? "Show a seam" : "Hide a seam");
    ++state_->sceneVersion;
}

bool Session::seamShown(SeamId seam) const { return !std::ranges::contains(state_->scene.hiddenSeams, seam); }
const std::vector<SeamId>& Session::hiddenSeams() const { return state_->scene.hiddenSeams; }

void Session::setMeasurementShown(MeasurementId measurement, bool shown) {
    if (!document().contains(measurement) || !keep(state_->scene.hiddenMeasurements, measurement, !shown)) return;
    note(shown ? "Show a measurement" : "Hide a measurement");
    ++state_->sceneVersion;
}

bool Session::measurementShown(MeasurementId measurement) const { return !std::ranges::contains(state_->scene.hiddenMeasurements, measurement); }
const std::vector<MeasurementId>& Session::hiddenMeasurements() const { return state_->scene.hiddenMeasurements; }

// A panel, seam or measurement that is gone takes with it what was set for it: its id may be given out again.
void Session::forgetTheGone() {
    if (eraseGone(state_->scene.hidden, document()) > 0) ++state_->sceneVersion;
    if (eraseGone(state_->scene.hiddenSeams, document()) > 0) ++state_->sceneVersion;
    if (eraseGone(state_->scene.hiddenMeasurements, document()) > 0) ++state_->sceneVersion;
    if (eraseGone(state_->scene.inactive, document()) + eraseGone(state_->scene.frozen, document()) > 0) {
        state_->simulation->leaveOut(state_->scene.inactive, state_->scene.frozen);
        ++state_->sceneVersion;
    }
}

// ---- The body --------------------------------------------------------------------

bool Session::bodyReady() const { return state_->body.readyFor(document().avatar()); }
const std::optional<std::string>& Session::bodyProblem() const { return state_->body.problem(); }
std::optional<double> Session::bodyProgress() const { return state_->body.progress(); }
const BodySurface& Session::bodySurface() const { return state_->body.surface(); }
bool Session::bodyPresent() const { return !state_->scene.bodyHidden; }
bool Session::bodySeeThrough() const { return state_->scene.bodySeeThrough; }
bool Session::previewingBody() const { return state_->body.showingInstead(); }
const std::shared_ptr<const BodySurface>& Session::sharedBody() const { return state_->body.shown(); }

void Session::setBodyPresent(bool present) {
    if (bodyPresent() == present) return;
    note(present ? "Show the body" : "Hide the body");
    pauseForChange();  // hidden, the body takes no part
    state_->scene.bodyHidden = !present;
    ++state_->sceneVersion;
}

void Session::setBodySeeThrough(bool seeThrough) {
    if (bodySeeThrough() == seeThrough) return;
    note(seeThrough ? "See through the body" : "Make the body solid");
    state_->scene.bodySeeThrough = seeThrough;
    ++state_->sceneVersion;
}

bool Session::groundPresent() const { return !state_->scene.groundOff; }

void Session::setGroundPresent(bool present) {
    if (groundPresent() == present) return;
    note(present ? "Show the ground" : "Hide the ground");
    pauseForChange();  // the cloth meets another floor
    state_->scene.groundOff = !present;
    ++state_->sceneVersion;
}

sim::Watched Session::clothWatched() const { return state_->clothWatched; }

void Session::setClothWatched(sim::Watched watched) {
    if (clothWatched() == watched) return;
    state_->clothWatched = watched;
    state_->simulation->setWatched(watched);
}

void Session::previewBody(std::shared_ptr<const BodySurface> body) {
    if (state_->body.showInstead(std::move(body))) ++state_->sceneVersion;
}

void Session::followAvatar() {
    if (!state_->body.follow(document().avatar())) return;
    // The cloth starts again on another body; the drape on the one before is kept for undo.
    keepDrape();
    dropCloth();
    ++state_->sceneVersion;
}

//----------------------------------------------------------------------------
// Another document, what is saved, and the export.

bool Session::open(Document document, SceneState state) {
    note("Open a pattern");
    try {
        editor_.replace(std::move(document));  // first: until it is done, nothing has changed
    } catch (const std::bad_alloc&) {
        return false;
    }
    dropCloth();
    state_->simulation->callOff();  // now: making the mesh below wants the cores
    state_->playedAt.reset();
    state_->mesher.forget();
    state_->drapes.clear();
    state_->body.showInstead(nullptr);
    const std::optional<SavedDrape> drape = std::exchange(state.drape, std::nullopt);
    state_->scene = std::move(state);
    forgetTheGone();
    state_->simulation->leaveOut(state_->scene.inactive, state_->scene.frozen);
    followAvatar();
    state_->shownStep = editor_.step();
    // The mesh is of this document before any frame: the views and Play have no other to start from.
    if (drape) {
        hang(*drape);
    } else {
        state_->mesher.remesh(editor_, true);
        state_->mesher.arrange(editor_.document(), true);
    }
    markSaved();
    ++state_->sceneVersion;
    return true;
}

SceneState Session::state() const {
    SceneState state = state_->scene;
    eraseGone(state.inactive, document());  // a panel just removed, not yet forgotten
    eraseGone(state.frozen, document());
    eraseGone(state.hidden, document());
    eraseGone(state.hiddenSeams, document());
    eraseGone(state.hiddenMeasurements, document());
    if (!clothShown()) return state;
    const ClothNews& cloth = state_->cloth;
    SavedDrape drape{.time = cloth.time, .sewing = cloth.sewing, .eagerness = cloth.going.eagerness, .pushedOut = cloth.going.pushedOut, .searchedWithin = cloth.going.searchedAt.empty() ? 0.0 : cloth.going.searchedWithin, .lookedForParts = cloth.going.lookedForParts, .panels = {}};
    const std::vector<sim::PanelMesh>& panels = cloth.mesh->panels;
    for (std::size_t p = 0; p < panels.size() && p < cloth.positions.size(); ++p) {
        const sim::PanelMesh& panel = panels[p];
        const std::vector<Vec3>& at = cloth.positions[p];
        if (panel.triangles.empty() || at.size() != panel.points.size() || !document().contains(panel.panel)) continue;
        const bool draped = std::ranges::contains(cloth.draped, static_cast<std::uint32_t>(p));
        drape.panels.push_back({.panel = panel.panel, .anchor = panel.anchor, .flat = panel.points, .at = at, .triangles = panel.triangles, .draped = draped});
        if (p < cloth.going.eagernessOfParts.size()) drape.panels.back().eagernessOfParts = cloth.going.eagernessOfParts[p];
        if (p < cloth.going.leastOfParts.size() && std::isfinite(cloth.going.leastOfParts[p])) drape.panels.back().leastOfParts = cloth.going.leastOfParts[p];
        if (p < cloth.going.speeds.size() && cloth.going.speeds[p].size() == at.size()) drape.panels.back().speed = cloth.going.speeds[p];
        if (p < cloth.going.searchedAt.size() && cloth.going.searchedAt[p].size() == at.size()) drape.panels.back().searchedAt = cloth.going.searchedAt[p];
        if (p < cloth.going.skinFoundAt.size() && cloth.going.skinFoundAt[p].size() == at.size()) drape.panels.back().skinFoundAt = cloth.going.skinFoundAt[p];
        if (p < cloth.going.stopped.size()) drape.panels.back().stopped = cloth.going.stopped[p];
        if (p < cloth.going.goesWith.size() && cloth.going.goesWith[p] && document().contains(panels[*cloth.going.goesWith[p]].panel)) drape.panels.back().goesWith = panels[*cloth.going.goesWith[p]].panel;
    }
    if (!drape.panels.empty()) state.drape = std::move(drape);
    return state;
}

// Hangs a drape from a file on the document's mesh, paused. Where a panel is
// meshed as it was when it was saved, every particle is exactly where it was;
// where it is not (a later version may mesh otherwise), the cloth is carried
// over as it is after a change of the pattern.
void Session::hang(const SavedDrape& drape) {
    ClothMesher& mesher = state_->mesher;
    sim::ClothMesh then;
    sim::Placement thenAt;
    sim::Going thenGoing{.speeds = {}, .eagerness = drape.eagerness, .pushedOut = drape.pushedOut, .lookedForParts = drape.lookedForParts, .searchedAt = {}, .searchedWithin = drape.searchedWithin};
    for (const DrapedPanel& draped : drape.panels) {
        if (draped.triangles.empty() || draped.at.size() != draped.flat.size()) continue;
        sim::PanelMesh panel;
        panel.panel = draped.panel;
        panel.points = draped.flat;
        panel.triangles = draped.triangles;
        panel.anchor = draped.anchor;
        if (document().contains(draped.panel)) panel.particleDistance = document().get(draped.panel).particleDistance.value_or(defaultParticleDistance);
        then.panels.push_back(std::move(panel));
        thenAt.push_back(draped.at);
        thenGoing.speeds.push_back(draped.speed);
        thenGoing.eagernessOfParts.push_back(draped.eagernessOfParts);
        thenGoing.leastOfParts.push_back(draped.leastOfParts.value_or(std::numeric_limits<double>::infinity()));
        thenGoing.searchedAt.push_back(draped.searchedAt);
    }
    mesher.make(editor_, {.panels = state_->scene.frozen, .before = std::make_shared<const sim::ClothMesh>(then)});
    mesher.arrange(document(), true);
    if (then.panels.empty()) return;
    const std::shared_ptr<const sim::ClothMesh>& mesh = mesher.mesh();

    sim::Placement positions = mesher.arranged();
    positions.resize(mesh->panels.size());
    sim::Going going{.speeds = std::vector<std::vector<Vec3>>(mesh->panels.size()), .eagerness = drape.eagerness, .pushedOut = drape.pushedOut};
    going.eagernessOfParts.assign(mesh->panels.size(), 1.0), going.leastOfParts.assign(mesh->panels.size(), std::numeric_limits<double>::infinity());
    going.searchedAt.resize(mesh->panels.size()), going.searchedWithin = drape.searchedWithin;
    going.stopped.resize(mesh->panels.size()), going.goesWith.resize(mesh->panels.size()), going.skinFoundAt.resize(mesh->panels.size());
    std::vector<std::size_t> otherwise;  // panels meshed differently now
    std::vector<std::uint32_t> draped;   // panels whose cloth has hung
    // Files of earlier versions say it only while seams were closing: closed, what took part had hung.
    const bool says = drape.sewing || std::ranges::any_of(drape.panels, &DrapedPanel::draped);
    for (std::size_t p = 0; p < mesh->panels.size(); ++p) {
        const sim::PanelMesh& now = mesh->panels[p];
        const auto was = std::ranges::find(then.panels, now.panel, &sim::PanelMesh::panel);
        if (was == then.panels.end()) continue;
        const auto saved = std::ranges::find(drape.panels, now.panel, &DrapedPanel::panel);
        if (saved != drape.panels.end() && (says ? saved->draped : !std::ranges::contains(state_->scene.inactive, now.panel))) draped.push_back(static_cast<std::uint32_t>(p));
        const bool same = was->triangles == now.triangles && std::ranges::equal(was->points, now.points, [](const Vec2& a, const Vec2& b) {
                              return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-9;
                          });
        const auto old = static_cast<std::size_t>(was - then.panels.begin());
        if (same) positions[p] = thenAt[old], going.speeds[p] = thenGoing.speeds[old], going.searchedAt[p] = thenGoing.searchedAt[old], going.eagernessOfParts[p] = thenGoing.eagernessOfParts[old], going.leastOfParts[p] = thenGoing.leastOfParts[old];
        else otherwise.push_back(p);
        if (!same || saved == drape.panels.end()) continue;
        going.stopped[p] = saved->stopped, going.skinFoundAt[p] = saved->skinFoundAt;
        if (const auto with = std::ranges::find(mesh->panels, saved->goesWith, &sim::PanelMesh::panel); with != mesh->panels.end()) going.goesWith[p] = static_cast<std::uint32_t>(with - mesh->panels.begin());
    }
    // Carried over, the cloth crosses elsewhere: what is on the wrong side is looked for at once.
    if (otherwise.empty()) going.lookedForParts = drape.lookedForParts;
    else {
        const sim::Cloth old = sim::Cloth::resumed(then, thenAt, drape.time, true, thenGoing);
        const sim::Cloth carried = sim::Cloth::continued(*mesh, mesher.arranged(), old, then);
        sim::Going carriedGoing;
        carried.going(carriedGoing);
        for (std::size_t p : otherwise) {
            positions[p] = carried.positions()[p];
            going.speeds[p] = std::move(carriedGoing.speeds[p]);
        }
    }

    state_->simulation->resume(mesh, positions, drape.time, drape.sewing, state_->bodyForCloth(), draped, going);
    state_->bodyInUse = state_->bodyNow();
    state_->clothPlaced = mesher.places();
    holdAsTold(mesh, std::move(positions), drape.time, drape.sewing, std::move(draped), std::move(going));
}

bool Session::clothAsSaved() const {
    const State::Saved& saved = state_->saved;
    const ClothNews& cloth = state_->cloth;
    if (!clothShown() || !saved.cloth) return clothShown() == saved.cloth;
    if (cloth.time != saved.time) return false;
    return std::ranges::equal(cloth.positions, saved.positions, [](const std::vector<Vec3>& now, const std::vector<Vec3>& then) {
        // Far below what can be seen: a drape carried over to the same mesh comes out this near.
        return std::ranges::equal(now, then, [](Vec3 a, Vec3 b) {
            const Vec3 off = a - b;
            return std::abs(off.x) <= 1e-6 && std::abs(off.y) <= 1e-6 && std::abs(off.z) <= 1e-6;
        });
    });
}

bool Session::unsaved() const {
    const auto same = [](const auto& a, const auto& b) { return std::ranges::is_permutation(a, b); };
    const SceneState& now = state_->scene;
    const SceneState& saved = state_->saved.scene;
    return editor_.unsaved() || now.bodyHidden != saved.bodyHidden || now.bodySeeThrough != saved.bodySeeThrough || now.groundOff != saved.groundOff || !same(now.inactive, saved.inactive) || !same(now.frozen, saved.frozen) ||
           !same(now.hidden, saved.hidden) || !same(now.hiddenSeams, saved.hiddenSeams) ||
           !same(now.hiddenMeasurements, saved.hiddenMeasurements) || clothShown() != state_->saved.cloth || state_->clothMoved;
}

void Session::markSaved() {
    editor_.markSaved();
    state_->saved = {.scene = state_->scene, .cloth = clothShown(), .time = 0.0, .positions = {}};
    if (state_->saved.cloth) {
        state_->saved.time = state_->cloth.time;
        state_->saved.positions = state_->cloth.positions;
    }
    state_->clothMoved = false;
}

// ---- Export --------------------------------------------------------------------------

bool Session::hasGarment() const {
    const Document& doc = document();
    // The panels meshOf() makes cloth of.
    return std::ranges::any_of(editor_.shapes().panels, [&](const PanelResult& panel) {
        return doc.contains(panel.panel) && !doc.get(panel.panel).construction && !panel.pattern.edges.empty();
    });
}

std::expected<sim::Obj, std::string> Session::obj() {
    note("Export OBJ");
    followBody();
    followShapes(true);
    if (state_->mesher.failed(editor_.meshVersion())) {
        state_->toTell.reset();  // said here
        return std::unexpected("The cloth mesh could not be made, so there is nothing to export of the pattern as it is. Undo the last change and export again.");
    }
    if (state_->simulation->exists()) state_->simulation->waitForChanges();
    if (const std::optional<std::string> problem = takeNews()) return std::unexpected(*problem + " Export again.");
    sim::Obj obj = sim::objOf(document(), shownMesh(), shownPositions(), {.leftOut = state_->scene.hidden});
    if (obj.panels > 0) return obj;
    if (obj.leftOut > 0) return std::unexpected("There is nothing to export: the panels with cloth are hidden. Show one in the Outliner and export again.");
    return std::unexpected("There is nothing to export. Draw a panel on the table, or put right the one that has no cloth, and export again.");
}

} // namespace twintailor::session
