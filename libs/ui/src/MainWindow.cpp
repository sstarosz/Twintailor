// The window put together, and what it shows: frame by frame, after a change,
// and as gestures, tools and the selection change. Then what its parts report,
// the menus, typed values, files, avatars and recovery copies, each under a
// comment of its own.

#include "twintailor/ui/MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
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
#include <algorithm>
#include <array>
#include <cmath>
#include <expected>
#include <new>
#include <variant>

#include "twintailor/core/Fields.h"
#include "twintailor/core/File.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Autosave.h"
#include "twintailor/session/CrashDump.h"
#include "twintailor/session/CrashReport.h"
#include "twintailor/session/Samples.h"
#include "twintailor/session/Simulation.h"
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
#include "twintailor/ui/Version.h"
#include "Section.h"

namespace twintailor::ui {

namespace {

// The avatars that come with the program: the build and an installed
// package put the project's assets/ beside it (cmake/Twintailor.cmake).
QString assetsFolder() { return QCoreApplication::applicationDirPath() + "/assets"; }

constexpr const char* patternFiles = "Patterns (*.twintail)";

// A file named in a folder; the name alone where there is no folder to name.
QString inFolder(const QString& folder, const QString& name) { return folder.isEmpty() ? name : QDir(folder).filePath(name); }

// Whether a field is the length bar's or one of a card's on the table, which show what is typed in them already and
// decide themselves when they are left.
bool onTheTable(const TableView& table, const QWidget* typing) {
    return typing && (typing == table.lengthEditor() || table.pleatsCard()->isAncestorOf(typing) || table.pointCard()->isAncestorOf(typing) || table.cornerCard()->isAncestorOf(typing) ||
                      table.dartCard()->isAncestorOf(typing) || table.creaseCard()->isAncestorOf(typing) || table.shapeCard()->isAncestorOf(typing));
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
constexpr const char* waitingHint = "Preparing the avatar. The cloth starts when it is ready.";
// After a change has paused the cloth (Session).
constexpr const char* pausedHint = "The change paused the cloth: press Space to play it again.";

QDockWidget* makeDock(const QString& title, QWidget* content, QMainWindow* window) {
    auto* dock = new QDockWidget(title, window);
    dock->setObjectName(title);
    dock->setWidget(content);
    dock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    return dock;
}

// What a point's card shows of its layer.
PointCard::Shown shownPoint(const Document& doc, OpRef<AddPoint> layer) {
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
ShapeCard::Shown shownShape(const Document& doc, OpId layer, session::RoundSize size, bool justDrawn) {
    const OpData& shape = doc.get(layer);
    const bool circle = std::holds_alternative<Circle>(shape);
    ShapeCard::Shown shown{.caption = QString::fromUtf8(label(shape)), .numbers = {}, .round = circle, .size = circle ? size : session::RoundSize::Radius, .justDrawn = justDrawn};
    for (const Field& field : fields(shape)) {
        const bool radius = circle && field.id == FieldId{0};
        const QString word = !radius || shown.size == session::RoundSize::Radius ? QString::fromUtf8(field.label).toLower()
                             : shown.size == session::RoundSize::Diameter       ? QString("diameter")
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
std::optional<TableView::PointMeasure> pointMeasure(const session::Session& session, const std::optional<session::Outcome::PointField>& what) {
    const Document& doc = session.document();
    if (!what || !doc.contains(what->layer) || !doc.contains(what->panel)) return std::nullopt;
    const Result& shapes = session.editor().shapes();
    const Pattern& shape = shapes[what->panel];
    const AddPoint& point = doc.get(what->layer);
    const CornerRef corner = what->layer.corner();
    const Pattern before = outlineBefore(doc, what->layer.id);
    if (!shape.contains(corner) || !before.contains(point.at.edge)) return std::nullopt;
    // The corner it is measured from: an end of its edge as the edge was before the point divided it.
    const Edge& edge = before.edge(point.at.edge);
    const CornerRef from = before.vertices[point.measured == AddPoint::Measured::FromEnd ? edge.end : edge.start].name;
    if (!shape.contains(from)) return std::nullopt;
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
    explicit Raised(bool& flag) : flag_(flag), was_(std::exchange(flag, true)) {}
    ~Raised() { flag_ = was_; }
    Raised(const Raised&) = delete;
    Raised& operator=(const Raised&) = delete;

private:
    bool& flag_;
    bool was_;
};

} // namespace

MainWindow::MainWindow(session::Threading threading, QWidget* parent) : QMainWindow(parent), session_(Document{}, threading) {
    showTitle("untitled");
#ifndef Q_OS_WIN
    // The largest picture alone: under Wayland the edge of a small one is shown in false colours.
    setWindowIcon(QIcon(":/icon/twintailor-256.png"));
#endif
    resize(1600, 940);
    setDockNestingEnabled(true);

    shelf_ = new Shelf(this);
    // As in Maya: the action row under the menu, the shelf under that, and the
    // toolbox at the left edge, outside the docks.
    shelf_->actionRow()->setWindowTitle("Actions");
    addToolBar(Qt::TopToolBarArea, shelf_->actionRow());
    addToolBarBreak(Qt::TopToolBarArea);
    QToolBar* top = addToolBar("Shelf");
    top->setObjectName("shelf");
    top->setMovable(false);
    top->addWidget(shelf_);
    shelf_->toolbox()->setWindowTitle("Tools");
    addToolBar(Qt::LeftToolBarArea, shelf_->toolbox());

    space_ = new SpaceView(this);
    table_ = new TableView(this);
    views_ = new QSplitter(Qt::Horizontal, this);
    views_->addWidget(space_);
    views_->addWidget(table_);
    views_->setChildrenCollapsible(false);
    views_->setStretchFactor(0, 1);
    views_->setStretchFactor(1, 1);
    views_->setSizes({1, 1});  // each view's own size hint would otherwise decide: half and half
    setCentralWidget(views_);

    outliner_ = new Outliner(this);
    parameters_ = new ParametersPanel(this);
    attributes_ = new AttributeEditor(this);
    QDockWidget* outlinerDock = makeDock("Outliner", outliner_, this);
    // A long list of parameters scrolls in its own dock rather than taking the Outliner's height.
    auto* parametersScroll = new QScrollArea(this);
    parametersScroll->setWidgetResizable(true);
    parametersScroll->setFrameShape(QFrame::NoFrame);
    parametersScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    parametersScroll->setWidget(parameters_);
    QDockWidget* parametersDock = makeDock("Parameters", parametersScroll, this);
    QDockWidget* attributesDock = makeDock("Attribute Editor", attributes_, this);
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
    for (const Section* section : attributes_->findChildren<Section*>()) widest = std::max(widest, section->content()->minimumSizeHint().width());
    const int scrollBar = parametersScroll->verticalScrollBar()->sizeHint().width();
    resizeDocks({outlinerDock, attributesDock}, {280 + uses + scrollBar, std::max(300, widest + scrollBar)}, Qt::Horizontal);
    docks_ = {outlinerDock, parametersDock, attributesDock};

    problemNote_ = new QLabel(this);
    problemNote_->setObjectName("problemNote");
    problemNote_->setWordWrap(true);
    problemNote_->setStyleSheet(QString("QLabel { color: %1; background: %2; border: 1px solid %1; border-radius: 5px; padding: 4px 7px; }")
                                    .arg(theme::error.name(), theme::header.name()));
    problemNote_->hide();

    help_ = new QLabel(this);
    help_->setObjectName("helpLine");
    // The help line gives way to the numbers beside it: cut at its own edge, not
    // painted over them; the whole of it is in its tooltip.
    help_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pointerAt_ = new QLabel(this);
    pointerAt_->setObjectName("pointerAt");
    pointerAt_->setStyleSheet(theme::textColour(theme::quiet));
    // For finding what is slow; not one of the docks a user needs, so not in Windows.
    developer_ = new DeveloperPanel(this);
    developerDock_ = makeDock("Developer", developer_, this);
    // Along the bottom: its chart of the steps is as long as the window is wide.
    addDockWidget(Qt::BottomDockWidgetArea, developerDock_);
    resizeDocks({developerDock_}, {320}, Qt::Vertical);
    developerDock_->hide();
    // The cloth is coloured only while the dock is shown.
    connect(developerDock_, &QDockWidget::visibilityChanged, this, [this](bool shown) {
        session_.setClothWatched(shown ? developer_->chosenWatch() : sim::Watched::Nothing);
        if (!shown) return;
        developerShownAt_.reset();  // at once, not at the next quarter second
        showDeveloper();
    });
    connect(developer_, &DeveloperPanel::watchChosen, this, [this](sim::Watched what) { session_.setClothWatched(what); });
    connect(developer_, &DeveloperPanel::resetAsked, this, [this] {
        frameTimes_.forget();
        developerShownAt_.reset();  // at once
        showDeveloper();
    });
    clock_.start();
    statusBar()->addWidget(help_, 1);
    preparing_ = new QProgressBar(this);
    preparing_->setObjectName("bodyProgress");
    preparing_->setRange(0, 100);
    preparing_->setFormat("Preparing the avatar  %p %");
    preparing_->setAlignment(Qt::AlignCenter);
    preparing_->setFixedWidth(280);
    // No higher than the words beside it: the status line, and with it the views, keep their size.
    preparing_->setFixedHeight(fontMetrics().height());
    preparing_->hide();
    statusBar()->addPermanentWidget(preparing_);
    statusBar()->addPermanentWidget(pointerAt_);
    statusBar()->setSizeGripEnabled(false);
    say(hintFor(Tool::Select));

    connectParts();
    buildMenus();
    timer_ = new QTimer(this);
    timer_->setTimerType(Qt::PreciseTimer);  // a tick late is a picture of the screen missed
    connect(timer_, &QTimer::timeout, this, &MainWindow::tick);
    timer_->start(session::FrameTimes::tickMilliseconds(screen()->refreshRate()));
    refresh();
    QCoreApplication::instance()->installEventFilter(this);
}

void MainWindow::showBody(bool shown) {
    session_.setBodyPresent(shown);
    outliner_->showBody(bodyNow());
    tick();
}

void MainWindow::showBodySeeThrough(bool seeThrough) {
    session_.setBodySeeThrough(seeThrough);
    if (seeThroughAction_) seeThroughAction_->setChecked(seeThrough);
    outliner_->showBody(bodyNow());
    tick();
}

void MainWindow::setGround(bool on) {
    session_.setGroundPresent(on);
    refresh();
    tick();
}

void MainWindow::chooseSetting(Outliner::Setting setting) {
    drafting_.handle(session_, session::SelectPanel{std::nullopt});
    settingChosen_ = setting;
    refresh();
}

std::optional<FabricId> MainWindow::chosenFabric() const {
    const FabricId* fabric = settingChosen_ ? std::get_if<FabricId>(&*settingChosen_) : nullptr;
    return fabric ? std::optional(*fabric) : std::nullopt;
}

void MainWindow::addFabric(const Fabric& fabric) {
    const auto added = session_.run(session::AddFabric{fabric});
    if (!added) {
        say(QString::fromStdString(added.error()), true);
        return;
    }
    chooseSetting(added->fabric);
    say("Select panels and choose the new one under Fabric.");
}

void MainWindow::showSpace() {
    if (!space_->isVisible()) return;
    // While an avatar is chosen: no gizmo and nothing marked, and the new body is solid.
    const bool choosing = choosing_.has_value();
    space_->show(session_, choosing ? Tool::Select : drafting_.tool,
                 {.selected = choosing ? std::nullopt : drafting_.selection.panel,
                  .others = choosing ? std::vector<PanelId>{} : drafting_.selection.others,
                  .body = session_.bodyPresent(),
                  .floorGrid = floorGridAction_->isChecked(),
                  .mesh = shelf_->mesh()->isChecked(),
                  .seams = choosing ? std::vector<SeamId>{} : drafting_.selection.seams,
                  .seeThroughBody = !choosing && session_.bodySeeThrough(),
                  .bodyWire = bodyWireAction_->isChecked(),
                  .markInstances = markInstancesAction_->isChecked(),
                  .measures = !choosing,
                  .spotsSoFar = choosing ? std::vector<SurfaceSpot>{} : drafting_.spotsSoFar(),
                  .litMeasurement = choosing ? std::nullopt : litMeasurement_,
                  .sewing = choosing ? std::nullopt : table_->sewingNow(),
                  .clothSpot = choosing ? std::nullopt : drafting_.clothSpot});
}

void MainWindow::setThreading(session::Threading threading) {
    session_.setThreading(threading);
    shelf_->simulate()->setChecked(false);
}

Outliner::Body MainWindow::bodyNow() const {
    const std::shared_ptr<const Avatar>& avatar = session_.document().avatar();
    return {.name = avatar ? QString::fromStdString(avatar->name) : QString(),
            .shown = session_.bodyPresent(),
            .ready = session_.bodyReady(),
            .seeThrough = session_.bodySeeThrough()};
}

void MainWindow::startPicking(OpId layer, ReferenceId reference) {
    picking_ = Picking{layer, reference};
    useTool(Tool::Select);
    refresh();
}

void MainWindow::select(std::optional<PanelId> panel) {
    if (panel && !session_.document().contains(*panel)) panel.reset();
    if (panel == drafting_.selection.panel && drafting_.selection.others.empty() && drafting_.selection.seams.empty() && drafting_.selection.edges.empty()) return;
    drafting_.handle(session_, session::SelectPanel{panel});
    refresh();
}

bool MainWindow::panelsAreSelected() const { return drafting_.selection.seams.empty() && drafting_.selection.edges.empty() && drafting_.selection.lines.empty(); }

void MainWindow::selectSeam(SeamId seam) {
    if (!session_.document().contains(seam) || drafting_.selection.seams == std::vector<SeamId>{seam}) return;
    drafting_.handle(session_, session::SelectSeams{{seam}});
    refresh();
}

void MainWindow::chooseMode(session::SelectionMode mode) {
    stopPicking();
    takeBackTheDrag();
    drafting_.handle(session_, session::ChooseMode{mode});
    shelf_->setTool(drafting_.tool);
    refresh();
    table_->setFocus();  // so that Delete and Escape reach it
    say(hintFor(mode, drafting_.selection.seams.size() == 1));
}

void MainWindow::setTicking(bool running) {
    if (running) timer_->start(session::FrameTimes::tickMilliseconds(screen()->refreshRate()));
    else timer_->stop();
}

int MainWindow::tickMilliseconds() const { return timer_->interval(); }

// Once for each picture of the screen the window is on now: it may have been
// moved to another screen, or the screen's rate changed, since the last tick.
void MainWindow::paceTicks() {
    const int every = session::FrameTimes::tickMilliseconds(screen()->refreshRate());
    if (timer_->isActive() && timer_->interval() != every) timer_->setInterval(every);
}

void MainWindow::tick() {
    if (failed_) return;
    QElapsedTimer took;
    took.start();
    const bool meshShown = shelf_->mesh()->isChecked();
    if (const std::optional<std::string> problem = session_.update(space_->isVisible() || meshShown)) say(QString::fromStdString(*problem), true);
    // A change, a cloth that went wrong or a Reset that was redone has stopped it: Play shows that.
    if (pausedByChange()) say({});
    else if (!session_.simulating()) shelf_->simulate()->setChecked(false);
    table_->setMesh(meshShown ? session_.mesh() : nullptr);
    table_->showClothSpot(drafting_.clothSpot);
    if (session_.bodyReady() && helpLine() == waitingHint) say(shelf_->simulate()->isChecked() ? playingHint : "");
    if (session_.editor().version() != shownVersion_) refresh();
    showSpace();
    space_->showTime(session_.clothShown() ? std::optional<double>(session_.cloth().time) : std::nullopt, session_.clothShown() && session_.cloth().sewing);
    showPreparing(session_.bodyProgress());
    outliner_->showBody(bodyNow());
    outliner_->showPanelStates(session_.hiddenPanels(), session_.inactivePanels(), session_.frozenPanels());
    outliner_->showSeamStates(session_.hiddenSeams());
    outliner_->showMeasurementStates(session_.hiddenMeasurements());
    // The menu's item is the eye on "Measurements": ticked while any is shown.
    const std::size_t measured = session_.document().measurements().size();
    measurementsAction_->setEnabled(measured > 0);
    measurementsAction_->setChecked(session_.hiddenMeasurements().size() < std::max<std::size_t>(measured, 1));
    showMeshCounts();
    attributes_->showOpenSeams(session_.cloth().open);
    if (autosave_)
        if (const std::optional<std::string> problem =
                autosave_->update(session_, static_cast<double>(clock_.nsecsElapsed()) / 1e9, title_.toStdString(), path_.toStdString()))
            say(QString::fromStdString(*problem), true);
    showUnsaved();  // the cloth moves without a change of the document
    frameTimes_.took(session::FrameTimes::Work::Tick, static_cast<double>(took.nsecsElapsed()) / 1e6);
    frameTimes_.stepped(session_.cloth().steps, session_.cloth().step, session_.cloth().cloth);
    showDeveloper();
    paceTicks();
}

void MainWindow::showPreparing(std::optional<double> done) {
    // Only what changes: it is called every frame.
    if (done) {
        const int percent = static_cast<int>(*done * 100.0);
        if (preparing_->value() != percent) preparing_->setValue(percent);
    }
    if (preparing_->isHidden() == done.has_value()) preparing_->setVisible(done.has_value());
}

void MainWindow::showDeveloper() {
    if (developerDock_->isHidden()) return;
    const double now = static_cast<double>(clock_.nsecsElapsed()) / 1e6;
    if (developerShownAt_ && now - *developerShownAt_ < 250.0) return;
    developerShownAt_ = now;
    std::optional<session::FrameTimes::Cloth> cloth;
    if (session_.clothShown()) {
        std::size_t particles = 0;
        for (const sim::PanelMesh& panel : session_.cloth().mesh->panels) particles += panel.points.size();
        cloth = session::FrameTimes::Cloth{.stepMilliseconds = session_.cloth().step.whole(),
                                           .particles = particles,
                                           .running = session_.simulating(),
                                           .sewing = session_.cloth().sewing};
    }
    developer_->showTimes(frameTimes_, cloth);
    const session::ClothNews& news = session_.cloth();
    developer_->showScale(news.watching, sim::topOf(news.watching, news.watched));
}

// What the selected panels' cloth came to. Worked out again only when a new
// mesh was made or other panels were chosen, not every frame.
void MainWindow::showMeshCounts() {
    const session::Drafting::Selection& chosen = drafting_.selection;
    if (session_.meshesMade() == countedMesh_ && chosen.panel == countedPanel_ && chosen.others == countedOthers_) return;
    countedMesh_ = session_.meshesMade();
    countedPanel_ = chosen.panel;
    countedOthers_ = chosen.others;
    AttributeEditor::MeshCounts counts;
    const sim::ClothMesh& mesh = *session_.mesh();
    for (const sim::PanelMesh& panel : mesh.panels) {
        if (!chosen.has(panel.panel)) continue;
        counts.particles += panel.points.size();
        counts.triangles += panel.triangles.size();
        ++counts.panels;
    }
    for (const sim::Stitch& stitch : mesh.stitches) counts.stitches += chosen.has(mesh.panels[stitch.panelA].panel) || chosen.has(mesh.panels[stitch.panelB].panel);
    attributes_->showMesh(counts.panels > 0 ? std::optional(counts) : std::nullopt);
}

bool MainWindow::answer(const std::expected<void, std::string>& done, ValueField* field, const QElapsedTimer* since) {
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
    if (helpLine() != pausedHint) say({});  // a drag's next step leaves that said
    refresh();
    if (since) frameTimes_.took(session::FrameTimes::Work::Change, static_cast<double>(since->nsecsElapsed()) / 1e6);
    return true;
}

void MainWindow::refresh() {
    const Raised showing(refreshing_);
    const Document& doc = session_.document();
    if (!gesturing_) closeTypingIfOver();  // (a gesture that took the length away opens the bar again on another)
    // The point's card shows its point as it is, moved under it by a drag or an undo; what is being typed on it stays as typed.
    if (const auto& point = table_->pointCard()->what(); point && doc.contains(point->layer) && !settingPoint_) table_->pointCard()->showNumbers(shownPoint(doc, point->layer));
    table_->showPointMeasure(pointMeasure(session_, table_->pointCard()->what()));
    const Result& shapes = session_.editor().shapes();
    // Undo or redo of another avatar ends the cloth, or brings back the one that hung on it: it stands still then.
    if (doc.avatar() != shownAvatar_) {
        shownAvatar_ = doc.avatar();
        shelf_->simulate()->setChecked(false);
    }
    std::optional<PanelId>& selected = drafting_.selection.panel;
    if (selected && !doc.contains(*selected)) drafting_.forget(doc);
    std::vector<SeamId>& seams = drafting_.selection.seams;
    std::erase_if(seams, [&](SeamId seam) { return !doc.contains(seam); });
    std::erase_if(drafting_.selection.edges, [&](const PanelEdge& edge) { return !doc.contains(edge.panel); });
    std::erase_if(drafting_.selection.corners, [&](const session::PanelCorner& corner) { return !doc.contains(corner.panel); });
    if (!drafting_.selection.panels().empty() || !seams.empty() || !drafting_.selection.corners.empty() || !drafting_.selection.edges.empty()) settingChosen_.reset();
    if (const std::optional<FabricId> fabric = chosenFabric(); fabric && !doc.contains(*fabric)) settingChosen_.reset();
    shelf_->setMode(drafting_.mode());
    outliner_->show(doc, shapes, selected, drafting_.selection.others, bodyNow(), seams, settingChosen_);
    exportAction_->setEnabled(session_.hasGarment());
    for (QAction* onPanel : {shelf_->instance(), shelf_->mirroredInstance(), shelf_->bake(), shelf_->placeFromTable()}) onPanel->setEnabled(selected.has_value());
    const std::vector<PanelId> chosen = drafting_.selection.panels();
    shelf_->resetSelected()->setEnabled(!chosen.empty());
    shelf_->sewAsSource()->setEnabled(std::ranges::any_of(chosen, [&](PanelId panel) { return doc.contains(panel) && doc.instanceOf(panel); }));
    // Each selected panel is mirrored at the end, where it can be split.
    const auto mirroredLast = [&](PanelId panel) {
        return doc.contains(panel) && std::ranges::any_of(doc.operations(panel), [&](OpId op) {
                   const Mirror* mirror = std::get_if<Mirror>(&doc.get(op));
                   return mirror && mirror->appliedLast && doc.enabled(op);
               });
    };
    shelf_->splitAtMirror()->setEnabled(!chosen.empty() && std::ranges::all_of(chosen, mirroredLast));
    parameters_->show(doc, shapes);
    // Looking back only at a step of the selected panel.
    if (viewUntil_ && (!selected || !doc.contains(*viewUntil_) || !(doc.panelOf(*viewUntil_) == *selected))) viewUntil_.reset();
    showAllSteps_->setEnabled(viewUntil_.has_value());
    if (viewUntil_) past_ = evaluateUpTo(doc, *viewUntil_);
    std::optional<AttributeEditor::Settings> settings;
    if (settingChosen_ && std::holds_alternative<Outliner::Simulation>(*settingChosen_)) settings = AttributeEditor::SimulationNow{.ground = session_.groundPresent()};
    if (const std::optional<FabricId> fabric = chosenFabric()) settings = doc.get(*fabric);
    attributes_->show(doc, shapes, selected, viewUntil_, seams, settings, drafting_.selection.others);
    table_->show(doc, viewUntil_ ? past_ : shapes, selected, drafting_.selection.corners, drafting_.tool, drafting_.selection.others, seams, drafting_.mode(),
                 drafting_.selection.edges, drafting_.selection.lines, session_.inactivePanels(), session_.frozenPanels());
    lightPointedLayer();
    showSpace();
    // A layer's reference being chosen: offer what that layer could use.
    if (picking_ && (!doc.contains(picking_->operation))) picking_.reset();
    std::optional<TableView::Choice> choice;
    if (picking_) {
        const std::vector<ReferenceField> uses = references(doc.get(picking_->operation));
        if (picking_->reference.index < uses.size() && !std::holds_alternative<PanelId>(uses[picking_->reference.index].value)) {
            const Reference& slot = uses[picking_->reference.index].value;
            const auto kind = std::holds_alternative<EdgeRef>(slot)     ? TableView::Choice::Kind::Edge
                              : std::holds_alternative<CornerRef>(slot) ? TableView::Choice::Kind::Corner
                                                                        : TableView::Choice::Kind::Line;
            choice = TableView::Choice{doc.panelOf(picking_->operation), kind, outlineBefore(doc, picking_->operation)};
            const std::size_t offered = kind == TableView::Choice::Kind::Edge     ? choice->candidates.edges.size()
                                        : kind == TableView::Choice::Kind::Corner ? choice->candidates.vertices.size() + choice->candidates.points.size()
                                                                                  : choice->candidates.lines.size();
            const char* what = kind == TableView::Choice::Kind::Edge ? "an edge" : kind == TableView::Choice::Kind::Corner ? "a corner" : "a line";
            if (offered == 0)
                say(kind == TableView::Choice::Kind::Line ? "This panel has no line to choose yet. Draw one with the Line tool first. Esc cancels."
                                                          : "There is nothing to choose on this panel at this point. Esc cancels.",
                    true);
            else
                say(QString("Click ") + what + " on the highlighted panel. Esc cancels.");
        } else {
            picking_.reset();
        }
    }
    table_->choose(choice);
    if (choice) table_->setFocus();  // so Esc reaches it
    shelf_->undo()->setEnabled(session_.editor().canUndo() || table_->sewing());
    shelf_->redo()->setEnabled(session_.editor().canRedo());
    if (seeThroughAction_) seeThroughAction_->setChecked(session_.bodySeeThrough());
    showUnsaved();
    if (pausedByChange()) say({});  // after a change that had nothing else to say, as undo
    shownVersion_ = session_.editor().version();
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
    const bool placesInSpace = std::holds_alternative<session::MoveInSpace>(gesture) || std::holds_alternative<session::TurnInSpace>(gesture);
    const bool changesNothing = std::holds_alternative<session::SelectPanel>(gesture) || std::holds_alternative<session::SelectPanels>(gesture) ||
                                std::holds_alternative<session::SelectEdges>(gesture) || std::holds_alternative<session::SelectSeams>(gesture) ||
                                std::holds_alternative<session::CopySelection>(gesture);
    if (viewUntil_ && !changesNothing && !placesInSpace) {
        table_->cancel();
        say("Showing an earlier step: press Escape to show all steps and change the pattern again.", true);
        return;
    }
    const Raised handling(gesturing_);
    const bool lengthGesture = std::holds_alternative<session::EditLength>(gesture) || std::holds_alternative<session::EditLineLength>(gesture) ||
                               std::holds_alternative<session::UseShapeLength>(gesture);
    QElapsedTimer took;  // a drag's every step is a change, shown again in every dock
    took.start();
    const bool played = session_.simulating();
    const session::Outcome done = drafting_.handle(session_, gesture);
    if (std::holds_alternative<session::PastePanel>(gesture) && done.refused) table_->cancel();  // nothing to carry
    if (!done.notice.empty()) say(QString::fromStdString(done.notice), done.refused);
    // A drag's next step leaves the words of the last; not why the drag was refused, which stay till it ends.
    else if ((std::holds_alternative<session::MoveCorner>(gesture) || std::holds_alternative<session::MovePanel>(gesture)) && helpLine() != pausedHint &&
             !problemNote_->isVisible())
        say({});
    // What can be done with the seam just chosen.
    if (std::holds_alternative<session::SelectSeams>(gesture) && drafting_.mode() == session::SelectionMode::Seam && done.notice.empty() && helpLine() != pausedHint)
        say(hintFor(drafting_.mode(), drafting_.selection.seams.size() == 1));
    shelf_->setTool(drafting_.tool);  // a drawing tool that has done its work is back to Select
    refresh();
    frameTimes_.took(session::FrameTimes::Work::Change, static_cast<double>(took.nsecsElapsed()) / 1e6);
    if (done.openLayer) attributes_->openLayer(*done.openLayer);
    // Refused on the table: the words by the edge, corner or line it is about, or by the pointer, where the person is looking.
    if (done.refused && !done.notice.empty() && sender() == table_) {
        const std::optional<QPointF> about = done.refusedAt ? table_->placeOf(*done.refusedAt) : std::nullopt;
        noteProblem(QString::fromStdString(done.notice), *table_, about.value_or(table_->pointer()).toPoint());
    }
    if (done.typeLength) {
        // The length is a field of a layer, but it is typed on the table, where the edge is: the
        // Attribute Editor is the back end of this, not the way to work.
        // A length that is a parameter alone is typed as the parameter: what it holds is shown.
        const session::Outcome::LengthField& wanted = *done.typeLength;
        const Field field = fields(session_.document().get(wanted.operation))[wanted.field.index];
        const Expr value = wanted.parameter ? session_.document().get(*wanted.parameter).value : field.value;
        lengthText_ = fieldText(value, field.unit, session_.document());
        table_->typeLength(wanted, lengthText_);
        const QString paused = played && !session_.simulating() ? QString(" ") + pausedHint : QString();
        if (done.notice.empty()) say(lengthStatus(wanted) + paused);  // a refusal's words stay
    } else if (done.nameLength) {
        // The length was named in the typing edit: its name is asked for, and what is answered is part of it.
        table_->nameLength(*done.nameLength);
        say(QString::fromStdString("Type a name for this length and press Enter, or Esc to keep " + done.nameLength->name + "."));
    } else if (done.setPleats) {
        // The pleats were added in the typing edit: what is set on their card is part of it.
        const Pleats& pleats = session_.document().get(done.setPleats->layer);
        const auto text = [&](const Expr& value, Unit unit) { return fieldText(value, unit, session_.document()); };
        table_->openPleats(*done.setPleats, {.count = text(pleats.count, Unit::None),
                                             .depth = text(pleats.depth, Unit::Length),
                                             .hipDown = text(pleats.hipDown, Unit::Length),
                                             .hipWidth = text(pleats.hipWidth, Unit::Length),
                                             .stitchedDown = text(pleats.stitchedDown, Unit::Length),
                                             .angle = text(pleats.angle, Unit::Angle),
                                             .hold = text(pleats.hold, Unit::Fraction),
                                             .opens = text(pleats.opens, Unit::Angle),
                                             .kind = pleats.kind});
    } else if (done.setDart) {
        // The dart was added in the typing edit, or what is set on its card is one: all of it is one undo step.
        const Dart& dart = session_.document().get(done.setDart->layer);
        const auto text = [&](const Expr& value, Unit unit = Unit::Length) { return fieldText(value, unit, session_.document()); };
        const bool inside = asNumber(dart.fromEdge) != 0.0;  // a formula too: only a plain 0 is a dart into the edge
        table_->openDart(*done.setDart, {.width = text(dart.width),
                                         .height = text(dart.height),
                                         .depth = text(dart.depth),
                                         .bow = text(dart.bow),
                                         .legs = dart.legs,
                                         .fromEdge = inside ? std::optional(text(dart.fromEdge)) : std::nullopt,
                                         .tail = inside ? std::optional(text(dart.tail)) : std::nullopt,
                                         .lean = inside ? std::optional(text(dart.lean, Unit::Angle)) : std::nullopt});
    } else if (done.setCrease) {
        // A crease the gesture made is in the typing edit: what is set on its card is one undo step with it.
        const Crease& crease = session_.document().get(done.setCrease->layer);
        const auto text = [&](const Expr& value, Unit unit) { return fieldText(value, unit, session_.document()); };
        table_->openCrease(*done.setCrease, {.angle = text(crease.angle, Unit::Angle), .hold = text(crease.hold, Unit::Fraction), .opens = text(crease.opens, Unit::Angle)});
    } else if (done.setShape) {
        // The panel was drawn in the typing edit: what is set on its card is one undo step with it. A ring hangs
        // down from where it was placed.
        const bool ring = std::holds_alternative<RingSector>(session_.document().get(done.setShape->layer));
        const bool justDrawn = !std::holds_alternative<session::EditShape>(gesture);
        table_->openShape(*done.setShape, shownShape(session_.document(), done.setShape->layer, session::RoundSize::Radius, justDrawn), ring);
    } else if (done.setPoint) {
        // What is set on the point's card is one typing edit.
        table_->openPoint(*done.setPoint, shownPoint(session_.document(), done.setPoint->layer));
        table_->showPointMeasure(pointMeasure(session_, table_->pointCard()->what()));
    } else if (done.setCorner) {
        // What is typed on the corner's card is one typing edit.
        table_->openCorner(*done.setCorner);
    } else if ((lengthGesture && !table_->lengthEditor()) || std::holds_alternative<session::NameLength>(gesture) || std::holds_alternative<session::PleatEdge>(gesture) ||
               std::holds_alternative<session::AddDartOn>(gesture) || std::holds_alternative<session::FoldAt>(gesture) || std::holds_alternative<session::EditCrease>(gesture) ||
               std::holds_alternative<session::DrawRect>(gesture) || std::holds_alternative<session::DrawCircle>(gesture) || std::holds_alternative<session::DrawRing>(gesture)) {
        drafting_.commitTyping(session_);  // nothing to type, name or set: the gesture was refused, or has nothing to say
    }
    gesturing_ = false;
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
    drafting_.handle(session_, session::CancelDrag{});
    if (pulled_) session_.cancel(*pulled_);  // pulling the cloth is an edit of the window's own
    if (numberDragged_) session_.cancel(*numberDragged_);  // and so is turning a grain
    table_->cancel();
    space_->cancel();
}

void MainWindow::useTool(Tool tool) {
    takeBackTheDrag();
    drafting_.use(tool);
    shelf_->setTool(tool);
    refresh();
}

void MainWindow::stopPicking() {
    if (!picking_) return;
    picking_.reset();
    table_->choose(std::nullopt);
}

bool MainWindow::pausedByChange() const { return shelf_->simulate()->isChecked() && !session_.simulating() && session_.clothShown(); }

void MainWindow::noteProblem(const QString& why, const QWidget& over, QPoint at) {
    if (why.isEmpty() || !over.isVisible()) return;
    problemNote_->setText(why);
    problemNote_->setFixedWidth(std::min(problemNote_->fontMetrics().horizontalAdvance(why) + 20, 360));
    problemNote_->adjustSize();
    // Below and right of the place, kept inside the window.
    QPoint place = over.mapTo(this, at) + QPoint(12, 14);
    place.setX(std::clamp(place.x(), 0, std::max(0, width() - problemNote_->width())));
    if (place.y() + problemNote_->height() > height()) place.setY(over.mapTo(this, at).y() - problemNote_->height() - 6);
    place.setY(std::clamp(place.y(), 0, std::max(0, height() - problemNote_->height())));
    problemNote_->move(place);
    problemNote_->raise();
    problemNote_->show();
}

void MainWindow::lightPointedLayer() {
    const Document& doc = session_.document();
    if (!layerPointed_ || !doc.contains(*layerPointed_)) {
        table_->lightLayer({});
        return;
    }
    table_->lightLayer(session::litBy(doc, viewUntil_ ? past_ : session_.editor().shapes(), *layerPointed_));
}

void MainWindow::say(const QString& words, bool problem) {
    problemNote_->hide();  // what was refused before is said no more
    QString line = words;
    if (pausedByChange()) {
        shelf_->simulate()->setChecked(false);
        line = words.isEmpty() ? QString(pausedHint) : words + " " + pausedHint;
    }
    if (problem) ++problemsSaid_;
    help_->setText(line);
    help_->setToolTip(line);
    help_->setStyleSheet(theme::textColour(problem ? theme::error : theme::text));
}

QString MainWindow::helpLine() const { return help_->text(); }

QDockWidget* MainWindow::dock(const QString& name) const {
    for (QDockWidget* d : docks_)
        if (d->windowTitle() == name) return d;
    return nullptr;
}

void MainWindow::setViewLayout(ViewLayout layout) {
    layout_ = layout;
    shelf_->layout(layout)->setChecked(true);
    views_->setOrientation(layout == ViewLayout::Stacked ? Qt::Vertical : Qt::Horizontal);
    space_->setVisible(layout != ViewLayout::TableOnly);
    table_->setVisible(layout != ViewLayout::SpaceOnly);
    if (layout == ViewLayout::SideBySide || layout == ViewLayout::Stacked) views_->setSizes({1, 1});  // shared in half again
}

//----------------------------------------------------------------------------
// What each part of the window reports, and what that changes.

void MainWindow::connectParts() {
    // ---- What the user did, and what it changes ----
    connect(shelf_, &Shelf::toolChosen, this, [this](Tool tool) {
        stopPicking();
        // Said first: the table may say more as it takes the tool (Sew several opens a selected seam).
        const bool picking = tool == Tool::Select && drafting_.mode() != session::SelectionMode::Panel;
        say(picking ? QString(hintFor(drafting_.mode())) : QString(nameOf(tool)) + ": " + hintFor(tool));
        useTool(tool);
        // Edges selected: the tool does its work on them at once.
        if (const std::optional<session::Gesture> act = drafting_.onSelectedEdges(session_.editor().shapes())) on(*act);
    });
    connect(shelf_, &Shelf::modeChosen, this, [this](session::SelectionMode mode) { on(session::ChooseMode{mode}); });
    // Undo and redo: what was half done is dropped, and what is shown follows.
    const auto stepped = [this](bool moved) {
        if (!moved) return;
        stopPicking();
        drafting_.forget(session_.document());
        table_->cancel();
        refresh();
    };
    const auto step = [this, stepped](bool (session::Session::*which)(), const QString& what) {
        bool moved = false;
        try {
            moved = (session_.*which)();
        } catch (const std::bad_alloc&) {  // nothing is changed (Editor)
            say("There is not enough memory to " + what + ", so nothing was changed. Close other programs and try again.", true);
        }
        stepped(moved);
    };
    // Edges chosen with a Sew tool are taken back first, one by one.
    connect(shelf_->undo(), &QAction::triggered, this, [this, step] {
        if (!table_->takeBack()) step(&session::Session::undo, "undo");
    });
    connect(shelf_->redo(), &QAction::triggered, this, [step] { step(&session::Session::redo, "redo"); });
    connect(shelf_->simulate(), &QAction::toggled, this, [this](bool on) {
        const bool followed = session_.simulating() == on;  // the button follows the session: the words are not for a hand that paused it
        session_.simulate(on);
        // What a drag on the cloth does changes with Play and Pause.
        if (on && session_.bodyProblem()) say(QString::fromStdString(*session_.bodyProblem()), true);
        else if (on) say(session_.bodyReady() ? playingHint : waitingHint);
        else if (!followed && session_.clothShown()) say("Paused: in 3D, Select (Q) selects and Move (W) moves the selected panel, drape and all. H hides the selected panels.");
        else if (helpLine() == playingHint || helpLine() == waitingHint) say({});  // reset, or another garment: no cloth to drag
    });
    connect(shelf_->reset(), &QAction::triggered, this, [this] {
        if (session_.run(session::ResetCloth{})) say("The cloth is reset. Undo (Ctrl+Z) brings it back as it hung.");
        shelf_->simulate()->setChecked(false);
    });
    connect(shelf_->resetSelected(), &QAction::triggered, this, [this] {
        if (session_.run(session::ResetCloth{.panels = selectedPanels()})) {
            say("The cloth of the selected panels is reset; the others keep their drape. Undo (Ctrl+Z) brings it back as it hung.");
            shelf_->simulate()->setChecked(false);
        } else {
            say("The selected panels have no cloth to reset. Simulate first, or select a panel that is draped.", true);
        }
    });
    connect(shelf_, &Shelf::layoutChosen, this, &MainWindow::setViewLayout);
    connect(outliner_, &Outliner::settingChosen, this, &MainWindow::chooseSetting);
    connect(attributes_, &AttributeEditor::groundChosen, this, &MainWindow::setGround);
    connect(attributes_, &AttributeEditor::fabricTyped, this, [this](FabricNumber::Of number, const QString& text) {
        onceShown([this, number, text, fabric = chosenFabric()] {
            ValueField* field = attributes_->fabricField(number);
            if (!fabric || !session_.document().contains(*fabric)) return;
            if (const std::optional<Expr> value = read(text, field->unit(), field)) answer(session_.run(session::SetFabricNumber{*fabric, number, *asNumber(*value)}), field);
        });
    });
    connect(attributes_, &AttributeEditor::fabricDragged, this, [this](FabricNumber::Of number, double value, session::DragPhase phase) {
        if (const std::optional<FabricId> fabric = chosenFabric()) dragField(phase, session::SetFabricNumber{*fabric, number, value});  // the field holds a pull to its limits
    });
    connect(attributes_, &AttributeEditor::coloursChosen, this, [this](FabricColour front, std::optional<FabricColour> back) {
        if (const std::optional<FabricId> fabric = chosenFabric()) answer(session_.run(session::ColourFabric{*fabric, front, back}));
    });
    connect(attributes_, &AttributeEditor::coloursMoved, this, [this](FabricColour front, std::optional<FabricColour> back) {
        const std::optional<FabricId> fabric = chosenFabric();
        if (!fabric) return;
        if (!coloured_ || !session_.editing(*coloured_)) coloured_ = session_.begin();
        answer(session_.preview(*coloured_, session::ColourFabric{*fabric, front, back}));
    });
    connect(attributes_, &AttributeEditor::colourPicked, this, [this](bool kept) {
        if (!coloured_) return;
        if (kept) session_.commit(*coloured_);
        else session_.cancel(*coloured_);
        coloured_.reset();
        refresh();
    });
    connect(outliner_, &Outliner::fabricAdded, this, &MainWindow::addFabric);
    connect(outliner_, &Outliner::fabricCopyRequested, this, [this](FabricId fabric) {
        if (session_.document().contains(fabric)) addFabric(Fabric(session_.document().get(fabric)));
    });
    connect(outliner_, &Outliner::fabricRenamed, this, [this](FabricId fabric, const QString& name) {
        if (!session_.document().contains(fabric)) return;
        const std::string wanted = name.trimmed().toStdString();
        if (wanted != session_.document().get(fabric).name) answer(session_.run(session::RenameFabric{fabric, wanted}));
        else refresh();  // without the spaces round it
    });
    connect(outliner_, &Outliner::fabricDeleteRequested, this, [this](FabricId fabric) {
        if (session_.document().contains(fabric)) answer(session_.run(session::RemoveFabric{fabric}));
    });
    connect(outliner_, &Outliner::panelChosen, this, [this](PanelId panel) { select(panel); });
    connect(outliner_, &Outliner::panelsPicked, this, [this](const std::vector<PanelId>& panels, session::Pick how) {
        drafting_.handle(session_, session::SelectPanels{panels, panelsAreSelected() ? how : session::Pick::Replace});
        refresh();
    });
    connect(outliner_, &Outliner::seamChosen, this, [this](SeamId seam) { selectSeam(seam); });
    connect(table_, &TableView::gestured, this, &MainWindow::on);
    // While an avatar is chosen the 3D view only turns: nothing done in it changes anything.
    // A click with Shift or Ctrl on nothing leaves the selection as it was.
    connect(space_, &SpaceView::panelClicked, this, [this](std::optional<PanelId> panel, session::Pick how) {
        if (choosing_) return;
        if (how == session::Pick::Replace) {
            select(panel);
            return;
        }
        if (!panel) return;
        drafting_.handle(session_, session::SelectPanel{panel, panelsAreSelected() ? how : session::Pick::Replace});
        refresh();
    });
    connect(space_, &SpaceView::gestured, this, [this](const session::Gesture& gesture) {
        if (!choosing_) on(gesture);
    });
    connect(space_, &SpaceView::keyed, this, [this](QKeyCombination pressed) {
        if (choosing_) {
            if (pressed == QKeyCombination(Qt::Key_Escape)) stopChoosing();
            return;
        }
        if (pressed == QKeyCombination(Qt::Key_Escape) && session::measuring(drafting_.tool)) {
            if (drafting_.spotsSoFar().empty()) {
                useTool(Tool::Select);
            } else {  // the spots clicked for a tape are given up first
                takeBackTheDrag();
                refresh();
                say(hintFor(drafting_.tool));
            }
            return;
        }
        if (editInSpace(pressed)) return;
        // Keys typed while the 3D view's own window has the focus do not reach
        // the window's shortcuts by themselves.
        const QKeySequence typed(pressed);
        for (QAction* action : findChildren<QAction*>())
            if (action->isEnabled() && action->shortcuts().contains(typed)) {
                action->trigger();
                return;
            }
    });
    connect(space_, &SpaceView::hinted, this, [this](const QString& next) {
        if (!choosing_) say(next);
    });
    connect(space_, &SpaceView::clothPulled, this, [this](PanelId panel, std::uint32_t point, Vec3 to, session::DragPhase phase) {
        // Pulling the cloth by hand changes nothing in the document, only the drape: one undo step.
        if (choosing_ || !session_.document().contains(panel)) return;
        if (phase == session::DragPhase::Begin) pulled_ = session_.begin();
        if (!pulled_) return;
        if (phase == session::DragPhase::End) session_.commit(*pulled_);
        else if (session_.preview(*pulled_, session::PullCloth{panel, point, to}) && phase == session::DragPhase::Begin) refresh();  // there is something to undo
    });
    connect(space_, &SpaceView::clothPressed, this, [this](const render::ClothHit& hit) {
        // The spot keeps its dot through the pull or click that follows; the next frame shows it in both views.
        if (choosing_) return;
        if (const std::optional<Vec2> flat = render::flatOf(session_.shownMesh(), hit)) drafting_.clothSpot = session::ClothSpot{hit.panel, *flat};
    });
    connect(table_, &TableView::told, this, [this](const QString& why) {
        say(why, true);
        noteProblem(why, *table_, table_->pointer().toPoint());
    });
    // Not at once: it may come out of the middle of showing something, whose words it is to follow.
    connect(space_, &SpaceView::told, this, [this](const QString& why) { say(why, true); }, Qt::QueuedConnection);
    connect(table_, &TableView::hinted, this, [this](const QString& next) {
        say(next);
        shelf_->undo()->setEnabled(session_.editor().canUndo() || table_->sewing());  // undo takes chosen edges back
    });
    connect(attributes_, &AttributeEditor::referenceClicked, this, [this](OpId layer, ReferenceId reference) { startPicking(layer, reference); });
    connect(attributes_, &AttributeEditor::operationOffered, this, [this](PanelId panel, session::Offer offer) {
        if (!session_.document().contains(panel)) return;
        // Added as it starts; one that still needs an edge, corner or line shows a problem until it is chosen.
        const auto added = session_.run(session::AddLayer{panel, offer});
        if (!answer(added)) return;
        attributes_->openLayer(added->operation);
        if (added->toChoose) startPicking(added->operation, *added->toChoose);
        if (session_.document().operations(panel).size() == 1) table_->fit();  // a new shape: show it
    });
    connect(table_, &TableView::referencePicked, this, [this](const Reference& reference) {
        const std::optional<Picking> was = picking_;
        stopPicking();
        if (was) answer(session_.run(session::SetReference{was->operation, was->reference, reference}));
    });
    connect(table_, &TableView::choosingDropped, this, [this] {
        stopPicking();
        say({});
    });
    connect(table_, &TableView::pointerAt, this, [this](Vec2 at) {
        pointerAt_->setText(QString::fromStdString("x " + formatValue(at.x, Unit::Length) + "   y " + formatValue(at.y, Unit::Length)));
    });
    connect(table_, &TableView::sewingChanged, this, [this] { showSpace(); });  // the 3D view shows the seam being sewn
    connect(table_, &TableView::painted, this, [this](double milliseconds) {
        frameTimes_.shown(session::FrameTimes::View::Table, static_cast<double>(clock_.nsecsElapsed()) / 1e6);
        frameTimes_.took(session::FrameTimes::Work::TablePainting, milliseconds);
    });
    connect(space_, &SpaceView::drawn, this, [this](double milliseconds) {
        frameTimes_.shown(session::FrameTimes::View::Space, static_cast<double>(clock_.nsecsElapsed()) / 1e6);
        frameTimes_.took(session::FrameTimes::Work::SpaceDrawing, milliseconds);
    });

    connect(parameters_, &ParametersPanel::valueTyped, this, [this](Param parameter, const QString& text) {
        onceShown([this, parameter, text] {
            if (!session_.document().contains(parameter)) return;
            ValueField* field = parameters_->field(parameter);
            if (const std::optional<Expr> value = read(text, session_.document().get(parameter).unit, field))
                answer(session_.run(session::SetField{parameter, *value}), field);
        });
    });
    connect(parameters_, &ParametersPanel::addRequested, this, [this](Unit unit) {
        answer(session_.run(session::AddParameter{.value = unit == Unit::Fraction ? Expr(0.5) : Expr(10_cm), .unit = unit}));
    });
    connect(parameters_, &ParametersPanel::duplicateRequested, this, [this](Param parameter) {
        if (session_.document().contains(parameter)) answer(session_.run(session::AddParameter{.copyOf = parameter}));
    });
    connect(parameters_, &ParametersPanel::measurementRenamed, this, [this](MeasurementId measurement, const QString& name) {
        onceShown([this, measurement, wanted = name.toStdString()] {
            if (session_.document().contains(measurement)) answer(session_.run(session::RenameMeasurement{measurement, wanted}));
        });
    });
    connect(parameters_, &ParametersPanel::measurementEased, this, [this](MeasurementId measurement, const QString& text) {
        onceShown([this, measurement, text] {
            if (!session_.document().contains(measurement)) return;
            // Nothing, a number of cm, or a share.
            double amount = 0.0;
            bool inPercent = false;
            if (!text.isEmpty()) {
                inPercent = text.contains('%');  // a share has its sign; anything else is cm
                const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), inPercent ? Unit::Fraction : Unit::Length, session_.document());
                const std::optional<double> number = std::holds_alternative<Expr>(parsed) ? asNumber(std::get<Expr>(parsed)) : std::nullopt;
                if (!number) {
                    say("The ease is a number of cm or a share: 2 cm, -3 %. Type one, or nothing.", true);
                    return;
                }
                amount = inPercent ? std::round(*number * 1e8) / 1e6 : *number;  // a share is typed as a fraction of one: -0.03 is -3 %
            }
            answer(session_.run(session::EaseMeasurement{measurement, amount, inPercent}));
        });
    });
    connect(parameters_, &ParametersPanel::lieChosen, this, [this](MeasurementId measurement, TapeLie lie) {
        const Document& doc = session_.document();
        if (!doc.contains(measurement) || !doc.get(measurement).placed() || doc.get(measurement).lie == lie) return;
        answer(session_.run(session::PlaceMeasurement{measurement, doc.get(measurement).spots, lie}));
    });
    connect(parameters_, &ParametersPanel::placeRequested, this, [this](MeasurementId measurement) { on(session::PlaceAgain{measurement}); });
    connect(parameters_, &ParametersPanel::measurementRemoved, this, [this](MeasurementId measurement) {
        if (session_.document().contains(measurement)) answer(session_.run(session::RemoveMeasurement{measurement}));
    });
    connect(parameters_, &ParametersPanel::measurementPointed, this, [this](std::optional<MeasurementId> measurement) {
        litMeasurement_ = measurement;
        showSpace();
    });

    // Dragging a number: the same changes as typing it, one undo step per drag.
    connect(parameters_, &ParametersPanel::valueDragged, this, [this](Param parameter, double value, session::DragPhase phase) {
        if (session_.document().contains(parameter)) dragField(phase, session::SetField{parameter, Expr(value)});
    });
    connect(attributes_, &AttributeEditor::fieldDragged, this, [this](OpId layer, FieldId id, double value, session::DragPhase phase) {
        if (session_.document().contains(layer)) dragField(phase, session::SetField{.field = session::OperationField{layer, id}, .value = Expr(value), .pulled = true});
    });
    connect(attributes_, &AttributeEditor::placeDragged, this, [this](session::PanelField place, double value, session::DragPhase phase) {
        if (session_.document().contains(place.panel)) dragField(phase, session::SetField{place, Expr(value)});
    });
    connect(parameters_, &ParametersPanel::renamed, this, [this](Param parameter, const QString& name) {
        onceShown([this, parameter, wanted = name.toStdString()] {
            if (!session_.document().contains(parameter) || wanted == session_.document().get(parameter).name) return;
            QLineEdit* field = parameters_->nameField(parameter);
            const auto renamed = session_.run(session::RenameParameter{parameter, wanted});
            if (renamed) {
                answer(renamed);
                return;
            }
            say(QString::fromStdString(renamed.error()), true);
            if (field) field->setText(QString::fromStdString(session_.document().get(parameter).name));
        });
    });
    connect(parameters_, &ParametersPanel::removeRequested, this, [this](Param parameter) {
        if (session_.document().contains(parameter)) answer(session_.run(session::RemoveParameter{parameter}));
    });
    connect(outliner_, &Outliner::renamed, this, [this](PanelId panel, const QString& name) {
        if (!session_.document().contains(panel)) return;
        const std::string wanted = name.trimmed().toStdString();
        if (wanted == session_.document().get(panel).name) return;
        const auto renamed = session_.run(session::RenamePanel{panel, wanted});
        if (renamed) {
            answer(renamed);
            return;
        }
        say(QString::fromStdString(renamed.error()), true);
        refresh();  // shows the old name again
    });
    connect(attributes_, &AttributeEditor::layerSwitched, this, [this](OpId layer, bool on) { answer(session_.run(session::SwitchLayer{layer, on})); });
    connect(attributes_, &AttributeEditor::layerRenamed, this, [this](OpId layer, const QString& name) {
        onceShown([this, layer, wanted = name.toStdString()] {
            if (session_.document().contains(layer)) answer(session_.run(session::RenameLayer{layer, wanted}));
        });
    });
    connect(attributes_, &AttributeEditor::layerOpened, this, [this] { refresh(); });
    // Escape comes back from looking at an earlier step; it is only taken while looking back.
    showAllSteps_ = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    showAllSteps_->setEnabled(false);
    connect(showAllSteps_, &QShortcut::activated, attributes_, &AttributeEditor::showAllSteps);
    connect(attributes_, &AttributeEditor::seamHovered, table_, &TableView::lightSeam);
    connect(attributes_, &AttributeEditor::layerHovered, this, [this](std::optional<OpId> layer) {
        layerPointed_ = layer;
        lightPointedLayer();
    });
    // The seam's second side walked from its other end.
    connect(attributes_, &AttributeEditor::seamTurned, this, [this](SeamId seam) {
        if (!session_.document().contains(seam)) return;
        Seam turned = session_.document().get(seam);
        std::ranges::reverse(turned.b);
        for (SeamStretch& stretch : turned.b) stretch = stretch.turned();
        answer(session_.run(session::SetSeam{seam, std::move(turned)}));
    });
    // A number of a seam's fold, as typed on its card: how far, how much less at the lower end, how firmly.
    const auto foldTyped = [this](SeamId seam, const QString& text, Unit unit, std::optional<double> session::FoldSeam::* number, const char* whenNoNumber) {
        onceShown([this, seam, text, unit, number, whenNoNumber] {
            if (!session_.document().contains(seam)) return;
            const std::optional<Expr> value = read(text, unit, nullptr);
            if (!value) return;
            const std::optional<double> typed = asNumber(*value);
            if (!typed) {
                say(whenNoNumber, true);
                return;
            }
            session::FoldSeam fold{.seam = seam};
            fold.*number = *typed;
            answer(session_.run(fold));
        });
    };
    connect(attributes_, &AttributeEditor::seamFoldTyped, this, [foldTyped](SeamId seam, const QString& text) {
        foldTyped(seam, text, Unit::Angle, &session::FoldSeam::degrees, "A seam's fold is a number of degrees: type one from -180 to 180.");
    });
    connect(attributes_, &AttributeEditor::seamOpensTyped, this, [foldTyped](SeamId seam, const QString& text) {
        foldTyped(seam, text, Unit::Angle, &session::FoldSeam::opens, "How far a seam's fold opens is a number of degrees: type one from -180 to 180.");
    });
    connect(attributes_, &AttributeEditor::seamHoldTyped, this, [foldTyped](SeamId seam, const QString& text) {
        foldTyped(seam, text, Unit::Fraction, &session::FoldSeam::hold, "How firmly a seam holds its fold is a share: type one from 0 to 100 %.");
    });
    connect(attributes_, &AttributeEditor::seamDragged, this, [this](const session::FoldSeam& fold, session::DragPhase phase) {
        if (session_.document().contains(fold.seam)) dragField(phase, fold);
    });
    connect(attributes_, &AttributeEditor::seamSwitched, this, [this](SeamId seam, bool on) {
        if (session_.document().contains(seam)) answer(session_.run(session::SwitchSeam{seam, on}));
    });
    connect(attributes_, &AttributeEditor::seamRemoved, this, [this](SeamId seam) {
        if (session_.document().contains(seam)) answer(session_.run(session::RemoveSeam{seam}));
    });
    connect(outliner_, &Outliner::seamDeleteRequested, this, [this](SeamId seam) {
        // One of several selected: they all go, as with Delete on the table.
        if (std::ranges::contains(drafting_.selection.seams, seam)) on(session::DeleteSelection{});
        else if (session_.document().contains(seam)) answer(session_.run(session::RemoveSeam{seam}));
    });
    connect(attributes_, &AttributeEditor::panelReferenceChosen, this, [this](OpId layer, ReferenceId reference, PanelId panel) {
        answer(session_.run(session::SetReference{layer, reference, Reference(panel)}));
    });
    connect(attributes_, &AttributeEditor::cutSideChosen, this, [this](OpId layer, Cut::Side side) {
        answer(session_.run(session::SetCutSide{OpRef<Cut>(layer), side}));
    });
    connect(attributes_, &AttributeEditor::pointMeasureChosen, this, [this](OpId layer, AddPoint::Measured measured) {
        answer(session_.run(session::SetPointMeasure{OpRef<AddPoint>(layer), measured}));
    });
    connect(attributes_, &AttributeEditor::pleatKindChosen, this, [this](OpId layer, Pleats::Kind kind) {
        answer(session_.run(session::SetPleatKind{OpRef<Pleats>(layer), kind}));
    });
    connect(attributes_, &AttributeEditor::dartLegsChosen, this, [this](OpId layer, Dart::Legs legs) {
        answer(session_.run(session::SetDartLegs{OpRef<Dart>(layer), legs}));
    });
    connect(attributes_, &AttributeEditor::lengthKeepingChosen, this, [this](OpId layer, SetLength::Keeping keeping) {
        answer(session_.run(session::SetKeeping{layer, keeping}));
    });
    connect(attributes_, &AttributeEditor::mirrorLastChanged, this, [this](OpId layer, bool last) {
        answer(session_.run(session::SetMirrorLast{OpRef<Mirror>(layer), last}));
    });
    connect(attributes_, &AttributeEditor::instanceChanged, this, [this](OpId layer, bool mirrored, bool exact) {
        answer(session_.run(session::SetInstance{OpRef<Instance>(layer), mirrored, exact}));
    });
    connect(attributes_, &AttributeEditor::layerMoved, this, [this](OpId layer, std::size_t to) {
        // A layer dragged to where it cannot go is quietly left where it is.
        if (const auto moved = session_.run(session::MoveLayer{layer, to})) answer(moved);
    });
    connect(attributes_, &AttributeEditor::layerRemoved, this, [this](OpId layer) {
        if (viewUntil_ == layer) viewUntil_.reset();
        answer(session_.run(session::RemoveLayer{layer}));
    });
    connect(attributes_, &AttributeEditor::stepViewed, this, [this](std::optional<OpId> layer) {
        // The last step is the panel as it is: that is no looking back.
        if (layer && session_.document().contains(*layer)) {
            const std::vector<OpId> made = session_.document().operations(session_.document().panelOf(*layer));
            if (!made.empty() && made.back() == *layer) layer.reset();
        }
        viewUntil_ = layer;
        table_->cancel();
        say(layer ? "Showing the panel as it was at this step. Nothing is changed on the table until you show all steps again." : QString());
        refresh();
    });
    connect(attributes_, &AttributeEditor::fieldTyped, this, [this](OpId layer, FieldId id, const QString& text) {
        onceShown([this, layer, id, text] { typed(layer, id, text, attributes_->field(layer, id)); });
    });
    connect(table_, &TableView::keepingChosen, this, [this](OpId layer, SetLength::Keeping keeping) {
        if (!session_.document().contains(layer)) return;
        const auto done = session_.run(drafting_.typingIn(session_),
                                       session::SetKeeping{layer, keeping, session::Grows::InPlaceUnlessSewn});
        if (!done) table_->showLengthProblem(QString::fromStdString(done.error()));
        // The anchor shown is the one the document has, whether or not the change was taken.
        const SetLength::Keeping now = std::get<SetLength>(session_.document().get(layer)).keeping;
        table_->showKeeping(now);
        say(endsSaid(now) + ". Enter applies, Esc cancels.", !done);
        refresh();
    });
    connect(table_, &TableView::lengthEdited, this, [this](OpId layer, FieldId id, const QString& text) { previewLength(layer, id, text); });
    connect(table_, &TableView::lengthCommitted, this, [this](OpId layer, FieldId id, const QString& text) {
        previewLength(layer, id, text);  // what is in the field, if it was not shown yet
        drafting_.commitTyping(session_);
        say({});
    });
    connect(table_, &TableView::lengthCancelled, this, [this] { cancelLength(); });
    // A length just named is given the name asked for in the same undo step, or keeps the one it has.
    connect(table_, &TableView::nameChosen, this, [this](Param parameter, const QString& name) {
        if (session_.document().contains(parameter)) {
            const auto done = session_.run(drafting_.typingIn(session_), session::RenameParameter{parameter, name.toStdString()});
            if (!done) {
                table_->showNameProblem(QString::fromStdString(done.error()));
                return;
            }
        }
        table_->closeName();
        drafting_.commitTyping(session_);
        say({});
        refresh();
    });
    connect(table_, &TableView::nameKept, this, [this] {
        drafting_.commitTyping(session_);
        say({});
    });
    // Pleats just added are set on their card in the same undo step: kept as they are, or taken back whole.
    const PleatsCard* pleats = table_->pleatsCard();
    connect(pleats, &PleatsCard::edited, this, [this](FieldId id, const QString& text) { setPleats(id, text); });
    connect(pleats, &PleatsCard::kindChosen, this, [this](Pleats::Kind kind) { setPleatKind(kind); });
    connect(pleats, &PleatsCard::kept, this, [this] {
        drafting_.commitTyping(session_);
        say({});
        refresh();
    });
    connect(pleats, &PleatsCard::cancelled, this, [this] {
        drafting_.cancelTyping(session_);  // all of the edit goes, and is forgotten: it must not be left to redo
        const session::Drafting::Selection chosen = drafting_.selection;
        drafting_.forget(session_.document());
        drafting_.selection = chosen;
        say({});
        refresh();
    });
    // A dart is set on its card in one undo step, with the dart if the tool has just added it.
    const DartCard* dart = table_->dartCard();
    connect(dart, &DartCard::edited, this, [this](FieldId id, const QString& text) { setDart(id, text); });
    connect(dart, &DartCard::legsChosen, this, [this](Dart::Legs legs) { setDartLegs(legs); });
    connect(dart, &DartCard::kept, this, [this] {
        drafting_.commitTyping(session_);
        say({});
        refresh();
    });
    connect(dart, &DartCard::cancelled, this, [this] {
        drafting_.cancelTyping(session_);  // all of the edit goes, and is forgotten: it must not be left to redo
        const session::Drafting::Selection chosen = drafting_.selection;
        drafting_.forget(session_.document());
        drafting_.selection = chosen;
        say({});
        refresh();
    });
    connect(dart, &DartCard::removed, this, [this](OpId layer) {
        // What was typed goes first; a dart the tool had just added goes with it, any other in a step of its own.
        drafting_.cancelTyping(session_);
        const session::Drafting::Selection chosen = drafting_.selection;
        drafting_.forget(session_.document());
        drafting_.selection = chosen;
        say({});
        if (session_.document().contains(layer)) answer(session_.run(session::RemoveLayer{layer}));
        refresh();
    });
    // A crease is set on its card in one undo step, with the crease if the gesture has just made it.
    const CreaseCard* crease = table_->creaseCard();
    connect(crease, &CreaseCard::edited, this, [this](FieldId id, const QString& text) { setCrease(id, text); });
    connect(crease, &CreaseCard::kept, this, [this] {
        drafting_.commitTyping(session_);
        say({});
        refresh();
    });
    connect(crease, &CreaseCard::cancelled, this, [this] {
        drafting_.cancelTyping(session_);  // all of the edit goes, and is forgotten: it must not be left to redo
        const session::Drafting::Selection chosen = drafting_.selection;
        drafting_.forget(session_.document());
        drafting_.selection = chosen;
        say({});
        refresh();
    });
    connect(crease, &CreaseCard::removed, this, [this](OpId layer) {
        // What was typed goes first; a crease the gesture had just made goes with it, any other in a step of its own.
        drafting_.cancelTyping(session_);
        const session::Drafting::Selection chosen = drafting_.selection;
        drafting_.forget(session_.document());
        drafting_.selection = chosen;
        say({});
        if (session_.document().contains(layer)) answer(session_.run(session::RemoveLayer{layer}));
        refresh();
    });
    // A shape just drawn is set on its card in one undo step with it; Esc takes it back, panel and all. Opened again,
    // what is typed there is one undo step, and Esc leaves it as it was.
    const ShapeCard* shape = table_->shapeCard();
    connect(shape, &ShapeCard::edited, this, [this](FieldId id, const QString& text) { setShape(id, text); });
    connect(shape, &ShapeCard::sizeChosen, this, [this](session::RoundSize size) {
        ShapeCard& card = *table_->shapeCard();
        if (!card.what() || !session_.document().contains(card.what()->layer)) return;
        const QString problem = card.problem();
        card.showNumbers(shownShape(session_.document(), card.what()->layer, size, card.isJustDrawn()));
        table_->update();  // the size the table marks
        card.showProblem(problem);
    });
    connect(shape, &ShapeCard::kept, this, [this] {
        drafting_.commitTyping(session_);
        say({});
        refresh();
    });
    connect(shape, &ShapeCard::cancelled, this, [this] {
        drafting_.cancelTyping(session_);  // the panel goes with what was typed, and is forgotten: it must not be left to redo
        drafting_.forget(session_.document());
        say({});
        refresh();
    });
    // A point is set on its card in one undo step.
    const PointCard* point = table_->pointCard();
    connect(point, &PointCard::edited, this, [this](FieldId id, const QString& text) { setPoint(id, text); });
    connect(point, &PointCard::measureChosen, this, [this](AddPoint::Measured measured) { setPointMeasure(measured); });
    connect(point, &PointCard::kept, this, [this] {
        drafting_.commitTyping(session_);
        say({});
        refresh();
    });
    connect(point, &PointCard::cancelled, this, [this] {
        drafting_.cancelTyping(session_);  // all of the edit goes, and is forgotten: it must not be left to redo
        const session::Drafting::Selection chosen = drafting_.selection;
        drafting_.forget(session_.document());
        drafting_.selection = chosen;
        say({});
        refresh();
    });
    // A corner is placed on its card in one undo step.
    const CornerCard* corner = table_->cornerCard();
    connect(corner, &CornerCard::edited, this, [this](const QString& x, const QString& y) { setCorner(x, y); });
    connect(corner, &CornerCard::kept, this, [this] {
        drafting_.commitTyping(session_);
        say({});
        refresh();
    });
    connect(corner, &CornerCard::cancelled, this, [this] {
        drafting_.cancelTyping(session_);  // all of the edit goes, and is forgotten: it must not be left to redo
        const session::Drafting::Selection chosen = drafting_.selection;
        drafting_.forget(session_.document());
        drafting_.selection = chosen;
        say({});
        refresh();
    });
    connect(attributes_, &AttributeEditor::placeTyped, this, [this](session::PanelField place, const QString& text) {
        onceShown([this, place, text] {
            const auto* inSpace = std::get_if<session::SpaceField>(&place.field);
            typed(place, text, inSpace ? attributes_->spaceField(*inSpace) : attributes_->tableField(std::get<session::TableField>(place.field)));
        });
    });
    connect(outliner_, &Outliner::copyRequested, this, [this](PanelId panel) { on(session::AddBeside{panel, session::Follow::Copy}); });
    // Instances and their seams are made for every selected panel; the rest of the shelf acts on the shown one.
    connect(shelf_, &Shelf::instanceRequested, this, [this] { on(session::DuplicateSelection{session::Follow::Instance}); });
    connect(shelf_, &Shelf::mirroredInstanceRequested, this, [this] { on(session::DuplicateSelection{session::Follow::MirroredInstance}); });
    connect(shelf_, &Shelf::splitAtMirrorRequested, this, [this] { on(session::DuplicateSelection{session::Follow::SplitAtMirror}); });
    connect(shelf_, &Shelf::sewAsSourceRequested, this, [this] { on(session::SewAsSource{}); });
    connect(shelf_, &Shelf::bakeRequested, this, [this] {
        const std::optional<PanelId> panel = drafting_.selection.panel;
        if (!panel) return;
        const auto baked = session_.run(session::BakePanel{*panel});
        if (!baked) {
            say(QString::fromStdString(baked.error()));
            return;
        }
        say(QString("Turned %1 formula%2 into numbers.").arg(baked->replaced).arg(baked->replaced == 1 ? "" : "s"));
        refresh();
    });
    connect(shelf_, &Shelf::placeFromTableRequested, this, [this] {
        if (const std::optional<PanelId> selected = drafting_.selection.panel) answer(session_.run(session::PlaceFromTable{*selected}));
    });
    connect(outliner_, &Outliner::baseOnlyChanged, this, [this](PanelId panel, bool baseOnly) {
        if (session_.document().contains(panel)) answer(session_.run(session::SetConstruction{panel, baseOnly}));
    });
    connect(outliner_, &Outliner::deleteRequested, this, [this](PanelId panel) {
        on(session::DeletePanel{panel});
    });

    // A particle distance, a wear order, the eye or the activation of one of several selected panels is given to them all.
    const auto withIt = [this](PanelId panel) {
        const std::vector<PanelId> chosen = drafting_.selection.panels();
        return std::ranges::contains(chosen, panel) ? chosen : std::vector<PanelId>{panel};
    };
    connect(attributes_, &AttributeEditor::particleDistanceTyped, this, [this, withIt](PanelId panel, const QString& text) {
        onceShown([this, panel, text, panels = withIt(panel)] {
            if (!std::ranges::all_of(panels, [this](PanelId each) { return session_.document().contains(each); })) return;
            ValueField* field = selected() == panel ? attributes_->particleDistance() : nullptr;  // by now it may show another panel's
            if (const std::optional<Expr> value = read(text, Unit::Length, field)) answer(session_.run(session::SetParticleDistance{panels, *value}), field);
        });
    });
    connect(attributes_, &AttributeEditor::particleDistanceDragged, this, [this, withIt](PanelId panel, double value, session::DragPhase phase) {
        if (!session_.document().contains(panel)) return;
        dragField(phase, session::SetParticleDistance{withIt(panel), Expr(value)});  // the field holds a pull to its limits
    });
    connect(attributes_, &AttributeEditor::panelFabricChosen, this, [this, withIt](PanelId panel, std::optional<FabricId> fabric) {
        if (session_.document().contains(panel)) answer(session_.run(session::SetPanelFabric{withIt(panel), fabric}));
    });
    connect(attributes_, &AttributeEditor::grainTyped, this, [this, withIt](PanelId panel, const QString& text) {
        onceShown([this, panel, text, panels = withIt(panel)] {
            if (!std::ranges::all_of(panels, [this](PanelId each) { return session_.document().contains(each); })) return;
            ValueField* field = selected() == panel ? attributes_->grain() : nullptr;  // by now it may show another panel's
            if (const std::optional<Expr> value = read(text, Unit::Angle, field)) answer(session_.run(session::SetGrain{panels, *asNumber(*value)}), field);
        });
    });
    const auto turnGrain = [this, withIt](PanelId panel, double degrees, session::DragPhase phase) {
        if (session_.document().contains(panel)) dragField(phase, session::SetGrain{withIt(panel), degrees});
    };
    connect(attributes_, &AttributeEditor::grainDragged, this, turnGrain);
    connect(table_, &TableView::grainDragged, this, turnGrain);
    connect(attributes_, &AttributeEditor::wearOrderTyped, this, [this, withIt](PanelId panel, const QString& text) {
        onceShown([this, panel, text, panels = withIt(panel)] {
            if (!std::ranges::all_of(panels, [this](PanelId each) { return session_.document().contains(each); })) return;
            ValueField* field = selected() == panel ? attributes_->wearOrder() : nullptr;  // by now it may show another panel's
            if (const std::optional<Expr> value = read(text, Unit::None, field)) answer(session_.run(session::SetWearOrder{panels, *value}), field);
        });
    });
    connect(attributes_, &AttributeEditor::wearOrderDragged, this, [this, withIt](PanelId panel, double value, session::DragPhase phase) {
        if (!session_.document().contains(panel)) return;
        dragField(phase, session::SetWearOrder{withIt(panel), Expr(value)});  // the field holds a pull to whole numbers within its limits
    });
    connect(outliner_, &Outliner::bodyShownChanged, this, &MainWindow::showBody);
    connect(outliner_, &Outliner::bodySeeThroughChanged, this, &MainWindow::showBodySeeThrough);
    connect(outliner_, &Outliner::panelShownChanged, this, [this, withIt](PanelId panel, bool shown) {
        for (const PanelId each : withIt(panel)) session_.setPanelShown(each, shown);
        tick();
    });
    connect(outliner_, &Outliner::panelActiveChanged, this, [this, withIt](PanelId panel, bool active) {
        for (const PanelId each : withIt(panel)) session_.setPanelActive(each, active);
        refresh();  // the table draws a deactivated panel faded
        tick();
    });
    connect(outliner_, &Outliner::panelFrozenChanged, this, [this, withIt](PanelId panel, bool frozen) {
        for (const PanelId each : withIt(panel)) session_.setPanelFrozen(each, frozen);
        refresh();  // the table draws a frozen panel frosted
        tick();
    });
    connect(outliner_, &Outliner::seamShownChanged, this, [this](SeamId seam, bool shown) {
        session_.setSeamShown(seam, shown);
        tick();
    });
    connect(outliner_, &Outliner::measurementShownChanged, this, [this](MeasurementId measurement, bool shown) {
        session_.setMeasurementShown(measurement, shown);
        tick();
    });
}

//----------------------------------------------------------------------------
// The menu bar.

namespace {

// A menu item that calls `does`; the same in every Qt 6.
template <class Does>
QAction* item(QMenu* menu, const QString& text, const QKeySequence& shortcut, QObject* owner, Does does) {
    QAction* action = menu->addAction(text);
    action->setShortcut(shortcut);
    QObject::connect(action, &QAction::triggered, owner, does);
    return action;
}

} // namespace

void MainWindow::buildMenus() {
    QMenu* file = menuBar()->addMenu("File");
    // These three are buttons of the action row too.
    for (QAction* shared : {shelf_->fileNew(), shelf_->fileOpen(), shelf_->fileSave()}) file->addAction(shared);
    connect(shelf_->fileNew(), &QAction::triggered, this, [this] {
        if (mayDiscard("starting a new pattern")) open(Document{}, "untitled");
    });
    connect(shelf_->fileOpen(), &QAction::triggered, this, [this] {
        if (!mayDiscard("opening another pattern")) return;
        const QString path = QFileDialog::getOpenFileName(this, "Open", folderFor(Files::Patterns), patternFiles);
        if (!path.isEmpty()) openFile(path);
    });
    connect(shelf_->fileSave(), &QAction::triggered, this, [this] { save(); });
    item(file, "Save as…", QKeySequence::SaveAs, this, [this] {
        if (takeWhatIsTyped()) saveWhereAsked("Save as");
    })->setObjectName("fileSaveAs");
    exportAction_ = item(file, "Export OBJ…", QKeySequence("Ctrl+E"), this, [this] {
        if (!takeWhatIsTyped()) return;
        const QString path =
            QFileDialog::getSaveFileName(this, "Export OBJ", inFolder(folderFor(Files::Exports), title_ + ".obj"), "Wavefront OBJ (*.obj)");
        if (!path.isEmpty()) exportObj(path);
    });
    exportAction_->setObjectName("fileExportObj");
    file->addSeparator();
    QMenu* samples = file->addMenu("Samples");
    for (std::size_t i = 0; i < session::samples().size(); ++i)
        item(samples, session::samples()[i].name, {}, this, [this, i] {
            if (mayDiscard("opening a sample")) openSample(i);
        })->setObjectName(QString("fileSample%1").arg(i));
    file->addSeparator();
    item(file, "Quit", QKeySequence::Quit, this, [this] { close(); });

    QMenu* edit = menuBar()->addMenu("Edit");
    edit->addAction(shelf_->undo());
    edit->addAction(shelf_->redo());

    QMenu* body = menuBar()->addMenu("Body");
    item(body, "Avatar from OBJ…", {}, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, "Avatar", folderFor(Files::Avatars), "Wavefront OBJ (*.obj)");
        if (!path.isEmpty()) chooseAvatar(path);
    })->setObjectName("bodyAvatar");

