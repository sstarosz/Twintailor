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
#include "SimulationController.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/sim/Export.h"
#include "Drapes.h"

namespace twintailor::session {

namespace {

// Takes out what names something the document no longer has; how many went.
template <class Id>
std::size_t eraseGone(std::vector<Id>& list,
                      const Document& doc) {
    return std::erase_if(list, [&](Id id) { return !doc.contains(id); });
}

// Whether a panel that stood still in this cloth is free now: its seams may stand open, and are to be drawn in again.
bool freed(const Document& doc,
           const sim::ClothSnapshot& then) {
    const auto is = [&](PanelId panel, SimulationMode part) { return doc.contains(panel) && doc.get(panel).simulationMode == part; };
    return std::ranges::any_of(then.deactivated,
                               [&](PanelId panel) { return is(panel, SimulationMode::Active) || is(panel, SimulationMode::Frozen); }) ||
           std::ranges::any_of(then.frozen, [&](PanelId panel) { return is(panel, SimulationMode::Active); });
}

}  // namespace

struct Session::State {
    explicit State(Threading threading) : simulationController(threading) {}

    std::optional<ActionLog> log;
    std::optional<std::pair<std::uint64_t, std::string_view>> previewed;  // the preview last noted: its edit and command

    Drapes drapes;
    std::uint64_t shownStep = 0;        // the state of the history that the cloth is of
    std::optional<std::string> toTell;  // a problem update() has still to hand out
    // What is hidden, and the body's looks. Its drape stays empty: the cloth is below.
    SceneState scene;
    std::uint64_t sceneVersion = 1;
    // What the 3D view draws of the document beside the mesh, and the document's version when it was looked at.
    struct Drawn {
        struct Panel {
            PanelId panel;
            SimulationMode mode;
            FabricColour front;
            std::optional<FabricColour> back;
            friend bool operator==(const Panel&,
                                   const Panel&) = default;
        };
        std::vector<Measurement> measurements;
        std::vector<Panel> panels;
        Ground ground;
        bool bodyHidden = false;
        friend bool operator==(const Drawn&,
                               const Drawn&) = default;
    };
    Drawn drawn;
    std::uint64_t drawnAt = 0;

    std::shared_ptr<const BodySurface> bodyInstead;  // drawn in place of the avatar's (previewBody)

