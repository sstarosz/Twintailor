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
#include "twintailor/sim/ChangeSnapshot.h"
#include "twintailor/sim/Simulator.h"
#include "twintailor/sim/Export.h"
#include "twintailor/session/Drapes.h"

namespace twintailor::session {

namespace {

// Takes out what names something the document no longer has; how many went.
template <class Id>
std::size_t eraseGone(std::vector<Id>& list,
                      const Document& doc) {
    return std::erase_if(list, [&](Id id) { return !doc.contains(id); });
}

}  // namespace

Session::Session(Document document,
                 Threading threading)
    : m_editor(std::move(document)), m_simulationController(threading) {
    followAvatar();
}

// ---- The log -------------------------------------------------------------------------

void Session::keepLog(std::string file,
                      std::string heading) {
    m_log.emplace(std::move(file), std::move(heading));
}

void Session::note(std::string_view what) {
    if (m_log) {
        m_log->note(what);
    }
}

void Session::endLog() {
    if (!m_log) {
        return;
    }
    const std::string file = m_log->file();
    m_log.reset();
    std::error_code ignored;
    std::filesystem::remove(filePath(file), ignored);
}

void Session::noteCommand(std::string_view name) { note(name); }

void Session::notePreview(Edit edit,
                          std::string_view name) {
    const std::pair shown{edit.number, name};
    if (!m_log || m_previewed == shown) {
        return;
    }
    m_previewed = shown;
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
        m_simulationController.advance();
        news = takeNews();
    } else {
        m_simulationController.suspend();
        // An undo or redo brings its drape back all the same: a file holds the cloth there is.
        if (m_editor.step() != m_shownStep) {
            followShapes();
        }
        news = takeNews();
    }
    if (!news) {
        news = std::exchange(m_toTell, std::nullopt);  // anything else is told next time
    }
    if (news) {
        note("A problem to tell:");  // two lines: nothing is put together while memory may be short
        note(*news);
    }
    return news;
}

void Session::followBody() {
    followAvatar();
    if (std::optional<std::string> failed = m_simulationController.takeProblem()) {
        m_toTell = std::move(failed);
    }
    forgetTheGone();
}

//----------------------------------------------------------------------------
// The cloth: pulled and reset, and its drapes in the history.

// The cloth was put as it was at another moment: it is shown from now on, before the thread has told of it. A state of the
// history left in between keeps it, and a file holds it.
void Session::showCloth(std::shared_ptr<const ClothSnapshot> snapshot) {
    ClothNews& cloth = m_cloth;
    cloth.snapshot = std::move(snapshot);
    cloth.open.clear();
    cloth.failed = false;
    m_clothMoved = m_saved.cloth && !clothAsSaved();
    ++m_sceneVersion;
}

void Session::play() {
    if (simulating()) {
        return;
    }
    note("Play");
    if (!m_editor.unfinished()) {
        keepForPlay();
    }
    m_simulationController.play();
}

void Session::pause() {
    if (!simulating()) {
        return;
    }
    note("Pause");
    release();                       // in the middle of a pull, the cloth stands still
    m_simulationController.pause();  // now: its thread must not step a cloth that a change is handed to
}

// Playing is an undo step: the drape as it hangs now, or none, is kept for the state before it, and undo puts
// the cloth back so. In the middle of a change (a drag) it is not: that change is the step. Played again with
// nothing done since the last Play, it goes on in that step: paused and played again, it is one run of the cloth.
void Session::keepForPlay() {
    if (m_playedAt == m_editor.step()) {
        return;
    }
    catchUp();  // the cloth kept is that of the state being left
    if (clothShown()) {
        keepDrape();
    } else {
        m_drapes.keep(m_editor, m_shownStep, std::nullopt);
    }
    const Edit play = begin();
    m_editor.addStep(play);
    m_editor.commit(play);  // not commit(): the log has the Play already
    m_shownStep = m_editor.step();
    m_playedAt = m_editor.step();
}

bool Session::simulating() const { return m_simulationController.playing(); }

// With no cloth yet there is nothing a change could disturb, and Play stays as it was told.
void Session::pauseForChange() {
    if (m_simulationController.started()) {
        pause();
    }
}
bool Session::pulling() const { return m_held.has_value(); }
bool Session::clothShown() const { return m_simulationController.started() && m_cloth.snapshot->mesh != nullptr; }
const ClothNews& Session::cloth() const { return m_cloth; }
const std::shared_ptr<const ClothMesh>& Session::mesh() const { return m_simulationController.arranged()->mesh; }
std::uint64_t Session::meshesMade() const { return m_simulationController.meshesMade(); }
const ClothSnapshot& Session::shownCloth() const { return clothShown() ? *m_cloth.snapshot : *m_simulationController.arranged(); }
std::uint64_t Session::sceneVersion() const { return m_sceneVersion; }