    QMenu* view = menuBar()->addMenu("View");
    item(view, "Frame everything", {}, this, [this] {
        table_->fit();
        space_->frame();
    });
    // H, as in Maya: the selected panels go from the 3D view, and come back when all of them were hidden.
    item(view, "Hide or show the selected panels", QKeySequence(Qt::Key_H), this, [this] {
        const std::vector<PanelId> panels = selectedPanels();
        if (panels.empty()) {
            say("Select a panel first: H hides it in 3D, and H again shows it.");
            return;
        }
        const bool show = std::ranges::none_of(panels, [this](PanelId panel) { return session_.panelShown(panel); });
        for (const PanelId panel : panels) session_.setPanelShown(panel, show);
        tick();
    })->setObjectName("hidePanels");
    // Shift+H beside it: the selected panels take no part in the cloth, and take part again when all of them were out.
    item(view, "Deactivate or activate the selected panels", QKeySequence(Qt::SHIFT | Qt::Key_H), this, [this] {
        const std::vector<PanelId> panels = selectedPanels();
        if (panels.empty()) {
            say("Select a panel first: Shift+H deactivates it, and Shift+H again activates it.");
            return;
        }
        const bool active = std::ranges::none_of(panels, [this](PanelId panel) { return session_.panelActive(panel); });
        for (const PanelId panel : panels) session_.setPanelActive(panel, active);
        refresh();  // the table draws a deactivated panel faded
        tick();
    })->setObjectName("deactivatePanels");
    item(view, "Freeze or unfreeze the selected panels", QKeySequence(Qt::SHIFT | Qt::Key_F), this, [this] {
        const std::vector<PanelId> panels = selectedPanels();
        if (panels.empty()) {
            QToolTip::showText(QCursor::pos(), "Select a panel first, then freeze it.", this);
            return;
        }
        const bool freeze = !std::ranges::all_of(panels, [this](PanelId panel) { return session_.panelFrozen(panel); });
        for (const PanelId panel : panels) session_.setPanelFrozen(panel, freeze);
        refresh();  // the table draws a frozen panel frosted
        tick();
    })->setObjectName("freezePanels");
    view->addSeparator();
    seeThroughAction_ = view->addAction("See-through body");
    seeThroughAction_->setObjectName("seeThroughBody");
    seeThroughAction_->setCheckable(true);
    seeThroughAction_->setChecked(session_.bodySeeThrough());
    connect(seeThroughAction_, &QAction::triggered, this, &MainWindow::showBodySeeThrough);
    bodyWireAction_ = view->addAction("Body wireframe");
    bodyWireAction_->setObjectName("bodyWire");
    bodyWireAction_->setCheckable(true);
    bodyWireAction_->setToolTip("Draws the triangles of the avatar over it in 3D.");
    connect(bodyWireAction_, &QAction::triggered, this, [this] { showSpace(); });
    floorGridAction_ = view->addAction("Floor grid");
    floorGridAction_->setObjectName("floorGrid");
    floorGridAction_->setCheckable(true);
    floorGridAction_->setChecked(true);
    floorGridAction_->setToolTip("Draws the floor's grid in 3D. It changes nothing in the simulation: the ground is set under Simulation in the Outliner.");
    connect(floorGridAction_, &QAction::triggered, this, [this] { showSpace(); });
    measurementsAction_ = view->addAction("Measurements");
    measurementsAction_->setObjectName("measurements");
    measurementsAction_->setCheckable(true);
    measurementsAction_->setChecked(true);
    measurementsAction_->setToolTip("Shows or hides the tape of every measurement on the body in 3D, as the eye on Measurements in the Outliner does. Each measurement's own eye is there too.");
    connect(measurementsAction_, &QAction::triggered, this, [this](bool shown) {
        for (const MeasurementId measurement : session_.document().measurements()) session_.setMeasurementShown(measurement, shown);
        tick();
    });
    markInstancesAction_ = view->addAction("Instances in violet");
    markInstancesAction_->setObjectName("markInstances");
    markInstancesAction_->setCheckable(true);
    markInstancesAction_->setToolTip("In 3D, draws instances violet, as the table does.");
    connect(markInstancesAction_, &QAction::triggered, this, &MainWindow::markInstances);
    QAction* grid = view->addAction("Grid on the table");
    grid->setCheckable(true);
    grid->setChecked(table_->gridShown());
    connect(grid, &QAction::triggered, this, [this](bool on) { table_->setGridShown(on); });
    QAction* lengths = view->addAction("Lengths on the table");
    lengths->setObjectName("tableLengths");
    lengths->setCheckable(true);
    lengths->setChecked(table_->lengthsShown());
    lengths->setToolTip("Writes the length of every edge of every panel beside it. Off, only the chosen panel and the selected edges show theirs.");
    connect(lengths, &QAction::triggered, this, [this](bool on) { table_->setLengthsShown(on); });
    QAction* grain = view->addAction("Grain on the table");
    grain->setObjectName("tableGrain");
    grain->setCheckable(true);
    grain->setChecked(table_->grainShown());
    grain->setToolTip("Draws an arrow on every panel along its fabric's warp. Select a panel and drag an end of its arrow to turn it; Ctrl holds it to every 15°.");
    connect(grain, &QAction::triggered, this, [this](bool on) { table_->setGrainShown(on); });
    QAction* seams = view->addAction("Every seam in full");
    seams->setObjectName("everySeamInFull");
    seams->setCheckable(true);
    seams->setChecked(table_->allSeamsShown());
    seams->setToolTip("Draws every seam on the table in full: which way it runs, what meets, its stitch lines and the numbers of its stretches.\n"
                      "Off, seams of panels that are not selected are faint, and stitch lines show only on the seam under the pointer and the selected seams.");
    connect(seams, &QAction::triggered, this, [this](bool on) { table_->setAllSeamsShown(on); });
    // As every other choice of the menu, with a tick: an icon there would stand where the tick is.
    shelf_->mesh()->setIconVisibleInMenu(false);
    view->addAction(shelf_->mesh());
    view->addSeparator();
    // For finding what is slow: the frames as this window and this screen have them, and the cloth's steps.
    QAction* developer = developerDock_->toggleViewAction();
    developer->setObjectName("showDeveloper");
    developer->setShortcut(QKeySequence("Ctrl+Shift+D"));
    view->addAction(developer);

