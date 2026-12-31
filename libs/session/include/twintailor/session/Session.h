#pragma once
// The window's side of the program: the document with its history, and the cloth last seen. It never waits for the cloth's
// thread (SimulationController): what it asks for is queued, and what came of it is picked up by update().
// What it hands out stays valid until the next call that changes it; the cloth is shared, so a view may keep it as long as
// it likes.

#include <deque>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "twintailor/core/SceneState.h"
#include "twintailor/session/ClothHistory.h"
#include "twintailor/session/CrashReport.h"
#include "twintailor/session/Editor.h"
#include "twintailor/session/SimulationController.h"

namespace twintailor {
struct BodySurface;
}  // namespace twintailor

namespace twintailor::sim {
struct Obj;
}  // namespace twintailor::sim

namespace twintailor::session {

class Session {
public:
    explicit Session(Document document = {});
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // The outlines, the history and what else there is to read of the document.
    const Editor& editor() const { return m_editor; }
    const Document& document() const { return m_editor.document(); }

    // ---- Commands and edits (Commands.h) ----
    // As the editor's (Editor::run, begin, preview, commit, cancel). While an avatar is loaded (loadingAvatar) they
    // change nothing and say so.
    template <DocumentChange C>
    Answer<C> run(const C& command) {
        if (loadingAvatar()) {
            return std::unexpected(std::string(refusedWhileLoading));
        }
        noteCommand(C::logName);
        auto done = m_editor.run(command);
        if (done) {
            pauseForChange();
            followHistory();
            followDocument();
        }
        endGrabWithItsEdit();
        return done;
    }
    Edit begin();
    template <DocumentChange C>
    Answer<C> run(Edit edit,
                  const C& command) {
        if (loadingAvatar()) {
            return std::unexpected(std::string(refusedWhileLoading));
        }
        noteCommand(C::logName);
        auto done = m_editor.run(edit, command);
        if (done) {
            pauseForChange();
            followHistory();
            followDocument();
        }
        return done;
    }
    template <DocumentChange C>
    Answer<C> preview(Edit edit,
                      const C& command) {
        if (loadingAvatar()) {
            return std::unexpected(std::string(refusedWhileLoading));
        }
        notePreview(edit, C::logName);
        auto done = m_editor.preview(edit, command);
        if (done) {
            pauseForChange();
            followHistory();
            followDocument();
        }
        return done;
    }
    void commit(Edit edit);
    // The document and the drape are as before the edit. Says whether there was
    // anything to take back.
    bool cancel(Edit edit);
    bool editing(Edit edit) const { return m_editor.editing(edit); }
    // One step back or forth in the history, as the editor's: an open edit ends
    // first, and the cloth that was kept for that step is shown at once. False: there was no step.
    bool undo();
    bool redo();
    // Another document, with no history: opening a file. The scene is as
    // `state` leaves it: its cloth hangs again, paused. It starts saved.
    // False: there is not enough memory to work out its outlines, and the
    // document that was open stays, with its history and cloth.
    bool open(Document document,
              SceneState state = {});

    // ---- The log of what is done (CrashReport.h) ----
    // From now on what is done here is noted in `file` before it is done:
    // commands (one that is previewed, once in its edit), undo and redo, the
    // cloth, what is hidden, and what update() has to tell.
    // `heading` is the log's first line.
    void keepLog(std::string file,
                 std::string heading);
    // A line for something done outside the session, as saving a file.
    void note(std::string_view what);
    // The run ends as it should: the log's file goes, and nothing more is noted.
    void endLog();

    // ---- Saving ----
    // How the scene is now, for a file: what is hidden, the body's
    // looks and the cloth as it hangs. None of it is an undo step.
    SceneState state() const;
    // Whether the document or that scene differs from what was last saved:
    // a change that is undone, or a panel hidden and shown again, is none.
    bool unsaved() const;
    // The document and the scene as they are now have been written to a file.
    void markSaved();
    // No file holds them: a recovered copy.
    void markUnsaved() { m_editor.markUnsaved(); }