bool Session::run(const ResetCloth& command) {
    noteCommand(ResetCloth::logName);
    catchUp();  // the cloth kept is that of the state being left
    const bool there = clothShown();
    // Naming every panel the cloth has is the Reset of all of it.
    const auto named = [&](const PanelMesh& made) { return std::ranges::contains(command.panels, made.panel); };
    if (there && !command.panels.empty() && !std::ranges::all_of(m_cloth.snapshot->mesh->panels, named)) {
        return resetPanels(command.panels);
    }
    if (there) {
        keepDrape();
        const Edit reset = begin();
        m_editor.addStep(reset);
        m_editor.commit(reset);  // not commit(): the log has the Reset already
        m_shownStep = m_editor.step();
        m_drapes.keep(m_editor, m_shownStep, std::nullopt);
    }
    clearCloth();
    return there;
}

bool Session::resetPanels(const std::vector<PanelId>& panels) {
    const ClothSnapshot& cloth = *m_cloth.snapshot;
    // Only a cloth made of the mesh that is arranged now can be set back by place.
    if (cloth.mesh != mesh() ||
        std::ranges::none_of(cloth.mesh->panels, [&](const PanelMesh& made) { return std::ranges::contains(panels, made.panel); })) {
        return false;
    }

    keepDrape();
    const auto snapshot =
        std::make_shared<const ClothSnapshot>(sim::resetPanels(cloth, panels, m_simulationController.arranged()->positions));
    const Edit step = begin();
    m_editor.addStep(step);
    m_editor.commit(step);  // not commit(): the log has the Reset already
    m_shownStep = m_editor.step();
    m_drapes.keep(m_editor, m_shownStep, Drape{snapshot});

    m_held.reset();
    m_pull.reset();
    pauseForChange();  // now: a cloth that still runs would step on from the place it is put, and the panel would not be flat
    m_simulationController.setSnapshot(snapshot);
    showCloth(snapshot);
    return true;
}

void Session::clearCloth() {
    m_held.reset();
    m_pull.reset();
    m_simulationController.clear();
    m_cloth.snapshot = noCloth;  // a cloth started next must not be taken for this one
    m_cloth.open.clear();
    m_clothMoved = false;
    ++m_sceneVersion;
}

bool Session::preview(Edit edit,
                      const PullCloth& pull) {
    if (!m_editor.editing(edit)) {
        return false;
    }
    if (m_pull == edit) {
        if (m_held) {
            m_simulationController.hold({.panel = m_held->panel, .point = m_held->point, .to = pull.to});
        }
        return pulling();
    }
    // An undo or redo that no frame has shown yet may bring another drape, or none.
    if (m_editor.step() != m_shownStep) {
        catchUp();
    }
    // While a body is being worked out there is nothing under the cloth yet: pulled, it would fall through.
    if (!clothShown() || !document().contains(pull.panel) || document().get(pull.panel).simulationMode != SimulationMode::Active ||
        !bodyReady()) {
        return false;
    }
    const std::vector<PanelMesh>& panels = m_cloth.snapshot->mesh->panels;
    const auto found = std::ranges::find(panels, pull.panel, &PanelMesh::panel);
    if (found == panels.end() || pull.point >= found->points.size()) {
        return false;
    }
    noteCommand(PullCloth::logName);
    // The pull is an undo step: the drape as it is now is kept for the state before it.
    keepDrape();
    m_editor.addStep(edit);
    m_shownStep = m_editor.step();
    m_pull = edit;
    m_held = Held{pull.panel, pull.point};
    m_simulationController.hold({.panel = m_held->panel, .point = m_held->point, .to = pull.to});
    return true;
}

void Session::catchUp() {
    followBody();
    if (m_editor.step() != m_shownStep) {
        followShapes();
    }
    // With no cloth there is only one being made ready, which is not waited for.
    if (m_simulationController.started()) {
        m_simulationController.waitForChanges();
    }
    if (std::optional<std::string> problem = takeNews()) {
        m_toTell = std::move(problem);
    }
}

void Session::release() {
    if (!m_held) {
        return;
    }
    m_held.reset();
    m_simulationController.letGo();
}

void Session::letGoAfterThePull() {
    if (!m_pull || m_editor.editing(*m_pull)) {
        return;
    }
    m_pull.reset();
    release();
}