    QMenu* windows = menuBar()->addMenu("Windows");
    for (const QDockWidget* dock : docks_) windows->addAction(dock->toggleViewAction());

    QMenu* help = menuBar()->addMenu("Help");
    item(help, "About Twintailor", {}, this, [this] {
        auto* about = new QMessageBox(QMessageBox::NoIcon, "About Twintailor", aboutText(), QMessageBox::Ok, this);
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
bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == problemNote_ && event->type() == QEvent::MouseButtonPress) {
        problemNote_->hide();
        return true;  // the click goes no further, to the table under it
    }
    if (event->type() == QEvent::MouseButtonPress && !failed_ && !QApplication::activePopupWidget()) {  // a field's own menu leaves it
        const auto* typing = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        const auto* pressed = qobject_cast<QWidget*>(watched);
        // The length bar and the cards on the table are left as they are: leaving them is for them to decide.
        if (typing && pressed && typing->window() == this && !onTheTable(*table_, typing) && pressed != typing && !typing->isAncestorOf(pressed))
            takeWhatIsTyped();
    }
    return QMainWindow::eventFilter(watched, event);
}

bool MainWindow::takeWhatIsTyped() {
    if (table_->lengthEditor() && !table_->lengthCard()->problem().isEmpty()) {
        say(QString("The length being typed cannot be used (%1). Correct it or press Esc, then try again.").arg(table_->lengthCard()->problem()), true);
        return false;
    }
    auto* typing = qobject_cast<QLineEdit*>(QApplication::focusWidget());
    // The length bar and the cards on the table show what is typed in them already.
    if (!typing || onTheTable(*table_, typing)) return true;
    const std::uint64_t before = problemsSaid_;
    typing->clearFocus();
    return problemsSaid_ == before;
}

void MainWindow::typed(OpId layer, FieldId id, const QString& text, ValueField* field) {
    if (!session_.document().contains(layer)) return;
    if (const std::optional<Expr> value = read(text, unitOf(layer, id), field)) answer(session_.run(session::SetField{session::OperationField{layer, id}, *value}), field);
}

void MainWindow::typed(const session::PanelField& place, const QString& text, ValueField* field) {
    if (!session_.document().contains(place.panel)) return;
    ValueField* marked = selected() == place.panel ? field : nullptr;  // by now the field may show another panel
    if (const std::optional<Expr> value = read(text, field->unit(), marked)) answer(session_.run(session::SetField{place, *value}), marked);
}

std::optional<Expr> MainWindow::read(const QString& text, Unit unit, ValueField* field) {
    std::variant<Expr, TextError> value = parseValue(text.toStdString(), unit, session_.document());
    // A field that holds a number only takes no formula, whatever it names.
    if (const Expr* typed = std::get_if<Expr>(&value); typed && field && field->numberOnly() && !asNumber(*typed))
        value = TextError{.message = "Type a number here, such as 2 or 4 mm: it cannot be a formula."};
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

void MainWindow::previewLength(OpId layer, FieldId id, const QString& text) {
    if (!session_.document().contains(layer)) return;
    if (text == lengthText_) {  // back to what is applied: whatever was said against what was typed since is over
        table_->showLengthProblem({});
        return;
    }
    const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), session_.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        table_->showLengthProblem(QString::fromStdString(problem->message));
        return;
    }
    const Expr value = std::get<Expr>(parsed);
    // A length that is a parameter alone is typed as the parameter, so the edge keeps its name.
    session::SetField set{.field = session::OperationField{layer, id}, .value = value, .grows = session::Grows::InPlaceUnlessSewn};
    if (const auto& typing = table_->lengthBeingTyped(); typing && typing->parameter && session_.document().contains(*typing->parameter)) set.field = *typing->parameter;
    // A preview: what is typed so far takes the place of what was typed before.
    const auto done = session_.preview(drafting_.typingIn(session_), set);
    if (!done) {
        table_->showLengthProblem(QString::fromStdString(done.error()));  // the document is as it was
        return;
    }
    table_->showLengthProblem({});
    lengthText_ = text;
    if (pausedByChange()) say(helpLine());  // how to apply or cancel the length stays said
    refresh();
}

void MainWindow::setPleats(FieldId id, const QString& text) {
    PleatsCard& card = *table_->pleatsCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpId layer = card.what()->layer;
    const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), session_.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        card.showProblem(QString::fromStdString(problem->message));
        return;
    }
    const auto done = session_.run(drafting_.typingIn(session_), session::SetField{session::OperationField{layer, id}, std::get<Expr>(parsed)});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));  // refused: the pleats are as they were
    if (done) refresh();
}

