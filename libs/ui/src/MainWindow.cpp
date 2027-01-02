#include "twintailor/ui/MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QPixmap>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLockFile>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStatusBar>
#include <QString>
#include <QTimer>
#include <QToolBar>
#include <QToolTip>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>
#include <expected>
#include <limits>
#include <new>
#include <variant>

#include "twintailor/core/Fields.h"
#include "twintailor/core/File.h"
#include "twintailor/core/Text.h"
#include "twintailor/core/Version.h"
#include "twintailor/session/Autosave.h"
#include "twintailor/session/CrashDump.h"
#include "twintailor/session/CrashReport.h"
#include "twintailor/session/Samples.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/Export.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"
#include "twintailor/ui/AttributeEditor.h"
#include "twintailor/ui/AvatarDialog.h"
#include "twintailor/ui/DeveloperPanel.h"
#include "twintailor/ui/LengthCard.h"
#include "twintailor/ui/Outliner.h"
#include "twintailor/ui/ParametersPanel.h"
#include "twintailor/ui/SpaceView.h"
#include "twintailor/ui/TableView.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"
#include "Section.h"

namespace twintailor::ui {

namespace {

// The avatars that come with the program: the build and an installed
// package put the project's assets/ beside it (cmake/Twintailor.cmake).
QString assetsFolder() { return QCoreApplication::applicationDirPath() + "/assets"; }

constexpr const char* patternFiles = "Patterns (*.twintail)";

// A file named in a folder; the name alone where there is no folder to name.
QString inFolder(const QString& folder,
                 const QString& name) {
    return folder.isEmpty() ? name : QDir(folder).filePath(name);
}

// Whether a field is the length bar's or one of a card's on the table, which show what is typed in them already and
// decide themselves when they are left.
bool onTheTable(const TableView& table,
                const QWidget* typing) {
    return typing != nullptr && (typing == table.lengthEditor() ||
                                 std::ranges::any_of(table.cards(), [&](const Card* card) { return card->isAncestorOf(typing); }));
}

// The pointer that says "wait", for as long as this is there.
struct Waiting {
    Waiting() { QGuiApplication::setOverrideCursor(Qt::WaitCursor); }
    ~Waiting() { QGuiApplication::restoreOverrideCursor(); }
    Waiting(const Waiting&) = delete;
    Waiting& operator=(const Waiting&) = delete;
};

// The help line while the cloth plays, and while Play waits for a new body.
constexpr const char* playingHint = "Playing: drag the cloth in 3D to pull it.";
// After a change has paused the cloth (Session).
constexpr const char* pausedHint = "The change paused the cloth: press Space to play it again.";

QDockWidget* makeDock(const QString& title,
                      QWidget* content,
                      QMainWindow* window) {
    auto* dock = new QDockWidget(title, window);
    dock->setObjectName(title);
    dock->setWidget(content);
    dock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    return dock;
}

// What a point's card shows of its layer.
PointCard::Shown shownPoint(const Document& doc,
                            OpRef<AddPoint> layer) {
    const AddPoint& point = doc.get(layer);
    const auto text = [&](const Expr& value, Unit unit) { return fieldText(value, unit, doc); };
    const Pattern before = outlineBefore(doc, layer.id);
    return {.place = text(point.at.along, point.measured == AddPoint::Measured::Share ? Unit::Fraction : Unit::Length),
            .measured = point.measured,
            .moveX = text(point.offset.x, Unit::Length),
            .moveY = text(point.offset.y, Unit::Length),
            .edgeLength = before.contains(point.at.edge) ? before.length(point.at.edge) : 0.0};
}

// What a shape's card shows of its starting layer: every number, in the layer's order, a circle's radius as the
// size it is typed as.
ShapeCard::Shown shownShape(const Document& doc,
                            OpId layer,
                            session::RoundSize size,
                            bool justDrawn) {
    const OpData& shape = doc.get(layer);
    const bool circle = std::holds_alternative<Circle>(shape);
    ShapeCard::Shown shown{.caption = QString::fromUtf8(label(shape)),
                           .numbers = {},
                           .round = circle,
                           .size = circle ? size : session::RoundSize::Radius,
                           .justDrawn = justDrawn};
    for (const Field& field : fields(shape)) {
        const bool radius = circle && field.id == FieldId{0};
        const QString word = !radius || shown.size == session::RoundSize::Radius ? QString::fromUtf8(field.label).toLower()
                             : shown.size == session::RoundSize::Diameter        ? QString("diameter")
                                                                                 : QString("circumference");
        shown.numbers.push_back({.field = field.id,
                                 .word = word,
                                 .text = fieldText(radius ? session::sizeOf(field.value, shown.size) : field.value, field.unit, doc),
                                 .unit = field.unit,
                                 .limits = field.limits});
    }
    return shown;
}

// What the table marks of the point whose card is open: nothing when none is.
std::optional<TableView::PointMeasure> pointMeasure(const session::Session& session,
                                                    const std::optional<session::Outcome::PointField>& what) {
    const Document& doc = session.document();
    if (!what || !doc.contains(what->layer) || !doc.contains(what->panel)) {
        return std::nullopt;
    }
    const Result& shapes = session.editor().shapes();
    const Pattern& shape = shapes[what->panel];
    const AddPoint& point = doc.get(what->layer);
    const CornerRef corner = what->layer.corner();
    const Pattern before = outlineBefore(doc, what->layer.id);
    if (!shape.contains(corner) || !before.contains(point.at.edge)) {
        return std::nullopt;
    }
    // The corner it is measured from: an end of its edge as the edge was before the point divided it.
    const Edge& edge = before.edge(point.at.edge);
    const CornerRef from = before.vertices[point.measured == AddPoint::Measured::FromEnd ? edge.end : edge.start].name;
    if (!shape.contains(from)) {
        return std::nullopt;
    }
    const Vec2 moved{valueOf(point.offset.x, shapes).value_or(0.0), valueOf(point.offset.y, shapes).value_or(0.0)};
    // On the table a number has its unit with it, as every number there has.
    const Unit unit = point.measured == AddPoint::Measured::Share ? Unit::Fraction : Unit::Length;
    const std::optional<double> place = asNumber(point.at.along);
    const QString label = place ? QString::fromStdString(formatValue(*place, unit)) : fieldText(point.at.along, unit, doc);
    return TableView::PointMeasure{what->panel, corner, shape.position(from), shape.position(corner) - moved, label};
}

// A flag that is up for as long as this is there.
class Raised {
public:
    explicit Raised(bool& flag) : m_flag(flag), m_was(std::exchange(flag, true)) {}
    ~Raised() { m_flag = m_was; }
    Raised(const Raised&) = delete;
    Raised& operator=(const Raised&) = delete;

private:
    bool& m_flag;
    bool m_was;
};

}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    showTitle("untitled");
    // On Windows there is no such picture, and the window takes the icon of the program's file. The largest picture
    // alone: under Wayland the edge of a small one is shown in false colours.
    setWindowIcon(QPixmap(":/icon/twintailor-256.png"));
    resize(1600, 940);
    setDockNestingEnabled(true);

    m_shelf = new Shelf(this);
    // As in Maya: the action row under the menu, the shelf under that, and the
    // toolbox at the left edge, outside the docks.
    m_shelf->actionRow()->setWindowTitle("Actions");
    addToolBar(Qt::TopToolBarArea, m_shelf->actionRow());
    addToolBarBreak(Qt::TopToolBarArea);
    QToolBar* top = addToolBar("Shelf");
    top->setObjectName("shelf");
    top->setMovable(false);
    top->addWidget(m_shelf);
    m_shelf->toolbox()->setWindowTitle("Tools");
    addToolBar(Qt::LeftToolBarArea, m_shelf->toolbox());

    m_space = new SpaceView(this);
    m_table = new TableView(this);
    m_views = new QSplitter(Qt::Horizontal, this);
    m_views->addWidget(m_space);
    m_views->addWidget(m_table);
    m_views->setChildrenCollapsible(false);
    m_views->setStretchFactor(0, 1);
    m_views->setStretchFactor(1, 1);
    m_views->setSizes({1, 1});  // each view's own size hint would otherwise decide: half and half
    setCentralWidget(m_views);

    m_outliner = new Outliner(this);
    m_parameters = new ParametersPanel(this);
    m_attributes = new AttributeEditor(this);
    QDockWidget* outlinerDock = makeDock("Outliner", m_outliner, this);
    // A long list of parameters scrolls in its own dock rather than taking the Outliner's height.
    auto* parametersScroll = new QScrollArea(this);
    parametersScroll->setWidgetResizable(true);
    parametersScroll->setFrameShape(QFrame::NoFrame);
    parametersScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    parametersScroll->setWidget(m_parameters);
    QDockWidget* parametersDock = makeDock("Parameters", parametersScroll, this);
    QDockWidget* attributesDock = makeDock("Attribute Editor", m_attributes, this);
    addDockWidget(Qt::LeftDockWidgetArea, outlinerDock);
    splitDockWidget(outlinerDock, parametersDock, Qt::Vertical);
    addDockWidget(Qt::RightDockWidgetArea, attributesDock);
    // Docks stacked as tabs show their tabs on top, as Maya's do.
    setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
    // The left docks are as wide as the samples' longest parameter name beside its number needs, with how
    // many fields use it and the scroll bar of a long list of parameters.
    const int uses = std::max(fontMetrics().horizontalAdvance("unused"), fontMetrics().horizontalAdvance("88 uses")) + 6;
    // The Attribute Editor is as wide as its widest section needs, which the system's font decides.
    int widest = 0;
    for (const Section* section : m_attributes->findChildren<Section*>()) {
        widest = std::max(widest, section->content()->minimumSizeHint().width());
    }
    const int scrollBar = parametersScroll->verticalScrollBar()->sizeHint().width();
    resizeDocks({outlinerDock, attributesDock}, {280 + uses + scrollBar, std::max(300, widest + scrollBar)}, Qt::Horizontal);
    m_docks = {outlinerDock, parametersDock, attributesDock};

    m_problemNote = new QLabel(this);
    m_problemNote->setObjectName("problemNote");
    m_problemNote->setWordWrap(true);
    m_problemNote->setStyleSheet(
        QString("QLabel { color: %1; background: %2; border: 1px solid %1; border-radius: 5px; padding: 4px 7px; }")
            .arg(theme::error.name(), theme::header.name()));
    m_problemNote->hide();

    m_help = new QLabel(this);
    m_help->setObjectName("helpLine");
    // The help line gives way to the numbers beside it: cut at its own edge, not
    // painted over them; the whole of it is in its tooltip.
    m_help->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_pointerAt = new QLabel(this);
    m_pointerAt->setObjectName("pointerAt");
    m_pointerAt->setStyleSheet(theme::textColour(theme::quiet));
    // For finding what is slow; not one of the docks a user needs, so not in Windows.
    m_developer = new DeveloperPanel(this);
    m_developerDock = makeDock("Developer", m_developer, this);
    // Along the bottom: its chart of the steps is as long as the window is wide.
    addDockWidget(Qt::BottomDockWidgetArea, m_developerDock);
    resizeDocks({m_developerDock}, {320}, Qt::Vertical);
    m_developerDock->hide();
    connect(m_developerDock, &QDockWidget::visibilityChanged, this, [this](bool shown) {
        if (!shown) {
            return;
        }
        m_developerShownAt.reset();  // at once, not at the next quarter second
        showDeveloper();
    });
    connect(m_developer, &DeveloperPanel::stepsAsked, this, [this](double seconds) {
        m_shelf->simulate()->setChecked(false);
        const double deltaTime = m_session.simulationSettings().solver.deltaTime;
        m_session.advance(std::max(1, static_cast<int>(std::lround(seconds / deltaTime))));
    });
    connect(m_developer, &DeveloperPanel::lookBackAsked, this, [this](std::size_t steps) {
        m_session.lookBack(steps);
        m_developerShownAt.reset();  // at once
        showDeveloper();
    });
    connect(m_developer, &DeveloperPanel::resetAsked, this, [this] {
        m_frameTimes.forget();
        m_developerShownAt.reset();  // at once
        showDeveloper();
    });
    m_clock.start();
    statusBar()->addWidget(m_help, 1);
    statusBar()->addPermanentWidget(m_pointerAt);
    statusBar()->setSizeGripEnabled(false);
    say(hintFor(Tool::Select));

    connectParts();
    buildMenus();
    m_timer = new QTimer(this);
    m_timer->setTimerType(Qt::PreciseTimer);  // a tick late is a picture of the screen missed
    connect(m_timer, &QTimer::timeout, this, &MainWindow::tick);
    m_timer->start(session::FrameTimes::tickMilliseconds(screen()->refreshRate()));
    refresh();
    QCoreApplication::instance()->installEventFilter(this);
}

void MainWindow::showBody(bool shown) {
    if (shown) {
        answer(m_session.run(session::ShowBody{}));
    } else {
        answer(m_session.run(session::HideBody{}));
    }
    tick();
}

void MainWindow::showBodySeeThrough(bool seeThrough) {
    m_session.setBodySeeThrough(seeThrough);
    if (m_seeThroughAction) {
        m_seeThroughAction->setChecked(seeThrough);
    }
    m_outliner->showBody(bodyNow());
    tick();
}

void MainWindow::setGround(const Ground& ground) {
    if (ground != m_session.document().ground()) {
        answer(m_session.run(session::SetGround{ground}));
        tick();
    }
}

void MainWindow::chooseSetting(Outliner::Setting setting) {
    m_drafting.handle(m_session, session::SelectPanel{std::nullopt});
    m_settingChosen = setting;
    refresh();
}

std::optional<FabricId> MainWindow::chosenFabric() const {
    const FabricId* fabric = m_settingChosen ? std::get_if<FabricId>(&*m_settingChosen) : nullptr;
    return fabric ? std::optional(*fabric) : std::nullopt;
}

void MainWindow::addFabric(const Fabric& fabric) {
    const auto added = m_session.run(session::AddFabric{fabric});
    if (!added) {
        say(QString::fromStdString(added.error()), true);
        return;
    }
    chooseSetting(added->fabric);
    say("Select panels and choose the new one under Fabric.");
}

void MainWindow::showSpace() {
    if (!m_space->isVisible()) {
        return;
    }
    // While an avatar is chosen: no gizmo and nothing marked, and the new body is solid.
    const bool choosing = m_choosing.has_value();
    m_space->show(m_session, choosing ? Tool::Select : m_drafting.tool(),
                  {.selected = choosing ? std::nullopt : m_drafting.selection().panel,
                   .others = choosing ? std::vector<PanelId>{} : m_drafting.selection().others,
                   .body = !m_session.document().bodyHidden(),
                   .floorGrid = m_floorGridAction->isChecked(),
                   .mesh = m_shelf->mesh()->isChecked(),
                   .seams = choosing ? std::vector<SeamId>{} : m_drafting.selection().seams,
                   .seeThroughBody = !choosing && m_session.bodySeeThrough(),
                   .bodyWire = m_bodyWireAction->isChecked(),
                   .markInstances = m_markInstancesAction->isChecked(),
                   .measures = !choosing,
                   .spotsSoFar = choosing ? std::vector<SurfaceSpot>{} : m_drafting.spotsSoFar(),
                   .litMeasurement = choosing ? std::nullopt : m_litMeasurement,
                   .sewing = choosing ? std::nullopt : m_table->sewingNow(),
                   .clothSpot = choosing ? std::nullopt : m_drafting.clothSpot(),
                   // Only while the dock is shown: a closed dock leaves no cloth in colours nobody chose.
                   .colouring = m_developerDock->isHidden() ? render::ClothColouring::Fabric : m_developer->chosenColouring()});
}

Outliner::Body MainWindow::bodyNow() const {
    const std::shared_ptr<const Avatar>& avatar = m_session.document().avatar();
    return {.name = avatar ? QString::fromStdString(avatar->name) : QString(),
            .shown = !m_session.document().bodyHidden(),
            .ready = !m_session.loadingAvatar(),
            .seeThrough = m_session.bodySeeThrough()};
}

