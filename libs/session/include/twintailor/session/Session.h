#pragma once
// What it hands out stays valid until the next call that changes it; the
// mesh is shared, so a view may keep it as long as it likes.

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "twintailor/core/ClothSnapshot.h"
#include "twintailor/core/SceneState.h"
#include "twintailor/session/ClothNews.h"
#include "twintailor/session/CrashReport.h"
#include "twintailor/session/Drapes.h"
#include "twintailor/session/Editor.h"
#include "twintailor/session/SimulationController.h"
#include "twintailor/session/Threading.h"
#include "twintailor/sim/Layout.h"

namespace twintailor {
struct BodySurface;
}  // namespace twintailor

namespace twintailor::sim {
struct Obj;
}  // namespace twintailor::sim

namespace twintailor::session {

class Session {
public:
    explicit Session(Document document = {},
                     Threading threading = Threading::OwnThread);
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // The outlines, the history and what else there is to read of the document.
    const Editor& editor() const { return m_editor; }
    const Document& document() const { return m_editor.document(); }

    // ---- Commands and edits (Commands.h) ----
    // As the editor's (Editor::run, begin, preview, commit, cancel). A pull of
    // the cloth is run only as a preview; the particle is let go when its edit
    // is over.
    template <DocumentChange C>
    Answer<C> run(const C& command) {
        noteCommand(C::logName);
        auto done = m_editor.run(command);
        if (done) {
            pauseForChange();
        }
        letGoAfterThePull();
        return done;
    }
    Edit begin();
    template <DocumentChange C>
    Answer<C> run(Edit edit,
                  const C& command) {
        noteCommand(C::logName);
        auto done = m_editor.run(edit, command);
        if (done) {
            pauseForChange();
        }
        return done;
    }
    template <DocumentChange C>
    Answer<C> preview(Edit edit,
                      const C& command) {
        notePreview(edit, C::logName);
        auto done = m_editor.preview(edit, command);
        if (done) {
            pauseForChange();
        }
        return done;
    }
    // Takes hold of a particle of the cloth shown, or leads the one held, as a
    // hand would; `command.panel` and `.point` matter only as it takes hold.
    // While it is held the cloth runs, even when it is not being simulated.
    // False: there is nothing to take hold of, the hold is over (a new mesh, a
    // reset), or the edit is.
    bool preview(Edit edit,
                 const PullCloth& pull);
    // Takes the cloth off and stops it, or of the panels it names only (the
    // others keep their drape, at rest). False: there was no cloth, or none of
    // those panels has any, and there is no undo step.
    bool run(const ResetCloth& command);
    void commit(Edit edit);
    // The document and the drape are as before the edit. Says whether there was
    // anything to take back.
    bool cancel(Edit edit);
    bool editing(Edit edit) const { return m_editor.editing(edit); }
    bool pulling() const;
    // One step back or forth in the history, as the editor's: an open edit ends
    // first, and the drape comes back at the next update(). False: there was no step.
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

    // ---- The mesh and the arrangement ----
    // The pattern as triangles, each panel as fine as its own particle
    // distance says. Made again only when the outlines (or a distance, which
    // is part of the document) change. With Threading::OwnThread it is made in the
    // background, so while a corner is dragged it may be of outlines a few
    // frames old; it never names a panel the document no longer has.
    const std::shared_ptr<const ClothMesh>& mesh() const;
    std::uint64_t meshesMade() const;

    // ---- The body ----
    // The body is the document's avatar (Document::setAvatar); the session reads
    // no files. Its surface is there as soon as the session has seen it: at once
    // for a document that is opened, at the next update() after a change.
    // Working out how to collide with it takes a moment and happens in the
    // background; until then, and with no avatar, there is nothing to collide
    // with and the cloth falls to the floor. Another body ends the cloth; undo
    // and redo bring back the drape that hung on the body they come back to.
    bool bodyReady() const;
    // Why there will be no body to collide with: working it out failed, out of
    // memory most likely. The cloth waits until the document has another avatar.
    const std::optional<std::string>& bodyProblem() const;
    // How far working out the body has got, from 0 to 1; empty while none is
    // being worked out. Another avatar gives the work up at once and starts
    // again: nothing waits for a body that is no longer wanted.
    std::optional<double> bodyProgress() const;
    const BodySurface& bodySurface() const;
    // Drawn so that cloth inside it shows; the simulation is the same.
    void setBodySeeThrough(bool seeThrough);
    bool bodySeeThrough() const;
    // What the cloth's steps tell of each particle (sim::Watched), for the 3D view to colour the cloth by:
    // View > Developer. The program's for as long as it runs: not saved, and not undone.
    void setClothWatched(sim::Watched watched);
    sim::Watched clothWatched() const;
    // A body shown in place of the avatar's while another is being chosen. It is
    // only drawn: the document, the cloth and what it collides with stay as they
    // are. Null: the avatar's own again. Opening a document ends it.
    void previewBody(std::shared_ptr<const BodySurface> body);
    bool previewingBody() const;
    // What to draw as the body: the one being chosen, else bodySurface(). As a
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

