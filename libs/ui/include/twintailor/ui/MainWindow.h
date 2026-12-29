#pragma once

#include <cstdint>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QPointer>
#include <array>
#include <memory>
#include <optional>
#include <vector>

#include "twintailor/core/Avatar.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/session/FrameTimes.h"
#include "twintailor/session/Session.h"
#include "twintailor/ui/Outliner.h"
#include "twintailor/ui/Shelf.h"

class QDialog;
class QDockWidget;
class QLabel;
class QLockFile;
class QProgressBar;
class QShortcut;
class QSplitter;
class QTimer;

namespace twintailor::session {
class Autosave;
}  // namespace twintailor::session

namespace twintailor::ui {

class AttributeEditor;
class AvatarDialog;
class Card;
class DeveloperPanel;
class ParametersPanel;
class SpaceView;
class TableView;
class ValueField;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    // Another document in the window, at once, with its scene as `state` leaves
    // it: the File menu asks first about unsaved changes, these do not. It
    // starts saved. False, with why in the help line: there is not enough memory
    // for it, and the document that was there stays.
    bool open(Document document,
              const QString& title,
              SceneState state = {});
    // A sample, on the body it is draped on (its avatar from assets/).
    void openSample(std::size_t index);
    // What the File and Body menus do once a file is chosen. Each says why in
    // the help line when it cannot, and then changes nothing. An avatar goes
    // into the document, as one undo step.
    bool openFile(const QString& path);
    [[nodiscard]] bool saveAs(const QString& path);
    // Writes the garment to an OBJ file (Session::obj) and says in the help
    // line how many panels went where.
    bool exportObj(const QString& path);
    // An avatar from an OBJ file, read as `readAs` says; by default the file
    // is taken to be as the document is: cm, y up, facing +z.
    bool loadAvatar(const QString& path,
                    const AvatarImport& readAs = {});
    // What Body > Avatar from OBJ... does with the chosen file: opens the
    // AvatarDialog ("avatarImport") with a guess of its unit and axes, and
    // shows the body in 3D as it is chosen. Meanwhile only the dialog and the
    // 3D view's camera take the hand. OK puts the avatar on, standing on the
    // floor; Cancel changes nothing.
    void chooseAvatar(const QString& path);
    // From now on unsaved work is copied after every change into a folder of its own
    // under `folder`, and a copy that a run which stopped left there is
    // offered at once. Closing the window takes the copy away; the program
    // stopping otherwise leaves it for the next start. What is done is noted
    // there too, as is a crash dump if the program catches crashes
    // (session/CrashDump.h); a run that did not end as it should gets a crash
    // report, in "crash-reports" beside `folder` (session/CrashReport.h).
    void keepRecoveryIn(const QString& folder,
                        double waitSeconds = 30.0);  // (session::Autosave)
    // What the program remembers between runs (the folders of the last pattern,
    // avatar and export, where the next file dialog of each starts, and View >
    // Instances in violet) is read from this file now and written to it from now
    // on. Without this it is remembered only while the window is there.
    void keepSettingsIn(const QString& file);
    // Until a copy that is being written is on disk, for tests.
    void finishRecoveryCopy();
    // An error that nothing else handled: the window cannot be trusted to go
    // on. Unsaved work is copied at once, as it is, and the window stops
    // working; then a message ("cannotGoOn") says what happened and where the
    // work is. Closing it emits mustEnd(), and whoever made the window ends
    // the program. Only the first error is told.
    void cannotGoOn(const QString& error);
    void select(std::optional<PanelId> panel);
    // What is selected; the docks show its first panel.
    const session::Drafting::Selection& selection() const { return m_drafting.selection(); }
    void selectSeam(SeamId seam);  // instead of panels
    std::optional<OpId> viewedStep() const { return m_viewUntil; }
    // The body shown in 3D or hidden; hidden, it is also out of the simulation.
    void showBody(bool shown);
    void showBodySeeThrough(bool seeThrough);  // the body drawn so that cloth inside it shows
    void setGround(const Ground& ground);
    void chooseSetting(Outliner::Setting setting);  // as a click on its row in the Outliner
    void markInstances(bool on);                    // instances drawn violet in 3D; remembered by the program

