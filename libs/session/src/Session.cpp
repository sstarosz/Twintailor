#include "twintailor/session/Session.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <limits>
#include <memory>
#include <new>
#include <numeric>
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
#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/sim/Export.h"
#include "AvatarBody.h"
#include "ClothMesher.h"
#include "Drapes.h"

namespace twintailor::session {

namespace {

// Takes out what names something the document no longer has; how many went.
template <class Id>
std::size_t eraseGone(std::vector<Id>& list,
                      const Document& doc) {
    return std::erase_if(list, [&](Id id) { return !doc.contains(id); });
}

}  // namespace

struct Session::State {
    explicit State(Threading threading) : mesher(threading), simulation(threading) {}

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
    std::vector<Measurement> measured;                                           // the measurements the scene was last of
    std::vector<std::pair<FabricColour, std::optional<FabricColour>>> coloured;  // and each panel's colours, front and back
    std::uint64_t measuredAt = 0;                                                // the document's version when they were looked at

    // The cloth in motion.
    SimulationController simulation;
    ClothNews cloth;
    bool simulating = false;
    std::optional<std::uint64_t> playedAt;  // the state of the history that Play last made
    // What the simulator was last given, and where each panel stood then. A pattern is given before Play already, so that
    // the cloth is there when it begins.
    std::shared_ptr<const sim::ClothMesh> meshInUse;
    std::vector<Placed> clothPlaced;
    std::shared_ptr<const sim::ClothMesh> meshFailed;  // no cloth could be made of it: not tried again before Play
    bool clothStarted = false;                         // it has been let run since the last Reset, or a drape was put back
    sim::Environment environmentInUse;                 // what the cloth was last told
    sim::Watched clothWatched = sim::Watched::Nothing;
    struct Held {
        PanelId panel;
        std::uint32_t point;  // of its mesh
    };
    std::optional<Held> held;
    std::optional<Edit> pull;  // the edit the cloth is being pulled in

    // The scene as it was last saved, to tell whether it has changed since.
    struct Saved {
        SceneState scene;
        bool cloth = false;  // whether there was cloth
        std::shared_ptr<const sim::State> state = sim::noState;
    };
    Saved saved;
    bool clothMoved = false;  // the cloth differs from the saved one: worked out when news of it comes

    // Whether a panel that stood still in this cloth is free now: its seams may stand open, and are to be drawn in again.
    bool takesOneBack(const sim::State& then) const {
        const auto active = [&](PanelId panel) { return !std::ranges::contains(scene.inactive, panel); };
        return std::ranges::any_of(then.leftOut, active) || std::ranges::any_of(then.frozen, [&](PanelId panel) {
                   return active(panel) && !std::ranges::contains(scene.frozen, panel);
               });
    }