void MainWindow::setPleatKind(Pleats::Kind kind) {
    PleatsCard& card = *table_->pleatsCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpRef<Pleats> layer = card.what()->layer;
    const auto done = session_.run(drafting_.typingIn(session_), session::SetPleatKind{layer, kind});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));
    card.showKind(session_.document().get(layer).kind);  // a kind that was refused goes back to the one they have
    if (done) refresh();
}

void MainWindow::setDart(FieldId id, const QString& text) {
    DartCard& card = *table_->dartCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpId layer = card.what()->layer;
    const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), session_.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        card.showProblem(QString::fromStdString(problem->message));
        return;
    }
    const auto done = session_.run(drafting_.typingIn(session_), session::SetField{session::OperationField{layer, id}, std::get<Expr>(parsed)});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));  // refused: the dart is as it was
    if (done) refresh();
}

void MainWindow::setCrease(FieldId id, const QString& text) {
    CreaseCard& card = *table_->creaseCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpId layer = card.what()->layer;
    const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), session_.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        card.showProblem(QString::fromStdString(problem->message));
        return;
    }
    const auto done = session_.run(drafting_.typingIn(session_), session::SetField{session::OperationField{layer, id}, std::get<Expr>(parsed)});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));  // refused: the crease is as it was
    if (done) refresh();
}