void MainWindow::startPicking(OpId layer,
                              ReferenceId reference) {
    m_picking = Picking{layer, reference};
    useTool(Tool::Select);
    refresh();
}

void MainWindow::select(std::optional<PanelId> panel) {
    if (panel && !m_session.document().contains(*panel)) {
        panel.reset();
    }
    if (panel == m_drafting.selection().panel && m_drafting.selection().others.empty() && m_drafting.selection().seams.empty() &&
        m_drafting.selection().edges.empty()) {
        return;
    }
    m_drafting.handle(m_session, session::SelectPanel{panel});
    refresh();
}

bool MainWindow::panelsAreSelected() const {
    return m_drafting.selection().seams.empty() && m_drafting.selection().edges.empty() && m_drafting.selection().lines.empty();
}

void MainWindow::selectSeam(SeamId seam) {
    if (!m_session.document().contains(seam) || m_drafting.selection().seams == std::vector<SeamId>{seam}) {
        return;
    }
    m_drafting.handle(m_session, session::SelectSeams{{seam}});
    refresh();
}

void MainWindow::chooseMode(session::SelectionMode mode) {
    stopPicking();
    takeBackTheDrag();
    m_drafting.handle(m_session, session::ChooseMode{mode});
    m_shelf->setTool(m_drafting.tool());
    refresh();
    m_table->setFocus();  // so that Delete and Escape reach it
    say(hintFor(mode, m_drafting.selection().seams.size() == 1));
}

void MainWindow::setTicking(bool running) {
    if (running) {
        m_timer->start(session::FrameTimes::tickMilliseconds(screen()->refreshRate()));
    } else {
        m_timer->stop();
    }
}

int MainWindow::tickMilliseconds() const { return m_timer->interval(); }

// Once for each picture of the screen the window is on now: it may have been
// moved to another screen, or the screen's rate changed, since the last tick.
void MainWindow::paceTicks() {
    const int every = session::FrameTimes::tickMilliseconds(screen()->refreshRate());
    if (m_timer->isActive() && m_timer->interval() != every) {
        m_timer->setInterval(every);
    }
}

void MainWindow::tick() {
    if (m_failed) {
        return;
    }
    QElapsedTimer took;
    took.start();
    const bool meshShown = m_shelf->mesh()->isChecked();
    if (const std::optional<std::string> problem = m_session.update()) {
        say(QString::fromStdString(*problem), true);
    }
    // A change, a cloth that went wrong or a Reset that was redone has stopped it: Play shows that.
    if (pausedByChange()) {
        say({});
    } else if (!m_session.simulating()) {
        m_shelf->simulate()->setChecked(false);
    }
    m_table->setMesh(meshShown && m_session.cloth() ? m_session.cloth()->restShape : nullptr);
    m_table->showClothSpot(m_drafting.clothSpot());
    if (m_session.editor().version() != m_shownVersion) {
        refresh();
    }
    showSpace();
    m_space->showTime(m_session.clothDraped() ? std::optional<double>(m_session.cloth()->motion.seconds) : std::nullopt,
                      m_session.status() && m_session.status()->diagnostics.stitchesClosing > 0);
    showAvatarLoad();
    m_outliner->showBody(bodyNow());
    m_outliner->showPanelStates(m_session.hiddenPanels(), m_session.document().panels(SimulationMode::Deactivated),
                                m_session.document().panels(SimulationMode::Frozen));
    m_outliner->showSeamStates(m_session.hiddenSeams());
    m_outliner->showMeasurementStates(m_session.hiddenMeasurements());
    // The menu's item is the eye on "Measurements": ticked while any is shown.
    const std::size_t measured = m_session.document().measurements().size();
    m_measurementsAction->setEnabled(measured > 0);
    m_measurementsAction->setChecked(m_session.hiddenMeasurements().size() < std::max<std::size_t>(measured, 1));
    showMeshCounts();
    const cloth::Shared<session::SimulationSnapshot>& status = m_session.status();
    m_attributes->showWaitingSeams(status && status->diagnostics.stitchesWaiting > 0 && m_session.cloth()
                                       ? cloth::waitingSeams(*m_session.cloth())
                                       : std::vector<cloth::WaitingSeam>());
    if (m_autosave) {
        if (const std::optional<std::string> problem = m_autosave->update(m_session, static_cast<double>(m_clock.nsecsElapsed()) / 1e9,
                                                                          m_title.toStdString(), m_path.toStdString())) {
            say(QString::fromStdString(*problem), true);
        }
    }
    showUnsaved();  // the cloth moves without a change of the document
    m_frameTimes.took(session::FrameTimes::Work::Tick, static_cast<double>(took.nsecsElapsed()) / 1e6);
    if (status) {
        m_frameTimes.stepped(status->steps, status->diagnostics, status->generation);
    }
    showDeveloper();
    paceTicks();
}

