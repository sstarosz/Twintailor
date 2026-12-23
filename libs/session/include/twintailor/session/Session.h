#pragma once
// One open document and everything worked out from it: the outlines, the
// cloth mesh, where the panels are in space, the body, and the cloth in
// motion. It knows nothing of windows: a window shows what it holds and
// hands it what the user did. The window and the tests both use it.
//
//   Session session(std::move(doc));
//   session.run(SetField{.field = waist, .value = 80_cm});  // a command (Commands.h), one undo step
//   session.undo();
//   session.simulate(true);
//   ...each frame:
//   session.update();
//   draw(session.shownMesh(), session.shownPositions(), session.bodySurface());
//
// The document is changed by commands run here, and in no other way: the
// editor that holds it is handed out for reading.
//
// A change pauses the cloth: a command (also as it is previewed, so a drag
// pauses it as it begins), undo, redo and what takes part. It is simulated
// again when it is told to. Pulling the cloth does not pause it.
//
// What it hands out stays valid until the next call that changes it; the
// mesh is shared, so a view may keep it as long as it likes.

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "twintailor/core/SceneState.h"
#include "twintailor/session/Editor.h"
#include "twintailor/session/Threading.h"
#include "twintailor/sim/Layout.h"

namespace twintailor {
struct BodySurface;
}  // namespace twintailor

namespace twintailor::sim {
struct ClothMesh;
struct Obj;
enum class Watched : std::uint8_t;
}  // namespace twintailor::sim

namespace twintailor::session {

struct ClothNews;

class Session {
public:
    explicit Session(Document document = {}, Threading threading = Threading::OwnThread);
    ~Session();  // a body still being worked out is given up
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // The outlines, the history and what else there is to read of the document.
    const Editor& editor() const { return editor_; }
    const Document& document() const { return editor_.document(); }

    // ---- Commands and edits (Commands.h) ----
    // As the editor's (Editor::run, begin, preview, commit, cancel). A pull of
    // the cloth is run only as a preview; the particle is let go when its edit
    // is over.
    template <DocumentChange C>
    std::expected<typename C::Done, std::string> run(const C& command) {
        noteCommand(C::logName);
        auto done = editor_.run(command);
        if (done) pauseForChange();
        letGoAfterThePull();
        return done;
    }
    Edit begin();
    template <DocumentChange C>
    std::expected<typename C::Done, std::string> run(Edit edit, const C& command) {
        noteCommand(C::logName);
        auto done = editor_.run(edit, command);
        if (done) pauseForChange();
        return done;
    }
    template <DocumentChange C>
    std::expected<typename C::Done, std::string> preview(Edit edit, const C& command) {
        notePreview(edit, C::logName);
        auto done = editor_.preview(edit, command);
        if (done) pauseForChange();
        return done;
    }
    // Takes hold of a particle of the cloth shown, or leads the one held, as a
    // hand would; `command.panel` and `.point` matter only as it takes hold.
    // While it is held the cloth runs, even when it is not being simulated.
    // False: there is nothing to take hold of, the hold is over (a new mesh, a
    // reset), or the edit is.
    bool preview(Edit edit, const PullCloth& pull);
    // Takes the cloth off and stops it, or of the panels it names only (the
    // others keep their drape, at rest). False: there was no cloth, or none of
    // those panels has any, and there is no undo step.
    bool run(const ResetCloth& command);
    void commit(Edit edit);
    // The document and the drape are as before the edit. Says whether there was
    // anything to take back.
    bool cancel(Edit edit);
    bool editing(Edit edit) const { return editor_.editing(edit); }
    bool pulling() const;
    // One step back or forth in the history, as the editor's: an open edit ends
    // first, and the drape comes back at the next update(). False: there was no step.
    bool undo();
    bool redo();
    // Another document, with no history: opening a file. The scene is as
    // `state` leaves it: its drape hangs again, paused. It starts saved.
    // False: there is not enough memory to work out its outlines, and the
    // document that was open stays, with its history and cloth.
    bool open(Document document, SceneState state = {});

    // ---- The log of what is done (CrashReport.h) ----
    // From now on what is done here is noted in `file` before it is done:
    // commands (one that is previewed, once in its edit), undo and redo, the
    // cloth, what is hidden, deactivated and frozen, and what update() has to tell.
    // `heading` is the log's first line.
    void keepLog(std::string file, std::string heading);
    // A line for something done outside the session, as saving a file.
    void note(std::string_view what);
    // The run ends as it should: the log's file goes, and nothing more is noted.
    void endLog();

    // ---- Saving ----
    // How the scene is now, for a file: what is hidden, deactivated and frozen, the body's
    // looks and the cloth as it hangs. None of it is an undo step.
    SceneState state() const;
    // Whether the document or that scene differs from what was last saved:
    // a change that is undone, or a panel hidden and shown again, is none.
    bool unsaved() const;
    // The document and the scene as they are now have been written to a file.
    void markSaved();
    // No file holds them: a recovered copy.
    void markUnsaved() { editor_.markUnsaved(); }