void Session::keepDrape() {
    if (!clothShown()) {
        return;
    }
    const ClothNews& cloth = m_cloth;
    m_drapes.keep(m_editor, m_shownStep, Drape{cloth.snapshot});
}

void Session::followShapes() {
    // Undo and redo bring the drape back: the cloth is kept for each state of
    // the history as it was left, and put back when that state comes back. A
    // state a Reset left with no cloth comes back with none; one that nothing is
    // kept for keeps the cloth there is.
    std::optional<Drape> drapeBack;
    if (m_editor.step() != m_shownStep) {
        keepDrape();
        if (const std::optional<Drape>* kept = m_drapes.of(m_editor.step())) {
            if (*kept) {
                drapeBack = *kept;
            } else {
                clearCloth();
            }
        }
        m_shownStep = m_editor.step();
    }
    if (m_editor.version() != m_drawnAt) {
        m_drawnAt = m_editor.version();
        Drawn drawn{.ground = document().ground(), .bodyHidden = document().bodyHidden()};
        for (const MeasurementId id : document().measurements()) {
            drawn.measurements.push_back(document().get(id));
        }
        for (const PanelId panel : document().panels()) {
            const Fabric& fabric = document().get(document().fabricOf(panel));
            drawn.panels.push_back({panel, document().get(panel).simulationMode, fabric.front, fabric.back});
        }
        if (drawn != m_drawn) {
            m_drawn = std::move(drawn);
            ++m_sceneVersion;
        }
    }
    if (drapeBack) {
        m_held.reset();
        m_simulationController.setDocument(m_editor, drapeBack->snapshot);
        showCloth(drapeBack->snapshot);
    } else {
        m_simulationController.setDocument(m_editor);
    }
    followArranged();
}

void Session::followArranged() {
    if (std::optional<std::string> failed = m_simulationController.takeProblem()) {
        m_toTell = std::move(failed);
    }
    const std::shared_ptr<const ClothSnapshot>& arranged = m_simulationController.arranged();
    if (arranged == m_arranged) {
        return;
    }
    if (arranged->mesh != m_arranged->mesh) {
        m_held.reset();  // the controller lets go too: the particles are numbered anew
    }
    m_arranged = arranged;
    ++m_sceneVersion;
}

std::optional<std::string> Session::takeNews() {
    if (!m_simulationController.fetch(m_cloth)) {
        return std::nullopt;
    }
    ++m_sceneVersion;
    m_clothMoved = m_saved.cloth && !clothAsSaved();
    if (!m_cloth.failed) {
        return std::nullopt;
    }
    const std::string error = m_cloth.problem;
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
    if (!document().contains(panel) || !keep(m_scene.hidden, panel, !shown)) {
        return;
    }
    note(shown ? "Show a panel" : "Hide a panel");
    ++m_sceneVersion;
}

bool Session::panelShown(PanelId panel) const { return !std::ranges::contains(m_scene.hidden, panel); }
const std::vector<PanelId>& Session::hiddenPanels() const { return m_scene.hidden; }

void Session::setSeamShown(SeamId seam,
                           bool shown) {
    if (!document().contains(seam) || !keep(m_scene.hiddenSeams, seam, !shown)) {
        return;
    }
    note(shown ? "Show a seam" : "Hide a seam");
    ++m_sceneVersion;
}

bool Session::seamShown(SeamId seam) const { return !std::ranges::contains(m_scene.hiddenSeams, seam); }
const std::vector<SeamId>& Session::hiddenSeams() const { return m_scene.hiddenSeams; }

void Session::setMeasurementShown(MeasurementId measurement,
                                  bool shown) {
    if (!document().contains(measurement) || !keep(m_scene.hiddenMeasurements, measurement, !shown)) {
        return;
    }
    note(shown ? "Show a measurement" : "Hide a measurement");
    ++m_sceneVersion;
}

bool Session::measurementShown(MeasurementId measurement) const { return !std::ranges::contains(m_scene.hiddenMeasurements, measurement); }
const std::vector<MeasurementId>& Session::hiddenMeasurements() const { return m_scene.hiddenMeasurements; }

// A panel, seam or measurement that is gone takes with it what was set for it: its id may be given out again.
void Session::forgetTheGone() {
    if (eraseGone(m_scene.hidden, document()) > 0) {
        ++m_sceneVersion;
    }
    if (eraseGone(m_scene.hiddenSeams, document()) > 0) {
        ++m_sceneVersion;
    }
    if (eraseGone(m_scene.hiddenMeasurements, document()) > 0) {
        ++m_sceneVersion;
    }
}