void MainWindow::showAvatarLoad() {
    const std::optional<double> done = m_session.avatarLoadProgress();
    if (!done) {
        m_avatarLoadSince.reset();
        if (m_avatarLoad) {
            m_avatarLoad->deleteLater();
            m_avatarLoad = nullptr;
        }
        return;
    }
    const double now = static_cast<double>(m_clock.nsecsElapsed()) / 1e6;
    if (!m_avatarLoadSince) {
        m_avatarLoadSince = now;
    }
    if (!m_avatarLoad && now - *m_avatarLoadSince < 300.0) {
        return;  // a light avatar is ready before anything could be shown
    }
    if (!m_avatarLoad) {
        m_avatarLoad = new QDialog(this, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
        m_avatarLoad->setObjectName("avatarLoad");
        m_avatarLoad->setWindowTitle("Loading the avatar");
        m_avatarLoad->setWindowModality(Qt::WindowModal);
        auto* const rows = new QVBoxLayout(m_avatarLoad);
        rows->addWidget(new QLabel("Making the avatar ready for the cloth.", m_avatarLoad));
        m_avatarLoadBar = new QProgressBar(m_avatarLoad);
        m_avatarLoadBar->setRange(0, 100);
        m_avatarLoadBar->setMinimumWidth(320);
        rows->addWidget(m_avatarLoadBar);
        if (m_session.avatarLoadCancellable()) {
            auto* const cancel = new QPushButton("Cancel", m_avatarLoad);
            cancel->setObjectName("cancelAvatarLoad");
            rows->addWidget(cancel, 0, Qt::AlignRight);
            connect(cancel, &QPushButton::clicked, m_avatarLoad, &QDialog::reject);
        }
        // Esc too: it cancels where the load can be taken back, and else the progress comes back in the next frame.
        connect(m_avatarLoad, &QDialog::rejected, this, [this] { m_session.cancelAvatarLoad(); });
    }
    if (m_avatarLoad->isHidden()) {
        m_avatarLoad->show();
    }
    // Only what changes: it is called every frame.
    if (const int percent = static_cast<int>(*done * 100.0); m_avatarLoadBar->value() != percent) {
        m_avatarLoadBar->setValue(percent);
    }
}

void MainWindow::showDeveloper() {
    if (m_developerDock->isHidden()) {
        return;
    }
    const double now = static_cast<double>(m_clock.nsecsElapsed()) / 1e6;
    if (m_developerShownAt && now - *m_developerShownAt < 250.0) {
        return;
    }
    m_developerShownAt = now;
    std::optional<session::FrameTimes::Cloth> cloth;
    if (m_session.clothDraped()) {
        std::size_t particles = 0;
        for (const cloth::PanelMotion& panel : m_session.cloth()->motion.panels) {
            particles += panel.positions.size();
        }
        cloth = session::FrameTimes::Cloth{.stepMilliseconds = m_session.status() ? m_session.status()->diagnostics.whole() : 0.0,
                                           .particles = particles,
                                           .seconds = m_session.cloth()->motion.seconds,
                                           .steps = m_session.status() ? m_session.status()->steps : 0,
                                           .running = m_session.simulating(),
                                           .sewing = false};
    }
    m_developer->showTimes(m_frameTimes, cloth);
    m_developer->showScale(m_developer->chosenColouring(), m_space->scene()->hottest);
    m_developer->showPast(m_session.stepsKept(), m_session.lookingBack());
}

// What the selected panels' cloth came to. Worked out again only when a new
// mesh was made or other panels were chosen, not every frame.
void MainWindow::showMeshCounts() {
    const session::Drafting::Selection& chosen = m_drafting.selection();
    const std::shared_ptr<const cloth::ClothRestShape> model = m_session.cloth() ? m_session.cloth()->restShape : nullptr;
    if (model == m_countedMesh && chosen.panel == m_countedPanel && chosen.others == m_countedOthers) {
        return;
    }
    m_countedMesh = model;
    m_countedPanel = chosen.panel;
    m_countedOthers = chosen.others;
    AttributeEditor::MeshCounts counts;
    static const cloth::ClothRestShape none;
    const cloth::ClothRestShape& mesh = model ? *model : none;
    for (const cloth::PanelRestShape& panel : mesh.panels) {
        if (!chosen.has(panel.id)) {
            continue;
        }
        counts.particles += panel.mesh->points.size();
        counts.triangles += panel.mesh->triangles.size();
        ++counts.panels;
    }
    for (const Stitch& stitch : mesh.stitches) {
        counts.stitches += static_cast<std::size_t>(chosen.has(mesh.panels[stitch.panelA].id) || chosen.has(mesh.panels[stitch.panelB].id));
    }
    m_attributes->showMesh(counts.panels > 0 ? std::optional(counts) : std::nullopt);
}

void MainWindow::setSimulationMode(const std::vector<PanelId>& panels,
                                   SimulationMode simulationMode) {
    answer(m_session.run(session::SetSimulationMode{panels, simulationMode}));
    tick();
}

void MainWindow::freeFrom(SimulationMode from,
                          std::vector<PanelId> panels) {
    std::erase_if(panels, [&](PanelId panel) { return m_session.document().get(panel).simulationMode != from; });
    setSimulationMode(panels, SimulationMode::Active);
}

void MainWindow::switchSimulationMode(const std::vector<PanelId>& panels,
                                      SimulationMode to) {
    if (std::ranges::all_of(panels, [&](PanelId panel) { return m_session.document().get(panel).simulationMode == to; })) {
        setSimulationMode(panels, SimulationMode::Active);
    } else {
        setSimulationMode(panels, to);
    }
}

bool MainWindow::answer(const std::expected<void, std::string>& done,
                        ValueField* field,
                        const QElapsedTimer* since) {
    if (!done) {
        const QString why = QString::fromStdString(done.error());
        say("Not changed: " + why, true);
        const QPointer<ValueField> marked = field;
        refresh();  // first: showing a field takes its mark off
        if (marked) {
            marked->refuse(why);
            noteProblem(why, *marked, QPoint(0, marked->height() - 14));
        }
        return false;
    }
    if (helpLine() != pausedHint) {
        say({});  // a drag's next step leaves that said
    }
    refresh();
    if (since) {
        m_frameTimes.took(session::FrameTimes::Work::Change, static_cast<double>(since->nsecsElapsed()) / 1e6);
    }
    return true;
}

void MainWindow::refresh() {
    const Raised showing(m_refreshing);
    const Document& doc = m_session.document();
    if (!m_gesturing) {
        closeTypingIfOver();  // (a gesture that took the length away opens the bar again on another)
    }
    // The point's card shows its point as it is, moved under it by a drag or an undo; what is being typed on it stays as typed.
    if (const auto& point = m_table->pointCard()->what(); point && doc.contains(point->layer) && !m_settingPoint) {
        m_table->pointCard()->showNumbers(shownPoint(doc, point->layer));
    }
    m_table->showPointMeasure(pointMeasure(m_session, m_table->pointCard()->what()));
    const Result& shapes = m_session.editor().shapes();
    // Undo or redo of another avatar ends the cloth, or brings back the one that hung on it: it stands still then.
    if (doc.avatar() != m_shownAvatar) {
        m_shownAvatar = doc.avatar();
        m_shelf->simulate()->setChecked(false);
    }
    const std::optional<PanelId>& selected = m_drafting.selection().panel;
    if (selected && !doc.contains(*selected)) {
        m_drafting.forget(doc);
    }
    session::Drafting::Selection left = m_drafting.selection();
    std::erase_if(left.seams, [&](SeamId seam) { return !doc.contains(seam); });
    std::erase_if(left.edges, [&](const PanelEdge& edge) { return !doc.contains(edge.panel); });
    std::erase_if(left.corners, [&](const session::PanelCorner& corner) { return !doc.contains(corner.panel); });
    m_drafting.select(std::move(left));
    const std::vector<SeamId>& seams = m_drafting.selection().seams;
    if (!m_drafting.selection().panels().empty() || !seams.empty() || !m_drafting.selection().corners.empty() ||
        !m_drafting.selection().edges.empty()) {
        m_settingChosen.reset();
    }
    if (const std::optional<FabricId> fabric = chosenFabric(); fabric && !doc.contains(*fabric)) {
        m_settingChosen.reset();
    }
    m_shelf->setMode(m_drafting.mode());
    m_outliner->show(doc, shapes, selected, m_drafting.selection().others, bodyNow(), seams, m_settingChosen);
    m_exportAction->setEnabled(m_session.hasGarment());
    for (QAction* onPanel : {m_shelf->instance(), m_shelf->mirroredInstance(), m_shelf->bake(), m_shelf->placeFromTable()}) {
        onPanel->setEnabled(selected.has_value());
    }
    const std::vector<PanelId> chosen = m_drafting.selection().panels();
    m_shelf->resetSelected()->setEnabled(!chosen.empty());
    m_shelf->sewAsSource()->setEnabled(
        std::ranges::any_of(chosen, [&](PanelId panel) { return doc.contains(panel) && doc.instanceOf(panel); }));
    // Each selected panel is mirrored at the end, where it can be split.
    const auto mirroredLast = [&](PanelId panel) {
        return doc.contains(panel) && std::ranges::any_of(doc.operations(panel), [&](OpId op) {
                   const Mirror* mirror = std::get_if<Mirror>(&doc.get(op));
                   return mirror && mirror->appliedLast && doc.enabled(op);
               });
    };
    m_shelf->splitAtMirror()->setEnabled(!chosen.empty() && std::ranges::all_of(chosen, mirroredLast));
    m_parameters->show(doc, shapes);
    // Looking back only at a step of the selected panel.
    if (m_viewUntil && (!selected || !doc.contains(*m_viewUntil) || !(doc.panelOf(*m_viewUntil) == *selected))) {
        m_viewUntil.reset();
    }
    m_showAllSteps->setEnabled(m_viewUntil.has_value());
    if (m_viewUntil) {
        m_past = evaluateUpTo(doc, *m_viewUntil);
    }
    std::optional<AttributeEditor::Settings> settings;
    if (m_settingChosen && std::holds_alternative<Outliner::Simulation>(*m_settingChosen)) {
        settings = AttributeEditor::SimulationNow{.ground = m_session.document().ground(), .settings = m_session.simulationSettings()};
    }
    if (const std::optional<FabricId> fabric = chosenFabric()) {
        settings = doc.get(*fabric);
    }
    m_attributes->show(doc, shapes, selected, m_viewUntil, seams, settings, m_drafting.selection().others);
    m_table->show(doc, m_viewUntil ? m_past : shapes, selected, m_drafting.selection().corners, m_drafting.tool(),
                  m_drafting.selection().others, seams, m_drafting.mode(), m_drafting.selection().edges, m_drafting.selection().lines,
                  doc.panels(SimulationMode::Deactivated), doc.panels(SimulationMode::Frozen));
    lightPointedLayer();
    showSpace();
    // A layer's reference being chosen: offer what that layer could use.
    if (m_picking && (!doc.contains(m_picking->operation))) {
        m_picking.reset();
    }
    std::optional<TableView::Choice> choice;
    if (m_picking) {
        const std::vector<ReferenceField> uses = references(doc.get(m_picking->operation));
        if (m_picking->reference.index < uses.size() && !std::holds_alternative<PanelId>(uses[m_picking->reference.index].value)) {
            const Reference& slot = uses[m_picking->reference.index].value;
            const auto kind = std::holds_alternative<EdgeRef>(slot)     ? TableView::Choice::Kind::Edge
                              : std::holds_alternative<CornerRef>(slot) ? TableView::Choice::Kind::Corner
                                                                        : TableView::Choice::Kind::Line;
            choice = TableView::Choice{doc.panelOf(m_picking->operation), kind, outlineBefore(doc, m_picking->operation)};
            const std::size_t offered = kind == TableView::Choice::Kind::Edge ? choice->candidates.edges.size()
                                        : kind == TableView::Choice::Kind::Corner
                                            ? choice->candidates.vertices.size() + choice->candidates.points.size()
                                            : choice->candidates.lines.size();
            const char* what = kind == TableView::Choice::Kind::Edge     ? "an edge"
                               : kind == TableView::Choice::Kind::Corner ? "a corner"
                                                                         : "a line";
            if (offered == 0) {
                say(kind == TableView::Choice::Kind::Line
                        ? "This panel has no line to choose yet. Draw one with the Line tool first. Esc cancels."
                        : "There is nothing to choose on this panel at this point. Esc cancels.",
                    true);
            } else {
                say(QString("Click ") + what + " on the highlighted panel. Esc cancels.");
            }
        } else {
            m_picking.reset();
        }
    }
    m_table->choose(choice);
    if (choice) {
        m_table->setFocus();  // so Esc reaches it
    }
    m_shelf->undo()->setEnabled(m_session.editor().canUndo() || m_table->sewing());
    m_shelf->redo()->setEnabled(m_session.editor().canRedo());
    if (m_seeThroughAction) {
        m_seeThroughAction->setChecked(m_session.bodySeeThrough());
    }
    showUnsaved();
    if (pausedByChange()) {
        say({});  // after a change that had nothing else to say, as undo
    }
    m_shownVersion = m_session.editor().version();
}

void MainWindow::on(const session::Gesture& gesture) {
    if (std::holds_alternative<session::CancelDrag>(gesture)) {
        takeBackTheDrag();
        refresh();
        return;
    }
    if (const auto* chosen = std::get_if<session::ChooseMode>(&gesture)) {
        chooseMode(chosen->mode);
        return;
    }
    // Looking back at an earlier step, the pattern does not change; placing panels in space still does.
    const bool placesInSpace =
        std::holds_alternative<session::MoveInSpace>(gesture) || std::holds_alternative<session::TurnInSpace>(gesture);
    const bool changesNothing =
        std::holds_alternative<session::SelectPanel>(gesture) || std::holds_alternative<session::SelectPanels>(gesture) ||
        std::holds_alternative<session::SelectEdges>(gesture) || std::holds_alternative<session::SelectSeams>(gesture) ||
        std::holds_alternative<session::CopySelection>(gesture);
    if (m_viewUntil && !changesNothing && !placesInSpace) {
        m_table->cancel();
        say("Showing an earlier step: press Escape to show all steps and change the pattern again.", true);
        return;
    }
    const Raised handling(m_gesturing);
    const bool lengthGesture = std::holds_alternative<session::EditLength>(gesture) ||
                               std::holds_alternative<session::EditLineLength>(gesture) ||
                               std::holds_alternative<session::UseShapeLength>(gesture);
    QElapsedTimer took;  // a drag's every step is a change, shown again in every dock
    took.start();
    const bool played = m_session.simulating();
    const session::Outcome done = m_drafting.handle(m_session, gesture);
    if (std::holds_alternative<session::PastePanel>(gesture) && done.refused) {
        m_table->cancel();  // nothing to carry
    }
    if (!done.notice.empty()) {
        say(QString::fromStdString(done.notice), done.refused);
        // A drag's next step leaves the words of the last; not why the drag was refused, which stay till it ends.
    } else if ((std::holds_alternative<session::MoveCorner>(gesture) || std::holds_alternative<session::MovePanel>(gesture)) &&
               helpLine() != pausedHint && !m_problemNote->isVisible()) {
        say({});
    }
    // What can be done with the seam just chosen.
    if (std::holds_alternative<session::SelectSeams>(gesture) && m_drafting.mode() == session::SelectionMode::Seam && done.notice.empty() &&
        helpLine() != pausedHint) {
        say(hintFor(m_drafting.mode(), m_drafting.selection().seams.size() == 1));
    }
    m_shelf->setTool(m_drafting.tool());  // a drawing tool that has done its work is back to Select
    refresh();
    m_frameTimes.took(session::FrameTimes::Work::Change, static_cast<double>(took.nsecsElapsed()) / 1e6);
    if (done.openLayer) {
        m_attributes->openLayer(*done.openLayer);
    }
    // Refused on the table: the words by the edge, corner or line it is about, or by the pointer, where the person is looking.
    if (done.refused && !done.notice.empty() && sender() == m_table) {
        const std::optional<QPointF> about = done.refusedAt ? m_table->placeOf(*done.refusedAt) : std::nullopt;
        noteProblem(QString::fromStdString(done.notice), *m_table, about.value_or(m_table->pointer()).toPoint());
    }
    const auto text = [&](const Expr& value, Unit unit = Unit::Length) { return fieldText(value, unit, m_session.document()); };
    if (done.typeLength) {
        // The length is a field of a layer, but it is typed on the table, where the edge is: the
        // Attribute Editor is the back end of this, not the way to work.
        // A length that is a parameter alone is typed as the parameter: what it holds is shown.
        const session::Outcome::LengthField& wanted = *done.typeLength;
        const Field field = fields(m_session.document().get(wanted.operation))[wanted.field.index];
        const Expr value = wanted.parameter ? m_session.document().get(*wanted.parameter).value : field.value;
        m_lengthText = text(value, field.unit);
        m_table->typeLength(wanted, m_lengthText);
        const QString paused = played && !m_session.simulating() ? QString(" ") + pausedHint : QString();
        if (done.notice.empty()) {
            say(lengthStatus(wanted) + paused);  // a refusal's words stay
        }
    } else if (done.nameLength) {
        // The length was named in the typing edit: its name is asked for, and what is answered is part of it.
        m_table->nameLength(*done.nameLength);
        say(QString::fromStdString("Type a name for this length and press Enter, or Esc to keep " + done.nameLength->name + "."));
    } else if (done.setPleats) {
        // The pleats were added in the typing edit: what is set on their card is part of it.
        const Pleats& pleats = m_session.document().get(done.setPleats->layer);
        m_table->openPleats(*done.setPleats, {.count = text(pleats.count, Unit::None),
                                              .depth = text(pleats.depth),
                                              .hipDown = text(pleats.hipDown),
                                              .hipWidth = text(pleats.hipWidth),
                                              .stitchedDown = text(pleats.stitchedDown),
                                              .angle = text(pleats.angle, Unit::Angle),
                                              .hold = text(pleats.hold, Unit::Fraction),
                                              .opens = text(pleats.opens, Unit::Angle),
                                              .kind = pleats.kind});
    } else if (done.setDart) {
        // The dart was added in the typing edit, or what is set on its card is one: all of it is one undo step.
        const Dart& dart = m_session.document().get(done.setDart->layer);
        const bool inside = asNumber(dart.fromEdge) != 0.0;  // a formula too: only a plain 0 is a dart into the edge
        m_table->openDart(*done.setDart, {.width = text(dart.width),
                                          .height = text(dart.height),
                                          .depth = text(dart.depth),
                                          .bow = text(dart.bow),
                                          .legs = dart.legs,
                                          .fromEdge = inside ? std::optional(text(dart.fromEdge)) : std::nullopt,
                                          .tail = inside ? std::optional(text(dart.tail)) : std::nullopt,
                                          .lean = inside ? std::optional(text(dart.lean, Unit::Angle)) : std::nullopt});
    } else if (done.setCrease) {
        // A crease the gesture made is in the typing edit: what is set on its card is one undo step with it.
        const Crease& crease = m_session.document().get(done.setCrease->layer);
        m_table->openCrease(*done.setCrease, {.angle = text(crease.angle, Unit::Angle),
                                              .hold = text(crease.hold, Unit::Fraction),
                                              .opens = text(crease.opens, Unit::Angle)});
    } else if (done.setShape) {
        // The panel was drawn in the typing edit: what is set on its card is one undo step with it. A ring hangs
        // down from where it was placed.
        const bool ring = std::holds_alternative<RingSector>(m_session.document().get(done.setShape->layer));
        const bool justDrawn = !std::holds_alternative<session::EditShape>(gesture);
        m_table->openShape(*done.setShape, shownShape(m_session.document(), done.setShape->layer, session::RoundSize::Radius, justDrawn),
                           ring);
    } else if (done.setPoint) {
        // What is set on the point's card is one typing edit.
        m_table->openPoint(*done.setPoint, shownPoint(m_session.document(), done.setPoint->layer));
        m_table->showPointMeasure(pointMeasure(m_session, m_table->pointCard()->what()));
    } else if (done.setCorner) {
        // What is typed on the corner's card is one typing edit.
        m_table->openCorner(*done.setCorner);
    } else if ((lengthGesture && !m_table->lengthEditor()) || std::holds_alternative<session::NameLength>(gesture) ||
               std::holds_alternative<session::PleatEdge>(gesture) || std::holds_alternative<session::AddDartOn>(gesture) ||
               std::holds_alternative<session::FoldAt>(gesture) || std::holds_alternative<session::EditCrease>(gesture) ||
               std::holds_alternative<session::DrawRect>(gesture) || std::holds_alternative<session::DrawCircle>(gesture) ||
               std::holds_alternative<session::DrawRing>(gesture)) {
        m_drafting.commitTyping(m_session);  // nothing to type, name or set: the gesture was refused, or has nothing to say
    }
    m_gesturing = false;
    closeTypingIfOver();  // a bar left for a length that this gesture took away, or for one before it
}

// Delete, Ctrl+C, Ctrl+V and Ctrl+D typed in the 3D view do what they do on the
// table, to the selected panels. The 3D view shows no corners, so Delete takes
// whole panels; Paste has no place on the table to use, so it goes beside the originals.
bool MainWindow::editInSpace(QKeyCombination pressed) {
    const QKeySequence typed(pressed);
    if (pressed == QKeyCombination(Qt::Key_Delete) || pressed == QKeyCombination(Qt::Key_Backspace)) {
        on(session::DeleteSelection{.wholePanels = true});  // says so when nothing is selected
    } else if (typed == QKeySequence(QKeySequence::Copy)) {
        on(session::CopySelection{});
    } else if (typed == QKeySequence(QKeySequence::Paste)) {
        on(session::PastePanel{std::nullopt});
    } else if (pressed == QKeyCombination(Qt::ControlModifier, Qt::Key_D)) {
        on(session::DuplicateSelection{});
    } else {
        return false;
    }
    return true;
}

void MainWindow::takeBackTheDrag() {
    m_drafting.handle(m_session, session::CancelDrag{});
    if (m_session.grabbing()) {
        m_session.endGrab();
        m_session.undo();  // the cloth as it hung before it was grabbed
    }
    if (m_numberDragged) {
        m_session.cancel(*m_numberDragged);  // and so is turning a grain
    }
    m_table->cancel();
    m_space->cancel();
}

void MainWindow::useTool(Tool tool) {
    takeBackTheDrag();
    m_drafting.use(tool);
    m_shelf->setTool(tool);
    refresh();
}

void MainWindow::stopPicking() {
    if (!m_picking) {
        return;
    }
    m_picking.reset();
    m_table->choose(std::nullopt);
}

bool MainWindow::pausedByChange() const { return m_shelf->simulate()->isChecked() && !m_session.simulating() && m_session.clothDraped(); }

void MainWindow::noteProblem(const QString& why,
                             const QWidget& over,
                             QPoint at) {
    if (why.isEmpty() || !over.isVisible()) {
        return;
    }
    m_problemNote->setText(why);
    m_problemNote->setFixedWidth(std::min(m_problemNote->fontMetrics().horizontalAdvance(why) + 20, 360));
    m_problemNote->adjustSize();
    // Below and right of the place, kept inside the window.
    QPoint place = over.mapTo(this, at) + QPoint(12, 14);
    place.setX(std::clamp(place.x(), 0, std::max(0, width() - m_problemNote->width())));
    if (place.y() + m_problemNote->height() > height()) {
        place.setY(over.mapTo(this, at).y() - m_problemNote->height() - 6);
    }
    place.setY(std::clamp(place.y(), 0, std::max(0, height() - m_problemNote->height())));
    m_problemNote->move(place);
    m_problemNote->raise();
    m_problemNote->show();
}

void MainWindow::lightPointedLayer() {
    const Document& doc = m_session.document();
    if (!m_layerPointed || !doc.contains(*m_layerPointed)) {
        m_table->lightLayer({});
        return;
    }
    m_table->lightLayer(session::litBy(doc, m_viewUntil ? m_past : m_session.editor().shapes(), *m_layerPointed));
}

void MainWindow::say(const QString& words,
                     bool problem) {
    m_problemNote->hide();  // what was refused before is said no more
    QString line = words;
    if (pausedByChange()) {
        m_shelf->simulate()->setChecked(false);
        line = words.isEmpty() ? QString(pausedHint) : words + " " + pausedHint;
    }
    if (problem) {
        ++m_problemsSaid;
    }
    m_help->setText(line);
    m_help->setToolTip(line);
    m_help->setStyleSheet(theme::textColour(problem ? theme::error : theme::text));
}

QString MainWindow::helpLine() const { return m_help->text(); }

QDockWidget* MainWindow::dock(const QString& name) const {
    for (QDockWidget* d : m_docks) {
        if (d->windowTitle() == name) {
            return d;
        }
    }
    return nullptr;
}

void MainWindow::setViewLayout(ViewLayout layout) {
    m_layout = layout;
    m_shelf->layout(layout)->setChecked(true);
    m_views->setOrientation(layout == ViewLayout::Stacked ? Qt::Vertical : Qt::Horizontal);
    m_space->setVisible(layout != ViewLayout::TableOnly);
    m_table->setVisible(layout != ViewLayout::SpaceOnly);
    if (layout == ViewLayout::SideBySide || layout == ViewLayout::Stacked) {
        m_views->setSizes({1, 1});  // shared in half again
    }
}

//----------------------------------------------------------------------------
// What each part of the window reports, and what that changes.

void MainWindow::connectParts() {
    // What a part reports of a thing, answered with one command. One that has gone since is left alone.
    const auto runs = [this](auto* part, auto reported, auto command) {
        connect(part, reported, this, [this, command](auto of, auto... what) {
            if (m_session.document().contains(of)) {
                answer(m_session.run(command(of, what...)));
            }
        });
    };
    // ---- What the user did, and what it changes ----
    connect(m_shelf, &Shelf::toolChosen, this, [this](Tool tool) {
        stopPicking();
        // Said first: the table may say more as it takes the tool (Sew several opens a selected seam).
        const bool picking = tool == Tool::Select && m_drafting.mode() != session::SelectionMode::Panel;
        say(picking ? QString(hintFor(m_drafting.mode())) : QString(nameOf(tool)) + ": " + hintFor(tool));
        useTool(tool);
        // Edges selected: the tool does its work on them at once.
        if (const std::optional<session::Gesture> act = m_drafting.onSelectedEdges(m_session.editor().shapes())) {
            on(*act);
        }
    });
    connect(m_shelf, &Shelf::modeChosen, this, [this](session::SelectionMode mode) { on(session::ChooseMode{mode}); });
    // Undo and redo: what was half done is dropped, and what is shown follows.
    const auto stepped = [this](bool moved) {
        if (!moved) {
            return;
        }
        stopPicking();
        m_drafting.forget(m_session.document());
        m_table->cancel();
        refresh();
    };
    const auto step = [this, stepped](bool (session::Session::*which)(), const QString& what) {
        bool moved = false;
        try {
            moved = (m_session.*which)();
        } catch (const std::bad_alloc&) {  // nothing is changed (Editor)
            say("There is not enough memory to " + what + ", so nothing was changed. Close other programs and try again.", true);
        }
        stepped(moved);
    };
    // Edges chosen with a Sew tool are taken back first, one by one.
    connect(m_shelf->undo(), &QAction::triggered, this, [this, step] {
        if (!m_table->takeBack()) {
            step(&session::Session::undo, "undo");
        }
    });
    connect(m_shelf->redo(), &QAction::triggered, this, [step] { step(&session::Session::redo, "redo"); });
    connect(m_shelf->simulate(), &QAction::toggled, this, [this](bool on) {
        const bool followed = m_session.simulating() == on;  // the button follows the session: the words are not for a hand that paused it
        if (on) {
            m_session.play();
        } else {
            m_session.pause();
        }
        // What a drag on the cloth does changes with Play and Pause.
        if (on) {
            say(playingHint);
        } else if (!followed && m_session.clothDraped()) {
            say("Paused: in 3D, Select (Q) selects and Move (W) moves the selected panel, drape and all. H hides the selected panels.");
        } else if (helpLine() == playingHint) {
            say({});  // reset, or another garment: no cloth to drag
        }
    });
    connect(m_shelf->reset(), &QAction::triggered, this, [this] {
        if (m_session.resetAll()) {
            say("The cloth is reset. Undo (Ctrl+Z) brings it back as it hung.");
        }
        m_shelf->simulate()->setChecked(false);
    });
    connect(m_shelf->resetSelected(), &QAction::triggered, this, [this] {
        if (m_session.resetPanels(m_drafting.selection().panels())) {
            say("The cloth of the selected panels is reset; the others keep their drape. Undo (Ctrl+Z) brings it back as it hung.");
            m_shelf->simulate()->setChecked(false);
        } else {
            say("The selected panels have no cloth to reset. Simulate first, or select a panel that is draped.", true);
        }
    });
    connect(m_shelf, &Shelf::layoutChosen, this, &MainWindow::setViewLayout);
    connect(m_outliner, &Outliner::settingChosen, this, &MainWindow::chooseSetting);
    connect(m_attributes, &AttributeEditor::groundChosen, this, &MainWindow::setGround);
    connect(m_attributes, &AttributeEditor::groundDragged, this,
            [this](const Ground& ground, session::DragPhase phase) { dragField(phase, session::SetGround{ground}); });
    connect(m_attributes, &AttributeEditor::groundHeightTyped, this, [this](const QString& text) {
        onceShown([this, text] {
            ValueField* field = m_attributes->groundHeight();
            const std::optional<Expr> value = read(text, field->unit(), field);
            if (!value) {
                return;
            }
            Ground ground = m_session.document().ground();
            ground.height = *asNumber(*value);
            if (!field->limits().allows(ground.height)) {
                field->refuse("The ground's height " + QString::fromStdString(field->limits().rule()));
                return;
            }
            setGround(ground);
        });
    });
    connect(m_attributes, &AttributeEditor::simulationSettingsChosen, this, [this](const session::SimulationSettings& settings) {
        m_session.setSimulationSettings(settings);
        refresh();
    });
    connect(m_attributes, &AttributeEditor::simulationNumberTyped, this, [this](std::size_t number, const QString& text) {
        onceShown([this, number, text] {
            ValueField* field = m_attributes->simulationField(number);
            const std::optional<Expr> typed = read(text, field->unit(), field);
            if (!typed) {
                return;
            }
            const AttributeEditor::SimulationNumber& which = AttributeEditor::simulationNumbers()[number];
            if (!field->limits().allows(*asNumber(*typed))) {
                field->refuse(QString(which.name) + " " + QString::fromStdString(field->limits().rule()));
                return;
            }
            session::SimulationSettings settings = m_session.simulationSettings();
            which.set(settings, *asNumber(*typed));
            m_session.setSimulationSettings(settings);
            refresh();
        });
    });
    connect(m_attributes, &AttributeEditor::fabricTyped, this, [this](FabricNumber::Of number, const QString& text) {
        onceShown([this, number, text, fabric = chosenFabric()] {
            ValueField* field = m_attributes->fabricField(number);
            if (!fabric || !m_session.document().contains(*fabric)) {
                return;
            }
            if (const std::optional<Expr> value = read(text, field->unit(), field)) {
                answer(m_session.run(session::SetFabricNumber{*fabric, number, *asNumber(*value)}), field);
            }
        });
    });
    connect(m_attributes, &AttributeEditor::fabricDragged, this, [this](FabricNumber::Of number, double value, session::DragPhase phase) {
        if (const std::optional<FabricId> fabric = chosenFabric()) {
            dragField(phase, session::SetFabricNumber{*fabric, number, value});  // the field holds a pull to its limits
        }
    });
    connect(m_attributes, &AttributeEditor::coloursChosen, this, [this](FabricColour front, std::optional<FabricColour> back) {
        if (const std::optional<FabricId> fabric = chosenFabric()) {
            answer(m_session.run(session::ColourFabric{*fabric, front, back}));
        }
    });
    connect(m_attributes, &AttributeEditor::coloursMoved, this, [this](FabricColour front, std::optional<FabricColour> back) {
        const std::optional<FabricId> fabric = chosenFabric();
        if (!fabric) {
            return;
        }
        if (!m_coloured || !m_session.editing(*m_coloured)) {
            m_coloured = m_session.begin();
        }
        answer(m_session.preview(*m_coloured, session::ColourFabric{*fabric, front, back}));
    });
    connect(m_attributes, &AttributeEditor::colourPicked, this, [this](bool kept) {
        if (!m_coloured) {
            return;
        }
        if (kept) {
            m_session.commit(*m_coloured);
        } else {
            m_session.cancel(*m_coloured);
        }
        m_coloured.reset();
        refresh();
    });
    connect(m_outliner, &Outliner::fabricAdded, this, &MainWindow::addFabric);
    connect(m_outliner, &Outliner::fabricCopyRequested, this, [this](FabricId fabric) {
        if (m_session.document().contains(fabric)) {
            addFabric(Fabric(m_session.document().get(fabric)));
        }
    });
    connect(m_outliner, &Outliner::fabricRenamed, this, [this](FabricId fabric, const QString& name) {
        if (!m_session.document().contains(fabric)) {
            return;
        }
        const std::string wanted = name.trimmed().toStdString();
        if (wanted != m_session.document().get(fabric).name) {
            answer(m_session.run(session::RenameFabric{fabric, wanted}));
        } else {
            refresh();  // without the spaces round it
        }
    });
    runs(m_outliner, &Outliner::fabricDeleteRequested, [](FabricId fabric) { return session::RemoveFabric{fabric}; });
    connect(m_outliner, &Outliner::panelChosen, this, [this](PanelId panel) { select(panel); });
    connect(m_outliner, &Outliner::panelsPicked, this, [this](const std::vector<PanelId>& panels, session::Pick how) {
        m_drafting.handle(m_session, session::SelectPanels{panels, panelsAreSelected() ? how : session::Pick::Replace});
        refresh();
    });
    connect(m_outliner, &Outliner::seamChosen, this, [this](SeamId seam) { selectSeam(seam); });
    connect(m_table, &TableView::gestured, this, &MainWindow::on);
    // While an avatar is chosen the 3D view only turns: nothing done in it changes anything.
    // A click with Shift or Ctrl on nothing leaves the selection as it was.
    connect(m_space, &SpaceView::panelClicked, this, [this](std::optional<PanelId> panel, session::Pick how) {
        if (m_choosing) {
            return;
        }
        if (how == session::Pick::Replace) {
            select(panel);
            return;
        }
        if (!panel) {
            return;
        }
        m_drafting.handle(m_session, session::SelectPanel{panel, panelsAreSelected() ? how : session::Pick::Replace});
        refresh();
    });
    connect(m_space, &SpaceView::gestured, this, [this](const session::Gesture& gesture) {
        if (!m_choosing) {
            on(gesture);
        }
    });
    connect(m_space, &SpaceView::keyed, this, [this](QKeyCombination pressed) {
        if (m_choosing) {
            if (pressed == QKeyCombination(Qt::Key_Escape)) {
                stopChoosing();
            }
            return;
        }
        if (pressed == QKeyCombination(Qt::Key_Escape) && session::measuring(m_drafting.tool())) {
            if (m_drafting.spotsSoFar().empty()) {
                useTool(Tool::Select);
            } else {  // the spots clicked for a tape are given up first
                takeBackTheDrag();
                refresh();
                say(hintFor(m_drafting.tool()));
            }
            return;
        }
        if (editInSpace(pressed)) {
            return;
        }
        // Keys typed while the 3D view's own window has the focus do not reach
        // the window's shortcuts by themselves.
        const QKeySequence typed(pressed);
        for (QAction* action : findChildren<QAction*>()) {
            if (action->isEnabled() && action->shortcuts().contains(typed)) {
                action->trigger();
                return;
            }
        }
    });
    connect(m_space, &SpaceView::hinted, this, [this](const QString& next) {
        if (!m_choosing) {
            say(next);
        }
    });
    connect(m_space, &SpaceView::clothPulled, this, [this](PanelId panel, std::uint32_t point, Vec3 to, session::DragPhase phase) {
        // Pulling the cloth by hand changes nothing in the document, only the drape: one undo step.
        if (phase == session::DragPhase::End) {
            m_session.endGrab();
        } else if (phase == session::DragPhase::Continue) {
            m_session.moveGrab(to);
        } else if (const cloth::PanelRestShape* const grabbed =
                       !m_choosing && m_session.cloth() ? m_session.cloth()->restShape->find(panel) : nullptr;
                   grabbed && point < grabbed->mesh->points.size() &&
                   m_session.beginGrab({.panel = panel, .materialPoint = grabbed->mesh->points[point], .target = to})) {
            refresh();  // there is something to undo
        }
    });
    connect(m_space, &SpaceView::clothPressed, this, [this](const render::ClothHit& hit) {
        // The spot keeps its dot through the pull or click that follows; the next frame shows it in both views.
        if (m_choosing) {
            return;
        }
        if (const std::optional<Vec2> flat = m_session.cloth() ? render::flatOf(*m_session.cloth()->restShape, hit) : std::nullopt) {
            m_drafting.setClothSpot(session::ClothSpot{hit.panel, *flat});
        }
    });
    connect(m_table, &TableView::told, this, [this](const QString& why) {
        say(why, true);
        noteProblem(why, *m_table, m_table->pointer().toPoint());
    });
    // Not at once: it may come out of the middle of showing something, whose words it is to follow.
    connect(m_space, &SpaceView::told, this, [this](const QString& why) { say(why, true); }, Qt::QueuedConnection);
    connect(m_table, &TableView::hinted, this, [this](const QString& next) {
        say(next);
        m_shelf->undo()->setEnabled(m_session.editor().canUndo() || m_table->sewing());  // undo takes chosen edges back
    });
    connect(m_attributes, &AttributeEditor::referenceClicked, this,
            [this](OpId layer, ReferenceId reference) { startPicking(layer, reference); });
    connect(m_attributes, &AttributeEditor::operationOffered, this, [this](PanelId panel, session::Offer offer) {
        if (!m_session.document().contains(panel)) {
            return;
        }
        // Added as it starts; one that still needs an edge, corner or line shows a problem until it is chosen.
        const auto added = m_session.run(session::AddLayer{panel, offer});
        if (!answer(added)) {
            return;
        }
        m_attributes->openLayer(added->operation);
        if (added->toChoose) {
            startPicking(added->operation, *added->toChoose);
        }
        if (m_session.document().operations(panel).size() == 1) {
            m_table->fit();  // a new shape: show it
        }
    });
    connect(m_table, &TableView::referencePicked, this, [this](const Reference& reference) {
        const std::optional<Picking> was = m_picking;
        stopPicking();
        if (was) {
            answer(m_session.run(session::SetReference{was->operation, was->reference, reference}));
        }
    });
    connect(m_table, &TableView::choosingDropped, this, [this] {
        stopPicking();
        say({});
    });
    connect(m_table, &TableView::pointerAt, this, [this](Vec2 at) {
        m_pointerAt->setText(QString::fromStdString("x " + formatValue(at.x, Unit::Length) + "   y " + formatValue(at.y, Unit::Length)));
    });
    connect(m_table, &TableView::sewingChanged, this, [this] { showSpace(); });  // the 3D view shows the seam being sewn
    connect(m_table, &TableView::painted, this, [this](double milliseconds) {
        m_frameTimes.shown(session::FrameTimes::View::Table, static_cast<double>(m_clock.nsecsElapsed()) / 1e6);
        m_frameTimes.took(session::FrameTimes::Work::TablePainting, milliseconds);
    });
    connect(m_space, &SpaceView::drawn, this, [this](double milliseconds) {
        m_frameTimes.shown(session::FrameTimes::View::Space, static_cast<double>(m_clock.nsecsElapsed()) / 1e6);
        m_frameTimes.took(session::FrameTimes::Work::SpaceDrawing, milliseconds);
    });

    connect(m_parameters, &ParametersPanel::valueTyped, this, [this](Param parameter, const QString& text) {
        onceShown([this, parameter, text] {
            if (!m_session.document().contains(parameter)) {
                return;
            }
            ValueField* field = m_parameters->field(parameter);
            if (const std::optional<Expr> value = read(text, m_session.document().get(parameter).unit, field)) {
                answer(m_session.run(session::SetField{parameter, *value}), field);
            }
        });
    });
    connect(m_parameters, &ParametersPanel::addRequested, this, [this](Unit unit) {
        answer(m_session.run(session::AddParameter{.value = unit == Unit::Fraction ? Expr(0.5) : Expr(10_cm), .unit = unit}));
    });
    runs(m_parameters, &ParametersPanel::duplicateRequested, [](Param parameter) { return session::AddParameter{.copyOf = parameter}; });
    connect(m_parameters, &ParametersPanel::measurementRenamed, this, [this](MeasurementId measurement, const QString& name) {
        onceShown([this, measurement, wanted = name.toStdString()] {
            if (m_session.document().contains(measurement)) {
                answer(m_session.run(session::RenameMeasurement{measurement, wanted}));
            }
        });
    });
    connect(m_parameters, &ParametersPanel::measurementEased, this, [this](MeasurementId measurement, const QString& text) {
        onceShown([this, measurement, text] {
            if (!m_session.document().contains(measurement)) {
                return;
            }
            // Nothing, a number of cm, or a share.
            double amount = 0.0;
            bool inPercent = false;
            if (!text.isEmpty()) {
                inPercent = text.contains('%');  // a share has its sign; anything else is cm
                const std::variant<Expr, TextError> parsed =
                    parseValue(text.toStdString(), inPercent ? Unit::Fraction : Unit::Length, m_session.document());
                const std::optional<double> number = std::holds_alternative<Expr>(parsed) ? asNumber(std::get<Expr>(parsed)) : std::nullopt;
                if (!number) {
                    say("The ease is a number of cm or a share: 2 cm, -3 %. Type one, or nothing.", true);
                    return;
                }
                amount = inPercent ? std::round(*number * 1e8) / 1e6 : *number;  // a share is typed as a fraction of one: -0.03 is -3 %
            }
            answer(m_session.run(session::EaseMeasurement{measurement, amount, inPercent}));
        });
    });
    connect(m_parameters, &ParametersPanel::lieChosen, this, [this](MeasurementId measurement, TapeLie lie) {
        const Document& doc = m_session.document();
        if (!doc.contains(measurement) || !doc.get(measurement).placed() || doc.get(measurement).lie == lie) {
            return;
        }
        answer(m_session.run(session::PlaceMeasurement{measurement, doc.get(measurement).spots, lie}));
    });
    connect(m_parameters, &ParametersPanel::placeRequested, this,
            [this](MeasurementId measurement) { on(session::PlaceAgain{measurement}); });
    runs(m_parameters, &ParametersPanel::measurementRemoved,
         [](MeasurementId measurement) { return session::RemoveMeasurement{measurement}; });
    connect(m_parameters, &ParametersPanel::measurementPointed, this, [this](std::optional<MeasurementId> measurement) {
        m_litMeasurement = measurement;
        showSpace();
    });

    // Dragging a number: the same changes as typing it, one undo step per drag.
    connect(m_parameters, &ParametersPanel::valueDragged, this, [this](Param parameter, double value, session::DragPhase phase) {
        if (m_session.document().contains(parameter)) {
            dragField(phase, session::SetField{parameter, Expr(value)});
        }
    });
    connect(m_attributes, &AttributeEditor::fieldDragged, this, [this](OpId layer, FieldId id, double value, session::DragPhase phase) {
        if (m_session.document().contains(layer)) {
            dragField(phase, session::SetField{.field = session::OperationField{layer, id}, .value = Expr(value), .pulled = true});
        }
    });
    connect(m_attributes, &AttributeEditor::placeDragged, this, [this](session::PanelField place, double value, session::DragPhase phase) {
        if (m_session.document().contains(place.panel)) {
            dragField(phase, session::SetField{place, Expr(value)});
        }
    });
    connect(m_parameters, &ParametersPanel::renamed, this, [this](Param parameter, const QString& name) {
        onceShown([this, parameter, wanted = name.toStdString()] {
            if (!m_session.document().contains(parameter) || wanted == m_session.document().get(parameter).name) {
                return;
            }
            QLineEdit* field = m_parameters->nameField(parameter);
            const auto renamed = m_session.run(session::RenameParameter{parameter, wanted});
            if (renamed) {
                answer(renamed);
                return;
            }
            say(QString::fromStdString(renamed.error()), true);
            if (field) {
                field->setText(QString::fromStdString(m_session.document().get(parameter).name));
            }
        });
    });
    runs(m_parameters, &ParametersPanel::removeRequested, [](Param parameter) { return session::RemoveParameter{parameter}; });
    connect(m_outliner, &Outliner::renamed, this, [this](PanelId panel, const QString& name) {
        if (!m_session.document().contains(panel)) {
            return;
        }
        const std::string wanted = name.trimmed().toStdString();
        if (wanted == m_session.document().get(panel).name) {
            return;
        }
        const auto renamed = m_session.run(session::RenamePanel{panel, wanted});
        if (renamed) {
            answer(renamed);
            return;
        }
        say(QString::fromStdString(renamed.error()), true);
        refresh();  // shows the old name again
    });
    runs(m_attributes, &AttributeEditor::layerSwitched, [](OpId layer, bool on) { return session::SwitchLayer{layer, on}; });
    connect(m_attributes, &AttributeEditor::layerRenamed, this, [this](OpId layer, const QString& name) {
        onceShown([this, layer, wanted = name.toStdString()] {
            if (m_session.document().contains(layer)) {
                answer(m_session.run(session::RenameLayer{layer, wanted}));
            }
        });
    });
    connect(m_attributes, &AttributeEditor::layerOpened, this, [this] { refresh(); });
    // Escape comes back from looking at an earlier step; it is only taken while looking back.
    m_showAllSteps = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    m_showAllSteps->setEnabled(false);
    connect(m_showAllSteps, &QShortcut::activated, this, [this] { emit m_attributes->stepViewed(std::nullopt); });
    connect(m_attributes, &AttributeEditor::seamHovered, m_table, &TableView::lightSeam);
    connect(m_attributes, &AttributeEditor::layerHovered, this, [this](std::optional<OpId> layer) {
        m_layerPointed = layer;
        lightPointedLayer();
    });
    // The seam's second side walked from its other end.
    connect(m_attributes, &AttributeEditor::seamTurned, this, [this](SeamId seam) {
        if (!m_session.document().contains(seam)) {
            return;
        }
        Seam turned = m_session.document().get(seam);
        std::ranges::reverse(turned.b);
        for (SeamStretch& stretch : turned.b) {
            stretch = stretch.turned();
        }
        answer(m_session.run(session::SetSeam{seam, std::move(turned)}));
    });
    // A number of a seam's fold, as typed on its card: how far, how much less at the lower end, how firmly.
    const auto foldTyped = [this](SeamId seam, const QString& text, Unit unit, std::optional<double> session::FoldSeam::* number,
                                  const char* whenNoNumber) {
        onceShown([this, seam, text, unit, number, whenNoNumber] {
            if (!m_session.document().contains(seam)) {
                return;
            }
            const std::optional<Expr> value = read(text, unit, nullptr);
            if (!value) {
                return;
            }
            const std::optional<double> typed = asNumber(*value);
            if (!typed) {
                say(whenNoNumber, true);
                return;
            }
            session::FoldSeam fold{.seam = seam};
            fold.*number = typed;
            answer(m_session.run(fold));
        });
    };
    connect(m_attributes, &AttributeEditor::seamFoldTyped, this, [foldTyped](SeamId seam, const QString& text) {
        foldTyped(seam, text, Unit::Angle, &session::FoldSeam::degrees, "A seam's fold is a number of degrees: type one from -180 to 180.");
    });
    connect(m_attributes, &AttributeEditor::seamOpensTyped, this, [foldTyped](SeamId seam, const QString& text) {
        foldTyped(seam, text, Unit::Angle, &session::FoldSeam::opens,
                  "How far a seam's fold opens is a number of degrees: type one from -180 to 180.");
    });
    connect(m_attributes, &AttributeEditor::seamHoldTyped, this, [foldTyped](SeamId seam, const QString& text) {
        foldTyped(seam, text, Unit::Fraction, &session::FoldSeam::hold,
                  "How firmly a seam holds its fold is a share: type one from 0 to 100 %.");
    });
    connect(m_attributes, &AttributeEditor::seamDragged, this, [this](const session::FoldSeam& fold, session::DragPhase phase) {
        if (m_session.document().contains(fold.seam)) {
            dragField(phase, fold);
        }
    });
    runs(m_attributes, &AttributeEditor::seamSwitched, [](SeamId seam, bool on) { return session::SwitchSeam{seam, on}; });
    runs(m_attributes, &AttributeEditor::seamRemoved, [](SeamId seam) { return session::RemoveSeam{seam}; });
    connect(m_outliner, &Outliner::seamDeleteRequested, this, [this](SeamId seam) {
        // One of several selected: they all go, as with Delete on the table.
        if (std::ranges::contains(m_drafting.selection().seams, seam)) {
            on(session::DeleteSelection{});
        } else if (m_session.document().contains(seam)) {
            answer(m_session.run(session::RemoveSeam{seam}));
        }
    });
    runs(m_attributes, &AttributeEditor::panelReferenceChosen,
         [](OpId layer, ReferenceId reference, PanelId panel) { return session::SetReference{layer, reference, Reference(panel)}; });
    runs(m_attributes, &AttributeEditor::cutSideChosen,
         [](OpId layer, Cut::Side side) { return session::SetCutSide{OpRef<Cut>(layer), side}; });
    runs(m_attributes, &AttributeEditor::pointMeasureChosen,
         [](OpId layer, AddPoint::Measured measured) { return session::SetPointMeasure{OpRef<AddPoint>(layer), measured}; });
    runs(m_attributes, &AttributeEditor::pleatKindChosen,
         [](OpId layer, Pleats::Kind kind) { return session::SetPleatKind{OpRef<Pleats>(layer), kind}; });
    runs(m_attributes, &AttributeEditor::dartLegsChosen,
         [](OpId layer, Dart::Legs legs) { return session::SetDartLegs{OpRef<Dart>(layer), legs}; });
    runs(m_attributes, &AttributeEditor::lengthKeepingChosen,
         [](OpId layer, SetLength::Keeping keeping) { return session::SetKeeping{layer, keeping}; });
    runs(m_attributes, &AttributeEditor::mirrorLastChanged,
         [](OpId layer, bool last) { return session::SetMirrorLast{OpRef<Mirror>(layer), last}; });
    runs(m_attributes, &AttributeEditor::instanceChanged,
         [](OpId layer, bool mirrored, bool exact) { return session::SetInstance{OpRef<Instance>(layer), mirrored, exact}; });
    connect(m_attributes, &AttributeEditor::layerMoved, this, [this](OpId layer, std::size_t to) {
        // A layer dragged to where it cannot go is quietly left where it is.
        if (const auto moved = m_session.run(session::MoveLayer{layer, to})) {
            answer(moved);
        }
    });
    connect(m_attributes, &AttributeEditor::layerRemoved, this, [this](OpId layer) {
        if (m_viewUntil == layer) {
            m_viewUntil.reset();
        }
        answer(m_session.run(session::RemoveLayer{layer}));
    });
    connect(m_attributes, &AttributeEditor::stepViewed, this, [this](std::optional<OpId> layer) {
        // The last step is the panel as it is: that is no looking back.
        if (layer && m_session.document().contains(*layer)) {
            const std::vector<OpId> made = m_session.document().operations(m_session.document().panelOf(*layer));
            if (!made.empty() && made.back() == *layer) {
                layer.reset();
            }
        }
        m_viewUntil = layer;
        m_table->cancel();
        say(layer ? "Showing the panel as it was at this step. Nothing is changed on the table until you show all steps again."
                  : QString());
        refresh();
    });
    connect(m_attributes, &AttributeEditor::fieldTyped, this, [this](OpId layer, FieldId id, const QString& text) {
        onceShown([this, layer, id, text] { typed(layer, id, text, m_attributes->field(layer, id)); });
    });
    connect(m_table, &TableView::keepingChosen, this, [this](OpId layer, SetLength::Keeping keeping) {
        if (!m_session.document().contains(layer)) {
            return;
        }
        const auto done =
            m_session.run(m_drafting.typingIn(m_session), session::SetKeeping{layer, keeping, session::Grows::InPlaceUnlessSewn});
        if (!done) {
            m_table->showLengthProblem(QString::fromStdString(done.error()));
        }
        // The anchor shown is the one the document has, whether or not the change was taken.
        const SetLength::Keeping now = std::get<SetLength>(m_session.document().get(layer)).keeping;
        m_table->showKeeping(now);
        say(endsSaid(now) + ". Enter applies, Esc cancels.", !done);
        refresh();
    });
    connect(m_table, &TableView::lengthEdited, this,
            [this](OpId layer, FieldId id, const QString& text) { previewLength(layer, id, text); });
    connect(m_table, &TableView::lengthCommitted, this, [this](OpId layer, FieldId id, const QString& text) {
        previewLength(layer, id, text);  // what is in the field, if it was not shown yet
        m_drafting.commitTyping(m_session);
        say({});
    });
    connect(m_table, &TableView::lengthCancelled, this, [this] { cancelLength(); });
    // A length just named is given the name asked for in the same undo step, or keeps the one it has.
    connect(m_table, &TableView::nameChosen, this, [this](Param parameter, const QString& name) {
        if (m_session.document().contains(parameter)) {
            const auto done = m_session.run(m_drafting.typingIn(m_session), session::RenameParameter{parameter, name.toStdString()});
            if (!done) {
                m_table->showNameProblem(QString::fromStdString(done.error()));
                return;
            }
        }
        m_table->closeName();
        m_drafting.commitTyping(m_session);
        say({});
        refresh();
    });
    connect(m_table, &TableView::nameKept, this, [this] {
        m_drafting.commitTyping(m_session);
        say({});
    });
    // What is typed on a card is one undo step, with the pleats, dart, crease or shape that was just added.
    for (const Card* card : m_table->cards()) {
        connect(card, &Card::kept, this, [this] {
            m_drafting.commitTyping(m_session);
            say({});
            refresh();
        });
        connect(card, &Card::cancelled, this, [this, card] {
            takeBackTyping(card != m_table->shapeCard());  // the panel of a shape just drawn goes, and is not chosen
            say({});
            refresh();
        });
        connect(card, &Card::removed, this, [this](OpId layer) {
            // What was typed goes first; a layer that was just added goes with it, any other in a step of its own.
            takeBackTyping();
            say({});
            if (m_session.document().contains(layer)) {
                answer(m_session.run(session::RemoveLayer{layer}));
            }
            refresh();
        });
    }
    const auto setsNumbersOf = [this](auto* card) {
        connect(card, &Card::edited, this, [this, card](FieldId id, const QString& text) {
            if (card->what()) {
                setOnCard(*card, card->what()->layer, id, text);
            }
        });
    };
    setsNumbersOf(m_table->pleatsCard());
    setsNumbersOf(m_table->dartCard());
    setsNumbersOf(m_table->creaseCard());
    setsNumbersOf(m_table->shapeCard());
    setsNumbersOf(m_table->pointCard());
    connect(m_table->cornerCard(), &Card::edited, this, [this] { setCorner(); });
    connect(m_table->pleatsCard(), &PleatsCard::kindChosen, this, [this, card = m_table->pleatsCard()](Pleats::Kind kind) {
        chosenOn(
            card, [kind](OpRef<Pleats> layer) { return session::SetPleatKind{layer, kind}; },
            [this, card](OpRef<Pleats> layer) { card->showKind(m_session.document().get(layer).kind); });
    });
    connect(m_table->dartCard(), &DartCard::legsChosen, this, [this, card = m_table->dartCard()](Dart::Legs legs) {
        // A bow made smaller for concave legs is shown.
        chosenOn(
            card, [legs](OpRef<Dart> layer) { return session::SetDartLegs{layer, legs}; },
            [this, card](OpRef<Dart> layer) {
                const Dart& now = m_session.document().get(layer);
                card->showLegs(now.legs, fieldText(now.bow, Unit::Length, m_session.document()));
            });
    });
    connect(m_table->pointCard(), &PointCard::measureChosen, this, [this, card = m_table->pointCard()](AddPoint::Measured measured) {
        chosenOn(
            card, [measured](OpRef<AddPoint> layer) { return session::SetPointMeasure{layer, measured}; },
            [this, card](OpRef<AddPoint> layer) { card->showNumbers(shownPoint(m_session.document(), layer)); });
    });
    connect(m_table->shapeCard(), &ShapeCard::sizeChosen, this, [this](session::RoundSize size) {
        ShapeCard& card = *m_table->shapeCard();
        if (!card.what() || !m_session.document().contains(card.what()->layer)) {
            return;
        }
        const QString problem = card.problem();
        card.showNumbers(shownShape(m_session.document(), card.what()->layer, size, card.isJustDrawn()));
        m_table->update();  // the size the table marks
        card.showProblem(problem);
    });
    connect(m_attributes, &AttributeEditor::placeTyped, this, [this](session::PanelField place, const QString& text) {
        onceShown([this, place, text] {
            const auto* inSpace = std::get_if<session::SpaceField>(&place.field);
            typed(place, text,
                  inSpace ? m_attributes->spaceField(*inSpace) : m_attributes->tableField(std::get<session::TableField>(place.field)));
        });
    });
    connect(m_outliner, &Outliner::copyRequested, this, [this](PanelId panel) { on(session::AddBeside{panel, session::Follow::Copy}); });
    // Instances and their seams are made for every selected panel; the rest of the shelf acts on the shown one.
    connect(m_shelf, &Shelf::instanceRequested, this, [this] { on(session::DuplicateSelection{session::Follow::Instance}); });
    connect(m_shelf, &Shelf::mirroredInstanceRequested, this,
            [this] { on(session::DuplicateSelection{session::Follow::MirroredInstance}); });
    connect(m_shelf, &Shelf::splitAtMirrorRequested, this, [this] { on(session::DuplicateSelection{session::Follow::SplitAtMirror}); });
    connect(m_shelf, &Shelf::sewAsSourceRequested, this, [this] { on(session::SewAsSource{}); });
    connect(m_shelf, &Shelf::bakeRequested, this, [this] {
        const std::optional<PanelId> panel = m_drafting.selection().panel;
        if (!panel) {
            return;
        }
        const auto baked = m_session.run(session::BakePanel{*panel});
        if (!baked) {
            say(QString::fromStdString(baked.error()));
            return;
        }
        say(QString("Turned %1 formula%2 into numbers.").arg(baked->replaced).arg(baked->replaced == 1 ? "" : "s"));
        refresh();
    });
    connect(m_shelf, &Shelf::placeFromTableRequested, this, [this] {
        if (const std::optional<PanelId> selected = m_drafting.selection().panel) {
            answer(m_session.run(session::PlaceFromTable{*selected}));
        }
    });
    runs(m_outliner, &Outliner::baseOnlyChanged, [](PanelId panel, bool baseOnly) { return session::SetConstruction{panel, baseOnly}; });
    connect(m_outliner, &Outliner::deleteRequested, this, [this](PanelId panel) { on(session::DeletePanel{panel}); });

    // A particle distance, a wear order, the eye or the activation of one of several selected panels is given to them all.
    const auto withIt = [this](PanelId panel) {
        const std::vector<PanelId> chosen = m_drafting.selection().panels();
        return std::ranges::contains(chosen, panel) ? chosen : std::vector<PanelId>{panel};
    };
    const auto setsPanels = [this, withIt](auto typed, auto dragged, ValueField* (AttributeEditor::*field)() const, auto command) {
        connect(m_attributes, typed, this, [this, withIt, field, command](PanelId panel, const QString& text) {
            onceShown([this, field, command, panel, text, panels = withIt(panel)] {
                if (!std::ranges::all_of(panels, [this](PanelId each) { return m_session.document().contains(each); })) {
                    return;
                }
                ValueField* typedIn = (m_attributes->*field)();
                ValueField* marked = m_drafting.selection().panel == panel ? typedIn : nullptr;  // by now it may show another panel's
                if (const std::optional<Expr> value = read(text, typedIn->unit(), marked)) {
                    answer(m_session.run(command(panels, *value)), marked);
                }
            });
        });
        connect(m_attributes, dragged, this, [this, withIt, command](PanelId panel, double value, session::DragPhase phase) {
            if (m_session.document().contains(panel)) {
                dragField(phase, command(withIt(panel), Expr(value)));  // the field holds a pull to its limits
            }
        });
    };
    setsPanels(&AttributeEditor::particleDistanceTyped, &AttributeEditor::particleDistanceDragged, &AttributeEditor::particleDistance,
               [](const std::vector<PanelId>& panels, const Expr& distance) { return session::SetParticleDistance{panels, distance}; });
    setsPanels(&AttributeEditor::wearOrderTyped, &AttributeEditor::wearOrderDragged, &AttributeEditor::wearOrder,
               [](const std::vector<PanelId>& panels, const Expr& order) { return session::SetWearOrder{panels, order}; });
    setsPanels(&AttributeEditor::grainTyped, &AttributeEditor::grainDragged, &AttributeEditor::grain,
               // What comes to no number is refused as one out of range.
               [](const std::vector<PanelId>& panels, const Expr& degrees) {
                   return session::SetGrain{panels, asNumber(degrees).value_or(std::numeric_limits<double>::quiet_NaN())};
               });
    connect(m_table, &TableView::grainDragged, this, [this, withIt](PanelId panel, double degrees, session::DragPhase phase) {
        if (m_session.document().contains(panel)) {
            dragField(phase, session::SetGrain{withIt(panel), degrees});
        }
    });
    connect(m_attributes, &AttributeEditor::panelFabricChosen, this, [this, withIt](PanelId panel, std::optional<FabricId> fabric) {
        if (m_session.document().contains(panel)) {
            answer(m_session.run(session::SetPanelFabric{withIt(panel), fabric}));
        }
    });
    connect(m_outliner, &Outliner::bodyShownChanged, this, &MainWindow::showBody);
    connect(m_outliner, &Outliner::bodySeeThroughChanged, this, &MainWindow::showBodySeeThrough);
    connect(m_outliner, &Outliner::panelShownChanged, this, [this, withIt](PanelId panel, bool shown) {
        for (const PanelId each : withIt(panel)) {
            m_session.setPanelShown(each, shown);
        }
        tick();
    });
    connect(m_outliner, &Outliner::panelActiveChanged, this, [this, withIt](PanelId panel, bool active) {
        if (active) {
            freeFrom(SimulationMode::Deactivated, withIt(panel));
        } else {
            setSimulationMode(withIt(panel), SimulationMode::Deactivated);
        }
    });
    connect(m_outliner, &Outliner::panelFrozenChanged, this, [this, withIt](PanelId panel, bool frozen) {
        if (frozen) {
            setSimulationMode(withIt(panel), SimulationMode::Frozen);
        } else {
            freeFrom(SimulationMode::Frozen, withIt(panel));
        }
    });
    connect(m_outliner, &Outliner::seamShownChanged, this, [this](SeamId seam, bool shown) {
        m_session.setSeamShown(seam, shown);
        tick();
    });
    connect(m_outliner, &Outliner::measurementShownChanged, this, [this](MeasurementId measurement, bool shown) {
        m_session.setMeasurementShown(measurement, shown);
        tick();
    });
}

//----------------------------------------------------------------------------
// The menu bar.

namespace {

// A menu item that calls `does`; the same in every Qt 6.
template <class Owner, class Does>
QAction* item(QMenu* menu,
              const QString& text,
              const QKeySequence& shortcut,
              Owner* owner,
              Does does) {
    QAction* action = menu->addAction(text);
    action->setShortcut(shortcut);
    QObject::connect(action, &QAction::triggered, owner, does);
    return action;
}

// One that is on or off, with a tick.
template <class Owner, class Does>
QAction* switchItem(QMenu* menu,
                    const QString& text,
                    const char* name,
                    bool on,
                    const QString& tip,
                    Owner* owner,
                    Does does) {
    QAction* action = item(menu, text, {}, owner, does);
    action->setObjectName(name);
    action->setCheckable(true);
    action->setChecked(on);
    action->setToolTip(tip);
    return action;
}

}  // namespace

void MainWindow::buildMenus() {
    QMenu* file = menuBar()->addMenu("File");
    // These three are buttons of the action row too.
    for (QAction* shared : {m_shelf->fileNew(), m_shelf->fileOpen(), m_shelf->fileSave()}) {
        file->addAction(shared);
    }
    connect(m_shelf->fileNew(), &QAction::triggered, this, [this] {
        if (mayDiscard("starting a new pattern")) {
            open(Document{}, "untitled");
        }
    });
    connect(m_shelf->fileOpen(), &QAction::triggered, this, [this] {
        if (!mayDiscard("opening another pattern")) {
            return;
        }
        const QString path = QFileDialog::getOpenFileName(this, "Open", folderFor(Files::Patterns), patternFiles);
        if (!path.isEmpty()) {
            openFile(path);
        }
    });
    connect(m_shelf->fileSave(), &QAction::triggered, this, [this] { save(); });
    item(file, "Save as…", QKeySequence::SaveAs, this, [this] {
        if (takeWhatIsTyped()) {
            saveWhereAsked("Save as");
        }
    })->setObjectName("fileSaveAs");
    m_exportAction = item(file, "Export OBJ…", QKeySequence("Ctrl+E"), this, [this] {
        if (!takeWhatIsTyped()) {
            return;
        }
        const QString path = QFileDialog::getSaveFileName(this, "Export OBJ", inFolder(folderFor(Files::Exports), m_title + ".obj"),
                                                          "Wavefront OBJ (*.obj)");
        if (!path.isEmpty()) {
            exportObj(path);
        }
    });
    m_exportAction->setObjectName("fileExportObj");
    file->addSeparator();
    QMenu* samples = file->addMenu("Samples");
    for (std::size_t i = 0; i < session::samples().size(); ++i) {
        item(samples, session::samples()[i].name, {}, this, [this, i] {
            if (mayDiscard("opening a sample")) {
                openSample(i);
            }
        })->setObjectName(QString("fileSample%1").arg(i));
    }
    file->addSeparator();
    item(file, "Quit", QKeySequence::Quit, this, [this] { close(); });

    QMenu* edit = menuBar()->addMenu("Edit");
    edit->addAction(m_shelf->undo());
    edit->addAction(m_shelf->redo());

    QMenu* body = menuBar()->addMenu("Body");
    item(body, "Avatar from OBJ…", {}, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, "Avatar", folderFor(Files::Avatars), "Wavefront OBJ (*.obj)");
        if (!path.isEmpty()) {
            chooseAvatar(path);
        }
    })->setObjectName("bodyAvatar");

    QMenu* view = menuBar()->addMenu("View");
    item(view, "Frame everything", {}, this, [this] {
        m_table->fit();
        m_space->frame();
    });
    // H, as in Maya: the selected panels go from the 3D view, and come back when all of them were hidden.
    item(view, "Hide or show the selected panels", QKeySequence(Qt::Key_H), this, [this] {
        const std::vector<PanelId> panels = m_drafting.selection().panels();
        if (panels.empty()) {
            say("Select a panel first: H hides it in 3D, and H again shows it.");
            return;
        }
        const bool show = std::ranges::none_of(panels, [this](PanelId panel) { return m_session.panelShown(panel); });
        for (const PanelId panel : panels) {
            m_session.setPanelShown(panel, show);
        }
        tick();
    })->setObjectName("hidePanels");
    // Shift+H beside it: the selected panels take no part in the cloth, and take part again when all of them were out.
    item(view, "Deactivate or activate the selected panels", QKeySequence(Qt::SHIFT | Qt::Key_H), this, [this] {
        const std::vector<PanelId> panels = m_drafting.selection().panels();
        if (panels.empty()) {
            say("Select a panel first: Shift+H deactivates it, and Shift+H again activates it.");
            return;
        }
        switchSimulationMode(panels, SimulationMode::Deactivated);
    })->setObjectName("deactivatePanels");
    item(view, "Freeze or unfreeze the selected panels", QKeySequence(Qt::SHIFT | Qt::Key_F), this, [this] {
        const std::vector<PanelId> panels = m_drafting.selection().panels();
        if (panels.empty()) {
            QToolTip::showText(QCursor::pos(), "Select a panel first, then freeze it.", this);
            return;
        }
        switchSimulationMode(panels, SimulationMode::Frozen);
    })->setObjectName("freezePanels");
    view->addSeparator();
    m_seeThroughAction = switchItem(view, "See-through body", "seeThroughBody", m_session.bodySeeThrough(), {}, this,
                                    [this](bool on) { showBodySeeThrough(on); });
    m_bodyWireAction = switchItem(view, "Body wireframe", "bodyWire", false, "Draws the triangles of the avatar over it in 3D.", this,
                                  [this] { showSpace(); });
    m_floorGridAction = switchItem(
        view, "Floor grid", "floorGrid", true,
        "Draws the floor's grid in 3D. It changes nothing in the simulation: the ground is set under Simulation in the Outliner.", this,
        [this] { showSpace(); });
    m_measurementsAction = switchItem(
        view, "Measurements", "measurements", true,
        "Shows or hides the tape of every measurement on the body in 3D, as the eye on Measurements in the Outliner does. Each measurement's own eye is there too.",
        this, [this](bool shown) {
            for (const MeasurementId measurement : m_session.document().measurements()) {
                m_session.setMeasurementShown(measurement, shown);
            }
            tick();
        });
    m_markInstancesAction = switchItem(view, "Instances in violet", "markInstances", false,
                                       "In 3D, draws instances violet, as the table does.", this, [this](bool on) { markInstances(on); });
    switchItem(view, "Grid on the table", "tableGrid", m_table->gridShown(), {}, m_table, &TableView::setGridShown);
    switchItem(view, "Lengths on the table", "tableLengths", m_table->lengthsShown(),
               "Writes the length of every edge of every panel beside it. Off, only the chosen panel and the selected edges show theirs.",
               m_table, &TableView::setLengthsShown);
    switchItem(
        view, "Grain on the table", "tableGrain", m_table->grainShown(),
        "Draws an arrow on every panel along its fabric's warp. Select a panel and drag an end of its arrow to turn it; Ctrl holds it to every 15°.",
        m_table, &TableView::setGrainShown);
    switchItem(
        view, "Every seam in full", "everySeamInFull", m_table->allSeamsShown(),
        "Draws every seam on the table in full: which way it runs, what meets, its stitch lines and the numbers of its stretches.\n"
        "Off, seams of panels that are not selected are faint, and stitch lines show only on the seam under the pointer and the selected seams.",
        m_table, &TableView::setAllSeamsShown);
    // As every other choice of the menu, with a tick: an icon there would stand where the tick is.
    m_shelf->mesh()->setIconVisibleInMenu(false);
    view->addAction(m_shelf->mesh());
    view->addSeparator();
    // For finding what is slow: the frames as this window and this screen have them, and the cloth's steps.
    QAction* developer = m_developerDock->toggleViewAction();
    developer->setObjectName("showDeveloper");
    developer->setShortcut(QKeySequence("Ctrl+Shift+D"));
    view->addAction(developer);

    QMenu* windows = menuBar()->addMenu("Windows");
    for (const QDockWidget* dock : m_docks) {
        windows->addAction(dock->toggleViewAction());
    }

    QMenu* help = menuBar()->addMenu("Help");
    item(help, "About Twintailor", {}, this, [this] {
        auto* about = new QMessageBox(QMessageBox::NoIcon, "About Twintailor",
                                      QString::fromStdString(versionLine()) +
                                          "\n\nMIT licence.\nQt is used under the LGPL 3. See THIRD-PARTY.md beside the program.",
                                      QMessageBox::Ok, this);
        about->setObjectName("about");
        about->setAttribute(Qt::WA_DeleteOnClose);
        about->setTextInteractionFlags(Qt::TextSelectableByMouse);  // so that a report can copy the version
        about->open();
    })->setObjectName("helpAbout");
}