    // One frame: the session catches up and everything shown follows.
    // A timer calls it once for each picture the screen shows (every 4 ms at
    // 240 Hz, 16 ms at 60 Hz); tests call it themselves.
    void tick();
    // Stops or starts that timer: a benchmark that counts frames runs them itself.
    void setTicking(bool running);
    // How often that timer calls it, for tests.
    int tickMilliseconds() const;

    const session::Session& session() const { return m_session; }
    // The parts, for tests.
    Shelf* shelf() const { return m_shelf; }
    Outliner* outliner() const { return m_outliner; }
    ParametersPanel* parameters() const { return m_parameters; }
    AttributeEditor* attributes() const { return m_attributes; }
    TableView* table() const { return m_table; }
    SpaceView* space() const { return m_space; }
    QDockWidget* dock(const QString& name) const;
    QString helpLine() const;
    // Why the last change was refused, beside what it was about: the field typed in, or the pointer on the
    // table. Hidden until a change is refused, and again at the next thing said or a click on it.
    QLabel* problemNote() const { return m_problemNote; }
    ViewLayout viewLayout() const { return m_layout; }
    // Every press of a mouse button in the program: what is typed is taken first.
    bool eventFilter(QObject* watched,
                     QEvent* event) override;

signals:
    // After cannotGoOn(), once its message has been read.
    void mustEnd();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    // Saves to the document's file, asking for one if it has none yet. False if
    // that was cancelled or the file could not be written.
    bool save();
    // Asks for the file, in a dialog called `dialog`, and saves to it.
    bool saveWhereAsked(const QString& dialog);
    // Whether the document may be left behind, `before` doing something: yes if
    // it is saved; otherwise the user is asked to save it, drop it or cancel.
    [[nodiscard]] bool mayDiscard(const QString& before);
    // The document's name in the title, with "*" while it has unsaved changes.
    void showTitle(const QString& title);
    void showUnsaved();
    // A field being typed in takes what is typed, as Enter does; false if that was refused,
    // or if the length bar shows something that cannot be used.
    bool takeWhatIsTyped();
    // A field says what was typed as it loses the focus, which showing the document can make it
    // do (its row goes, or is hidden). It is then taken once all is shown: the document must not
    // change while it is being shown.
    template <class Take>
    void onceShown(Take take) {
        if (m_refreshing) {
            QMetaObject::invokeMethod(this, std::move(take), Qt::QueuedConnection);
        } else {
            take();
        }
    }
    void offerRecovery(const QString& folder);
    void endRecovery();  // no copy, and no more of them: the window is closed
    // Writes a recovery copy of unsaved work now; how that went, in words.
    QString copyBeforeEnding();
    // The kinds of file the window asks for, each with a folder of its own.
    enum class Files : uint8_t { Patterns, Avatars, Exports };
    // Where a dialog for such files starts: the folder of the last one, while
    // it is there. Else the program's own avatars, the patterns' folder for
    // exports, and for patterns wherever the system starts (empty).
    QString folderFor(Files files) const;
    void rememberFolder(Files files,
                        const QString& file);
    // The status line says it before the window stops to read or write a file.
    void sayAtOnce(const QString& words);
    // While an avatar is loaded (Session::loadingAvatar) a progress takes all the window's input, with Cancel where the
    // load can be taken back. The window goes on drawing and answering the system.
    void showAvatarLoad();
    // The surface in an avatar's file the user chose; none, with why in the help line, if it cannot be read.
    std::optional<BodySurface> readChosenAvatar(const QString& path);
    // An avatar into the document, as one undo step; nothing if it is the one worn.
    bool wear(const std::shared_ptr<const Avatar>& avatar);
    // While an avatar is chosen: the dialog, what was switched off so that
    // nothing else takes the hand, and what to put back.
    struct ChoosingAvatar {
        AvatarDialog* dialog = nullptr;
        std::vector<QPointer<QWidget>> widgets{};
        std::vector<QPointer<QAction>> actions{};
        bool playing = false;
        ViewLayout layout = ViewLayout::SideBySide;
    };
    ChoosingAvatar holdTheRest();
    void endChoosing();   // the preview goes, and the rest is as it was
    void stopChoosing();  // as Cancel, if an avatar is being chosen
    void setSimulationMode(const std::vector<PanelId>& panels,
                           SimulationMode simulationMode);
    // Those of the panels that are frozen, or left out, move again.
    void freeFrom(SimulationMode from,
                  std::vector<PanelId> panels);
    // All of them, or move again if all of them are so already.
    void switchSimulationMode(const std::vector<PanelId>& panels,
                              SimulationMode to);
    // Shows what came of a command or a change: the new state, or why not, in the
    // help line and on `field`. With `since`, how long it took, for View > Developer.
    bool answer(const std::expected<void, std::string>& done,
                ValueField* field = nullptr,
                const QElapsedTimer* since = nullptr);
    template <class Done>
    bool answer(const std::expected<Done, std::string>& done,
                ValueField* field = nullptr,
                const QElapsedTimer* since = nullptr) {
        return answer(done ? std::expected<void, std::string>{} : std::unexpected(done.error()), field, since);
    }
    // A command run as a number is dragged in a field: one edit (Commands.h), so one undo step.
    template <session::DocumentChange C>
    void dragField(session::DragPhase phase,
                   const C& command) {
        if (phase == session::DragPhase::Begin) {
            m_numberDragged = m_session.begin();
        }
        if (!m_numberDragged || !m_session.editing(*m_numberDragged)) {
            return;  // something else was done: the drag is over
        }
        const session::Edit drag = *m_numberDragged;
        QElapsedTimer took;
        took.start();
        answer(m_session.preview(drag, command), nullptr, &took);
        if (phase == session::DragPhase::End) {
            m_session.commit(drag);
        }
    }
    // What was typed into a field that measures `unit`; empty, with the field marked, if it does not read.
    std::optional<Expr> read(const QString& text,
                             Unit unit,
                             ValueField* field);
    void refresh();
    std::optional<FabricId> chosenFabric() const;  // the one whose row is chosen in the Outliner
    void addFabric(const Fabric& fabric);
    // A length typed on the table, as it is typed: shown at once, in the edit the length is typed in
    // (Drafting::typingIn), so that Escape takes all of it back and Enter keeps it.
    void previewLength(OpId layer,
                       FieldId id,
                       const QString& text);
    void cancelLength();
    void takeBackTyping(bool keepChosen = true);  // what is typed on the table, all of its edit
    // What the bar says as it opens, and what keeping one end or the middle does to the edge.
    QString lengthStatus(const session::Outcome::LengthField& what) const;
    QString endsSaid(SetLength::Keeping keeping) const;
    Unit unitOf(OpId layer,
                FieldId id) const;  // what a field of a layer measures
    // A number of the layer a card sets, as it is typed.
    void setOnCard(Card& card,
                   OpId layer,
                   FieldId id,
                   const QString& text);
    // What is chosen with a button of a card. `show` puts what the layer has then on the card: refused, it is what it was.
    template <class LayerCard, class Command, class Show>
    void chosenOn(LayerCard* card,
                  Command command,
                  Show show);
    // A corner moved to where its card says on the table, in the typing edit.
    void setCorner();
    bool m_gesturing = false;  // a gesture is being handled: the bar may be reopened on something else
    // A bar or a card on the table goes when what it sets was undone or removed, or something else was done.
    void closeTypingIfOver();
    QString m_lengthText;  // the text that is applied now
    // What was typed for a field of a layer, in the Attribute Editor (`field` shows a refusal) or on the table.
    void typed(OpId layer,
               FieldId id,
               const QString& text,
               ValueField* field);
    // What was typed for a number of a panel's place.
    void typed(const session::PanelField& place,
               const QString& text,
               ValueField* field);
    // The help line. The first words after a change paused the cloth say so as well, and Play comes up.
    void say(const QString& words,
             bool problem = false);
    bool pausedByChange() const;  // the session has paused the cloth, and Play does not show it yet
    void setViewLayout(ViewLayout layout);
    // Connects what each part reports to what it changes.
    void connectParts();
    void buildMenus();
    void showSpace();          // the 3D view as the window has it now, if it is seen
    void lightPointedLayer();  // the table lights what the layer pointed at in the Attribute Editor does
    Outliner::Body bodyNow() const;
    void showMeshCounts();
    // What a gesture on the table changes.
    void on(const session::Gesture& gesture);
    // Delete, copy, paste and duplicate typed in the 3D view; false for any other key.
    bool editInSpace(QKeyCombination pressed);
    // The tool in use: kept by Drafting, shown by the shelf and both views.
    void useTool(Tool tool);
    // Escape, or a tool chosen, while something is held: all the drag has made is taken back.
    void takeBackTheDrag();
    // What a click takes on the table (session::ChooseMode), and says so.
    void chooseMode(session::SelectionMode mode);
    // No seam, edge or line is selected, so a panel picked with Shift or Ctrl joins the selected panels; otherwise it is the only one.
    bool panelsAreSelected() const;