void MainWindow::setShape(FieldId id, const QString& text) {
    ShapeCard& card = *table_->shapeCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpId layer = card.what()->layer;
    const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), session_.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        card.showProblem(QString::fromStdString(problem->message));
        return;
    }
    // A circle's diameter or circumference is kept as its radius.
    const bool round = id == FieldId{0} && std::holds_alternative<Circle>(session_.document().get(layer));
    const Expr value = round ? session::radiusFrom(std::get<Expr>(parsed), card.roundSize()) : std::get<Expr>(parsed);
    const auto done = session_.run(drafting_.typingIn(session_), session::SetField{session::OperationField{layer, id}, value});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));  // refused: the shape is as it was
    if (done) refresh();
}

void MainWindow::setDartLegs(Dart::Legs legs) {
    DartCard& card = *table_->dartCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpRef<Dart> layer = card.what()->layer;
    const auto done = session_.run(drafting_.typingIn(session_), session::SetDartLegs{layer, legs});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));
    // A kind that was refused goes back to the one it has; a bow made smaller for concave legs is shown.
    const Dart& now = session_.document().get(layer);
    card.showLegs(now.legs, fieldText(now.bow, Unit::Length, session_.document()));
    if (done) refresh();
}

void MainWindow::setPoint(FieldId id, const QString& text) {
    PointCard& card = *table_->pointCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpId layer = card.what()->layer;
    std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), unitOf(layer, id), session_.document());
    if (const TextError* problem = std::get_if<TextError>(&parsed)) {
        card.showProblem(QString::fromStdString(problem->message));
        return;
    }
    // A number past a corner of the edge stops just before it: the point is not put on another corner.
    if (const std::optional<double> number = asNumber(std::get<Expr>(parsed)); number && id == card.what()->place) parsed = Expr(card.placeWithin(*number));
    const Raised typing(settingPoint_);
    const auto done = session_.run(drafting_.typingIn(session_), session::SetField{session::OperationField{layer, id}, std::get<Expr>(parsed)});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));  // refused: the point is as it was
    if (done) refresh();
}