//----------------------------------------------------------------------------
// What is typed: taken before anything else is done, read as a value, and shown
// as it is typed where it is a length typed on the table.

// A button of a dock or of the toolbar takes no focus, so a click on it would leave the field
// typed in as it is, and change the pattern under it.
bool MainWindow::eventFilter(QObject* watched,
                             QEvent* event) {
    if (watched == m_problemNote && event->type() == QEvent::MouseButtonPress) {
        m_problemNote->hide();
        return true;  // the click goes no further, to the table under it
    }
    if (event->type() == QEvent::MouseButtonPress && !m_failed && !QApplication::activePopupWidget()) {  // a field's own menu leaves it
        const auto* typing = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        const auto* pressed = qobject_cast<QWidget*>(watched);
        // The length bar and the cards on the table are left as they are: leaving them is for them to decide.
        if (typing && pressed && typing->window() == this && !onTheTable(*m_table, typing) && pressed != typing &&
            !typing->isAncestorOf(pressed)) {
            takeWhatIsTyped();
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::takeWhatIsTyped() {
    if (m_table->lengthEditor() != nullptr && !m_table->lengthCard()->problem().isEmpty()) {
        say(QString("The length being typed cannot be used (%1). Correct it or press Esc, then try again.")
                .arg(m_table->lengthCard()->problem()),
            true);
        return false;
    }
    auto* typing = qobject_cast<QLineEdit*>(QApplication::focusWidget());
    // The length bar and the cards on the table show what is typed in them already.
    if (!typing || onTheTable(*m_table, typing)) {
        return true;
    }
    const std::uint64_t before = m_problemsSaid;
    typing->clearFocus();
    return m_problemsSaid == before;
}

void MainWindow::typed(OpId layer,
                       FieldId id,
                       const QString& text,
                       ValueField* field) {
    if (!m_session.document().contains(layer)) {
        return;
    }
    if (const std::optional<Expr> value = read(text, unitOf(layer, id), field)) {
        answer(m_session.run(session::SetField{session::OperationField{layer, id}, *value}), field);
    }
}

void MainWindow::typed(const session::PanelField& place,
                       const QString& text,
                       ValueField* field) {
    if (!m_session.document().contains(place.panel)) {
        return;
    }
    ValueField* marked = m_drafting.selection().panel == place.panel ? field : nullptr;  // by now the field may show another panel
    if (const std::optional<Expr> value = read(text, field->unit(), marked)) {
        answer(m_session.run(session::SetField{place, *value}), marked);
    }
}

std::optional<Expr> MainWindow::read(const QString& text,
                                     Unit unit,
                                     ValueField* field) {
    std::variant<Expr, TextError> value = parseValue(text.toStdString(), unit, m_session.document());
    // A field that holds a number only takes no formula, whatever it names.
    if (const Expr* typed = std::get_if<Expr>(&value); typed != nullptr && field != nullptr && field->numberOnly() && !asNumber(*typed)) {
        value = TextError{.message = "Type a number here, such as 2 or 4 mm: it cannot be a formula."};
    }
    if (const TextError* problem = std::get_if<TextError>(&value)) {
        const QString why = QString::fromStdString(problem->message);
        say(why, true);
        if (field) {
            field->refuse(why);
            noteProblem(why, *field, QPoint(0, field->height() - 14));
        }
        return std::nullopt;
    }
    return std::get<Expr>(value);
}

void MainWindow::previewLength(OpId layer,
                               FieldId id,
                               const QString& text) {
    if (!m_session.document().contains(layer)) {
        return;
    }
    if (text == m_lengthText) {  // back to what is applied: whatever was said against what was typed since is over
        m_table->showLengthProblem({});
        return;
    }
    const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), m_session.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        m_table->showLengthProblem(QString::fromStdString(problem->message));
        return;
    }
    const Expr value = std::get<Expr>(parsed);
    // A length that is a parameter alone is typed as the parameter, so the edge keeps its name.
    session::SetField set{.field = session::OperationField{layer, id}, .value = value, .grows = session::Grows::InPlaceUnlessSewn};
    if (const auto& typing = m_table->lengthBeingTyped();
        typing && typing->parameter && m_session.document().contains(*typing->parameter)) {
        set.field = *typing->parameter;
    }
    // A preview: what is typed so far takes the place of what was typed before.
    const auto done = m_session.preview(m_drafting.typingIn(m_session), set);
    if (!done) {
        m_table->showLengthProblem(QString::fromStdString(done.error()));  // the document is as it was
        return;
    }
    m_table->showLengthProblem({});
    m_lengthText = text;
    if (pausedByChange()) {
        say(helpLine());  // how to apply or cancel the length stays said
    }
    refresh();
}

void MainWindow::setOnCard(Card& card,
                           OpId layer,
                           FieldId id,
                           const QString& text) {
    if (!m_session.document().contains(layer)) {
        return;
    }
    const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), m_session.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        card.showProblem(QString::fromStdString(problem->message));
        return;
    }
    Expr value = std::get<Expr>(parsed);
    // A circle's diameter or circumference is kept as its radius.
    if (&card == m_table->shapeCard() && m_table->shapeCard()->isRound() && id == FieldId{0}) {
        value = session::radiusFrom(value, m_table->shapeCard()->roundSize());
    }
    // A number past a corner of the edge stops just before it: the point is not put on another corner.
    const PointCard& point = *m_table->pointCard();
    if (const std::optional<double> number = asNumber(value); number && &card == &point && point.what() && id == point.what()->place) {
        value = Expr(point.placeWithin(*number));
    }
    const Raised typing(m_settingPoint);
    const auto done = m_session.run(m_drafting.typingIn(m_session), session::SetField{session::OperationField{layer, id}, value});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));  // refused: the layer is as it was
    if (done) {
        refresh();
    }
}