    session::Session m_session;
    Shelf* m_shelf;
    Outliner* m_outliner;
    QShortcut* m_showAllSteps = nullptr;  // Escape, while an earlier step is shown
    ParametersPanel* m_parameters;
    AttributeEditor* m_attributes;
    TableView* m_table;
    SpaceView* m_space;
    QSplitter* m_views;
    QLabel* m_help;
    QLabel* m_problemNote;
    void noteProblem(const QString& why,
                     const QWidget& over,
                     QPoint at);      // m_problemNote shown at `at` in `over`
    QLabel* m_pointerAt;              // where the pointer is on the table
    QDialog* m_avatarLoad = nullptr;  // null: no avatar is loaded, or only for a moment so far
    QProgressBar* m_avatarLoadBar = nullptr;
    std::optional<double> m_avatarLoadSince;  // on m_clock, in ms
    QTimer* m_timer;
    void paceTicks();  // the timer follows the screen's rate
    // View > Developer: what the frames take in this window, on this screen, and the cloth's steps.
    session::FrameTimes m_frameTimes;
    DeveloperPanel* m_developer;
    QDockWidget* m_developerDock;
    QElapsedTimer m_clock;  // since the window was made: when each picture was shown
    std::optional<double> m_developerShownAt;
    void showDeveloper();  // four times a second while it is shown
    std::vector<QDockWidget*> m_docks;