void MainWindow::setPointMeasure(AddPoint::Measured measured) {
    PointCard& card = *table_->pointCard();
    if (!card.what() || !session_.document().contains(card.what()->layer)) return;
    const OpRef<AddPoint> layer = card.what()->layer;
    const auto done = session_.run(drafting_.typingIn(session_), session::SetPointMeasure{layer, measured});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));
    // The place counted over in the measure it has: one that was refused goes back to the one before.
    const QString problem = card.problem();
    card.showNumbers(shownPoint(session_.document(), layer));
    card.showProblem(problem);
    if (done) refresh();
}

void MainWindow::setCorner(const QString& x, const QString& y) {
    CornerCard& card = *table_->cornerCard();
    if (!card.what() || !session_.document().contains(card.what()->panel)) return;
    // Each number may be a formula of the parameters; the corner goes where they come to now.
    const auto numberOf = [&](const QString& text) -> std::expected<double, std::string> {
        const std::variant<Expr, TextError> parsed = parseValue(text.toStdString(), Unit::Length, session_.document());
        if (const TextError* problem = std::get_if<TextError>(&parsed)) return std::unexpected(problem->message);
        const std::optional<double> value = valueOf(std::get<Expr>(parsed), session_.editor().shapes());
        if (!value) return std::unexpected(std::string("Type a length, such as 12 cm."));
        return *value;
    };
    const std::expected<double, std::string> across = numberOf(x);
    const std::expected<double, std::string> up = numberOf(y);
    if (!across || !up) {
        card.showProblem(QString::fromStdString(!across ? across.error() : up.error()));
        return;
    }
    const session::Outcome::CornerField& what = *card.what();
    const auto done = session_.preview(drafting_.typingIn(session_), session::MoveCorners{{session::PanelCorner{what.panel, what.corner}}, Vec2{*across, *up} - what.at});
    card.showProblem(done ? QString() : QString::fromStdString(done.error()));  // refused: the corner is as it was
    if (done) refresh();
}