template <class LayerCard, class Command, class Show>
void MainWindow::chosenOn(LayerCard* card,
                          Command command,
                          Show show) {
    if (!card->what() || !m_session.document().contains(card->what()->layer)) {
        return;
    }
    const auto layer = card->what()->layer;
    const auto done = m_session.run(m_drafting.typingIn(m_session), command(layer));
    show(layer);
    card->showProblem(done ? QString() : QString::fromStdString(done.error()));
    if (done) {
        refresh();
    }
}

void MainWindow::setCorner() {
    CornerCard& card = *m_table->cornerCard();
    if (!card.what() || !m_session.document().contains(card.what()->panel)) {
        return;
    }
    // Each number may be a formula of the parameters; the corner goes where they come to now.
    const auto numberOf = [&](const QString& text) -> std::expected<double, std::string> {
        const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), Unit::Length, m_session.document());
        if (const TextError* problem = std::get_if<TextError>(&parsed)) {
            return std::unexpected(problem->message);
        }
        const std::optional<double> value = valueOf(std::get<Expr>(parsed), m_session.editor().shapes());
        if (!value) {
            return std::unexpected(std::string("Type a length, such as 12 cm."));
        }
        return *value;
    };
    const std::expected<double, std::string> across = numberOf(card.xField()->text());
    const std::expected<double, std::string> up = numberOf(card.yField()->text());
    if (!across || !up) {
        card.showProblem(QString::fromStdString(!across ? across.error() : up.error()));
        return;
    }
    const session::Outcome::CornerField& what = *card.what();
    const auto done =
        m_session.preview(m_drafting.typingIn(m_session),
                          session::MoveCorners{{session::PanelCorner{what.panel, what.corner}}, Vec2{*across, *up} - what.at});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));  // refused: the corner is as it was
    if (done) {
        refresh();
    }
}