    // ---- The body ----
    // The body is the document's avatar (Document::setAvatar); the session reads no files. Making it ready to collide
    // with takes seconds for a large one, on the cloth's thread. From the change or the opened file that brings another
    // avatar until then, the window shows a progress that takes all input, and every function here that changes
    // something does nothing. update(), cancelAvatarLoad() and what only reads still work.
    bool loadingAvatar() const { return m_avatarLoad.has_value(); }
    // From 0 to 1; none while no avatar is loaded.
    std::optional<double> avatarLoadProgress() const;
    // Whether the load came from a change, which can be taken back; one that came with an opened file, an undo or a redo cannot.
    bool avatarLoadCancellable() const { return m_avatarLoad && m_avatarLoad->cancellable; }
    // The load stops and the change that brought the avatar is undone: the document names the one before again.
    void cancelAvatarLoad();
    const BodySurface& bodySurface() const;
    // Drawn so that cloth inside it shows; the simulation is the same.
    void setBodySeeThrough(bool seeThrough);
    bool bodySeeThrough() const;
    // A body shown in place of the avatar's while another is being chosen. It is
    // only drawn: the document, the cloth and what it collides with stay as they
    // are. Null: the avatar's own again. Opening a document ends it.
    void previewBody(std::shared_ptr<const BodySurface> body);
    bool previewingBody() const;
    // What to draw as the body: the one being chosen, else the avatar's. As a
    // snapshot, which a view may keep: another body is another one.
    const std::shared_ptr<const BodySurface>& sharedBody() const;
    const BodySurface& shownBody() const { return *sharedBody(); }

    // ---- Panels, seams and measurements hidden ----
    // None of this changes the document, is an undo step or starts a drape
    // again; it is saved with the file (state()). It is forgotten for a panel,
    // seam or measurement that is gone.
    // A hidden panel is not drawn in 3D; it takes part in the cloth as before.
    void setPanelShown(PanelId panel,
                       bool shown);
    bool panelShown(PanelId panel) const;
    const std::vector<PanelId>& hiddenPanels() const;
    // A hidden seam has no lines in 3D; it sews as before.
    void setSeamShown(SeamId seam,
                      bool shown);
    bool seamShown(SeamId seam) const;
    const std::vector<SeamId>& hiddenSeams() const;
    // A hidden measurement has no tape on the body in 3D; formulas use it as before.
    void setMeasurementShown(MeasurementId measurement,
                             bool shown);
    bool measurementShown(MeasurementId measurement) const;
    const std::vector<MeasurementId>& hiddenMeasurements() const;

    // ---- The cloth ----
    // Play is an undo step: undo puts the cloth back as it hung before it, and keeps the change made before it. In
    // the middle of an edit (a drag) it is no step of its own, and played again
    // with nothing done since the last Play it goes on in that one.
    void play();
    void advance(int steps);  // the cloth goes so many steps on and stands: for looking at what a step does (View > Developer)
    // What the cloth is stepped with from now on. Not saved with the garment.
    const SimulationSettings& simulationSettings() const { return m_simulationSettings; }
    void setSimulationSettings(const SimulationSettings& settings);
    void pause();  // the cloth stays where it is
    bool simulating() const { return m_playback == Playback::Playing; }
    // The cloth is held by one place and follows `target`; meanwhile it runs, also while paused. One undo step.
    // False: there is no such panel in the cloth, or it does not move.
    bool beginGrab(const cloth::Grab& grab);
    void moveGrab(Vec3 target);
    void endGrab();
    bool grabbing() const { return m_grabEdit.has_value(); }
    // The cloth stands as it is arranged again, all of it or the panels named (the others keep their drape). One undo
    // step. False: no cloth was draped, or none of those panels is in it, and there is no undo step.
    bool resetAll();
    bool resetPanels(std::span<const PanelId> panels);

    // The cloth last seen, with the model it is of: the panels as they are arranged, or as they hang. It may be of the
    // document a moment ago. Null: there is none (yet).
    // While a step is looked back at (lookBack), the cloth as it was after that step.
    const cloth::Shared<cloth::ClothSnapshot>& cloth() const { return m_lookedAt ? m_lookedAt : m_visibleCloth; }
    // The cloth after each of the latest steps is kept, for looking at what the steps did (View > Developer). Looking
    // back shows it and changes nothing: the next step, or any change of the cloth, shows the cloth as it is again.
    static constexpr std::size_t stepsKeptAtMost = 300;
    std::size_t stepsKept() const { return m_clothAfterSteps.size(); }
    std::size_t lookingBack() const { return m_lookingBack; }  // steps before the latest; 0: the cloth as it is
    void lookBack(std::size_t steps);
    // Whether that cloth has moved since it stood as it is arranged.
    bool clothDraped() const { return m_visibleCloth && m_visibleCloth->motion.draped(); }
    // What the cloth's thread last told. Null: nothing yet.
    const cloth::Shared<SimulationSnapshot>& status() const { return m_frame; }
    // Goes up whenever anything a 3D view draws has changed.
    std::uint64_t sceneVersion() const;