    // ---- The mesh and the arrangement ----
    // The pattern as triangles, each panel as fine as its own particle
    // distance says. Made again only when the outlines (or a distance, which
    // is part of the document) change. With Threading::OwnThread it is made in the
    // background, so while a corner is dragged it may be of outlines a few
    // frames old; it never names a panel the document no longer has.
    const std::shared_ptr<const sim::ClothMesh>& mesh() const;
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
    // Whether the cloth meets the body. A hidden body is out of the simulation.
    void setBodyPresent(bool present);
    bool bodyPresent() const;
    // Drawn so that cloth inside it shows; the simulation is the same.
    void setBodySeeThrough(bool seeThrough);
    bool bodySeeThrough() const;
    // Whether the cloth meets the floor, y = 0, and the grid is drawn. Without
    // it the cloth still stops far below (sim::noGround). Saved with the scene.
    void setGroundPresent(bool present);
    bool groundPresent() const;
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

    // ---- Panels hidden, deactivated and frozen, seams and measurements hidden ----
    // None of this changes the document, is an undo step or starts a drape
    // again; it is saved with the file (state()). It is forgotten for a panel,
    // seam or measurement that is gone.
    // A hidden panel is not drawn in 3D; it takes part in the cloth as before.
    void setPanelShown(PanelId panel, bool shown);
    bool panelShown(PanelId panel) const;
    const std::vector<PanelId>& hiddenPanels() const;
    // A deactivated panel takes no part in the cloth: it stays where it is,
    // nothing touches it and its seams hold nothing (see sim::Cloth::leaveOut).
    void setPanelActive(PanelId panel, bool active);
    bool panelActive(PanelId panel) const;
    const std::vector<PanelId>& inactivePanels() const;
    // A frozen panel stands where it is, and other cloth rests on it (see sim::Cloth::leaveOut). It is one or the
    // other: freezing a deactivated panel activates it, and deactivating a frozen one ends its freeze.
    void setPanelFrozen(PanelId panel, bool frozen);
    bool panelFrozen(PanelId panel) const;
    const std::vector<PanelId>& frozenPanels() const;
    // A hidden seam has no lines in 3D; it sews as before.
    void setSeamShown(SeamId seam, bool shown);
    bool seamShown(SeamId seam) const;
    const std::vector<SeamId>& hiddenSeams() const;
    // A hidden measurement has no tape on the body in 3D; formulas use it as before.
    void setMeasurementShown(MeasurementId measurement, bool shown);
    bool measurementShown(MeasurementId measurement) const;
    const std::vector<MeasurementId>& hiddenMeasurements() const;

    // ---- The cloth in motion ----
    // Lets the cloth fall, or holds it where it is. It starts the first time,
    // from where the panels are arranged. While a body is being worked out the
    // cloth waits, and what was asked is kept: it runs once the body is ready.
    // Play is an undo step: undo puts the cloth back as it hung before it, or
    // takes it off if there was none, and keeps the change made before it. In
    // the middle of an edit (a drag) it is no step of its own, and played again
    // with nothing done since the last Play it goes on in that one.
    void simulate(bool on);
    bool simulating() const;
    // Whether there is cloth to show: started and not reset.
    bool clothShown() const;
    const ClothNews& cloth() const;
    // How the cloth runs; changing it resets the cloth.
    void setThreading(Threading threading);

    // What to draw in space: the cloth when there is some, else the panels
    // where they are arranged. The positions belong to that mesh.
    const sim::ClothMesh& shownMesh() const;
    const sim::Placement& shownPositions() const;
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
    struct State;  // all a session keeps beside its editor (Session.cpp)

    void noteCommand(std::string_view name);
    void notePreview(Edit edit, std::string_view name);  // once for each command an edit previews
    void letGoAfterThePull();                            // lets go of the held particle once its edit is over
    void pauseForChange();                               // a change pauses the cloth, at once
    void release();                                      // lets go of it
    void followAvatar();
    void keepDrape();  // the cloth as it hangs, for the state of the history it is of
    void keepForPlay();  // the undo step Play makes
    void dropCloth();  // stops the cloth and forgets it: no undo step
    bool resetPanels(const std::vector<PanelId>& panels);  // ResetCloth of some panels
    void hang(const SavedDrape& drape);
    void holdAsTold(std::shared_ptr<const sim::ClothMesh> mesh, sim::Placement positions, double time, bool sewing, std::vector<std::uint32_t> draped);
    bool clothAsSaved() const;
    void forgetTheGone();
    void tellWhatTakesPart(PanelId changed);  // the cloth, that a panel was deactivated, frozen or neither
    // Follows what has not been followed or heard of yet: after it the cloth held is that of the state there is.
    void catchUp();
    // The parts of update(): the body and what is gone; the mesh, the
    // arrangement and the cloth, waiting for the mesh if `now`; the news.
    void followBody();
    void followShapes(bool now);
    std::optional<std::string> takeNews();

    Editor editor_;
    std::unique_ptr<State> state_;
};

} // namespace twintailor::session