// ---- The body --------------------------------------------------------------------

bool Session::bodyReady() const { return m_simulationController.body().readyFor(document().avatar()); }
const std::optional<std::string>& Session::bodyProblem() const { return m_simulationController.body().problem(); }
std::optional<double> Session::bodyProgress() const { return m_simulationController.body().progress(); }
const BodySurface& Session::bodySurface() const { return *m_simulationController.body().surface(); }
bool Session::bodySeeThrough() const { return m_scene.bodySeeThrough; }
bool Session::previewingBody() const { return m_bodyInstead != nullptr; }
const std::shared_ptr<const BodySurface>& Session::sharedBody() const {
    return m_bodyInstead ? m_bodyInstead : m_simulationController.body().surface();
}

void Session::setBodySeeThrough(bool seeThrough) {
    if (bodySeeThrough() == seeThrough) {
        return;
    }
    note(seeThrough ? "See through the body" : "Make the body solid");
    m_scene.bodySeeThrough = seeThrough;
    ++m_sceneVersion;
}

sim::Watched Session::clothWatched() const { return m_clothWatched; }

void Session::setClothWatched(sim::Watched watched) {
    if (clothWatched() == watched) {
        return;
    }
    m_clothWatched = watched;
    m_simulationController.setWatched(watched);
}

void Session::previewBody(std::shared_ptr<const BodySurface> body) {
    if (m_bodyInstead != body) {
        m_bodyInstead = std::move(body);
        ++m_sceneVersion;
    }
}

void Session::followAvatar() {
    if (!m_simulationController.setAvatar(document().avatar())) {
        return;
    }
    // The cloth starts again on another body; the drape on the one before is kept for undo.
    keepDrape();
    clearCloth();
    ++m_sceneVersion;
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
    m_playedAt.reset();
    m_simulationController.forget();
    m_drapes.clear();
    m_bodyInstead.reset();
    const std::shared_ptr<const ClothSnapshot> cloth = std::exchange(state.cloth, nullptr);
    m_scene = std::move(state);
    forgetTheGone();
    followAvatar();
    m_shownStep = m_editor.step();
    // The mesh is of this document before any frame: the views and Play have no other to start from.
    if (cloth) {
        m_simulationController.makeMesh(m_editor, cloth->mesh);
        const ClothSnapshot& arranged = *m_simulationController.arranged();
        const auto hung = std::make_shared<const ClothSnapshot>(sim::carriedTo(*cloth, arranged.mesh, arranged.positions));
        m_simulationController.setSnapshot(hung);
        showCloth(hung);
    } else {
        m_simulationController.setDocumentNow(m_editor);
    }
    followArranged();
    markSaved();
    ++m_sceneVersion;
    return true;
}

SceneState Session::state() const {
    SceneState state = m_scene;
    eraseGone(state.hidden, document());  // a panel just removed, not yet forgotten
    eraseGone(state.hiddenSeams, document());
    eraseGone(state.hiddenMeasurements, document());
    if (clothShown()) {
        state.cloth = m_cloth.snapshot;
    }
    return state;
}

bool Session::clothAsSaved() const {
    const Saved& saved = m_saved;
    const ClothNews& cloth = m_cloth;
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
    const SceneState& now = m_scene;
    const SceneState& saved = m_saved.scene;
    return m_editor.unsaved() || now.bodySeeThrough != saved.bodySeeThrough || !same(now.hidden, saved.hidden) ||
           !same(now.hiddenSeams, saved.hiddenSeams) || !same(now.hiddenMeasurements, saved.hiddenMeasurements) ||
           clothShown() != m_saved.cloth || m_clothMoved;
}

void Session::markSaved() {
    m_editor.markSaved();
    m_saved = {.scene = m_scene, .cloth = clothShown(), .snapshot = m_cloth.snapshot};
    m_clothMoved = false;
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
    m_simulationController.setDocumentNow(m_editor);
    followArranged();
    if (m_simulationController.meshFailed(m_editor)) {
        m_toTell.reset();  // said here
        return std::unexpected(
            "The cloth mesh could not be made, so there is nothing to export of the pattern as it is. Undo the last change and export again.");
    }
    if (m_simulationController.started()) {
        m_simulationController.waitForChanges();
    }
    if (const std::optional<std::string> problem = takeNews()) {
        return std::unexpected(*problem + " Export again.");
    }
    sim::Obj obj = sim::objOf(document(), *shownCloth().mesh, shownCloth().positions, {.leftOut = m_scene.hidden});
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
