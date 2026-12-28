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
#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/Cloth.h"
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

// The body the cloth meets, for telling whether it has been told of another.
struct BodyInUse {
    bool present = true;
    bool ground = true;
    const sim::DistanceField* field = nullptr;
    friend bool operator==(const BodyInUse&,
                           const BodyInUse&) = default;
};

}  // namespace

struct Session::State {
    explicit State(Threading threading) : mesher(threading), simulation(std::make_unique<SimulationController>(threading)) {}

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
    std::unique_ptr<SimulationController> simulation;
    ClothNews cloth;
    bool prepared = false;       // the simulation was told to make the cloth ready that Play would start
    struct Starting {            // what that cloth depends on, beside where its mesh is arranged
        std::uint64_t mesh = 0;  // ClothMesher::made
        BodyInUse body;
        std::vector<PanelId> inactive{}, frozen{};
        sim::Watched watched = sim::Watched::Nothing;
        friend bool operator==(const Starting&,
                               const Starting&) = default;
    };
    Starting starting;
    std::chrono::steady_clock::time_point changedAt;  // when it last became another
    bool simulating = false;
    std::optional<std::uint64_t> playedAt;  // the state of the history that Play last made
    std::vector<Placed> clothPlaced;        // where each panel stood the last time the cloth was told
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
        if (scene.groundOff) {
            made.floor = sim::noGround;
        }
        return made;
    }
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
        if (simulating() && bodyReady()) {
            m_state->simulation->play();
        } else {
            m_state->simulation->pause();
        }
        m_state->simulation->advance();
        news = takeNews();
    } else {
        m_state->simulation->pause();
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

// A cloth handed to the thread is the cloth there is from that moment, before the thread has told of
// it: a state of the history left in between keeps it, and a file holds it.
void Session::holdAsTold(std::shared_ptr<const sim::ClothMesh> mesh,
                         sim::Placement positions,
                         double time,
                         bool sewing,
                         std::vector<std::uint32_t> draped,
                         sim::Going going) {
    ClothNews& cloth = m_state->cloth;
    cloth.mesh = std::move(mesh);
    cloth.positions = std::move(positions);
    cloth.going = std::move(going);
    cloth.time = time;
    cloth.sewing = sewing;
    cloth.draped = std::move(draped);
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
    if (!m_state->simulation->exists()) {
        return;
    }
    pause();
    m_state->simulation->pause();  // now: its thread must not step a cloth the change is handed to
}
bool Session::pulling() const { return m_state->held.has_value(); }
bool Session::clothShown() const { return m_state->simulation->exists() && m_state->cloth.mesh != nullptr; }
const ClothNews& Session::cloth() const { return m_state->cloth; }
const std::shared_ptr<const sim::ClothMesh>& Session::mesh() const { return m_state->mesher.mesh(); }
std::uint64_t Session::meshesMade() const { return m_state->mesher.made(); }
const sim::ClothMesh& Session::shownMesh() const { return clothShown() ? *m_state->cloth.mesh : *mesh(); }
const sim::Placement& Session::shownPositions() const { return clothShown() ? m_state->cloth.positions : m_state->mesher.arranged(); }
std::uint64_t Session::sceneVersion() const { return m_state->sceneVersion; }

bool Session::run(const ResetCloth& command) {
    noteCommand(ResetCloth::logName);
    catchUp();  // the cloth kept is that of the state being left
    const bool there = clothShown();
    // Naming every panel the cloth has is the Reset of all of it.
    const auto named = [&](const sim::PanelMesh& made) { return std::ranges::contains(command.panels, made.panel); };
    if (there && !command.panels.empty() && !std::ranges::all_of(m_state->cloth.mesh->panels, named)) {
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
    dropCloth();
    return there;
}

// The named panels go back where they are arranged; the others keep their positions, at rest. The cloth is at
// rest from here, and the seams are drawn closed again: those of the panels reset, to the ones that keep their drape.
bool Session::resetPanels(const std::vector<PanelId>& panels) {
    const ClothNews& cloth = m_state->cloth;
    const std::vector<sim::PanelMesh>& made = cloth.mesh->panels;
    // Only a cloth made of the mesh that is arranged now can be set back by place.
    if (cloth.mesh != m_state->mesher.mesh()) {
        return false;
    }
    const sim::Placement& arranged = m_state->mesher.arranged();
    std::vector<std::uint32_t> reset;
    for (std::uint32_t i = 0; i < made.size(); ++i) {
        if (std::ranges::contains(panels, made[i].panel) && i < arranged.size() && i < cloth.positions.size() &&
            arranged[i].size() == cloth.positions[i].size()) {
            reset.push_back(i);
        }
    }
    if (reset.empty()) {
        return false;
    }

    keepDrape();
    sim::Placement positions = cloth.positions;
    for (const std::uint32_t i : reset) {
        positions[i] = arranged[i];
    }
    std::vector<std::uint32_t> draped = cloth.draped;
    std::erase_if(draped, [&](std::uint32_t i) { return std::ranges::contains(reset, i); });

    const Edit step = begin();
    m_editor.addStep(step);
    m_editor.commit(step);  // not commit(): the log has the Reset already
    m_state->shownStep = m_editor.step();
    std::shared_ptr<const sim::ClothMesh> mesh = cloth.mesh;
    const double time = cloth.time;
    m_state->drapes.keep(m_editor, m_state->shownStep,
                         Drape{mesh, positions, {}, time, true, draped, m_state->scene.inactive, m_state->scene.frozen});

    m_state->held.reset();
    m_state->pull.reset();
    pauseForChange();  // now: a cloth that still runs would step on from the place it is put, and the panel would not be flat
    m_state->simulation->restore(mesh, positions, time, true, draped);
    m_state->clothPlaced = m_state->mesher.places();
    holdAsTold(std::move(mesh), std::move(positions), time, true, std::move(draped), {});
    return true;
}

void Session::dropCloth() {
    m_state->held.reset();
    m_state->pull.reset();
    m_state->simulation->stop();
    m_state->cloth.mesh.reset();  // a cloth started next must not be taken for this one
    m_state->cloth.positions.clear();
    m_state->cloth.going = {};
    m_state->cloth.open.clear();
    m_state->simulating = false;
    m_state->clothMoved = false;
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
            m_state->simulation->hold(m_state->held->panel, m_state->held->point, pull.to);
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
    const std::vector<sim::PanelMesh>& panels = m_state->cloth.mesh->panels;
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
    m_state->held = State::Held{static_cast<std::uint32_t>(found - panels.begin()), pull.point};
    m_state->simulation->hold(m_state->held->panel, m_state->held->point, pull.to);
    return true;
}

void Session::catchUp() {
    followBody();
    if (m_editor.step() != m_state->shownStep) {
        followShapes(false);
    }
    // With no cloth there is only one being made ready, which is not waited for.
    if (m_state->simulation->exists()) {
        m_state->simulation->waitForChanges();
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
    m_state->simulation->letGo();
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
    m_state->drapes.keep(m_editor, m_state->shownStep,
                         Drape{cloth.mesh, cloth.positions, cloth.going, cloth.time, cloth.sewing, cloth.draped, m_state->scene.inactive,
                               m_state->scene.frozen});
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
                dropCloth();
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
    if (drapeBack || m_state->simulation->exists()) {
        kept.panels = m_state->scene.frozen;
    }
    if (drapeBack) {
        kept.before = drapeBack->mesh;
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
    SimulationController& simulation = *m_state->simulation;

    if (drapeBack) {
        m_state->held.reset();
        // With other panels taking part than took part in it, its seams may stand open: drawn in again.
        const bool sewing = drapeBack->sewing || !std::ranges::is_permutation(m_state->scene.inactive, drapeBack->inactive) ||
                            !std::ranges::all_of(drapeBack->frozen, [&](PanelId panel) { return panelFrozen(panel); });
        if (simulation.exists()) {
            simulation.restore(drapeBack->mesh, drapeBack->positions, drapeBack->time, sewing, drapeBack->draped, drapeBack->going);
        } else {  // a Reset or another body ended the cloth
            simulation.resume(drapeBack->mesh, drapeBack->positions, drapeBack->time, sewing, m_state->bodyForCloth(), drapeBack->draped,
                              drapeBack->going);
            m_state->bodyInUse = m_state->bodyNow();
        }
        m_state->clothPlaced = placed;  // placed as it was then
        holdAsTold(drapeBack->mesh, std::move(drapeBack->positions), drapeBack->time, sewing, std::move(drapeBack->draped),
                   std::move(drapeBack->going));
    }

    // The cloth follows the pattern: when the mesh has changed it is carried
    // over and stays draped; a panel placed somewhere else is carried there,
    // drape and all. Nothing here starts a panel again.
    if (simulation.exists()) {
        std::vector<sim::Moved> moved;
        for (const Placed& panel : placed) {
            const Placed* was = findBy(m_state->clothPlaced, panel.panel, &Placed::panel);
            if (was && !(*was == panel)) {
                moved.push_back({panel.panel, sim::Motion{.before = was->arrangement, .after = panel.arrangement}});
            }
        }
        if (remeshed || !moved.empty()) {
            if (remeshed) {
                m_state->held.reset();  // the simulation lets go too: its particles are numbered anew
            }
            simulation.follow(mesher.mesh(), mesher.arranged(), std::move(moved));
            m_state->clothPlaced = placed;
        }
    }
    // The body the cloth meets: none while it is hidden.
    const BodyInUse bodyNow = m_state->bodyNow();
    if (simulation.exists() && !(bodyNow == m_state->bodyInUse)) {
        simulation.setBody(m_state->bodyForCloth());
        m_state->bodyInUse = bodyNow;
    }
    // Not on a mesh that another is about to replace: the drape would hang on how fast the computer makes that one.
    const bool meshed = !mesher.behind(m_editor.meshVersion()) && !mesher.keepsMoreThan(kept);
    State::Starting starting{mesher.made(), bodyNow, m_state->scene.inactive, m_state->scene.frozen, m_state->clothWatched};
    const bool another = rearranged || !meshed || !bodyReady() || starting != m_state->starting;
    if (another) {
        simulation.callOff();
        m_state->starting = std::move(starting);
    }
    if (simulating() && bodyReady() && !simulation.exists() && meshed) {
        simulation.start(mesher.mesh(), mesher.arranged(), m_state->bodyForCloth());
        m_state->clothPlaced = placed;
        m_state->bodyInUse = bodyNow;
    }
    // Made ready for Play once nothing has changed for a while: not for every place a drag passes.
    constexpr std::chrono::milliseconds aWhile{500};
    if (another || simulation.exists()) {
        m_state->prepared = false;
        m_state->changedAt = std::chrono::steady_clock::now();
    } else if (!m_state->prepared && std::chrono::steady_clock::now() - m_state->changedAt >= aWhile) {
        simulation.prepare(mesher.mesh(), mesher.arranged(), m_state->bodyForCloth());
        m_state->prepared = true;
    }
}

std::optional<std::string> Session::takeNews() {
    if (!m_state->simulation->fetch(m_state->cloth)) {
        return std::nullopt;
    }
    ++m_state->sceneVersion;
    m_state->clothMoved = m_state->saved.cloth && !clothAsSaved();
    if (!m_state->cloth.failed) {
        return std::nullopt;
    }
    const std::string error = m_state->cloth.problem;
    dropCloth();  // should never happen; if it does, stop instead of drawing nonsense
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
    if ((!panelActive(changed) || panelFrozen(changed)) && m_state->held &&
        m_state->cloth.mesh->panels[m_state->held->panel].panel == changed) {
        release();
    }
    m_state->simulation->leaveOut(m_state->scene.inactive, m_state->scene.frozen);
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
        m_state->simulation->leaveOut(m_state->scene.inactive, m_state->scene.frozen);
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

bool Session::groundPresent() const { return !m_state->scene.groundOff; }

void Session::setGroundPresent(bool present) {
    if (groundPresent() == present) {
        return;
    }
    note(present ? "Show the ground" : "Hide the ground");
    pauseForChange();  // the cloth meets another floor
    m_state->scene.groundOff = !present;
    ++m_state->sceneVersion;
}

sim::Watched Session::clothWatched() const { return m_state->clothWatched; }

void Session::setClothWatched(sim::Watched watched) {
    if (clothWatched() == watched) {
        return;
    }
    m_state->clothWatched = watched;
    m_state->simulation->setWatched(watched);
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
    dropCloth();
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
    dropCloth();
    m_state->simulation->callOff();  // now: making the mesh below wants the cores
    m_state->playedAt.reset();
    m_state->mesher.forget();
    m_state->drapes.clear();
    m_state->body.showInstead(nullptr);
    const std::optional<SavedDrape> drape = std::exchange(state.drape, std::nullopt);
    m_state->scene = std::move(state);
    forgetTheGone();
    m_state->simulation->leaveOut(m_state->scene.inactive, m_state->scene.frozen);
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
    SavedDrape drape{.time = cloth.time,
                     .sewing = cloth.sewing,
                     .eagerness = cloth.going.eagerness,
                     .pushedOut = cloth.going.pushedOut,
                     .searchedWithin = cloth.going.searchedAt.empty() ? 0.0 : cloth.going.searchedWithin,
                     .lookedForParts = cloth.going.lookedForParts,
                     .panels = {}};
    const std::vector<sim::PanelMesh>& panels = cloth.mesh->panels;
    for (std::size_t p = 0; p < panels.size() && p < cloth.positions.size(); ++p) {
        const sim::PanelMesh& panel = panels[p];
        const std::vector<Vec3>& at = cloth.positions[p];
        if (panel.triangles.empty() || at.size() != panel.points.size() || !document().contains(panel.panel)) {
            continue;
        }
        const bool draped = std::ranges::contains(cloth.draped, static_cast<std::uint32_t>(p));
        drape.panels.push_back(
            {.panel = panel.panel, .anchor = panel.anchor, .flat = panel.points, .at = at, .triangles = panel.triangles, .draped = draped});
        if (p < cloth.going.eagernessOfParts.size()) {
            drape.panels.back().eagernessOfParts = cloth.going.eagernessOfParts[p];
        }
        if (p < cloth.going.leastOfParts.size() && std::isfinite(cloth.going.leastOfParts[p])) {
            drape.panels.back().leastOfParts = cloth.going.leastOfParts[p];
        }
        if (p < cloth.going.speeds.size() && cloth.going.speeds[p].size() == at.size()) {
            drape.panels.back().speed = cloth.going.speeds[p];
        }
        if (p < cloth.going.searchedAt.size() && cloth.going.searchedAt[p].size() == at.size()) {
            drape.panels.back().searchedAt = cloth.going.searchedAt[p];
        }
        if (p < cloth.going.skinFoundAt.size() && cloth.going.skinFoundAt[p].size() == at.size()) {
            drape.panels.back().skinFoundAt = cloth.going.skinFoundAt[p];
        }
        if (p < cloth.going.stopped.size()) {
            drape.panels.back().stopped = cloth.going.stopped[p];
        }
        if (const auto with = p < cloth.going.goesWith.size() ? cloth.going.goesWith[p] : std::nullopt;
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
    sim::Placement thenAt;
    sim::Going thenGoing{.speeds = {},
                         .eagerness = drape.eagerness,
                         .pushedOut = drape.pushedOut,
                         .lookedForParts = drape.lookedForParts,
                         .searchedAt = {},
                         .searchedWithin = drape.searchedWithin};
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
        thenAt.push_back(draped.at);
        thenGoing.speeds.push_back(draped.speed);
        thenGoing.eagernessOfParts.push_back(draped.eagernessOfParts);
        thenGoing.leastOfParts.push_back(draped.leastOfParts.value_or(std::numeric_limits<double>::infinity()));
        thenGoing.searchedAt.push_back(draped.searchedAt);
    }
    mesher.make(m_editor, {.panels = m_state->scene.frozen, .before = std::make_shared<const sim::ClothMesh>(then)});
    mesher.arrange(document(), true);
    if (then.panels.empty()) {
        return;
    }
    const std::shared_ptr<const sim::ClothMesh>& mesh = mesher.mesh();

    sim::Placement positions = mesher.arranged();
    positions.resize(mesh->panels.size());
    sim::Going going{
        .speeds = std::vector<std::vector<Vec3>>(mesh->panels.size()), .eagerness = drape.eagerness, .pushedOut = drape.pushedOut};
    going.eagernessOfParts.assign(mesh->panels.size(), 1.0),
        going.leastOfParts.assign(mesh->panels.size(), std::numeric_limits<double>::infinity());
    going.searchedAt.resize(mesh->panels.size()), going.searchedWithin = drape.searchedWithin;
    going.stopped.resize(mesh->panels.size()), going.goesWith.resize(mesh->panels.size()), going.skinFoundAt.resize(mesh->panels.size());
    std::vector<std::size_t> otherwise;  // panels meshed differently now
    std::vector<std::uint32_t> draped;   // panels whose cloth has hung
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
            draped.push_back(static_cast<std::uint32_t>(p));
        }
        const bool same = was->triangles == now.triangles && std::ranges::equal(was->points, now.points, [](const Vec2& a, const Vec2& b) {
                              return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-9;
                          });
        const auto old = static_cast<std::size_t>(was - then.panels.begin());
        if (same) {
            positions[p] = thenAt[old], going.speeds[p] = thenGoing.speeds[old], going.searchedAt[p] = thenGoing.searchedAt[old],
            going.eagernessOfParts[p] = thenGoing.eagernessOfParts[old], going.leastOfParts[p] = thenGoing.leastOfParts[old];
        } else {
            otherwise.push_back(p);
        }
        if (!same || saved == drape.panels.end()) {
            continue;
        }
        going.stopped[p] = saved->stopped, going.skinFoundAt[p] = saved->skinFoundAt;
        if (const auto with = std::ranges::find(mesh->panels, saved->goesWith, &sim::PanelMesh::panel); with != mesh->panels.end()) {
            going.goesWith[p] = static_cast<std::uint32_t>(with - mesh->panels.begin());
        }
    }
    // Carried over, the cloth crosses elsewhere: what is on the wrong side is looked for at once.
    if (otherwise.empty()) {
        going.lookedForParts = drape.lookedForParts;
    } else {
        const sim::Cloth old = sim::Cloth::resumed(then, thenAt, drape.time, true, thenGoing);
        const sim::Cloth carried = sim::Cloth::continued(*mesh, mesher.arranged(), old, then);
        sim::Going carriedGoing;
        carried.going(carriedGoing);
        for (const std::size_t p : otherwise) {
            positions[p] = carried.positions()[p];
            going.speeds[p] = std::move(carriedGoing.speeds[p]);
        }
    }

    m_state->simulation->resume(mesh, positions, drape.time, drape.sewing, m_state->bodyForCloth(), draped, going);
    m_state->bodyInUse = m_state->bodyNow();
    m_state->clothPlaced = mesher.places();
    holdAsTold(mesh, std::move(positions), drape.time, drape.sewing, std::move(draped), std::move(going));
}

bool Session::clothAsSaved() const {
    const State::Saved& saved = m_state->saved;
    const ClothNews& cloth = m_state->cloth;
    if (!clothShown() || !saved.cloth) {
        return clothShown() == saved.cloth;
    }
    if (cloth.time != saved.time) {
        return false;
    }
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
    const SceneState& now = m_state->scene;
    const SceneState& saved = m_state->saved.scene;
    return m_editor.unsaved() || now.bodyHidden != saved.bodyHidden || now.bodySeeThrough != saved.bodySeeThrough ||
           now.groundOff != saved.groundOff || !same(now.inactive, saved.inactive) || !same(now.frozen, saved.frozen) ||
           !same(now.hidden, saved.hidden) || !same(now.hiddenSeams, saved.hiddenSeams) ||
           !same(now.hiddenMeasurements, saved.hiddenMeasurements) || clothShown() != m_state->saved.cloth || m_state->clothMoved;
}

void Session::markSaved() {
    m_editor.markSaved();
    m_state->saved = {.scene = m_state->scene, .cloth = clothShown(), .time = 0.0, .positions = {}};
    if (m_state->saved.cloth) {
        m_state->saved.time = m_state->cloth.time;
        m_state->saved.positions = m_state->cloth.positions;
    }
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
    if (m_state->simulation->exists()) {
        m_state->simulation->waitForChanges();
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