    // The cloth in motion.
    SimulationController simulationController;
    ClothNews cloth;
    std::shared_ptr<const sim::ClothSnapshot> arranged = simulationController.arranged();  // as last seen
    std::optional<std::uint64_t> playedAt;                                                 // the state of the history that Play last made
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
        std::shared_ptr<const sim::ClothSnapshot> snapshot = sim::noCloth;
    };
    Saved saved;
    bool clothMoved = false;  // the cloth differs from the saved one: worked out when news of it comes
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
        followShapes();
        m_state->simulationController.advance();
        news = takeNews();
    } else {
        m_state->simulationController.suspend();
        // An undo or redo brings its drape back all the same: a file holds the cloth there is.
        if (m_editor.step() != m_state->shownStep) {
            followShapes();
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
    if (std::optional<std::string> failed = m_state->simulationController.takeProblem()) {
        m_state->toTell = std::move(failed);
    }
    forgetTheGone();
}

//----------------------------------------------------------------------------
// The cloth: pulled and reset, and its drapes in the history.

// The cloth was put as it was at another moment: it is shown from now on, before the thread has told of it. A state of the
// history left in between keeps it, and a file holds it.
void Session::showCloth(std::shared_ptr<const sim::ClothSnapshot> snapshot) {
    ClothNews& cloth = m_state->cloth;
    cloth.snapshot = std::move(snapshot);
    cloth.open.clear();
    cloth.failed = false;
    m_state->clothMoved = m_state->saved.cloth && !clothAsSaved();
    ++m_state->sceneVersion;
}

void Session::play() {
    if (simulating()) {
        return;
    }
    note("Play");
    if (!m_editor.unfinished()) {
        keepForPlay();
    }
    m_state->simulationController.play();
}

void Session::pause() {
    if (!simulating()) {
        return;
    }
    note("Pause");
    release();                              // in the middle of a pull, the cloth stands still
    m_state->simulationController.pause();  // now: its thread must not step a cloth that a change is handed to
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

bool Session::simulating() const { return m_state->simulationController.playing(); }

// With no cloth yet there is nothing a change could disturb, and Play stays as it was told.
void Session::pauseForChange() {
    if (m_state->simulationController.started()) {
        pause();
    }
}
bool Session::pulling() const { return m_state->held.has_value(); }
bool Session::clothShown() const { return m_state->simulationController.started() && m_state->cloth.snapshot->mesh != nullptr; }
const ClothNews& Session::cloth() const { return m_state->cloth; }
const std::shared_ptr<const sim::ClothMesh>& Session::mesh() const { return m_state->simulationController.arranged()->mesh; }
std::uint64_t Session::meshesMade() const { return m_state->simulationController.meshesMade(); }
const sim::ClothSnapshot& Session::shownCloth() const {
    return clothShown() ? *m_state->cloth.snapshot : *m_state->simulationController.arranged();
}
std::uint64_t Session::sceneVersion() const { return m_state->sceneVersion; }

bool Session::run(const ResetCloth& command) {
    noteCommand(ResetCloth::logName);
    catchUp();  // the cloth kept is that of the state being left
    const bool there = clothShown();
    // Naming every panel the cloth has is the Reset of all of it.
    const auto named = [&](const sim::PanelMesh& made) { return std::ranges::contains(command.panels, made.panel); };
    if (there && !command.panels.empty() && !std::ranges::all_of(m_state->cloth.snapshot->mesh->panels, named)) {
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

bool Session::resetPanels(const std::vector<PanelId>& panels) {
    const sim::ClothSnapshot& cloth = *m_state->cloth.snapshot;
    // Only a cloth made of the mesh that is arranged now can be set back by place.
    if (cloth.mesh != mesh() ||
        std::ranges::none_of(cloth.mesh->panels, [&](const sim::PanelMesh& made) { return std::ranges::contains(panels, made.panel); })) {
        return false;
    }

    keepDrape();
    const auto snapshot =
        std::make_shared<const sim::ClothSnapshot>(sim::resetPanels(cloth, panels, m_state->simulationController.arranged()->positions));
    const Edit step = begin();
    m_editor.addStep(step);
    m_editor.commit(step);  // not commit(): the log has the Reset already
    m_state->shownStep = m_editor.step();
    m_state->drapes.keep(m_editor, m_state->shownStep, Drape{snapshot});

    m_state->held.reset();
    m_state->pull.reset();
    pauseForChange();  // now: a cloth that still runs would step on from the place it is put, and the panel would not be flat
    m_state->simulationController.setSnapshot(snapshot);
    showCloth(snapshot);
    return true;
}

void Session::clearCloth() {
    m_state->held.reset();
    m_state->pull.reset();
    m_state->simulationController.clear();
    m_state->cloth.snapshot = sim::noCloth;  // a cloth started next must not be taken for this one
    m_state->cloth.open.clear();
    m_state->clothMoved = false;
    ++m_state->sceneVersion;
}

bool Session::preview(Edit edit,
                      const PullCloth& pull) {
    if (!m_editor.editing(edit)) {
        return false;
    }
    if (m_state->pull == edit) {
        if (m_state->held) {
            m_state->simulationController.hold({.panel = m_state->held->panel, .point = m_state->held->point, .to = pull.to});
        }
        return pulling();
    }
    // An undo or redo that no frame has shown yet may bring another drape, or none.
    if (m_editor.step() != m_state->shownStep) {
        catchUp();
    }
    // While a body is being worked out there is nothing under the cloth yet: pulled, it would fall through.
    if (!clothShown() || !document().contains(pull.panel) || document().get(pull.panel).simulationMode != SimulationMode::Active ||
        !bodyReady()) {
        return false;
    }
    const std::vector<sim::PanelMesh>& panels = m_state->cloth.snapshot->mesh->panels;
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
    m_state->simulationController.hold({.panel = m_state->held->panel, .point = m_state->held->point, .to = pull.to});
    return true;
}

void Session::catchUp() {
    followBody();
    if (m_editor.step() != m_state->shownStep) {
        followShapes();
    }
    // With no cloth there is only one being made ready, which is not waited for.
    if (m_state->simulationController.started()) {
        m_state->simulationController.waitForChanges();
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
    m_state->simulationController.letGo();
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
    m_state->drapes.keep(m_editor, m_state->shownStep, Drape{cloth.snapshot});
}

void Session::followShapes() {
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
    if (m_editor.version() != m_state->drawnAt) {
        m_state->drawnAt = m_editor.version();
        State::Drawn drawn{.ground = document().ground(), .bodyHidden = document().bodyHidden()};
        for (const MeasurementId id : document().measurements()) {
            drawn.measurements.push_back(document().get(id));
        }
        for (const PanelId panel : document().panels()) {
            const Fabric& fabric = document().get(document().fabricOf(panel));
            drawn.panels.push_back({panel, document().get(panel).simulationMode, fabric.front, fabric.back});
        }
        if (drawn != m_state->drawn) {
            m_state->drawn = std::move(drawn);
            ++m_state->sceneVersion;
        }
    }
    if (drapeBack) {
        m_state->held.reset();
        m_state->simulationController.setDocument(m_editor, drapeBack->snapshot);
        showCloth(drapeBack->snapshot);
    } else {
        m_state->simulationController.setDocument(m_editor);
    }
    followArranged();
}

void Session::followArranged() {
    if (std::optional<std::string> failed = m_state->simulationController.takeProblem()) {
        m_state->toTell = std::move(failed);
    }
    const std::shared_ptr<const sim::ClothSnapshot>& arranged = m_state->simulationController.arranged();
    if (arranged == m_state->arranged) {
        return;
    }
    if (arranged->mesh != m_state->arranged->mesh) {
        m_state->held.reset();  // the controller lets go too: the particles are numbered anew
    }
    m_state->arranged = arranged;
    ++m_state->sceneVersion;
}

std::optional<std::string> Session::takeNews() {
    if (!m_state->simulationController.fetch(m_state->cloth)) {
        return std::nullopt;
    }
    ++m_state->sceneVersion;
    m_state->clothMoved = m_state->saved.cloth && !clothAsSaved();
    if (!m_state->cloth.failed) {
        return std::nullopt;
    }
    const std::string error = m_state->cloth.problem;
    clearCloth();  // should never happen; if it does, stop instead of drawing nonsense
    if (error.empty()) {
        return "The simulation went wrong and was reset.";
    }
    return std::format("The simulation stopped ({}) and was reset. Save your work before you play it again.", error);
}

//----------------------------------------------------------------------------
// The body, and what is hidden.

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

// ---- Panels, seams and measurements hidden ---------------------------------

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
}

// ---- The body --------------------------------------------------------------------

bool Session::bodyReady() const { return m_state->simulationController.body().readyFor(document().avatar()); }
const std::optional<std::string>& Session::bodyProblem() const { return m_state->simulationController.body().problem(); }
std::optional<double> Session::bodyProgress() const { return m_state->simulationController.body().progress(); }
const BodySurface& Session::bodySurface() const { return *m_state->simulationController.body().surface(); }
bool Session::bodySeeThrough() const { return m_state->scene.bodySeeThrough; }
bool Session::previewingBody() const { return m_state->bodyInstead != nullptr; }
const std::shared_ptr<const BodySurface>& Session::sharedBody() const {
    return m_state->bodyInstead ? m_state->bodyInstead : m_state->simulationController.body().surface();
}

void Session::setBodySeeThrough(bool seeThrough) {
    if (bodySeeThrough() == seeThrough) {
        return;
    }
    note(seeThrough ? "See through the body" : "Make the body solid");
    m_state->scene.bodySeeThrough = seeThrough;
    ++m_state->sceneVersion;
}

sim::Watched Session::clothWatched() const { return m_state->clothWatched; }

void Session::setClothWatched(sim::Watched watched) {
    if (clothWatched() == watched) {
        return;
    }
    m_state->clothWatched = watched;
    m_state->simulationController.setWatched(watched);
}

void Session::previewBody(std::shared_ptr<const BodySurface> body) {
    if (m_state->bodyInstead != body) {
        m_state->bodyInstead = std::move(body);
        ++m_state->sceneVersion;
    }
}

void Session::followAvatar() {
    if (!m_state->simulationController.setAvatar(document().avatar())) {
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
    m_state->simulationController.forget();
    m_state->drapes.clear();
    m_state->bodyInstead.reset();
    const std::optional<SavedDrape> drape = std::exchange(state.drape, std::nullopt);
    m_state->scene = std::move(state);
    forgetTheGone();
    followAvatar();
    m_state->shownStep = m_editor.step();
    // The mesh is of this document before any frame: the views and Play have no other to start from.
    if (drape) {
        hang(*drape);
    } else {
        m_state->simulationController.setDocumentNow(m_editor);
    }
    followArranged();
    markSaved();
    ++m_state->sceneVersion;
    return true;
}

SceneState Session::state() const {
    SceneState state = m_state->scene;
    eraseGone(state.hidden, document());  // a panel just removed, not yet forgotten
    eraseGone(state.hiddenSeams, document());
    eraseGone(state.hiddenMeasurements, document());
    if (!clothShown()) {
        return state;
    }
    const ClothNews& cloth = m_state->cloth;
    SavedDrape drape{.time = cloth.snapshot->time,
                     .sewing = cloth.snapshot->sewing || freed(document(), *cloth.snapshot),
                     .eagerness = cloth.snapshot->memory.eagerness,
                     .pushedOut = cloth.snapshot->memory.pushedOut,
                     .searchedWithin = cloth.snapshot->memory.searchedAt.empty() ? 0.0 : cloth.snapshot->memory.searchedWithin,
                     .lookedForParts = cloth.snapshot->memory.lookedForParts,
                     .panels = {}};
    const std::vector<sim::PanelMesh>& panels = cloth.snapshot->mesh->panels;
    for (std::size_t p = 0; p < panels.size() && p < cloth.snapshot->positions.size(); ++p) {
        const sim::PanelMesh& panel = panels[p];
        const std::vector<Vec3>& at = cloth.snapshot->positions[p];
        if (panel.triangles.empty() || at.size() != panel.points.size() || !document().contains(panel.panel)) {
            continue;
        }
        const bool draped = std::ranges::contains(cloth.snapshot->draped, static_cast<std::uint32_t>(p));
        drape.panels.push_back(
            {.panel = panel.panel, .anchor = panel.anchor, .flat = panel.points, .at = at, .triangles = panel.triangles, .draped = draped});
        if (p < cloth.snapshot->memory.eagernessOfParts.size()) {
            drape.panels.back().eagernessOfParts = cloth.snapshot->memory.eagernessOfParts[p];
        }
        if (p < cloth.snapshot->memory.leastOfParts.size() && std::isfinite(cloth.snapshot->memory.leastOfParts[p])) {
            drape.panels.back().leastOfParts = cloth.snapshot->memory.leastOfParts[p];
        }
        if (p < cloth.snapshot->speeds.size() && cloth.snapshot->speeds[p].size() == at.size()) {
            drape.panels.back().speed = cloth.snapshot->speeds[p];
        }
        if (p < cloth.snapshot->memory.searchedAt.size() && cloth.snapshot->memory.searchedAt[p].size() == at.size()) {
            drape.panels.back().searchedAt = cloth.snapshot->memory.searchedAt[p];
        }
        if (p < cloth.snapshot->memory.skinFoundAt.size() && cloth.snapshot->memory.skinFoundAt[p].size() == at.size()) {
            drape.panels.back().skinFoundAt = cloth.snapshot->memory.skinFoundAt[p];
        }
        if (p < cloth.snapshot->memory.stopped.size()) {
            drape.panels.back().stopped = cloth.snapshot->memory.stopped[p];
        }
        if (const auto with = p < cloth.snapshot->memory.goesWith.size() ? cloth.snapshot->memory.goesWith[p] : std::nullopt;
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
    sim::ClothMesh then;
    sim::ClothSnapshot thenSnapshot{.positions = {},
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
        thenSnapshot.positions.push_back(draped.at);
        thenSnapshot.speeds.push_back(draped.speed);
        thenSnapshot.memory.eagernessOfParts.push_back(draped.eagernessOfParts);
        thenSnapshot.memory.leastOfParts.push_back(draped.leastOfParts.value_or(std::numeric_limits<double>::infinity()));
        thenSnapshot.memory.searchedAt.push_back(draped.searchedAt);
    }
    thenSnapshot.mesh = std::make_shared<const sim::ClothMesh>(then);
    m_state->simulationController.makeMesh(m_editor, thenSnapshot.mesh);
    if (then.panels.empty()) {
        return;
    }
    const sim::ClothSnapshot& arranged = *m_state->simulationController.arranged();
    const std::shared_ptr<const sim::ClothMesh>& mesh = arranged.mesh;

    const std::size_t panels = mesh->panels.size();
    sim::ClothSnapshot snapshot{
        .mesh = mesh,
        .positions = arranged.positions,
        .speeds = std::vector<std::vector<Vec3>>(panels),
        .time = drape.time,
        .sewing = drape.sewing,
        .deactivated = document().panels(SimulationMode::Deactivated),
        .frozen = document().panels(SimulationMode::Frozen),
        .memory = {.eagerness = drape.eagerness, .pushedOut = drape.pushedOut, .searchedWithin = drape.searchedWithin}};
    snapshot.positions.resize(panels);
    sim::SolverMemory& memory = snapshot.memory;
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
        if (saved != drape.panels.end() &&
            (says ? saved->draped : document().get(now.panel).simulationMode != SimulationMode::Deactivated)) {
            snapshot.draped.push_back(static_cast<std::uint32_t>(p));
        }
        const bool same = was->triangles == now.triangles && std::ranges::equal(was->points, now.points, [](const Vec2& a, const Vec2& b) {
                              return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-9;
                          });
        const auto old = static_cast<std::size_t>(was - then.panels.begin());
        if (same) {
            snapshot.positions[p] = thenSnapshot.positions[old];
            snapshot.speeds[p] = thenSnapshot.speeds[old];
            memory.searchedAt[p] = thenSnapshot.memory.searchedAt[old];
            memory.eagernessOfParts[p] = thenSnapshot.memory.eagernessOfParts[old];
            memory.leastOfParts[p] = thenSnapshot.memory.leastOfParts[old];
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
        thenSnapshot.draped.resize(then.panels.size());
        std::ranges::iota(thenSnapshot.draped, std::uint32_t{0});
        sim::Simulator carried;
        carried.setSnapshot(thenSnapshot);
        carried.setModel(mesh, arranged.positions);
        sim::ClothSnapshot carriedSnapshot;
        carried.copySnapshot(carriedSnapshot);
        for (const std::size_t p : otherwise) {
            snapshot.positions[p] = std::move(carriedSnapshot.positions[p]);
            snapshot.speeds[p] = std::move(carriedSnapshot.speeds[p]);
        }
    }

    const auto hung = std::make_shared<const sim::ClothSnapshot>(std::move(snapshot));
    m_state->simulationController.setSnapshot(hung);
    showCloth(hung);
}

bool Session::clothAsSaved() const {
    const State::Saved& saved = m_state->saved;
    const ClothNews& cloth = m_state->cloth;
    if (!clothShown() || !saved.cloth) {
        return clothShown() == saved.cloth;
    }
    if (cloth.snapshot->time != saved.snapshot->time) {
        return false;
    }
    return std::ranges::equal(cloth.snapshot->positions, saved.snapshot->positions,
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
    return m_editor.unsaved() || now.bodySeeThrough != saved.bodySeeThrough || !same(now.hidden, saved.hidden) ||
           !same(now.hiddenSeams, saved.hiddenSeams) || !same(now.hiddenMeasurements, saved.hiddenMeasurements) ||
           clothShown() != m_state->saved.cloth || m_state->clothMoved;
}

void Session::markSaved() {
    m_editor.markSaved();
    m_state->saved = {.scene = m_state->scene, .cloth = clothShown(), .snapshot = m_state->cloth.snapshot};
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
    followShapes();
    m_state->simulationController.setDocumentNow(m_editor);
    followArranged();
    if (m_state->simulationController.meshFailed(m_editor)) {
        m_state->toTell.reset();  // said here
        return std::unexpected(
            "The cloth mesh could not be made, so there is nothing to export of the pattern as it is. Undo the last change and export again.");
    }
    if (m_state->simulationController.started()) {
        m_state->simulationController.waitForChanges();
    }
    if (const std::optional<std::string> problem = takeNews()) {
        return std::unexpected(*problem + " Export again.");
    }
    sim::Obj obj = sim::objOf(document(), *shownCloth().mesh, shownCloth().positions, {.leftOut = m_state->scene.hidden});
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