void MainWindow::closeTypingIfOver() {
    // The point's card stays while its point is there: a drag of the point under it, or an undo, ends
    // what was typed as a step of its own, and the card goes on.
    if (const auto& point = m_table->pointCard()->what()) {
        const bool gone = !m_session.document().contains(point->layer);
        if (gone) {
            m_table->pointCard()->dismiss();
        }
        if (gone || m_drafting.typingEnded(m_session)) {
            m_drafting.commitTyping(m_session);
        }
    }
    const auto closeIfOver = [this](auto* card, auto part) {
        const auto& what = card->what();
        if (!what || (m_session.document().contains((*what).*part) && !m_drafting.typingEnded(m_session))) {
            return;
        }
        card->dismiss();
        m_drafting.commitTyping(m_session);
    };
    closeIfOver(m_table->dartCard(), &session::Outcome::DartField::layer);
    closeIfOver(m_table->creaseCard(), &session::Outcome::CreaseField::layer);
    closeIfOver(m_table->shapeCard(), &session::Outcome::ShapeField::layer);
    closeIfOver(m_table->cornerCard(), &session::Outcome::CornerField::panel);
    closeIfOver(m_table->pleatsCard(), &session::Outcome::PleatsField::layer);
    const auto& typing = m_table->lengthBeingTyped();
    if (!typing || (m_session.document().contains(typing->operation) && !m_drafting.typingEnded(m_session))) {
        return;
    }
    m_table->closeLength();
    m_drafting.commitTyping(m_session);
}