void MainWindow::closeTypingIfOver() {
    // The point's card stays while its point is there: a drag of the point under it, or an undo, ends
    // what was typed as a step of its own, and the card goes on.
    if (const auto& point = table_->pointCard()->what()) {
        const bool gone = !session_.document().contains(point->layer);
        if (gone) table_->pointCard()->dismiss();
        if (gone || drafting_.typingEnded(session_)) drafting_.commitTyping(session_);
    }
    if (const auto& dart = table_->dartCard()->what(); dart && (!session_.document().contains(dart->layer) || drafting_.typingEnded(session_))) {
        table_->dartCard()->dismiss();
        drafting_.commitTyping(session_);
    }
    if (const auto& crease = table_->creaseCard()->what(); crease && (!session_.document().contains(crease->layer) || drafting_.typingEnded(session_))) {
        table_->creaseCard()->dismiss();
        drafting_.commitTyping(session_);
    }
    if (const auto& shape = table_->shapeCard()->what(); shape && (!session_.document().contains(shape->layer) || drafting_.typingEnded(session_))) {
        table_->shapeCard()->dismiss();
        drafting_.commitTyping(session_);
    }
    if (const auto& corner = table_->cornerCard()->what(); corner && (!session_.document().contains(corner->panel) || drafting_.typingEnded(session_))) {
        table_->cornerCard()->dismiss();
        drafting_.commitTyping(session_);
    }
    if (const auto& pleats = table_->pleatsCard()->what(); pleats && (!session_.document().contains(pleats->layer) || drafting_.typingEnded(session_))) {
        table_->pleatsCard()->dismiss();
        drafting_.commitTyping(session_);
    }
    const auto& typing = table_->lengthBeingTyped();
    if (!typing || (session_.document().contains(typing->operation) && !drafting_.typingEnded(session_))) return;
    table_->closeLength();
    drafting_.commitTyping(session_);
}

void MainWindow::cancelLength() {
    // All of the edit goes, and is forgotten: it must not be left to redo.
    drafting_.cancelTyping(session_);
    // A length moves corners and makes none, so what is chosen stays chosen: the click that left the
    // bar may be the one that adds to the corners.
    const session::Drafting::Selection chosen = drafting_.selection;
    drafting_.forget(session_.document());
    drafting_.selection = chosen;
    table_->cancel();
    say({});
    refresh();
}

QString MainWindow::lengthStatus(const session::Outcome::LengthField& what) const {
    // A length that is a parameter alone changes the parameter, and with it everything that uses it.
    const QString named = what.parameter ? QString::fromStdString("Type " + what.parameterName + ": everything that uses " + what.parameterName + " follows. ") : QString();
    if (!what.keeping) return what.parameter ? named + "Enter applies, Esc cancels." : QString::fromStdString("Type the " + what.label + ". Enter applies, Esc cancels.");
    return named + endsSaid(*what.keeping) + ". Click another anchor to change it. Enter applies, Esc cancels.";
}

QString MainWindow::endsSaid(SetLength::Keeping keeping) const {
    if (keeping == SetLength::Keeping::Middle) return "Midpoint fixed · both ends move";
    return table_->anchorWord(keeping) + " end fixed · the other end moves";
}

Unit MainWindow::unitOf(OpId layer, FieldId id) const { return fields(session_.document().get(layer))[id.index].unit; }

//----------------------------------------------------------------------------
// Documents opened, saved and exported, and what the program remembers between
// runs: where the file dialogs start, and View > Instances in violet.

namespace {

// The names the folders are kept under in the settings file, in MainWindow::Files' order.
constexpr std::array<const char*, 3> folderKeys = {"patternFolder", "avatarFolder", "exportFolder"};
constexpr const char* markInstancesKey = "instancesInViolet";

} // namespace

bool MainWindow::open(Document document, const QString& title, SceneState state) {
    stopChoosing();
    // A document that names no body (a new one, or a file from before avatars were saved) takes the one shown.
    if (!document.avatar()) document.setAvatar(session_.document().avatar());
    bool laidOut = true;
    try {
        session::layOutOnTheTable(document);
    } catch (const std::bad_alloc&) {
        laidOut = false;
    }
    // A bar for a length of the document that is going has nothing to type into, and the next document may
    // have a layer with the same number.
    table_->closeLength();
    if (!laidOut || !session_.open(std::move(document), std::move(state))) {
        say("There is not enough memory to open " + title + ", so the pattern before it is as it was. Close other programs and try again.", true);
        return false;
    }
    if (autosave_) autosave_->forget();  // what was there is saved, or thrown away
    shelf_->simulate()->setChecked(false);
    showTitle(title);
    path_.clear();
    drafting_ = {};
    stopPicking();
    table_->cancel();
    refresh();
    table_->fit();
    if (session_.document().panels().empty()) say("The table is empty: choose Rectangle on the shelf and drag on the table to draw a panel.");
    return true;
}

bool MainWindow::openFile(const QString& path) {
    rememberFolder(Files::Patterns, path);
    sayAtOnce("Opening " + QFileInfo(path).fileName() + "…");
    const Waiting waiting;  // a pattern with a detailed avatar takes seconds
    session_.note("Read a pattern file");
    std::variant<SavedScene, FileError> opened;
    try {
        opened = twintailor::open(path.toStdString());
    } catch (const std::bad_alloc&) {
        say("There is not enough memory to read " + QFileInfo(path).fileName() + ". Close other programs and try again.", true);
        return false;
    }
    if (const FileError* problem = std::get_if<FileError>(&opened)) {
        say(QString::fromStdString(problem->line ? "Line " + std::to_string(problem->line) + ": " + problem->message : problem->message), true);
        return false;
    }
    auto& scene = std::get<SavedScene>(opened);
    say({});  // opening says what there is to say
    if (!open(std::move(scene.document), QFileInfo(path).completeBaseName(), std::move(scene.state))) return false;
    path_ = path;
    return true;
}

bool MainWindow::saveAs(const QString& path) {
    rememberFolder(Files::Patterns, path);
    sayAtOnce("Saving " + QFileInfo(path).fileName() + "…");
    const Waiting waiting;
    session_.note("Save");
    std::string problem;
    try {
        problem = twintailor::save(session_.document(), path.toStdString(), session_.state());
    } catch (const std::bad_alloc&) {  // while the text is put together: the file is not touched yet
        problem = "There is not enough memory to save, so nothing was saved. Close other programs and save again.";
    }
    if (!problem.empty()) {
        say(QString::fromStdString(problem), true);
        return false;
    }
    path_ = path;
    session_.markSaved();
    if (autosave_) autosave_->forget();
    showTitle(QFileInfo(path).completeBaseName());
    showUnsaved();
    say("Saved.");
    return true;
}

bool MainWindow::exportObj(const QString& path) {
    rememberFolder(Files::Exports, path);
    const std::expected<sim::Obj, std::string> obj = session_.obj();
    if (!obj) {
        say(QString::fromStdString(obj.error()), true);
        return false;
    }
    if (const std::string problem = twintailor::writeFile(path.toStdString(), obj->text); !problem.empty()) {
        say(QString("Could not write the OBJ file: %1. Choose another place and export again.").arg(QString::fromStdString(problem)), true);
        return false;
    }
    QString words = QString("Exported %1 %2 to %3.").arg(obj->panels).arg(obj->panels == 1 ? "panel" : "panels", QDir::toNativeSeparators(path));
    if (obj->leftOut > 0) words += QString(" Left out: %1 hidden.").arg(obj->leftOut);
    if (obj->unmeshed > 0) words += QString(" Left out: %1 with no cloth; put its shape right and export again.").arg(obj->unmeshed);
    say(words);
    return true;
}