    // ---- The cloth in motion ----
    // Lets the cloth fall. It starts the first time,
    // from where the panels are arranged. While a body is being worked out the
    // cloth waits, and what was asked is kept: it runs once the body is ready.
    // Play is an undo step: undo puts the cloth back as it hung before it, or
    // takes it off if there was none, and keeps the change made before it. In
    // the middle of an edit (a drag) it is no step of its own, and played again
    // with nothing done since the last Play it goes on in that one.
    void play();
    void pause();  // the cloth stays where it is
    bool simulating() const;
    // Whether there is cloth to show: started and not reset.
    bool clothShown() const;
    const ClothNews& cloth() const;

    // What to draw in space: the cloth when there is some, else the panels
    // where they are arranged, as cloth that has not moved yet. It always has a mesh.
    const ClothSnapshot& shownCloth() const;
    // Goes up whenever anything a 3D view draws has changed.
    std::uint64_t sceneVersion() const;

    // ---- Export ----
    // Whether the document has a panel cut from cloth, one there is something to export of.
    bool hasGarment() const;
    // The garment as the text of an OBJ file (sim::objOf): the cloth as it
    // hangs, or with none the panels where they are arranged; hidden panels are
    // left out, deactivated ones are written as they stand. It first waits for
    // the mesh and the cloth to catch up with the document, so that what is
    // written is the pattern as it is now, also when nothing shows it in space.
    // The cloth is not stepped. On failure, why, and what to do.
    std::expected<sim::Obj, std::string> obj();

    // Brings everything up to date with the document and picks up news from
    // the cloth; call it once a frame. With `meshWanted` false the mesh, the
    // arrangement and the cloth are left alone (nothing shows them) and the
    // cloth holds still, but an undo or redo is followed.
    // Returns a problem to tell the user, if one came up: work in the
    // background that failed (the body, the mesh, the cloth) comes out here,
    // once, and the rest goes on.
    std::optional<std::string> update(bool meshWanted = true);

private:
    void noteCommand(std::string_view name);
    void notePreview(Edit edit,
                     std::string_view name);  // once for each command an edit previews
    void letGoAfterThePull();                 // lets go of the held particle once its edit is over
    void pauseForChange();                    // a change pauses the cloth, at once
    void release();                           // lets go of it
    void followAvatar();
    void keepDrape();                                      // the cloth as it hangs, for the state of the history it is of
    void keepForPlay();                                    // the undo step Play makes
    void clearCloth();                                     // no undo step
    bool resetPanels(const std::vector<PanelId>& panels);  // ResetCloth of some panels
    void showCloth(std::shared_ptr<const ClothSnapshot> snapshot);
    bool clothAsSaved() const;
    void forgetTheGone();
    // Follows what has not been followed or heard of yet: after it the cloth held is that of the state there is.
    void catchUp();
    // The parts of update(): the body and what is gone; the mesh, the
    // arrangement and the cloth; the news.
    void followBody();
    void followShapes();
    void followArranged();  // another mesh or arrangement: what is shown has changed
    [[nodiscard]] std::optional<std::string> takeNews();

    Editor m_editor;

    std::optional<ActionLog> m_log;
    std::optional<std::pair<std::uint64_t, std::string_view>> m_previewed;  // the preview last noted: its edit and command

    Drapes m_drapes;
    std::uint64_t m_shownStep = 0;        // the state of the history that the cloth is of
    std::optional<std::string> m_toTell;  // a problem update() has still to hand out
    // What is hidden, and the body's looks. Its cloth stays empty: it is below.
    SceneState m_scene;
    std::uint64_t m_sceneVersion = 1;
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
    Drawn m_drawn;
    std::uint64_t m_drawnAt = 0;

    std::shared_ptr<const BodySurface> m_bodyInstead;  // drawn in place of the avatar's (previewBody)

    // The cloth in motion.
    SimulationController m_simulationController;
    ClothNews m_cloth;
    std::shared_ptr<const ClothSnapshot> m_arranged = m_simulationController.arranged();  // as last seen
    std::optional<std::uint64_t> m_playedAt;                                              // the state of the history that Play last made
    sim::Watched m_clothWatched = sim::Watched::Nothing;
    struct Held {
        PanelId panel;
        std::uint32_t point;  // of its mesh
    };
    std::optional<Held> m_held;
    std::optional<Edit> m_pull;  // the edit the cloth is being pulled in

    // The scene as it was last saved, to tell whether it has changed since.
    struct Saved {
        SceneState scene;
        bool cloth = false;  // whether there was cloth
        std::shared_ptr<const ClothSnapshot> snapshot = noCloth;
    };
    Saved m_saved;
    bool m_clothMoved = false;  // the cloth differs from the saved one: worked out when news of it comes
};

}  // namespace twintailor::session