void MainWindow::takeBackTyping(bool keepChosen) {
    // All of the edit goes, and is forgotten: it must not be left to redo.
    m_drafting.cancelTyping(m_session);
    // What is typed moves corners and makes none, so what is chosen stays chosen: the click that left a
    // bar may be the one that adds to the corners.
    const session::Drafting::Selection chosen = m_drafting.selection();
    m_drafting.forget(m_session.document());
    if (keepChosen) {
        m_drafting.select(chosen);
    }
}

void MainWindow::cancelLength() {
    takeBackTyping();
    m_table->cancel();
    say({});
    refresh();
}

QString MainWindow::lengthStatus(const session::Outcome::LengthField& what) const {
    // A length that is a parameter alone changes the parameter, and with it everything that uses it.
    const QString named =
        what.parameter
            ? QString::fromStdString("Type " + what.parameterName + ": everything that uses " + what.parameterName + " follows. ")
            : QString();
    if (!what.keeping) {
        return what.parameter ? named + "Enter applies, Esc cancels."
                              : QString::fromStdString("Type the " + what.label + ". Enter applies, Esc cancels.");
    }
    return named + endsSaid(*what.keeping) + ". Click another anchor to change it. Enter applies, Esc cancels.";
}

QString MainWindow::endsSaid(SetLength::Keeping keeping) const {
    if (keeping == SetLength::Keeping::Middle) {
        return "Midpoint fixed · both ends move";
    }
    return m_table->anchorWord(keeping) + " end fixed · the other end moves";
}

Unit MainWindow::unitOf(OpId layer,
                        FieldId id) const {
    return fields(m_session.document().get(layer))[id.index].unit;
}

//----------------------------------------------------------------------------
// Documents opened, saved and exported, and what the program remembers between
// runs: where the file dialogs start, and View > Instances in violet.

namespace {

// The names the folders are kept under in the settings file, in MainWindow::Files' order.
constexpr std::array<const char*, 3> folderKeys = {"patternFolder", "avatarFolder", "exportFolder"};
constexpr const char* markInstancesKey = "instancesInViolet";

}  // namespace

bool MainWindow::open(Document document,
                      const QString& title,
                      SceneState state) {
    stopChoosing();
    // A document that names no body (a new one, or a file from before avatars were saved) takes the one shown.
    if (!document.avatar()) {
        document.setAvatar(m_session.document().avatar());
    }
    bool laidOut = true;
    try {
        session::layOutOnTheTable(document);
    } catch (const std::bad_alloc&) {
        laidOut = false;
    }
    // A bar for a length of the document that is going has nothing to type into, and the next document may
    // have a layer with the same number.
    m_table->closeLength();
    if (!laidOut || !m_session.open(std::move(document), std::move(state))) {
        say("There is not enough memory to open " + title + ", so the pattern before it is as it was. Close other programs and try again.",
            true);
        return false;
    }
    if (m_autosave) {
        m_autosave->forget();  // what was there is saved, or thrown away
    }
    m_shelf->simulate()->setChecked(false);
    showTitle(title);
    m_path.clear();
    m_drafting = {};
    stopPicking();
    m_table->cancel();
    refresh();
    m_table->fit();
    if (m_session.document().panels().empty()) {
        say("The table is empty: choose Rectangle on the shelf and drag on the table to draw a panel.");
    }
    return true;
}

bool MainWindow::openFile(const QString& path) {
    rememberFolder(Files::Patterns, path);
    sayAtOnce("Opening " + QFileInfo(path).fileName() + "…");
    const Waiting waiting;  // a pattern with a detailed avatar takes seconds
    m_session.note("Read a pattern file");
    std::variant<SavedScene, FileError> opened;
    try {
        opened = twintailor::open(path.toStdString());
    } catch (const std::bad_alloc&) {
        say("There is not enough memory to read " + QFileInfo(path).fileName() + ". Close other programs and try again.", true);
        return false;
    }
    if (const FileError* problem = std::get_if<FileError>(&opened)) {
        say(QString::fromStdString(problem->line ? "Line " + std::to_string(problem->line) + ": " + problem->message : problem->message),
            true);
        return false;
    }
    auto& scene = std::get<SavedScene>(opened);
    say({});  // opening says what there is to say
    if (!open(std::move(scene.document), QFileInfo(path).completeBaseName(), std::move(scene.state))) {
        return false;
    }
    m_path = path;
    return true;
}

bool MainWindow::saveAs(const QString& path) {
    rememberFolder(Files::Patterns, path);
    sayAtOnce("Saving " + QFileInfo(path).fileName() + "…");
    const Waiting waiting;
    m_session.note("Save");
    std::string problem;
    try {
        problem = twintailor::save(m_session.document(), path.toStdString(), m_session.state());
    } catch (const std::bad_alloc&) {  // while the text is put together: the file is not touched yet
        problem = "There is not enough memory to save, so nothing was saved. Close other programs and save again.";
    }
    if (!problem.empty()) {
        say(QString::fromStdString(problem), true);
        return false;
    }
    m_path = path;
    m_session.markSaved();
    if (m_autosave) {
        m_autosave->forget();
    }
    showTitle(QFileInfo(path).completeBaseName());
    showUnsaved();
    say("Saved.");
    return true;
}

bool MainWindow::exportObj(const QString& path) {
    rememberFolder(Files::Exports, path);
    const std::expected<sim::Obj, std::string> obj = m_session.obj();
    if (!obj) {
        say(QString::fromStdString(obj.error()), true);
        return false;
    }
    if (const std::string problem = twintailor::writeFile(path.toStdString(), obj->text); !problem.empty()) {
        say(QString("Could not write the OBJ file: %1. Choose another place and export again.").arg(QString::fromStdString(problem)), true);
        return false;
    }
    QString words =
        QString("Exported %1 %2 to %3.").arg(obj->panels).arg(obj->panels == 1 ? "panel" : "panels", QDir::toNativeSeparators(path));
    if (obj->leftOut > 0) {
        words += QString(" Left out: %1 hidden.").arg(obj->leftOut);
    }
    if (obj->unmeshed > 0) {
        words += QString(" Left out: %1 with no cloth; put its shape right and export again.").arg(obj->unmeshed);
    }
    say(words);
    return true;
}

bool MainWindow::save() {
    if (!takeWhatIsTyped()) {
        return false;
    }
    return m_path.isEmpty() ? saveWhereAsked("Save") : saveAs(m_path);
}

bool MainWindow::saveWhereAsked(const QString& dialog) {
    const QString path =
        QFileDialog::getSaveFileName(this, dialog, inFolder(folderFor(Files::Patterns), m_title + ".twintail"), patternFiles);
    return !path.isEmpty() && saveAs(path);
}