    // ---- Export ----
    // Whether the document has a panel cut from cloth, one there is something to export of.
    bool hasGarment() const;
    // The garment as the text of an OBJ file (sim::objOf): the cloth last seen; hidden panels are left out, deactivated
    // ones are written as they stand. On failure, why, and what to do.
    std::expected<sim::Obj, std::string> obj();

    // Hands the cloth's thread what changed in the document and picks up what it last published; call it once a frame.
    // Returns a problem to tell the user, if one came up, once.
    std::optional<std::string> update();

private:
    void noteCommand(std::string_view name);
    void notePreview(Edit edit,
                     std::string_view name);  // once for each command an edit previews
    void endGrabWithItsEdit();
    void pauseForChange();  // a change pauses a cloth that runs
    void keepClothForUndo();
    void keepForPlay();  // the undo step Play makes
    bool clothAsSaved() const;
    void forgetTheGone();
    cloth::SceneSource sourceNow() const;
    // The parts of update(): what the 3D view draws of the document, the cloth of another undo step, the document for
    // the cloth's thread.
    void followDocumentInView();
    void followHistory();
    void followDocument();
    void followStepOfHistory();  // after an undo or a redo
    // A request that makes another state of the cloth, and one that only moves the state there is.
    void submitChange(Action action);
    void submitInput(Action action);
    // From now on nothing published for an earlier request is shown: the cloth was put back, reset or opened.
    void submitRestoring(Action action);

    static constexpr std::string_view refusedWhileLoading = "The avatar is being loaded. Wait until it is ready, or cancel it.";

    Editor m_editor;

    std::optional<ActionLog> m_log;
    std::optional<std::pair<std::uint64_t, std::string_view>> m_lastLoggedPreview;  // its edit and command

    ClothHistory m_clothHistory;
    std::optional<std::string> m_problemForUser;  // until update() hands it out
    // What is hidden, and the body's looks. Its cloth stays empty: it is below.
    SceneState m_scene;
    std::uint64_t m_sceneVersion = 1;
    // What the 3D view draws of the document beside the mesh.
    struct DocumentInView {
        struct Panel {
            PanelId panel;
            SimulationMode mode;
            FabricColour front;
            std::optional<FabricColour> back;
            friend bool operator==(const Panel&,
                                   const Panel&) = default;
        };
        std::vector<Measurement> measurements{};
        std::vector<Panel> panels{};
        Ground ground;
        bool bodyHidden = false;
        friend bool operator==(const DocumentInView&,
                               const DocumentInView&) = default;
    };
    DocumentInView m_documentInView;
    std::uint64_t m_documentInViewVersion = 0;

    std::shared_ptr<const BodySurface> m_previewedBody;  // in place of the avatar's

    std::shared_ptr<const Avatar> m_avatarOfBody;      // whose surface m_bodySurface is
    std::shared_ptr<const BodySurface> m_bodySurface;  // never null

    cloth::Shared<cloth::ClothSnapshot> m_visibleCloth;
    cloth::Shared<SimulationSnapshot> m_frame;
    std::deque<cloth::Shared<cloth::ClothSnapshot>> m_clothAfterSteps;  // oldest first
    std::uint64_t m_stepsKeptUpTo = 0;                                  // SimulationSnapshot::steps of the newest
    cloth::Shared<cloth::ClothSnapshot> m_lookedAt;                     // null: the cloth as it is
    std::size_t m_lookingBack = 0;
    Generation m_generation = 0;
    Generation m_restoredAt = 0;
    std::uint64_t m_submittedVersion = 0;  // Editor::version of the document the cloth's thread was handed
    std::shared_ptr<const Avatar> m_submittedAvatar;
    struct AvatarLoad {
        Generation generation = 0;  // over when something of this request is published
        bool cancellable = false;
    };
    std::optional<AvatarLoad> m_avatarLoad;
    Playback m_playback = Playback::Paused;
    SimulationSettings m_simulationSettings;
    void readyToRun();                         // before the cloth moves by its steps: an undo step, on the document as it is
    std::optional<std::string> m_toldProblem;  // the last one update() handed out
    std::optional<std::uint64_t> m_undoStepOfPlay;
    std::optional<Edit> m_grabEdit;  // a grab is one undo step

    struct LastSaved {
        SceneState scene;
        cloth::Shared<cloth::ClothSnapshot> cloth;  // null: none was draped
    };
    LastSaved m_lastSaved;
    bool m_clothDiffersFromSaved = false;  // worked out when another cloth is seen

    SimulationController m_simulationController;  // the last member: its thread ends before anything else goes
};

}  // namespace twintailor::session