    // What the cloth meets: a hidden body is out of it.
    sim::Environment environment() const { return {.body = scene.bodyHidden ? sim::Body{} : body.prepared(), .ground = scene.ground}; }
};

Session::Session(Document document,
                 Threading threading)
    : m_editor(std::move(document)), m_state(std::make_unique<State>(threading)) {
    followAvatar();
}

Session::~Session() = default;

// ---- The log -------------------------------------------------------------------------

void Session::keepLog(std::string file,
                      std::string heading) {
    m_state->log.emplace(std::move(file), std::move(heading));
}

void Session::note(std::string_view what) {
    if (m_state->log) {
        m_state->log->note(what);
    }
}

void Session::endLog() {
    if (!m_state->log) {
        return;
    }
    const std::string file = m_state->log->file();
    m_state->log.reset();
    std::error_code ignored;
    std::filesystem::remove(filePath(file), ignored);
}

void Session::noteCommand(std::string_view name) { note(name); }

void Session::notePreview(Edit edit,
                          std::string_view name) {
    const std::pair shown{edit.number, name};
    if (!m_state->log || m_state->previewed == shown) {
        return;
    }
    m_state->previewed = shown;
    note(std::format("{}, previewed", name));
}

// ---- Commands, edits and the history -------------------------------------------------

Edit Session::begin() {
    const Edit edit = m_editor.begin();
    letGoAfterThePull();
    return edit;
}

void Session::commit(Edit edit) {
    if (m_editor.editing(edit) && m_editor.unfinished()) {
        note("Commit");
    }
    m_editor.commit(edit);
    letGoAfterThePull();
}

bool Session::cancel(Edit edit) {
    if (m_editor.editing(edit) && m_editor.unfinished()) {
        note("Cancel");
    }
    const bool taken = m_editor.cancel(edit);  // the drape of the state before comes back at the next update
    letGoAfterThePull();
    return taken;
}

bool Session::undo() {
    if (m_editor.canUndo()) {
        note("Undo");
    }
    const bool moved = m_editor.undo();
    if (moved) {
        pauseForChange();
    }
    letGoAfterThePull();
    return moved;
}

bool Session::redo() {
    if (m_editor.canRedo()) {
        note("Redo");
    }
    const bool moved = m_editor.redo();
    if (moved) {
        pauseForChange();
    }
    letGoAfterThePull();
    return moved;
}

// ---- Following the document ----------------------------------------------------------

std::optional<std::string> Session::update(bool meshWanted) {
    followBody();
    std::optional<std::string> news;
    if (meshWanted) {
        followShapes(false);
        if (simulating() && bodyReady() && m_state->clothStarted) {
            m_state->simulation.play();
        } else {
            m_state->simulation.pause();
        }
        m_state->simulation.advance();
        news = takeNews();
    } else {
        m_state->simulation.pause();
        // An undo or redo brings its drape back all the same: a file holds the cloth there is.
        if (m_editor.step() != m_state->shownStep) {
            followShapes(false);
        }
        news = takeNews();
    }
    if (!news) {
        news = std::exchange(m_state->toTell, std::nullopt);  // anything else is told next time
    }
    if (news) {
        note("A problem to tell:");  // two lines: nothing is put together while memory may be short
        note(*news);
    }
    return news;
}

void Session::followBody() {
    followAvatar();
    if (std::optional<std::string> failed = m_state->body.takeIfReady()) {
        m_state->toTell = std::move(failed);
    }
    forgetTheGone();
}

//----------------------------------------------------------------------------
// The cloth: pulled and reset, and its drapes in the history.

// The cloth is as it was at another moment: from now on, before the thread has told of it. A state of the
// history left in between keeps it, and a file holds it.
void Session::putCloth(std::shared_ptr<const sim::State> state) {
    m_state->simulation.setState(state);
    m_state->clothStarted = true;
    m_state->meshInUse = state->mesh;
    m_state->clothPlaced = m_state->mesher.places();
    ClothNews& cloth = m_state->cloth;
    cloth.state = std::move(state);
    cloth.open.clear();
    cloth.failed = false;
    m_state->clothMoved = m_state->saved.cloth && !clothAsSaved();
    ++m_state->sceneVersion;
}

void Session::play() {
    if (m_state->simulating) {
        return;
    }
    note("Play");
    if (!m_editor.unfinished()) {
        keepForPlay();
    }
    m_state->simulating = true;
}

void Session::pause() {
    if (!m_state->simulating) {
        return;
    }
    note("Pause");
    release();  // in the middle of a pull, the cloth stands still
    m_state->simulating = false;
}

// Playing is an undo step: the drape as it hangs now, or none, is kept for the state before it, and undo puts
// the cloth back so. In the middle of a change (a drag) it is not: that change is the step. Played again with
// nothing done since the last Play, it goes on in that step: paused and played again, it is one run of the cloth.
void Session::keepForPlay() {
    if (m_state->playedAt == m_editor.step()) {
        return;
    }
    catchUp();  // the cloth kept is that of the state being left
    if (clothShown()) {
        keepDrape();
    } else {
        m_state->drapes.keep(m_editor, m_state->shownStep, std::nullopt);
    }
    const Edit play = begin();
    m_editor.addStep(play);
    m_editor.commit(play);  // not commit(): the log has the Play already
    m_state->shownStep = m_editor.step();
    m_state->playedAt = m_editor.step();
}

bool Session::simulating() const { return m_state->simulating; }

// With no cloth yet there is nothing a change could disturb, and Play stays as it was told.
void Session::pauseForChange() {
    if (!m_state->clothStarted) {
        return;
    }
    pause();
    m_state->simulation.pause();  // now: its thread must not step a cloth the change is handed to
}
bool Session::pulling() const { return m_state->held.has_value(); }
bool Session::clothShown() const { return m_state->clothStarted && m_state->cloth.state->mesh != nullptr; }
const ClothNews& Session::cloth() const { return m_state->cloth; }
const std::shared_ptr<const sim::ClothMesh>& Session::mesh() const { return m_state->mesher.mesh(); }
std::uint64_t Session::meshesMade() const { return m_state->mesher.made(); }
const sim::ClothMesh& Session::shownMesh() const { return clothShown() ? *m_state->cloth.state->mesh : *mesh(); }
const sim::Placement& Session::shownPositions() const {
    return clothShown() ? m_state->cloth.state->positions : m_state->mesher.arranged();
}
std::uint64_t Session::sceneVersion() const { return m_state->sceneVersion; }

bool Session::run(const ResetCloth& command) {
    noteCommand(ResetCloth::logName);
    catchUp();  // the cloth kept is that of the state being left
    const bool there = clothShown();
    // Naming every panel the cloth has is the Reset of all of it.
    const auto named = [&](const sim::PanelMesh& made) { return std::ranges::contains(command.panels, made.panel); };
    if (there && !command.panels.empty() && !std::ranges::all_of(m_state->cloth.state->mesh->panels, named)) {
        return resetPanels(command.panels);
    }
    if (there) {
        keepDrape();
        const Edit reset = begin();
        m_editor.addStep(reset);
        m_editor.commit(reset);  // not commit(): the log has the Reset already
        m_state->shownStep = m_editor.step();
        m_state->drapes.keep(m_editor, m_state->shownStep, std::nullopt);
    }
    clearCloth();
    return there;
}

// The named panels go back where they are arranged; the others keep their positions, at rest. The cloth is at
// rest from here, and the seams are drawn closed again: those of the panels reset, to the ones that keep their drape.
bool Session::resetPanels(const std::vector<PanelId>& panels) {
    const ClothNews& cloth = m_state->cloth;
    const std::vector<sim::PanelMesh>& made = cloth.state->mesh->panels;
    // Only a cloth made of the mesh that is arranged now can be set back by place.
    if (cloth.state->mesh != m_state->mesher.mesh()) {
        return false;
    }
    const sim::Placement& arranged = m_state->mesher.arranged();
    std::vector<std::uint32_t> reset;
    for (std::uint32_t i = 0; i < made.size(); ++i) {
        if (std::ranges::contains(panels, made[i].panel) && i < arranged.size() && i < cloth.state->positions.size() &&
            arranged[i].size() == cloth.state->positions[i].size()) {
            reset.push_back(i);
        }
    }
    if (reset.empty()) {
        return false;
    }

    keepDrape();
    const auto state = std::make_shared<sim::State>(sim::State{.mesh = cloth.state->mesh,
                                                               .positions = cloth.state->positions,
                                                               .time = cloth.state->time,
                                                               .sewing = true,
                                                               .draped = cloth.state->draped,
                                                               .leftOut = cloth.state->leftOut,
                                                               .frozen = cloth.state->frozen});
    for (const std::uint32_t i : reset) {
        state->positions[i] = arranged[i];
    }
    std::erase_if(state->draped, [&](std::uint32_t i) { return std::ranges::contains(reset, i); });

    const Edit step = begin();
    m_editor.addStep(step);
    m_editor.commit(step);  // not commit(): the log has the Reset already
    m_state->shownStep = m_editor.step();
    m_state->drapes.keep(m_editor, m_state->shownStep, Drape{state});

    m_state->held.reset();
    m_state->pull.reset();
    pauseForChange();  // now: a cloth that still runs would step on from the place it is put, and the panel would not be flat
    putCloth(state);
    return true;
}

void Session::clearCloth() {
    m_state->held.reset();
    m_state->pull.reset();
    m_state->simulation.clear();
    m_state->cloth.state = sim::noState;  // a cloth started next must not be taken for this one
    m_state->cloth.open.clear();
    m_state->simulating = false;
    m_state->clothMoved = false;
    m_state->clothStarted = false;
    m_state->meshInUse.reset();
    m_state->clothPlaced.clear();
    ++m_state->sceneVersion;
}

bool Session::preview(Edit edit,
                      const PullCloth& pull) {
    if (!m_editor.editing(edit)) {
        return false;
    }
    if (m_state->pull == edit) {
        if (m_state->held) {
            m_state->simulation.hold({.panel = m_state->held->panel, .point = m_state->held->point, .to = pull.to});
        }
        return pulling();
    }
    // An undo or redo that no frame has shown yet may bring another drape, or none.
    if (m_editor.step() != m_state->shownStep) {
        catchUp();
    }
    // While a body is being worked out there is nothing under the cloth yet: pulled, it would fall through.
    if (!clothShown() || !panelActive(pull.panel) || panelFrozen(pull.panel) || !bodyReady()) {
        return false;
    }
    const std::vector<sim::PanelMesh>& panels = m_state->cloth.state->mesh->panels;
    const auto found = std::ranges::find(panels, pull.panel, &sim::PanelMesh::panel);
    if (found == panels.end() || pull.point >= found->points.size()) {
        return false;
    }
    noteCommand(PullCloth::logName);
    // The pull is an undo step: the drape as it is now is kept for the state before it.
    keepDrape();
    m_editor.addStep(edit);
    m_state->shownStep = m_editor.step();
    m_state->pull = edit;
    m_state->held = State::Held{pull.panel, pull.point};
    m_state->simulation.hold({.panel = m_state->held->panel, .point = m_state->held->point, .to = pull.to});
    return true;
}

void Session::catchUp() {
    followBody();
    if (m_editor.step() != m_state->shownStep) {
        followShapes(false);
    }
    // With no cloth there is only one being made ready, which is not waited for.
    if (m_state->clothStarted) {
        m_state->simulation.waitForChanges();
    }
    if (std::optional<std::string> problem = takeNews()) {
        m_state->toTell = std::move(problem);
    }
}

void Session::release() {
    if (!m_state->held) {
        return;
    }
    m_state->held.reset();
    m_state->simulation.letGo();
}

void Session::letGoAfterThePull() {
    if (!m_state->pull || m_editor.editing(*m_state->pull)) {
        return;
    }
    m_state->pull.reset();
    release();
}

void Session::keepDrape() {
    if (!clothShown()) {
        return;
    }
    const ClothNews& cloth = m_state->cloth;
    m_state->drapes.keep(m_editor, m_state->shownStep, Drape{cloth.state});
}

void Session::followShapes(bool now) {
    // Undo and redo bring the drape back: the cloth is kept for each state of
    // the history as it was left, and put back when that state comes back. A
    // state a Reset left with no cloth comes back with none; one that nothing is
    // kept for keeps the cloth there is.
    std::optional<Drape> drapeBack;
    if (m_editor.step() != m_state->shownStep) {
        keepDrape();
        if (const std::optional<Drape>* kept = m_state->drapes.of(m_editor.step())) {
            if (*kept) {
                drapeBack = *kept;
            } else {
                clearCloth();
            }
        }
        m_state->shownStep = m_editor.step();
    }
    // The tapes on the body and the fabrics' colours are part of the scene. They change only with the document.
    if (m_editor.version() != m_state->measuredAt) {
        m_state->measuredAt = m_editor.version();
        std::vector<Measurement> measured;
        for (const MeasurementId id : document().measurements()) {
            measured.push_back(document().get(id));
        }
        if (measured != m_state->measured) {
            m_state->measured = std::move(measured);
            ++m_state->sceneVersion;
        }
        std::vector<std::pair<FabricColour, std::optional<FabricColour>>> coloured;
        for (const PanelId panel : document().panels()) {
            const Fabric& fabric = document().get(document().fabricOf(panel));
            coloured.emplace_back(fabric.front, fabric.back);
        }
        if (coloured != m_state->coloured) {
            m_state->coloured = std::move(coloured);
            ++m_state->sceneVersion;
        }
    }
    // A drape brought back is put on a mesh of the same outlines: made now, not in the background.
    ClothMesher& mesher = m_state->mesher;
    // A frozen panel keeps the particles that its cloth is made of.
    KeptPanels kept;
    if (drapeBack || m_state->clothStarted) {
        kept.panels = m_state->scene.frozen;
    }
    if (drapeBack) {
        kept.before = drapeBack->state->mesh;
    }
    const bool remeshed = mesher.remesh(m_editor, now || drapeBack.has_value(), kept);
    if (std::optional<std::string> failed = mesher.takeProblem()) {
        m_state->toTell = std::move(failed);
    }
    // Where its particles are arranged is worked out again only when the mesh or a placement changed.
    const bool rearranged = mesher.arrange(document(), remeshed);
    if (rearranged) {
        ++m_state->sceneVersion;
    }
    const std::vector<Placed>& placed = mesher.places();
    SimulationController& simulation = m_state->simulation;

    if (drapeBack) {
        m_state->held.reset();
        // With other panels taking part than took part in it, its seams may stand open: drawn in again.
        std::shared_ptr<const sim::State> state = drapeBack->state;
        if (m_state->takesOneBack(*state) && !state->sewing) {
            const auto sewnAgain = std::make_shared<sim::State>(*state);
            sewnAgain->sewing = true;
            state = sewnAgain;
        }
        putCloth(std::move(state));
    }

    const sim::Environment environment = m_state->environment();
    if (environment != m_state->environmentInUse) {
        simulation.setEnvironment(environment);
        m_state->environmentInUse = environment;
    }

    // The cloth follows the pattern: when the mesh has changed it is carried
    // over and stays draped; a panel placed somewhere else is carried there,
    // drape and all. Nothing here starts a panel again.
    std::vector<sim::Moved> moved;
    for (const Placed& panel : placed) {
        const Placed* was = findBy(m_state->clothPlaced, panel.panel, &Placed::panel);
        if (was && !(*was == panel)) {
            moved.push_back({panel.panel, sim::Motion{.before = was->arrangement, .after = panel.arrangement}});
        }
    }
    const bool another = m_state->meshInUse != mesher.mesh();
    // Cloth is not started on a mesh that another is about to replace: the drape would hang on how fast the computer
    // makes that one.
    const bool meshed = !mesher.behind(m_editor.meshVersion()) && !mesher.keepsMoreThan(kept);
    // Before Play the pattern is given once it stands still, not for every place a drag passes.
    const bool still = !m_editor.unfinished() && mesher.mesh() != m_state->meshFailed;
    if ((another || !moved.empty()) && (m_state->clothStarted || (meshed && (simulating() || still)))) {
        if (another) {
            m_state->held.reset();  // the simulation lets go too: its particles are numbered anew
        }
        if (!m_state->clothStarted) {
            moved.clear();  // it starts where it is arranged now
        }
        simulation.setModel(mesher.mesh(), mesher.arranged(), std::move(moved));
        m_state->meshInUse = mesher.mesh();
        m_state->clothPlaced = placed;
    }
    if (simulating() && bodyReady() && meshed) {
        m_state->clothStarted = true;
    }
}

std::optional<std::string> Session::takeNews() {
    if (!m_state->simulation.fetch(m_state->cloth)) {
        return std::nullopt;
    }
    ++m_state->sceneVersion;
    m_state->clothMoved = m_state->saved.cloth && !clothAsSaved();
    if (!m_state->cloth.failed) {
        return std::nullopt;
    }
    const std::string error = m_state->cloth.problem;
    m_state->meshFailed = m_state->meshInUse;
    clearCloth();  // should never happen; if it does, stop instead of drawing nonsense
    if (error.empty()) {
        return "The simulation went wrong and was reset.";
    }
    return std::format("The simulation stopped ({}) and was reset. Save your work before you play it again.", error);
}

//----------------------------------------------------------------------------
// The body, and what is hidden, deactivated and frozen.

namespace {

// Puts `id` into the list or takes it out; whether that changed anything.
template <class Id>
bool keep(std::vector<Id>& list,
          Id id,
          bool in) {
    if (std::ranges::contains(list, id) == in) {
        return false;
    }
    if (in) {
        list.push_back(id);
    } else {
        std::erase(list, id);
    }
    return true;
}

}  // namespace

// ---- Panels hidden, deactivated and frozen, seams and measurements hidden ---------------------------------

void Session::setPanelShown(PanelId panel,
                            bool shown) {
    if (!document().contains(panel) || !keep(m_state->scene.hidden, panel, !shown)) {
        return;
    }
    note(shown ? "Show a panel" : "Hide a panel");
    ++m_state->sceneVersion;
}

bool Session::panelShown(PanelId panel) const { return !std::ranges::contains(m_state->scene.hidden, panel); }
const std::vector<PanelId>& Session::hiddenPanels() const { return m_state->scene.hidden; }

void Session::setPanelActive(PanelId panel,
                             bool active) {
    if (!document().contains(panel) || !keep(m_state->scene.inactive, panel, !active)) {
        return;
    }
    note(active ? "Activate a panel" : "Deactivate a panel");
    if (!active) {
        keep(m_state->scene.frozen, panel, false);
    }
    tellWhatTakesPart(panel);
}

void Session::setPanelFrozen(PanelId panel,
                             bool frozen) {
    if (!document().contains(panel) || !keep(m_state->scene.frozen, panel, frozen)) {
        return;
    }
    note(frozen ? "Freeze a panel" : "Unfreeze a panel");
    if (frozen) {
        keep(m_state->scene.inactive, panel, false);
    }
    tellWhatTakesPart(panel);
}

void Session::tellWhatTakesPart(PanelId changed) {
    pauseForChange();
    if ((!panelActive(changed) || panelFrozen(changed)) && m_state->held && m_state->held->panel == changed) {
        release();
    }
    m_state->simulation.leaveOut(m_state->scene.inactive, m_state->scene.frozen);
    ++m_state->sceneVersion;
}

bool Session::panelActive(PanelId panel) const { return !std::ranges::contains(m_state->scene.inactive, panel); }
const std::vector<PanelId>& Session::inactivePanels() const { return m_state->scene.inactive; }
bool Session::panelFrozen(PanelId panel) const { return std::ranges::contains(m_state->scene.frozen, panel); }
const std::vector<PanelId>& Session::frozenPanels() const { return m_state->scene.frozen; }

void Session::setSeamShown(SeamId seam,
                           bool shown) {
    if (!document().contains(seam) || !keep(m_state->scene.hiddenSeams, seam, !shown)) {
        return;
    }
    note(shown ? "Show a seam" : "Hide a seam");
    ++m_state->sceneVersion;
}

bool Session::seamShown(SeamId seam) const { return !std::ranges::contains(m_state->scene.hiddenSeams, seam); }
const std::vector<SeamId>& Session::hiddenSeams() const { return m_state->scene.hiddenSeams; }

void Session::setMeasurementShown(MeasurementId measurement,
                                  bool shown) {
    if (!document().contains(measurement) || !keep(m_state->scene.hiddenMeasurements, measurement, !shown)) {
        return;
    }
    note(shown ? "Show a measurement" : "Hide a measurement");
    ++m_state->sceneVersion;
}

bool Session::measurementShown(MeasurementId measurement) const {
    return !std::ranges::contains(m_state->scene.hiddenMeasurements, measurement);
}
const std::vector<MeasurementId>& Session::hiddenMeasurements() const { return m_state->scene.hiddenMeasurements; }

// A panel, seam or measurement that is gone takes with it what was set for it: its id may be given out again.
void Session::forgetTheGone() {
    if (eraseGone(m_state->scene.hidden, document()) > 0) {
        ++m_state->sceneVersion;
    }
    if (eraseGone(m_state->scene.hiddenSeams, document()) > 0) {
        ++m_state->sceneVersion;
    }
    if (eraseGone(m_state->scene.hiddenMeasurements, document()) > 0) {
        ++m_state->sceneVersion;
    }
    if (eraseGone(m_state->scene.inactive, document()) + eraseGone(m_state->scene.frozen, document()) > 0) {
        m_state->simulation.leaveOut(m_state->scene.inactive, m_state->scene.frozen);
        ++m_state->sceneVersion;
    }
}

// ---- The body --------------------------------------------------------------------

bool Session::bodyReady() const { return m_state->body.readyFor(document().avatar()); }
const std::optional<std::string>& Session::bodyProblem() const { return m_state->body.problem(); }
std::optional<double> Session::bodyProgress() const { return m_state->body.progress(); }
const BodySurface& Session::bodySurface() const { return m_state->body.surface(); }
bool Session::bodyPresent() const { return !m_state->scene.bodyHidden; }
bool Session::bodySeeThrough() const { return m_state->scene.bodySeeThrough; }
bool Session::previewingBody() const { return m_state->body.showingInstead(); }
const std::shared_ptr<const BodySurface>& Session::sharedBody() const { return m_state->body.shown(); }

void Session::setBodyPresent(bool present) {
    if (bodyPresent() == present) {
        return;
    }
    note(present ? "Show the body" : "Hide the body");
    pauseForChange();  // hidden, the body takes no part
    m_state->scene.bodyHidden = !present;
    ++m_state->sceneVersion;
}

void Session::setBodySeeThrough(bool seeThrough) {
    if (bodySeeThrough() == seeThrough) {
        return;
    }
    note(seeThrough ? "See through the body" : "Make the body solid");
    m_state->scene.bodySeeThrough = seeThrough;
    ++m_state->sceneVersion;
}

const Ground& Session::ground() const { return m_state->scene.ground; }

void Session::setGround(const Ground& ground) {
    if (this->ground() == ground) {
        return;
    }
    note(std::format("Set the ground {}, at {:g} cm", ground.on ? "on" : "off", ground.height));
    pauseForChange();  // the cloth meets another ground
    m_state->scene.ground = ground;
    ++m_state->sceneVersion;
}

sim::Watched Session::clothWatched() const { return m_state->clothWatched; }

void Session::setClothWatched(sim::Watched watched) {
    if (clothWatched() == watched) {
        return;
    }
    m_state->clothWatched = watched;
    m_state->simulation.setWatched(watched);
}

void Session::previewBody(std::shared_ptr<const BodySurface> body) {
    if (m_state->body.showInstead(std::move(body))) {
        ++m_state->sceneVersion;
    }
}

void Session::followAvatar() {
    if (!m_state->body.follow(document().avatar())) {
        return;
    }
    // The cloth starts again on another body; the drape on the one before is kept for undo.
    keepDrape();
    clearCloth();
    ++m_state->sceneVersion;
}

//----------------------------------------------------------------------------
// Another document, what is saved, and the export.

bool Session::open(Document document,
                   SceneState state) {
    note("Open a pattern");
    try {
        m_editor.replace(std::move(document));  // first: until it is done, nothing has changed
    } catch (const std::bad_alloc&) {
        return false;
    }
    clearCloth();
    m_state->playedAt.reset();
    m_state->mesher.forget();
    m_state->drapes.clear();
    m_state->body.showInstead(nullptr);
    const std::optional<SavedDrape> drape = std::exchange(state.drape, std::nullopt);
    m_state->scene = std::move(state);
    forgetTheGone();
    m_state->simulation.leaveOut(m_state->scene.inactive, m_state->scene.frozen);
    followAvatar();
    m_state->shownStep = m_editor.step();
    // The mesh is of this document before any frame: the views and Play have no other to start from.
    if (drape) {
        hang(*drape);
    } else {
        m_state->mesher.remesh(m_editor, true);
        m_state->mesher.arrange(m_editor.document(), true);
    }
    markSaved();
    ++m_state->sceneVersion;
    return true;
}

SceneState Session::state() const {
    SceneState state = m_state->scene;
    eraseGone(state.inactive, document());  // a panel just removed, not yet forgotten
    eraseGone(state.frozen, document());
    eraseGone(state.hidden, document());
    eraseGone(state.hiddenSeams, document());
    eraseGone(state.hiddenMeasurements, document());
    if (!clothShown()) {
        return state;
    }
    const ClothNews& cloth = m_state->cloth;
    SavedDrape drape{.time = cloth.state->time,
                     .sewing = cloth.state->sewing || m_state->takesOneBack(*cloth.state),
                     .eagerness = cloth.state->memory.eagerness,
                     .pushedOut = cloth.state->memory.pushedOut,
                     .searchedWithin = cloth.state->memory.searchedAt.empty() ? 0.0 : cloth.state->memory.searchedWithin,
                     .lookedForParts = cloth.state->memory.lookedForParts,
                     .panels = {}};
    const std::vector<sim::PanelMesh>& panels = cloth.state->mesh->panels;
    for (std::size_t p = 0; p < panels.size() && p < cloth.state->positions.size(); ++p) {
        const sim::PanelMesh& panel = panels[p];
        const std::vector<Vec3>& at = cloth.state->positions[p];
        if (panel.triangles.empty() || at.size() != panel.points.size() || !document().contains(panel.panel)) {
            continue;
        }
        const bool draped = std::ranges::contains(cloth.state->draped, static_cast<std::uint32_t>(p));
        drape.panels.push_back(
            {.panel = panel.panel, .anchor = panel.anchor, .flat = panel.points, .at = at, .triangles = panel.triangles, .draped = draped});
        if (p < cloth.state->memory.eagernessOfParts.size()) {
            drape.panels.back().eagernessOfParts = cloth.state->memory.eagernessOfParts[p];
        }
        if (p < cloth.state->memory.leastOfParts.size() && std::isfinite(cloth.state->memory.leastOfParts[p])) {
            drape.panels.back().leastOfParts = cloth.state->memory.leastOfParts[p];
        }
        if (p < cloth.state->speeds.size() && cloth.state->speeds[p].size() == at.size()) {
            drape.panels.back().speed = cloth.state->speeds[p];
        }
        if (p < cloth.state->memory.searchedAt.size() && cloth.state->memory.searchedAt[p].size() == at.size()) {
            drape.panels.back().searchedAt = cloth.state->memory.searchedAt[p];
        }
        if (p < cloth.state->memory.skinFoundAt.size() && cloth.state->memory.skinFoundAt[p].size() == at.size()) {
            drape.panels.back().skinFoundAt = cloth.state->memory.skinFoundAt[p];
        }
        if (p < cloth.state->memory.stopped.size()) {
            drape.panels.back().stopped = cloth.state->memory.stopped[p];
        }
        if (const auto with = p < cloth.state->memory.goesWith.size() ? cloth.state->memory.goesWith[p] : std::nullopt;
            with && document().contains(panels[*with].panel)) {
            drape.panels.back().goesWith = panels[*with].panel;
        }
    }
    if (!drape.panels.empty()) {
        state.drape = std::move(drape);
    }
    return state;
}

// Hangs a drape from a file on the document's mesh, paused. Where a panel is
// meshed as it was when it was saved, every particle is exactly where it was;
// where it is not (a later version may mesh otherwise), the cloth is carried
// over as it is after a change of the pattern.
void Session::hang(const SavedDrape& drape) {
    ClothMesher& mesher = m_state->mesher;
    sim::ClothMesh then;
    sim::State thenState{.positions = {},
                         .time = drape.time,
                         .memory = {.eagerness = drape.eagerness,
                                    .pushedOut = drape.pushedOut,
                                    .lookedForParts = drape.lookedForParts,
                                    .searchedWithin = drape.searchedWithin}};
    for (const DrapedPanel& draped : drape.panels) {
        if (draped.triangles.empty() || draped.at.size() != draped.flat.size()) {
            continue;
        }
        sim::PanelMesh panel;
        panel.panel = draped.panel;
        panel.points = draped.flat;
        panel.triangles = draped.triangles;
        panel.anchor = draped.anchor;
        if (document().contains(draped.panel)) {
            panel.particleDistance = document().get(draped.panel).particleDistance.value_or(defaultParticleDistance);
        }
        then.panels.push_back(std::move(panel));
        thenState.positions.push_back(draped.at);
        thenState.speeds.push_back(draped.speed);
        thenState.memory.eagernessOfParts.push_back(draped.eagernessOfParts);
        thenState.memory.leastOfParts.push_back(draped.leastOfParts.value_or(std::numeric_limits<double>::infinity()));
        thenState.memory.searchedAt.push_back(draped.searchedAt);
    }
    thenState.mesh = std::make_shared<const sim::ClothMesh>(then);
    mesher.make(m_editor, {.panels = m_state->scene.frozen, .before = thenState.mesh});
    mesher.arrange(document(), true);
    if (then.panels.empty()) {
        return;
    }
    const std::shared_ptr<const sim::ClothMesh>& mesh = mesher.mesh();

    const std::size_t panels = mesh->panels.size();
    sim::State state{.mesh = mesh,
                     .positions = mesher.arranged(),
                     .speeds = std::vector<std::vector<Vec3>>(panels),
                     .time = drape.time,
                     .sewing = drape.sewing,
                     .leftOut = m_state->scene.inactive,
                     .frozen = m_state->scene.frozen,
                     .memory = {.eagerness = drape.eagerness, .pushedOut = drape.pushedOut, .searchedWithin = drape.searchedWithin}};
    state.positions.resize(panels);
    sim::SolverMemory& memory = state.memory;
    memory.eagernessOfParts.assign(panels, 1.0);
    memory.leastOfParts.assign(panels, std::numeric_limits<double>::infinity());
    memory.searchedAt.resize(panels);
    memory.stopped.resize(panels);
    memory.goesWith.resize(panels);
    memory.skinFoundAt.resize(panels);
    std::vector<std::size_t> otherwise;  // panels meshed differently now
    // Files of earlier versions say it only while seams were closing: closed, what took part had hung.
    const bool says = drape.sewing || std::ranges::any_of(drape.panels, &DrapedPanel::draped);
    for (std::size_t p = 0; p < mesh->panels.size(); ++p) {
        const sim::PanelMesh& now = mesh->panels[p];
        const auto was = std::ranges::find(then.panels, now.panel, &sim::PanelMesh::panel);
        if (was == then.panels.end()) {
            continue;
        }
        const auto saved = std::ranges::find(drape.panels, now.panel, &DrapedPanel::panel);
        if (saved != drape.panels.end() && (says ? saved->draped : !std::ranges::contains(m_state->scene.inactive, now.panel))) {
            state.draped.push_back(static_cast<std::uint32_t>(p));
        }
        const bool same = was->triangles == now.triangles && std::ranges::equal(was->points, now.points, [](const Vec2& a, const Vec2& b) {
                              return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-9;
                          });
        const auto old = static_cast<std::size_t>(was - then.panels.begin());
        if (same) {
            state.positions[p] = thenState.positions[old];
            state.speeds[p] = thenState.speeds[old];
            memory.searchedAt[p] = thenState.memory.searchedAt[old];
            memory.eagernessOfParts[p] = thenState.memory.eagernessOfParts[old];
            memory.leastOfParts[p] = thenState.memory.leastOfParts[old];
        } else {
            otherwise.push_back(p);
        }
        if (!same || saved == drape.panels.end()) {
            continue;
        }
        memory.stopped[p] = saved->stopped;
        memory.skinFoundAt[p] = saved->skinFoundAt;
        if (const auto with = std::ranges::find(mesh->panels, saved->goesWith, &sim::PanelMesh::panel); with != mesh->panels.end()) {
            memory.goesWith[p] = static_cast<std::uint32_t>(with - mesh->panels.begin());
        }
    }
    // Carried over, the cloth crosses elsewhere: what is on the wrong side is looked for at once.
    if (otherwise.empty()) {
        memory.lookedForParts = drape.lookedForParts;
    } else {
        thenState.draped.resize(then.panels.size());
        std::ranges::iota(thenState.draped, std::uint32_t{0});
        sim::Simulator carried;
        carried.setState(thenState);
        carried.setModel(mesh, mesher.arranged());
        sim::State carriedState;
        carried.copyState(carriedState);
        for (const std::size_t p : otherwise) {
            state.positions[p] = std::move(carriedState.positions[p]);
            state.speeds[p] = std::move(carriedState.speeds[p]);
        }
    }

    putCloth(std::make_shared<const sim::State>(std::move(state)));
}

bool Session::clothAsSaved() const {
    const State::Saved& saved = m_state->saved;
    const ClothNews& cloth = m_state->cloth;
    if (!clothShown() || !saved.cloth) {
        return clothShown() == saved.cloth;
    }
    if (cloth.state->time != saved.state->time) {
        return false;
    }
    return std::ranges::equal(cloth.state->positions, saved.state->positions,
                              [](const std::vector<Vec3>& now, const std::vector<Vec3>& then) {
                                  // Far below what can be seen: a drape carried over to the same mesh comes out this near.
                                  return std::ranges::equal(now, then, [](Vec3 a, Vec3 b) {
                                      const Vec3 off = a - b;
                                      return std::abs(off.x) <= 1e-6 && std::abs(off.y) <= 1e-6 && std::abs(off.z) <= 1e-6;
                                  });
                              });
}

bool Session::unsaved() const {
    const auto same = [](const auto& a, const auto& b) { return std::ranges::is_permutation(a, b); };
    const SceneState& now = m_state->scene;
    const SceneState& saved = m_state->saved.scene;
    return m_editor.unsaved() || now.bodyHidden != saved.bodyHidden || now.bodySeeThrough != saved.bodySeeThrough ||
           now.ground != saved.ground || !same(now.inactive, saved.inactive) || !same(now.frozen, saved.frozen) ||
           !same(now.hidden, saved.hidden) || !same(now.hiddenSeams, saved.hiddenSeams) ||
           !same(now.hiddenMeasurements, saved.hiddenMeasurements) || clothShown() != m_state->saved.cloth || m_state->clothMoved;
}

void Session::markSaved() {
    m_editor.markSaved();
    m_state->saved = {.scene = m_state->scene, .cloth = clothShown(), .state = m_state->cloth.state};
    m_state->clothMoved = false;
}

// ---- Export --------------------------------------------------------------------------

bool Session::hasGarment() const {
    const Document& doc = document();
    // The panels meshOf() makes cloth of.
    return std::ranges::any_of(m_editor.shapes().panels, [&](const PanelResult& panel) {
        return doc.contains(panel.panel) && !doc.get(panel.panel).construction && !panel.pattern.edges.empty();
    });
}

std::expected<sim::Obj, std::string> Session::obj() {
    note("Export OBJ");
    followBody();
    followShapes(true);
    if (m_state->mesher.failed(m_editor.meshVersion())) {
        m_state->toTell.reset();  // said here
        return std::unexpected(
            "The cloth mesh could not be made, so there is nothing to export of the pattern as it is. Undo the last change and export again.");
    }
    if (m_state->clothStarted) {
        m_state->simulation.waitForChanges();
    }
    if (const std::optional<std::string> problem = takeNews()) {
        return std::unexpected(*problem + " Export again.");
    }
    sim::Obj obj = sim::objOf(document(), shownMesh(), shownPositions(), {.leftOut = m_state->scene.hidden});
    if (obj.panels > 0) {
        return obj;
    }
    if (obj.leftOut > 0) {
        return std::unexpected("There is nothing to export: the panels with cloth are hidden. Show one in the Outliner and export again.");
    }
    return std::unexpected(
        "There is nothing to export. Draw a panel on the table, or put right the one that has no cloth, and export again.");
}

}  // namespace twintailor::session