bool MainWindow::mayDiscard(const QString& before) {
    if (!takeWhatIsTyped()) {
        return false;
    }
    if (!m_session.unsaved()) {
        return true;
    }
    QMessageBox box(QMessageBox::Question, "Twintailor", QString("Save the changes to %1 before %2?").arg(m_title, before),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.button(QMessageBox::Discard)->setText("Don't Save");
    box.setDefaultButton(QMessageBox::Save);
    box.setEscapeButton(QMessageBox::Cancel);
    const int answer = box.exec();
    if (answer == QMessageBox::Save) {
        return save();
    }
    return answer == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    // After an error nothing is saved or thrown away: closing would take the recovery copy with it.
    if (m_failed) {
        event->ignore();
        return;
    }
    stopChoosing();
    if (!mayDiscard("closing")) {
        event->ignore();
        return;
    }
    endRecovery();
    QMainWindow::closeEvent(event);
}

void MainWindow::showTitle(const QString& title) {
    m_title = title;
    setWindowTitle(title + "[*]  —  Twintailor");  // Qt shows the "*" while the window is marked modified
}

void MainWindow::showUnsaved() {
    // Only when it changes: Qt hands the title to the system again each time.
    const bool unsaved = m_session.unsaved();
    if (isWindowModified() != unsaved) {
        setWindowModified(unsaved);
    }
}

void MainWindow::keepSettingsIn(const QString& file) {
    m_settingsFile = file;
    const QSettings settings(file, QSettings::IniFormat);
    for (std::size_t i = 0; i < m_folders.size(); ++i) {
        if (const QString kept = settings.value(folderKeys[i]).toString(); !kept.isEmpty()) {
            m_folders[i] = kept;
        }
    }
    m_markInstancesAction->setChecked(settings.value(markInstancesKey, false).toBool());
    showSpace();
}

// How the person likes to look at any pattern, so it is the program's to remember, not the file's.
void MainWindow::markInstances(bool on) {
    m_markInstancesAction->setChecked(on);
    if (!m_settingsFile.isEmpty()) {
        QSettings(m_settingsFile, QSettings::IniFormat).setValue(markInstancesKey, on);
    }
    showSpace();
}

QString MainWindow::folderFor(Files files) const {
    const QString& kept = m_folders[static_cast<std::size_t>(files)];
    if (!kept.isEmpty() && QDir(kept).exists()) {
        return kept;
    }
    if (files == Files::Avatars) {
        return assetsFolder();
    }
    return files == Files::Exports ? folderFor(Files::Patterns) : QString();
}

void MainWindow::rememberFolder(Files files,
                                const QString& file) {
    const QFileInfo chosen(file);
    if (!chosen.dir().exists()) {
        return;
    }
    const auto which = static_cast<std::size_t>(files);
    m_folders[which] = chosen.absolutePath();
    // A convenience: where it cannot be written, it is remembered for this run alone.
    if (!m_settingsFile.isEmpty()) {
        QSettings(m_settingsFile, QSettings::IniFormat).setValue(folderKeys[which], m_folders[which]);
    }
}

void MainWindow::sayAtOnce(const QString& words) {
    say(words);
    statusBar()->repaint();  // now: the window is about to be busy
}

//----------------------------------------------------------------------------
// The avatar: read from a file, chosen in its dialog while the 3D view shows it,
// put on, and brought by a sample.

namespace {

constexpr const char* noMemoryForAvatar =
    "There is not enough memory for this avatar. Close other programs, or choose a model with fewer triangles.";

// The surface in an OBJ file, in the file's own numbers; or why there is none.
std::expected<BodySurface, QString> readSurface(const QString& path) {
    try {
        std::expected<BodySurface, std::string> read = sim::loadObj(path.toStdString());
        if (!read) {
            return std::unexpected(QString::fromStdString(read.error()) + ". Choose another Wavefront OBJ file.");
        }
        return std::move(*read);
    } catch (const std::bad_alloc&) {
        return std::unexpected(noMemoryForAvatar);
    }
}

// A surface read from `path` as an avatar, named as the file is; or why there is none.
std::expected<std::shared_ptr<const Avatar>, QString> avatarFrom(const BodySurface& file,
                                                                 const QString& path,
                                                                 const AvatarImport& readAs) {
    try {
        return std::make_shared<const Avatar>(sim::avatarOf(file, QFileInfo(path).fileName().toStdString(), readAs));
    } catch (const std::bad_alloc&) {
        return std::unexpected(noMemoryForAvatar);
    }
}

}  // namespace

bool MainWindow::loadAvatar(const QString& path,
                            const AvatarImport& readAs) {
    const std::optional<BodySurface> file = readChosenAvatar(path);
    if (!file) {
        return false;
    }
    const auto avatar = avatarFrom(*file, path, readAs);
    if (!avatar) {
        say(avatar.error(), true);
    }
    return avatar && wear(*avatar);
}

std::optional<BodySurface> MainWindow::readChosenAvatar(const QString& path) {
    m_session.note("Read an avatar file");
    std::expected<BodySurface, QString> read = readSurface(path);
    if (!read) {
        say(read.error(), true);
        return std::nullopt;
    }
    return std::move(*read);
}

void MainWindow::chooseAvatar(const QString& path) {
    stopChoosing();
    rememberFolder(Files::Avatars, path);
    sayAtOnce("Reading " + QFileInfo(path).fileName() + "…");
    const Waiting waiting;
    std::optional<BodySurface> read = readChosenAvatar(path);
    if (!read) {
        return;
    }
    // Read once: kept while the dialog is open, for the preview and for OK.
    const auto file = std::make_shared<const BodySurface>(std::move(*read));
    m_choosing = holdTheRest();  // before the dialog is made: what is its own stays usable
    auto* dialog = new AvatarDialog(sim::sizeOf(*file), sim::guessImport(*file), this);
    m_choosing->dialog = dialog;
    dialog->setObjectName("avatarImport");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    const auto preview = [this, file](const AvatarImport& chosen) {
        try {
            m_session.previewBody(std::make_shared<const BodySurface>(sim::imported(*file, sim::standing(*file, chosen))));
            showSpace();
        } catch (const std::bad_alloc&) {
            say(noMemoryForAvatar, true);
        }
    };
    connect(dialog, &AvatarDialog::changed, this, preview);
    connect(dialog, &QDialog::finished, this, [this, dialog, file, path](int result) {
        const AvatarImport chosen = dialog->choice();
        endChoosing();
        if (result != QDialog::Accepted) {
            return;
        }
        const auto avatar = avatarFrom(*file, path, sim::standing(*file, chosen));
        if (avatar) {
            wear(*avatar);
        } else {
            say(avatar.error(), true);
        }
    });
    say("The 3D view shows the avatar as you choose it: Alt and the mouse turn the view. OK puts it on.");
    preview(dialog->choice());
    dialog->show();
    // Beside the 3D view, not on it: over the table.
    const QWidget* beside = m_table->isVisible() ? static_cast<QWidget*>(m_table) : m_attributes;
    dialog->move(beside->mapToGlobal(QPoint(24, 24)));
}

MainWindow::ChoosingAvatar MainWindow::holdTheRest() {
    ChoosingAvatar held{.playing = m_shelf->simulate()->isChecked(), .layout = m_layout};
    m_shelf->simulate()->setChecked(false);  // the cloth waits: it is on the body that is on, not the one shown
    if (m_layout == ViewLayout::TableOnly) {
        setViewLayout(ViewLayout::SideBySide);  // the body is seen in 3D
    }
    // The actions too: their keys work wherever the focus is.
    for (QAction* action : findChildren<QAction*>()) {
        if (action->isEnabled()) {
            action->setEnabled(false);
            held.actions.emplace_back(action);
        }
    }
    std::vector<QWidget*> rest{menuBar(), m_table};
    rest.insert(rest.end(), m_docks.begin(), m_docks.end());
    for (QToolBar* bar : findChildren<QToolBar*>(Qt::FindDirectChildrenOnly)) {
        rest.push_back(bar);
    }
    for (QWidget* widget : rest) {
        if (widget->isEnabled()) {
            widget->setEnabled(false);
            held.widgets.emplace_back(widget);
        }
    }
    return held;
}

void MainWindow::endChoosing() {
    if (!m_choosing) {
        return;
    }
    const ChoosingAvatar was = std::move(*m_choosing);
    m_choosing.reset();
    for (const QPointer<QWidget>& widget : was.widgets) {
        if (widget) {
            widget->setEnabled(true);
        }
    }
    for (const QPointer<QAction>& action : was.actions) {
        if (action) {
            action->setEnabled(true);
        }
    }
    if (m_layout != was.layout) {
        setViewLayout(was.layout);
    }
    m_session.previewBody(nullptr);
    m_shelf->simulate()->setChecked(was.playing);
    say({});
    refresh();
}

void MainWindow::stopChoosing() {
    if (m_choosing && m_choosing->dialog) {
        m_choosing->dialog->reject();
    }
}

bool MainWindow::wear(const std::shared_ptr<const Avatar>& avatar) {
    const std::shared_ptr<const Avatar>& worn = m_session.document().avatar();
    if (worn && *worn == *avatar) {
        return true;  // the one that is on: nothing to change
    }
    m_shelf->simulate()->setChecked(false);  // the cloth starts again on another body
    const auto toBePlaced = [this] {
        const Document& doc = m_session.document();
        return std::ranges::count_if(doc.measurements(), [&](MeasurementId id) { return !doc.get(id).placed(); });
    };
    const auto before = toBePlaced();
    if (!answer(m_session.run(session::SetAvatar{avatar}))) {
        return false;
    }
    if (toBePlaced() > before) {
        say("This avatar has another shape: place the measurements on it again, with their Place buttons under Parameters.");
    }
    return true;
}

void MainWindow::openSample(std::size_t index) {
    const session::Sample& sample = session::samples().at(index);
    m_session.note("Open sample " + std::to_string(index + 1));
    Document document = sample.build();
    // The project's avatars are read as they are: in cm, y up, where they should stand.
    const QString path = assetsFolder() + "/" + sample.avatar;
    const std::expected<BodySurface, QString> file = readSurface(path);
    const std::expected<std::shared_ptr<const Avatar>, QString> avatar = file ? avatarFrom(*file, path, {}) : std::unexpected(file.error());
    if (avatar) {
        document.setAvatar(*avatar);
    }
    if (!open(std::move(document), sample.name)) {
        return;
    }
    if (!avatar) {
        say(avatar.error(), true);  // opened all the same, on the body that was there
    }
}

//----------------------------------------------------------------------------
// Recovery copies: kept while a run lasts, offered after one that stopped, and
// made one last time after an error the window cannot go on from. Each run
// holds its folder until the window goes.

MainWindow::~MainWindow() {
    // Not closed: a copy of unsaved work stays for the next start. After an error the log stays too, for a report.
    if (!m_autosave) {
        return;
    }
    m_autosave.reset();  // waits for a copy being written
    if (!m_failed) {
        m_session.endLog();
        session::writeCrashDumpTo({});
    }
    m_recoveryLock.reset();
    if (!m_failed && !session::hasRecovery(m_recoveryFolder.toStdString())) {
        QDir(m_recoveryFolder).removeRecursively();
    }
}

// Each run keeps its copy in a folder of its own, and holds a lock there while
// it runs: a folder whose lock can be taken is of a run that has stopped.
void MainWindow::keepRecoveryIn(const QString& folder,
                                double waitSeconds) {
    const QString own = QDir(folder).absoluteFilePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
    auto lock = std::make_unique<QLockFile>(own + "/running");
    lock->setStaleLockTime(0);  // only a program that has stopped gives its lock up, however old it is
    if (!QDir().mkpath(own) || !lock->tryLock()) {
        say("No recovery copies can be kept: " + own + " cannot be written. Save your work often.", true);
        return;
    }
    m_recoveryFolder = own;
    m_recoveryLock = std::move(lock);
    m_session.keepLog(session::actionLogIn(own.toStdString()), versionLine());
    session::writeCrashDumpTo(session::crashDumpIn(own.toStdString()));
    m_autosave = std::make_unique<session::Autosave>(own.toStdString(), waitSeconds);
    offerRecovery(folder);
}

// The copies that stopped runs left, the newest first: each is opened or
// deleted, or kept to be offered at the next start. A run that did not end as
// it should gets a crash report first, in "crash-reports" beside the folder.
void MainWindow::offerRecovery(const QString& folder) {
    const QString reports = QDir::cleanPath(folder + "/../crash-reports");
    QString reported;  // where the newest report is, in words
    const auto sayOfReport = [&] {
        if (!reported.isEmpty()) {
            say("Twintailor did not close properly last time. " + reported);
        }
    };
    const QFileInfoList left = QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const QFileInfo& run : left) {
        const QString theirs = run.absoluteFilePath();
        if (theirs == m_recoveryFolder) {
            continue;
        }
        QLockFile lock(theirs + "/running");
        lock.setStaleLockTime(0);
        if (!lock.tryLock()) {
            continue;  // that run is still going
        }
        const auto remove = [&] {
            lock.unlock();
            QDir(theirs).removeRecursively();
        };
        const std::string stopped = theirs.toStdString();
        const QString when =
            QFileInfo(QString::fromStdString(session::actionLogIn(stopped))).lastModified().toString("yyyy-MM-dd HH-mm-ss");
        const std::optional<std::string> report = session::keepCrashReport(stopped, reports.toStdString(), when.toStdString());
        if (report && reported.isEmpty()) {
            reported = QString("A crash report is in %1").arg(QDir::toNativeSeparators(QString::fromStdString(*report)));
        }
        if (!session::hasRecovery(theirs.toStdString())) {
            remove();  // it stopped with nothing unsaved
            continue;
        }
        std::expected<session::Recovery, std::string> copy = session::readRecovery(theirs.toStdString());
        if (!copy) {
            say("A recovery copy cannot be read (" + QString::fromStdString(copy.error()) + "). It is left in " + theirs + ".", true);
            continue;
        }
        const QString title = QString::fromStdString(copy->title);
        QString question = QString("Twintailor stopped before %1 was saved. Open the recovered copy?").arg(title);
        if (!reported.isEmpty()) {
            question += "\n\n" + reported;
        }
        QMessageBox box(QMessageBox::Question, "Twintailor", question, QMessageBox::Open | QMessageBox::Discard | QMessageBox::Cancel,
                        this);
        box.setTextInteractionFlags(Qt::TextSelectableByMouse);  // so that the report's place can be copied
        box.button(QMessageBox::Discard)->setText("Delete");
        box.button(QMessageBox::Cancel)->setText("Not Now");
        box.setDefaultButton(QMessageBox::Open);
        box.setEscapeButton(QMessageBox::Cancel);
        const int answer = box.exec();
        if (answer == QMessageBox::Discard) {
            remove();
            continue;
        }
        if (answer != QMessageBox::Open) {
            sayOfReport();
            return;
        }
        // Without the memory for it, the copy stays, to be offered at the next start.
        if (!open(std::move(copy->scene.document), title, std::move(copy->scene.state))) {
            return;
        }
        m_path = QString::fromStdString(copy->path);  // Save writes it to its own file, if it had one
        m_session.markUnsaved();
        // Copied again before the old copy goes, so that there is one all along.
        m_autosave->write(m_session, copy->title, copy->path);
        if (const std::optional<std::string> problem = m_autosave->wait()) {
            say(QString::fromStdString(*problem), true);
        } else {
            remove();
            say(reported.isEmpty() ? QString("Recovered. Save to keep it.") : "Recovered. Save to keep it. " + reported);
        }
        showUnsaved();
        return;
    }
    sayOfReport();
}

void MainWindow::finishRecoveryCopy() {
    if (!m_autosave) {
        return;
    }
    if (const std::optional<std::string> problem = m_autosave->wait()) {
        say(QString::fromStdString(*problem), true);
    }
}

void MainWindow::endRecovery() {
    if (!m_autosave) {
        return;
    }
    m_autosave->forget();
    m_autosave.reset();
    m_session.endLog();
    session::writeCrashDumpTo({});
    m_recoveryLock.reset();
    QDir(m_recoveryFolder).removeRecursively();
}

void MainWindow::cannotGoOn(const QString& error) {
    if (std::exchange(m_failed, true)) {
        return;
    }
    m_timer->stop();
    try {
        m_session.note("Error: " + error.toStdString());
    } catch (const std::exception&) {  // NOLINT(bugprone-empty-catch): out of memory, most likely: the report goes without the words
    }
    const QString words =
        QString("Twintailor met an error it cannot go on from, and has to close (%1).\n\n").arg(error) + copyBeforeEnding();
    // The message not at once: the error may have come out of the middle of drawing.
    QTimer::singleShot(0, this, [this, words] {
        auto* box = new QMessageBox(QMessageBox::Critical, "Twintailor", words, QMessageBox::Close, this);
        box->setObjectName("cannotGoOn");
        box->setTextInteractionFlags(Qt::TextSelectableByMouse);  // so that a report can copy the error
        connect(box, &QMessageBox::finished, this, &MainWindow::mustEnd);
        box->open();
    });
}

QString MainWindow::copyBeforeEnding() {
    try {
        if (!m_session.unsaved()) {
            return "Nothing was unsaved.";
        }
        if (!m_autosave) {
            return "No recovery copy could be kept: the changes since the last save are lost.";
        }
        const std::expected<void, std::string> written = m_autosave->writeNow(m_session, m_title.toStdString(), m_path.toStdString());
        if (written) {
            return "Your unsaved work was copied. Start Twintailor again: it offers to open it.";
        }
        return QString("Your unsaved work could not be copied (%1). Start Twintailor again: it offers an earlier copy, if there is one.")
            .arg(QString::fromStdString(written.error()));
    } catch (const std::exception& problem) {
        return QString("Your unsaved work could not be copied (%1). Start Twintailor again: it offers an earlier copy, if there is one.")
            .arg(QString::fromUtf8(problem.what()));
    }
}

}  // namespace twintailor::ui
