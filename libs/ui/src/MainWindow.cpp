// The window put together, and what it shows: frame by frame, after a change,
// and as gestures, tools and the selection change. What its parts report is
// connected in MainWindowWiring.cpp; menus, files, recovery copies, avatars and
// typed values have a file each.

#include "twintailor/ui/MainWindow.h"

#include <QAction>
#include <QCoreApplication>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QLabel>
#include <QLockFile>
#include <QProgressBar>
#include <QScreen>
#include <QShortcut>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <algorithm>

#include "twintailor/core/Text.h"
#include "twintailor/ui/AttributeEditor.h"
#include "twintailor/ui/Outliner.h"
#include "twintailor/ui/ParametersPanel.h"
#include "twintailor/ui/SpaceView.h"
#include "twintailor/ui/TableView.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"
#include "MainWindowShared.h"

namespace twintailor::ui {

namespace {

QDockWidget* makeDock(const QString& title, QWidget* content, QMainWindow* window) {
    auto* dock = new QDockWidget(title, window);
    dock->setObjectName(title);
    dock->setWidget(content);
    dock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    return dock;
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
    QDockWidget* parametersDock = makeDock("Parameters", parameters_, this);
    QDockWidget* attributesDock = makeDock("Attribute Editor", attributes_, this);
    addDockWidget(Qt::LeftDockWidgetArea, outlinerDock);
    splitDockWidget(outlinerDock, parametersDock, Qt::Vertical);
    addDockWidget(Qt::RightDockWidgetArea, attributesDock);
    // Docks stacked as tabs show their tabs on top, as Maya's do.
    setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
    resizeDocks({outlinerDock, attributesDock}, {240, 300}, Qt::Horizontal);
    docks_ = {outlinerDock, parametersDock, attributesDock};

    help_ = new QLabel(this);
    help_->setObjectName("helpLine");
    // The help line gives way to the numbers beside it: cut at its own edge, not
    // painted over them; the whole of it is in its tooltip.
    help_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pointerAt_ = new QLabel(this);
    pointerAt_->setObjectName("pointerAt");
    pointerAt_->setStyleSheet(theme::textColour(theme::quiet));
    frameTimesLine_ = new QLabel(this);
    frameTimesLine_->setObjectName("frameTimes");
    frameTimesLine_->setMinimumWidth(1);  // whole where there is room; cut, after the help line, where there is not
    frameTimesLine_->setStyleSheet(theme::textColour(theme::quiet));
    frameTimesLine_->hide();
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
    statusBar()->addPermanentWidget(frameTimesLine_);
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
    if (bodyAction_) bodyAction_->setChecked(shown);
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

void MainWindow::showSpace() {
    if (!space_->isVisible()) return;
    // While an avatar is chosen: no gizmo and nothing marked, and the new body is solid.
    const bool choosing = choosing_.has_value();
    space_->show(session_, choosing ? Tool::Select : drafting_.tool,
                 {.selected = choosing ? std::nullopt : drafting_.selection.panel,
                  .body = session_.bodyPresent(),
                  .floorGrid = floorGridAction_->isChecked(),
                  .mesh = shelf_->mesh()->isChecked(),
                  .seams = choosing ? std::vector<SeamId>{} : drafting_.selection.seams,
                  .seeThroughBody = !choosing && session_.bodySeeThrough(),
                  .markInstances = markInstancesAction_->isChecked(),
                  .measures = !choosing && (measurementsAction_->isChecked() || session::measuring(drafting_.tool)),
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
    if (panel == drafting_.selection.panel && drafting_.selection.seams.empty() && drafting_.selection.edges.empty()) return;
    drafting_.handle(session_, session::SelectPanel{panel});
    refresh();
}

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
    say(hintFor(mode));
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
    outliner_->showPanelStates(session_.hiddenPanels(), session_.inactivePanels());
    outliner_->showSeamStates(session_.hiddenSeams());
    showMeshCounts();
    attributes_->showOpenSeams(session_.cloth().open);
    if (autosave_)
        if (const std::optional<std::string> problem =
                autosave_->update(session_, static_cast<double>(clock_.nsecsElapsed()) / 1e9, title_.toStdString(), path_.toStdString()))
            say(QString::fromStdString(*problem), true);
    showUnsaved();  // the cloth moves without a change of the document
    frameTimes_.took(session::FrameTimes::Work::Tick, static_cast<double>(took.nsecsElapsed()) / 1e6);
    showFrameTimes();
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

void MainWindow::showFrameTimes() {
    if (frameTimesLine_->isHidden()) return;
    const double now = static_cast<double>(clock_.nsecsElapsed()) / 1e6;
    if (frameTimesShownAt_ && now - *frameTimesShownAt_ < 250.0) return;
    frameTimesShownAt_ = now;
    std::optional<session::FrameTimes::Cloth> cloth;
    if (session_.clothShown()) {
        std::size_t particles = 0;
        for (const sim::PanelMesh& panel : session_.cloth().mesh->panels) particles += panel.points.size();
        cloth = session::FrameTimes::Cloth{.stepMilliseconds = session_.cloth().stepMilliseconds,
                                           .particles = particles,
                                           .running = session_.simulating(),
                                           .sewing = session_.cloth().sewing};
    }
    frameTimesLine_->setText(QString::fromStdString(frameTimes_.text(cloth)));
    frameTimesLine_->setToolTip(frameTimesLine_->text());
}

// What the selected panel's cloth came to. Worked out again only when a new
// mesh was made or another panel was chosen, not every frame.
void MainWindow::showMeshCounts() {
    const std::optional<PanelId> panel = drafting_.selection.panel;
    if (session_.meshesMade() == countedMesh_ && panel == countedPanel_) return;
    countedMesh_ = session_.meshesMade();
    countedPanel_ = panel;
    std::optional<AttributeEditor::MeshCounts> counts;
    const sim::ClothMesh& mesh = *session_.mesh();
    for (std::size_t i = 0; panel && i < mesh.panels.size(); ++i) {
        if (!(mesh.panels[i].panel == *panel)) continue;
        counts = AttributeEditor::MeshCounts{.particles = mesh.panels[i].points.size(), .triangles = mesh.panels[i].triangles.size()};
        for (const sim::Stitch& stitch : mesh.stitches) counts->stitches += stitch.panelA == i || stitch.panelB == i;
    }
    attributes_->showMesh(counts);
}

void MainWindow::showProblem(const session::Problem& problem) {
    problemShownAt_ = session_.editor().version();
    table_->showProblem(problem);
}

bool MainWindow::answer(const std::expected<void, std::string>& done, ValueField* field, const QElapsedTimer* since) {
    if (!done) {
        const QString why = QString::fromStdString(done.error());
        say("Not changed: " + why, true);
        const QPointer<ValueField> marked = field;
        refresh();  // first: showing a field takes its mark off
        if (marked) marked->refuse(why);
        else if (const std::optional<session::Problem> where = session_.problem()) showProblem(*where);  // the field shows its own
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
    if (problemShownAt_ != session_.editor().version()) table_->clearProblem();  // a change since: it is over
    if (!gesturing_) closeTypingIfOver();  // (a gesture that took the length away opens the bar again on another)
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
    shelf_->setMode(drafting_.mode());
    outliner_->show(doc, shapes, selected, bodyNow(), seams, settingChosen_);
    exportAction_->setEnabled(session_.hasGarment());
    for (QAction* onPanel : {shelf_->instance(), shelf_->mirroredInstance(), shelf_->bake(), shelf_->placeFromTable()}) onPanel->setEnabled(selected.has_value());
    const std::vector<PanelId> chosen = drafting_.selection.panels();
    shelf_->resetSelected()->setEnabled(!chosen.empty());
    shelf_->sewAsSource()->setEnabled(std::ranges::any_of(chosen, [&](PanelId panel) { return doc.contains(panel) && doc.instanceOf(panel); }));
    parameters_->show(doc, shapes);
    // Looking back only at a step of the selected panel.
    if (viewUntil_ && (!selected || !doc.contains(*viewUntil_) || !(doc.panelOf(*viewUntil_) == *selected))) viewUntil_.reset();
    showAllSteps_->setEnabled(viewUntil_.has_value());
    if (viewUntil_) past_ = evaluateUpTo(doc, *viewUntil_);
    std::optional<AttributeEditor::Settings> settings;
    if (settingChosen_ == Outliner::Setting::simulation) settings = AttributeEditor::SimulationNow{.ground = session_.groundPresent()};
    if (settingChosen_ == Outliner::Setting::fabric) settings = doc.fabric();
    attributes_->show(doc, shapes, selected, viewUntil_, seams, settings);
    table_->show(doc, viewUntil_ ? past_ : shapes, selected, drafting_.selection.corners, drafting_.tool, drafting_.selection.others, seams, drafting_.mode(),
                 drafting_.selection.edges);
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
    if (bodyAction_) bodyAction_->setChecked(session_.bodyPresent());  // as the file that was opened has it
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
    if (!done.notice.empty()) say(QString::fromStdString(done.notice), done.refused);
    else if ((std::holds_alternative<session::MoveCorner>(gesture) || std::holds_alternative<session::MovePanel>(gesture)) && helpLine() != pausedHint) say({});
    if (done.refused && done.problem) showProblem(*done.problem);
    shelf_->setTool(drafting_.tool);  // a drawing tool that has done its work is back to Select
    refresh();
    frameTimes_.took(session::FrameTimes::Work::Change, static_cast<double>(took.nsecsElapsed()) / 1e6);
    if (done.typeLength) {
        // The length is a field of a layer, but it is typed on the table, where the edge is: the
        // Attribute Editor is the back end of this, not the way to work.
        // A length that is a parameter alone is typed as the parameter: what it holds is shown.
        const session::Outcome::LengthField& wanted = *done.typeLength;
        const Field field = fields(session_.document().get(wanted.operation))[wanted.field.index];
        const Expr value = wanted.parameter ? session_.document().get(*wanted.parameter).value : field.value;
        const std::optional<double> number = asNumber(value);
        const std::string now = number ? formatValue(*number, field.unit) : "= " + formatExpr(value, session_.document());
        lengthText_ = QString::fromStdString(now);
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
        const auto text = [&](const Expr& value, Unit unit) {
            const std::optional<double> number = asNumber(value);
            return QString::fromStdString(number ? formatValue(*number, unit) : "= " + formatExpr(value, session_.document()));
        };
        table_->openPleats(*done.setPleats, {.count = text(pleats.count, Unit::None),
                                             .depth = text(pleats.depth, Unit::Length),
                                             .hipDown = text(pleats.hipDown, Unit::Length),
                                             .hipWidth = text(pleats.hipWidth, Unit::Length),
                                             .hips = QString::fromStdString(done.setPleats->hips),
                                             .kind = pleats.kind});
    } else if ((lengthGesture && !table_->lengthEditor()) || std::holds_alternative<session::NameLength>(gesture) || std::holds_alternative<session::PleatEdge>(gesture)) {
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

void MainWindow::say(const QString& words, bool problem) {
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

} // namespace twintailor::ui