    std::array<QString, 3> m_folders;  // of the last file of each kind, in Files' order
    QString m_settingsFile;            // where they are kept between runs; empty: nowhere
    session::Drafting m_drafting;      // the tool, the selection, and the drags in progress
    std::optional<ChoosingAvatar> m_choosing;
    std::optional<session::Edit> m_numberDragged;   // while a number is dragged
    std::optional<session::Edit> m_coloured;        // while a fabric's colour is being picked
    std::optional<MeasurementId> m_litMeasurement;  // whose row the pointer is on, in Parameters
    std::shared_ptr<const Avatar> m_shownAvatar;    // the document's, as last shown
    QAction* m_exportAction = nullptr;
    QAction* m_seeThroughAction = nullptr;
    QAction* m_bodyWireAction = nullptr;
    QAction* m_floorGridAction = nullptr;
    QAction* m_measurementsAction = nullptr;           // checked while any measurement is shown on the body
    std::optional<Outliner::Setting> m_settingChosen;  // its settings are what the Attribute Editor shows
    QAction* m_markInstancesAction = nullptr;          // checked: instances are violet in 3D
    std::uint64_t m_problemsSaid = 0;                  // how many times the help line has said that something cannot be
    bool m_refreshing = false;                         // the document is being shown
    bool m_settingPoint = false;                       // what is typed on the point's card is being taken: its texts stay as typed
    // Recovery copies: the folder this run keeps them in, held by a lock while it runs.
    QString m_recoveryFolder;
    std::unique_ptr<QLockFile> m_recoveryLock;
    std::unique_ptr<session::Autosave> m_autosave;
    bool m_failed = false;  // cannotGoOn() has been called: nothing more is done
    // Looking back: the selected panel shown on the table as of this step, and
    // what it was then. Nothing is reshaped on the table meanwhile.
    std::optional<OpId> m_viewUntil;
    std::optional<OpId> m_layerPointed;  // the layer whose card the pointer is on
    Result m_past;                       // where the panel carried in space was when the drag began
    // The layer reference being chosen by a click on the table, if one is.
    struct Picking {
        OpId operation;
        ReferenceId reference;
    };
    std::optional<Picking> m_picking;
    void stopPicking();
    // A layer's edge, corner or line is chosen next by a click on the table.
    void startPicking(OpId layer,
                      ReferenceId reference);
    std::uint64_t m_shownVersion = 0;
    std::shared_ptr<const cloth::ClothRestShape> m_countedMesh;  // the mesh the attribute editor's counts are of, and of which panels
    std::optional<PanelId> m_countedPanel;
    std::vector<PanelId> m_countedOthers;
    ViewLayout m_layout = ViewLayout::SideBySide;
    QString m_path;
    QString m_title;
};

}  // namespace twintailor::ui