bool MainWindow::save() {
    if (!takeWhatIsTyped()) return false;
    return path_.isEmpty() ? saveWhereAsked("Save") : saveAs(path_);
}

bool MainWindow::saveWhereAsked(const QString& dialog) {
    const QString path = QFileDialog::getSaveFileName(this, dialog, inFolder(folderFor(Files::Patterns), title_ + ".twintail"), patternFiles);
    return !path.isEmpty() && saveAs(path);
}

bool MainWindow::mayDiscard(const QString& before) {
    if (!takeWhatIsTyped()) return false;
    if (!session_.unsaved()) return true;
    QMessageBox box(QMessageBox::Question, "Twintailor", QString("Save the changes to %1 before %2?").arg(title_, before),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.button(QMessageBox::Discard)->setText("Don't Save");
    box.setDefaultButton(QMessageBox::Save);
    box.setEscapeButton(QMessageBox::Cancel);
    const int answer = box.exec();
    if (answer == QMessageBox::Save) return save();
    return answer == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    // After an error nothing is saved or thrown away: closing would take the recovery copy with it.
    if (failed_) {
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
    title_ = title;
    setWindowTitle(title + "[*]  —  Twintailor");  // Qt shows the "*" while the window is marked modified
}

void MainWindow::showUnsaved() {
    // Only when it changes: Qt hands the title to the system again each time.
    const bool unsaved = session_.unsaved();
    if (isWindowModified() != unsaved) setWindowModified(unsaved);
}

void MainWindow::keepSettingsIn(const QString& file) {
    settingsFile_ = file;
    const QSettings settings(file, QSettings::IniFormat);
    for (std::size_t i = 0; i < folders_.size(); ++i)
        if (const QString kept = settings.value(folderKeys[i]).toString(); !kept.isEmpty()) folders_[i] = kept;
    markInstancesAction_->setChecked(settings.value(markInstancesKey, false).toBool());
    showSpace();
}

// How the person likes to look at any pattern, so it is the program's to remember, not the file's.
void MainWindow::markInstances(bool on) {
    markInstancesAction_->setChecked(on);
    if (!settingsFile_.isEmpty()) QSettings(settingsFile_, QSettings::IniFormat).setValue(markInstancesKey, on);
    showSpace();
}

QString MainWindow::folderFor(Files files) const {
    const QString& kept = folders_[static_cast<std::size_t>(files)];
    if (!kept.isEmpty() && QDir(kept).exists()) return kept;
    if (files == Files::Avatars) return assetsFolder();
    return files == Files::Exports ? folderFor(Files::Patterns) : QString();
}

void MainWindow::rememberFolder(Files files, const QString& file) {
    const QFileInfo chosen(file);
    if (!chosen.dir().exists()) return;
    const auto which = static_cast<std::size_t>(files);
    folders_[which] = chosen.absolutePath();
    // A convenience: where it cannot be written, it is remembered for this run alone.
    if (!settingsFile_.isEmpty()) QSettings(settingsFile_, QSettings::IniFormat).setValue(folderKeys[which], folders_[which]);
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
        if (!read) return std::unexpected(QString::fromStdString(read.error()) + ". Choose another Wavefront OBJ file.");
        return std::move(*read);
    } catch (const std::bad_alloc&) {
        return std::unexpected(noMemoryForAvatar);
    }
}

// A surface read from `path` as an avatar, named as the file is; or why there is none.
std::expected<std::shared_ptr<const Avatar>, QString> avatarFrom(const BodySurface& file, const QString& path, const AvatarImport& readAs) {
    try {
        return std::make_shared<const Avatar>(sim::avatarOf(file, QFileInfo(path).fileName().toStdString(), readAs));
    } catch (const std::bad_alloc&) {
        return std::unexpected(noMemoryForAvatar);
    }
}

} // namespace

bool MainWindow::loadAvatar(const QString& path, const AvatarImport& readAs) {
    const std::optional<BodySurface> file = readChosenAvatar(path);
    if (!file) return false;
    const auto avatar = avatarFrom(*file, path, readAs);
    if (!avatar) say(avatar.error(), true);
    return avatar && wear(*avatar);
}

std::optional<BodySurface> MainWindow::readChosenAvatar(const QString& path) {
    session_.note("Read an avatar file");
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
    if (!read) return;
    // Read once: kept while the dialog is open, for the preview and for OK.
    const auto file = std::make_shared<const BodySurface>(std::move(*read));
    choosing_ = holdTheRest();  // before the dialog is made: what is its own stays usable
    auto* dialog = new AvatarDialog(sim::sizeOf(*file), sim::guessImport(*file), this);
    choosing_->dialog = dialog;
    dialog->setObjectName("avatarImport");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    const auto preview = [this, file](const AvatarImport& chosen) {
        try {
            session_.previewBody(std::make_shared<const BodySurface>(sim::imported(*file, sim::standing(*file, chosen))));
            showSpace();
        } catch (const std::bad_alloc&) {
            say(noMemoryForAvatar, true);
        }
    };
    connect(dialog, &AvatarDialog::changed, this, preview);
    connect(dialog, &QDialog::finished, this, [this, dialog, file, path](int result) {
        const AvatarImport chosen = dialog->choice();
        endChoosing();
        if (result != QDialog::Accepted) return;
        const auto avatar = avatarFrom(*file, path, sim::standing(*file, chosen));
        if (avatar) wear(*avatar);
        else say(avatar.error(), true);
    });
    say("The 3D view shows the avatar as you choose it: Alt and the mouse turn the view. OK puts it on.");
    preview(dialog->choice());
    dialog->show();
    // Beside the 3D view, not on it: over the table.
    const QWidget* beside = table_->isVisible() ? static_cast<QWidget*>(table_) : attributes_;
    dialog->move(beside->mapToGlobal(QPoint(24, 24)));
}

MainWindow::ChoosingAvatar MainWindow::holdTheRest() {
    ChoosingAvatar held{.playing = shelf_->simulate()->isChecked(), .layout = layout_};
    shelf_->simulate()->setChecked(false);  // the cloth waits: it is on the body that is on, not the one shown
    if (layout_ == ViewLayout::TableOnly) setViewLayout(ViewLayout::SideBySide);  // the body is seen in 3D
    // The actions too: their keys work wherever the focus is.
    for (QAction* action : findChildren<QAction*>())
        if (action->isEnabled()) {
            action->setEnabled(false);
            held.actions.emplace_back(action);
        }
    std::vector<QWidget*> rest{menuBar(), table_};
    rest.insert(rest.end(), docks_.begin(), docks_.end());
    for (QToolBar* bar : findChildren<QToolBar*>(Qt::FindDirectChildrenOnly)) rest.push_back(bar);
    for (QWidget* widget : rest)
        if (widget->isEnabled()) {
            widget->setEnabled(false);
            held.widgets.emplace_back(widget);
        }
    return held;
}

void MainWindow::endChoosing() {
    if (!choosing_) return;
    const ChoosingAvatar was = std::move(*choosing_);
    choosing_.reset();
    for (const QPointer<QWidget>& widget : was.widgets)
        if (widget) widget->setEnabled(true);
    for (const QPointer<QAction>& action : was.actions)
        if (action) action->setEnabled(true);
    if (layout_ != was.layout) setViewLayout(was.layout);
    session_.previewBody(nullptr);
    shelf_->simulate()->setChecked(was.playing);
    say({});
    refresh();
}

void MainWindow::stopChoosing() {
    if (choosing_ && choosing_->dialog) choosing_->dialog->reject();
}

bool MainWindow::wear(const std::shared_ptr<const Avatar>& avatar) {
    const std::shared_ptr<const Avatar>& worn = session_.document().avatar();
    if (worn && *worn == *avatar) return true;  // the one that is on: nothing to change
    shelf_->simulate()->setChecked(false);      // the cloth starts again on another body
    const auto toBePlaced = [this] {
        const Document& doc = session_.document();
        return std::ranges::count_if(doc.measurements(), [&](MeasurementId id) { return !doc.get(id).placed(); });
    };
    const auto before = toBePlaced();
    if (!answer(session_.run(session::SetAvatar{avatar}))) return false;
    if (toBePlaced() > before) say("This avatar has another shape: place the measurements on it again, with their Place buttons under Parameters.");
    return true;
}

void MainWindow::openSample(std::size_t index) {
    const session::Sample& sample = session::samples().at(index);
    session_.note("Open sample " + std::to_string(index + 1));
    Document document = sample.build();
    // The project's avatars are read as they are: in cm, y up, where they should stand.
    const QString path = assetsFolder() + "/" + sample.avatar;
    const std::expected<BodySurface, QString> file = readSurface(path);
    const std::expected<std::shared_ptr<const Avatar>, QString> avatar =
        file ? avatarFrom(*file, path, {}) : std::unexpected(file.error());
    if (avatar) document.setAvatar(*avatar);
    if (!open(std::move(document), sample.name)) return;
    if (!avatar) say(avatar.error(), true);  // opened all the same, on the body that was there
}

//----------------------------------------------------------------------------
// Recovery copies: kept while a run lasts, offered after one that stopped, and
// made one last time after an error the window cannot go on from. Each run
// holds its folder until the window goes.

MainWindow::~MainWindow() {
    // Not closed: a copy of unsaved work stays for the next start. After an error the log stays too, for a report.
    if (!autosave_) return;
    autosave_.reset();  // waits for a copy being written
    if (!failed_) {
        session_.endLog();
        session::writeCrashDumpTo({});
    }
    recoveryLock_.reset();
    if (!failed_ && !session::hasRecovery(recoveryFolder_.toStdString())) QDir(recoveryFolder_).removeRecursively();
}

// Each run keeps its copy in a folder of its own, and holds a lock there while
// it runs: a folder whose lock can be taken is of a run that has stopped.
void MainWindow::keepRecoveryIn(const QString& folder, double waitSeconds) {
    const QString own = QDir(folder).absoluteFilePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
    auto lock = std::make_unique<QLockFile>(own + "/running");
    lock->setStaleLockTime(0);  // only a program that has stopped gives its lock up, however old it is
    if (!QDir().mkpath(own) || !lock->tryLock()) {
        say("No recovery copies can be kept: " + own + " cannot be written. Save your work often.", true);
        return;
    }
    recoveryFolder_ = own;
    recoveryLock_ = std::move(lock);
    session_.keepLog(session::actionLogIn(own.toStdString()), versionLine().toStdString());
    session::writeCrashDumpTo(session::crashDumpIn(own.toStdString()));
    autosave_ = std::make_unique<session::Autosave>(own.toStdString(), waitSeconds);
    offerRecovery(folder);
}

// The copies that stopped runs left, the newest first: each is opened or
// deleted, or kept to be offered at the next start. A run that did not end as
// it should gets a crash report first, in "crash-reports" beside the folder.
void MainWindow::offerRecovery(const QString& folder) {
    const QString reports = QDir::cleanPath(folder + "/../crash-reports");
    QString reported;  // where the newest report is, in words
    const auto sayOfReport = [&] {
        if (!reported.isEmpty()) say("Twintailor did not close properly last time. " + reported);
    };
    const QFileInfoList left = QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const QFileInfo& run : left) {
        const QString theirs = run.absoluteFilePath();
        if (theirs == recoveryFolder_) continue;
        QLockFile lock(theirs + "/running");
        lock.setStaleLockTime(0);
        if (!lock.tryLock()) continue;  // that run is still going
        const auto remove = [&] {
            lock.unlock();
            QDir(theirs).removeRecursively();
        };
        const std::string stopped = theirs.toStdString();
        const QString when = QFileInfo(QString::fromStdString(session::actionLogIn(stopped))).lastModified().toString("yyyy-MM-dd HH-mm-ss");
        const std::optional<std::string> report = session::keepCrashReport(stopped, reports.toStdString(), when.toStdString());
        if (report && reported.isEmpty())
            reported = QString("A crash report is in %1").arg(QDir::toNativeSeparators(QString::fromStdString(*report)));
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
        if (!reported.isEmpty()) question += "\n\n" + reported;
        QMessageBox box(QMessageBox::Question, "Twintailor", question, QMessageBox::Open | QMessageBox::Discard | QMessageBox::Cancel, this);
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
        if (!open(std::move(copy->scene.document), title, std::move(copy->scene.state))) return;
        path_ = QString::fromStdString(copy->path);  // Save writes it to its own file, if it had one
        session_.markUnsaved();
        // Copied again before the old copy goes, so that there is one all along.
        autosave_->write(session_, copy->title, copy->path);
        if (const std::optional<std::string> problem = autosave_->wait()) {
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
    if (!autosave_) return;
    if (const std::optional<std::string> problem = autosave_->wait()) say(QString::fromStdString(*problem), true);
}

void MainWindow::endRecovery() {
    if (!autosave_) return;
    autosave_->forget();
    autosave_.reset();
    session_.endLog();
    session::writeCrashDumpTo({});
    recoveryLock_.reset();
    QDir(recoveryFolder_).removeRecursively();
}

void MainWindow::cannotGoOn(const QString& error) {
    if (std::exchange(failed_, true)) return;
    timer_->stop();
    try {
        session_.note("Error: " + error.toStdString());
    } catch (const std::exception&) {  // NOLINT(bugprone-empty-catch): out of memory, most likely: the report goes without the words
    }
    const QString words = QString("Twintailor met an error it cannot go on from, and has to close (%1).\n\n").arg(error) + copyBeforeEnding();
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
        if (!session_.unsaved()) return "Nothing was unsaved.";
        if (!autosave_) return "No recovery copy could be kept: the changes since the last save are lost.";
        const std::expected<void, std::string> written = autosave_->writeNow(session_, title_.toStdString(), path_.toStdString());
        if (written) return "Your unsaved work was copied. Start Twintailor again: it offers to open it.";
        return QString("Your unsaved work could not be copied (%1). Start Twintailor again: it offers an earlier copy, if there is one.")
            .arg(QString::fromStdString(written.error()));
    } catch (const std::exception& problem) {
        return QString("Your unsaved work could not be copied (%1). Start Twintailor again: it offers an earlier copy, if there is one.")
            .arg(QString::fromUtf8(problem.what()));
    }
}

} // namespace twintailor::ui
