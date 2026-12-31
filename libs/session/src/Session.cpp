#include "twintailor/session/Session.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/ClothSnapshot.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/core/Find.h"
#include "twintailor/session/CrashReport.h"
#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/Export.h"

namespace twintailor::session {

namespace {

// Takes out what names something the document no longer has; how many went.
template <class Id>
std::size_t eraseGone(std::vector<Id>& list,
                      const Document& doc) {
    return std::erase_if(list, [&](Id id) { return !doc.contains(id); });
}

// The avatar's own surface, which lasts as long as it is held; an empty one for no avatar.
std::shared_ptr<const BodySurface> surfaceOf(const std::shared_ptr<const Avatar>& avatar) {
    if (!avatar) {
        return std::make_shared<const BodySurface>();
    }
    return {avatar, &avatar->surface};
}

bool sameSurface(const std::shared_ptr<const Avatar>& a,
                 const std::shared_ptr<const Avatar>& b) {
    return a == b || (a && b && a->surface == b->surface);
}

// TODO(refactor/solver): a file holds the cloth as the old solver had it (core/ClothSnapshot.h). These two go when
// File.cpp reads and writes cloth::ClothSnapshot.
twintailor::ClothSnapshot fileOf(const cloth::ClothSnapshot& cloth) {
    ClothMesh mesh{.stitches = cloth.restShape->stitches};
    twintailor::ClothSnapshot file{.time = cloth.motion.seconds};
    for (std::size_t i = 0; i < cloth.restShape->panels.size(); ++i) {
        mesh.panels.push_back(*cloth.restShape->panels[i].mesh);
        file.positions.push_back(cloth.motion.panels[i].positions);
        file.speeds.push_back(cloth.motion.panels[i].velocities);
        file.turns.push_back(cloth.motion.panels[i].turns);
    }
    file.mesh = std::make_shared<const ClothMesh>(std::move(mesh));
    return file;
}

// Null: the file's cloth does not fit the document it came with.
cloth::Shared<cloth::ClothSnapshot> snapshotOf(const twintailor::ClothSnapshot& file,
                                               const Document& document) {
    if (!file.mesh || file.positions.size() != file.mesh->panels.size()) {
        return nullptr;
    }
    cloth::ClothRestShape restShape{.stitches = file.mesh->stitches};
    cloth::ClothMotion motion{.seconds = file.time};
    for (std::size_t i = 0; i < file.mesh->panels.size(); ++i) {
        const PanelMesh& mesh = file.mesh->panels[i];
        if (!document.contains(mesh.panel) || file.positions[i].size() != mesh.points.size()) {
            return nullptr;
        }
        restShape.panels.push_back(cloth::panelOf(document, std::make_shared<const PanelMesh>(mesh)));
        const bool moving = i < file.speeds.size() && file.speeds[i].size() == mesh.points.size();
        motion.panels.push_back({.id = mesh.panel,
                                 .positions = file.positions[i],
                                 .velocities = moving ? file.speeds[i] : std::vector<Vec3>(mesh.points.size()),
                                 .turns = i < file.turns.size() ? file.turns[i] : std::vector<double>()});
    }
    return std::make_shared<const cloth::ClothSnapshot>(std::make_shared<const cloth::ClothRestShape>(std::move(restShape)),
                                                        std::move(motion));
}

}  // namespace

Session::Session(Document document) : m_editor(std::move(document)) {
    m_avatarOfBody = this->document().avatar();
    m_bodySurface = surfaceOf(m_avatarOfBody);
    m_clothHistory.goToStepOf(m_editor);
    followDocument();
    if (m_avatarLoad) {
        m_avatarLoad->cancellable = false;  // it came with the document
    }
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
    if (!m_log || m_lastLoggedPreview == shown) {
        return;
    }
    m_lastLoggedPreview = shown;
    note(std::format("{}, previewed", name));
}

// ---- Commands, edits and the history -------------------------------------------------

Edit Session::begin() {
    const Edit edit = m_editor.begin();
    endGrabWithItsEdit();
    return edit;
}

void Session::commit(Edit edit) {
    if (m_editor.editing(edit) && m_editor.unfinished()) {
        note("Commit");
    }
    m_editor.commit(edit);
    endGrabWithItsEdit();
}

bool Session::cancel(Edit edit) {
    if (m_editor.editing(edit) && m_editor.unfinished()) {
        note("Cancel");
    }
    const bool taken = m_editor.cancel(edit);  // the cloth of the state before comes back at the next update
    endGrabWithItsEdit();
    return taken;
}

bool Session::undo() {
    if (loadingAvatar()) {
        return false;
    }
    if (m_editor.canUndo()) {
        note("Undo");
    }
    const bool moved = m_editor.undo();
    endGrabWithItsEdit();
    if (moved) {
        followStepOfHistory();
    }
    return moved;
}

bool Session::redo() {
    if (loadingAvatar()) {
        return false;
    }
    if (m_editor.canRedo()) {
        note("Redo");
    }
    const bool moved = m_editor.redo();
    endGrabWithItsEdit();
    if (moved) {
        followStepOfHistory();
    }
    return moved;
}

void Session::followStepOfHistory() {
    pause();
    followHistory();
    followDocument();
    if (m_avatarLoad) {
        m_avatarLoad->cancellable = false;  // taking back an undo is a redo, not a cancel
    }
}

// ---- Following the document ----------------------------------------------------------

std::optional<std::string> Session::update() {
    forgetTheGone();
    followDocumentInView();
    followHistory();
    followDocument();

    std::optional<std::string> news = std::exchange(m_problemForUser, std::nullopt);
    cloth::Shared<SimulationSnapshot> frame = m_simulationController.latest();
    if (frame && frame != m_frame && frame->generation >= m_restoredAt) {
        if (frame->activity == Activity::Failed) {
            m_playback = Playback::Paused;
        } else if (frame->cloth != m_visibleCloth) {
            m_visibleCloth = frame->cloth;  // an empty scene has none
            m_clothDiffersFromSaved = !clothAsSaved();
            m_lookedAt.reset();
            m_lookingBack = 0;
        }
        if (frame->steps != m_stepsKeptUpTo && frame->cloth && frame->activity != Activity::Failed) {
            m_stepsKeptUpTo = frame->steps;
            if (m_clothAfterSteps.size() == stepsKeptAtMost) {
                m_clothAfterSteps.pop_front();
            }
            m_clothAfterSteps.push_back(frame->cloth);
        }
        if (m_avatarLoad && frame->generation >= m_avatarLoad->generation) {
            m_avatarLoad.reset();
        }
        if (frame->problem && frame->problem != m_toldProblem && !news) {
            news = frame->problem;
        }
        m_toldProblem = frame->problem;
        m_frame = std::move(frame);
        ++m_sceneVersion;
    }
    if (news) {
        note("A problem to tell:");  // two lines: nothing is put together while memory may be short
        note(*news);
    }
    return news;
}

void Session::followDocumentInView() {
    if (document().avatar() != m_avatarOfBody) {
        m_avatarOfBody = document().avatar();
        m_bodySurface = surfaceOf(m_avatarOfBody);
        ++m_sceneVersion;
    }
    if (m_editor.version() != m_documentInViewVersion) {
        m_documentInViewVersion = m_editor.version();
        DocumentInView now{.ground = document().ground(), .bodyHidden = document().bodyHidden()};
        for (const MeasurementId id : document().measurements()) {
            now.measurements.push_back(document().get(id));
        }
        for (const PanelId panel : document().panels()) {
            const Fabric& fabric = document().get(document().fabricOf(panel));
            now.panels.push_back({panel, document().get(panel).simulationMode, fabric.front, fabric.back});
        }
        if (now != m_documentInView) {
            m_documentInView = std::move(now);
            ++m_sceneVersion;
        }
    }
}

// Another undo step: the cloth last seen is kept for the step that is left, and the one kept for the step come to is
// put back. Where nothing was kept, the cloth there is stays.
void Session::followHistory() {
    if (!m_clothHistory.isBehind(m_editor)) {
        return;
    }
    keepClothForUndo();
    m_clothHistory.goToStepOf(m_editor);
    const std::optional<cloth::Shared<cloth::ClothSnapshot>> kept = m_clothHistory.cloth();
    if (!kept) {
        return;
    }
    m_submittedVersion = m_editor.version();
    m_visibleCloth = *kept;
    m_clothDiffersFromSaved = !clothAsSaved();
    ++m_sceneVersion;
    submitRestoring(Restore{sourceNow(), *kept});
}

void Session::followDocument() {
    if (m_editor.version() == m_submittedVersion) {
        return;
    }
    m_submittedVersion = m_editor.version();
    const bool anotherBody = !sameSurface(document().avatar(), m_submittedAvatar);
    submitChange(ApplyDocument{sourceNow()});
    if (anotherBody) {
        submitRestoring(ResetAll{});  // the cloth starts again on another body; undo brings back how it hung on the one before
    }
}

cloth::SceneSource Session::sourceNow() const {
    // TODO(refactor/solver): the document is copied for every change; the editor could share the one it holds.
    return {
        .document = std::make_shared<const Document>(document()), .shapes = m_editor.sharedShapes(), .meshVersion = m_editor.meshVersion()};
}

void Session::submitChange(Action action) {
    ++m_generation;
    const cloth::SceneSource* source = nullptr;
    if (const ApplyDocument* const applied = std::get_if<ApplyDocument>(&action)) {
        source = &applied->source;
    } else if (const Restore* const restored = std::get_if<Restore>(&action)) {
        source = &restored->source;
    }
    if (source) {
        const std::shared_ptr<const Avatar>& avatar = source->document->avatar();
        if (avatar && !sameSurface(avatar, m_submittedAvatar)) {
            m_avatarLoad = AvatarLoad{.generation = m_generation, .cancellable = std::holds_alternative<ApplyDocument>(action)};
        }
        m_submittedAvatar = avatar;
    }
    m_simulationController.submit({m_generation, std::move(action)});
}

void Session::submitInput(Action action) { m_simulationController.submit({m_generation, std::move(action)}); }

void Session::submitRestoring(Action action) {
    submitChange(std::move(action));
    m_restoredAt = m_generation;
}

//----------------------------------------------------------------------------
// The cloth: played, grabbed and reset, and its history.

void Session::play() {
    if (simulating() || loadingAvatar()) {
        return;
    }
    readyToRun();
    m_playback = Playback::Playing;
    submitInput(Playback::Playing);
}

void Session::readyToRun() {
    note("Play");
    followHistory();
    if (!m_editor.unfinished()) {
        keepForPlay();
    }
    followDocument();
}

void Session::advance(int steps) {
    if (loadingAvatar()) {
        return;
    }
    if (!simulating()) {
        readyToRun();
    }
    m_playback = Playback::Paused;
    submitInput(Advance{steps});
}

void Session::setSimulationSettings(const SimulationSettings& settings) {
    m_simulationSettings = settings;
    submitInput(settings);
}

void Session::pause() {
    endGrab();  // in the middle of a grab, the cloth stands still
    if (!simulating()) {
        return;
    }
    note("Pause");
    m_playback = Playback::Paused;
    submitInput(Playback::Paused);
}

// Playing is an undo step: the cloth as it hangs now is kept for the state before it, and undo puts
// it back so. In the middle of a change (a drag) it is not: that change is the step. Played again with
// nothing done since the last Play, it goes on in that step: paused and played again, it is one run of the cloth.
void Session::keepForPlay() {
    if (m_undoStepOfPlay == m_editor.step()) {
        return;
    }
    m_clothHistory.keep(m_editor, clothDraped() ? m_visibleCloth : nullptr);
    const Edit play = begin();
    m_editor.addStep(play);
    m_editor.commit(play);  // not commit(): the log has the Play already
    m_clothHistory.goToStepOf(m_editor);
    m_undoStepOfPlay = m_editor.step();
}

void Session::pauseForChange() {
    if (clothDraped()) {
        pause();
    }
}

void Session::keepClothForUndo() {
    if (clothDraped()) {
        m_clothHistory.keep(m_editor, m_visibleCloth);
    }
}

bool Session::resetAll() {
    if (loadingAvatar()) {
        return false;
    }
    note("ResetCloth");
    followHistory();
    followDocument();
    pause();
    const bool draped = clothDraped();
    if (draped) {
        keepClothForUndo();
        const Edit reset = begin();
        m_editor.addStep(reset);
        m_editor.commit(reset);  // not commit(): the log has the Reset already
        m_clothHistory.goToStepOf(m_editor);
        m_clothHistory.keep(m_editor, nullptr);
    }
    submitRestoring(ResetAll{});
    return draped;
}

bool Session::resetPanels(std::span<const PanelId> panels) {
    if (loadingAvatar()) {
        return false;
    }
    followHistory();
    followDocument();
    if (!clothDraped() || std::ranges::none_of(panels, [&](PanelId panel) { return m_visibleCloth->restShape->find(panel) != nullptr; })) {
        return false;
    }
    note("ResetCloth");
    pause();
    keepClothForUndo();
    const Edit reset = begin();
    m_editor.addStep(reset);
    m_editor.commit(reset);  // not commit(): the log has the Reset already
    m_clothHistory.goToStepOf(m_editor);
    submitRestoring(ResetPanels{{panels.begin(), panels.end()}});
    return true;
}

bool Session::beginGrab(const cloth::Grab& grab) {
    if (loadingAvatar() || grabbing()) {
        return false;
    }
    followHistory();
    followDocument();
    const cloth::PanelRestShape* const panel = m_visibleCloth ? m_visibleCloth->restShape->find(grab.panel) : nullptr;
    if (!panel || panel->mobility != cloth::Mobility::Dynamic) {
        return false;
    }
    note("PullCloth");
    // The grab is an undo step: the cloth as it is now is kept for the state before it.
    keepClothForUndo();
    m_grabEdit = m_editor.begin();
    m_editor.addStep(*m_grabEdit);
    // The step changes nothing of the document: the cloth is not given it again, which would count as another cloth.
    m_submittedVersion = m_editor.version();
    m_clothHistory.goToStepOf(m_editor);
    submitInput(BeginGrab{grab});
    return true;
}

void Session::moveGrab(Vec3 target) {
    if (grabbing()) {
        submitInput(MoveGrab{target});
    }
}

void Session::endGrab() {
    if (!grabbing()) {
        return;
    }
    m_editor.commit(*m_grabEdit);
    m_submittedVersion = m_editor.version();
    endGrabWithItsEdit();
}

void Session::endGrabWithItsEdit() {
    if (!m_grabEdit || m_editor.editing(*m_grabEdit)) {
        return;
    }
    m_grabEdit.reset();
    submitInput(EndGrab{});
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

std::optional<double> Session::avatarLoadProgress() const {
    if (!loadingAvatar()) {
        return std::nullopt;
    }
    return m_simulationController.colliderProgress().value_or(0.0);  // not begun yet: nothing done
}

void Session::cancelAvatarLoad() {
    if (!avatarLoadCancellable() || !m_editor.canUndo()) {
        return;
    }
    note("Cancel the avatar");
    m_simulationController.cancelColliderBuild(m_generation);
    m_avatarLoad.reset();
    m_editor.undo();
    // The collider of the avatar before is still there: what is stopped changes nothing.
    m_submittedAvatar = document().avatar();
    followHistory();
    followDocument();
}

std::uint64_t Session::sceneVersion() const { return m_sceneVersion; }

void Session::lookBack(std::size_t steps) {
    m_lookingBack = m_clothAfterSteps.empty() ? 0 : std::min(steps, m_clothAfterSteps.size() - 1);
    m_lookedAt = m_lookingBack == 0 ? nullptr : m_clothAfterSteps[m_clothAfterSteps.size() - 1 - m_lookingBack];
    ++m_sceneVersion;
}
const BodySurface& Session::bodySurface() const { return *m_bodySurface; }
bool Session::bodySeeThrough() const { return m_scene.bodySeeThrough; }
bool Session::previewingBody() const { return m_previewedBody != nullptr; }
const std::shared_ptr<const BodySurface>& Session::sharedBody() const { return m_previewedBody ? m_previewedBody : m_bodySurface; }

void Session::setBodySeeThrough(bool seeThrough) {
    if (bodySeeThrough() == seeThrough) {
        return;
    }
    note(seeThrough ? "See through the body" : "Make the body solid");
    m_scene.bodySeeThrough = seeThrough;
    ++m_sceneVersion;
}

void Session::previewBody(std::shared_ptr<const BodySurface> body) {
    if (m_previewedBody != body) {
        m_previewedBody = std::move(body);
        ++m_sceneVersion;
    }
}

//----------------------------------------------------------------------------
// Another document, what is saved, and the export.

bool Session::open(Document document,
                   SceneState state) {
    if (loadingAvatar()) {
        return false;
    }
    note("Open a pattern");
    try {
        m_editor.replace(std::move(document));  // first: until it is done, nothing has changed
    } catch (const std::bad_alloc&) {
        return false;
    }
    m_grabEdit.reset();
    m_undoStepOfPlay.reset();
    m_clothHistory.clear();
    m_clothHistory.goToStepOf(m_editor);
    m_previewedBody.reset();
    const std::shared_ptr<const twintailor::ClothSnapshot> file = std::exchange(state.cloth, nullptr);
    m_scene = std::move(state);
    forgetTheGone();
    followDocumentInView();

    m_playback = Playback::Paused;
    submitInput(EndGrab{});
    submitInput(Playback::Paused);
    m_submittedVersion = m_editor.version();
    m_visibleCloth = file ? snapshotOf(*file, this->document()) : nullptr;
    m_frame.reset();
    m_toldProblem.reset();
    submitRestoring(Restore{sourceNow(), m_visibleCloth});
    if (m_avatarLoad) {
        m_avatarLoad->cancellable = false;
    }
    markSaved();
    ++m_sceneVersion;
    return true;
}

SceneState Session::state() const {
    SceneState state = m_scene;
    eraseGone(state.hidden, document());  // a panel just removed, not yet forgotten
    eraseGone(state.hiddenSeams, document());
    eraseGone(state.hiddenMeasurements, document());
    if (clothDraped()) {
        state.cloth = std::make_shared<const twintailor::ClothSnapshot>(fileOf(*m_visibleCloth));
    }
    return state;
}

bool Session::clothAsSaved() const {
    const cloth::Shared<cloth::ClothSnapshot>& saved = m_lastSaved.cloth;
    if (!clothDraped() || !saved) {
        return clothDraped() == (saved != nullptr);
    }
    if (m_visibleCloth == saved) {
        return true;
    }
    if (m_visibleCloth->motion.seconds != saved->motion.seconds) {
        return false;
    }
    return std::ranges::equal(m_visibleCloth->motion.panels, saved->motion.panels,
                              [](const cloth::PanelMotion& now, const cloth::PanelMotion& then) {
                                  // Far below what can be seen: a drape carried over to the same mesh comes out this near.
                                  return std::ranges::equal(now.positions, then.positions, [](Vec3 a, Vec3 b) {
                                      const Vec3 off = a - b;
                                      return std::abs(off.x) <= 1e-6 && std::abs(off.y) <= 1e-6 && std::abs(off.z) <= 1e-6;
                                  });
                              });
}

bool Session::unsaved() const {
    const auto same = [](const auto& a, const auto& b) { return std::ranges::is_permutation(a, b); };
    const SceneState& now = m_scene;
    const SceneState& saved = m_lastSaved.scene;
    return m_editor.unsaved() || now.bodySeeThrough != saved.bodySeeThrough || !same(now.hidden, saved.hidden) ||
           !same(now.hiddenSeams, saved.hiddenSeams) || !same(now.hiddenMeasurements, saved.hiddenMeasurements) || m_clothDiffersFromSaved;
}

void Session::markSaved() {
    m_editor.markSaved();
    m_lastSaved = {.scene = m_scene, .cloth = clothDraped() ? m_visibleCloth : nullptr};
    m_clothDiffersFromSaved = false;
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
    update();
    if (!m_frame || m_frame->generation != m_generation) {
        return std::unexpected("The cloth is still being made ready for the pattern as it is now. Export again in a moment.");
    }
    if (m_frame->activity == Activity::Failed) {
        return std::unexpected(
            "The cloth mesh could not be made, so there is nothing to export of the pattern as it is. Undo the last change and export again.");
    }
    // TODO(refactor/solver): sim::objOf takes the cloth as the old solver had it.
    const twintailor::ClothSnapshot cloth =
        m_visibleCloth ? fileOf(*m_visibleCloth) : twintailor::ClothSnapshot{.mesh = std::make_shared<const ClothMesh>()};
    sim::Obj obj = sim::objOf(document(), *cloth.mesh, cloth.positions, {.leftOut = m_scene.hidden});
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
