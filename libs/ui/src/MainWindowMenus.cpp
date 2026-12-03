// The menu bar.

#include "twintailor/ui/MainWindow.h"

#include <QAction>
#include <QDockWidget>
#include <QFileDialog>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>

#include "twintailor/session/Samples.h"
#include "twintailor/ui/SpaceView.h"
#include "twintailor/ui/TableView.h"
#include "twintailor/ui/Version.h"
#include "MainWindowShared.h"

namespace twintailor::ui {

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
    item(file, "New", QKeySequence::New, this, [this] {
        if (mayDiscard("starting a new pattern")) open(Document{}, "untitled");
    })->setObjectName("fileNew");
    item(file, "Open…", QKeySequence::Open, this, [this] {
        if (!mayDiscard("opening another pattern")) return;
        const QString path = QFileDialog::getOpenFileName(this, "Open", folderFor(Files::Patterns), patternFiles);
        if (!path.isEmpty()) openFile(path);
    })->setObjectName("fileOpen");
    item(file, "Save", QKeySequence::Save, this, [this] { save(); })->setObjectName("fileSave");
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
    view->addSeparator();
    bodyAction_ = view->addAction("Body");
    bodyAction_->setCheckable(true);
    bodyAction_->setChecked(session_.bodyPresent());
    bodyAction_->setToolTip("Hidden, the body is also taken out of the simulation.");
    connect(bodyAction_, &QAction::triggered, this, &MainWindow::showBody);
    seeThroughAction_ = view->addAction("See-through body");
    seeThroughAction_->setObjectName("seeThroughBody");
    seeThroughAction_->setCheckable(true);
    seeThroughAction_->setChecked(session_.bodySeeThrough());
    connect(seeThroughAction_, &QAction::triggered, this, &MainWindow::showBodySeeThrough);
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
    measurementsAction_->setToolTip("Draws the measurements' tapes on the body in 3D, with their lengths. While a measuring tool is chosen they show whatever this says.");
    connect(measurementsAction_, &QAction::triggered, this, [this] { showSpace(); });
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
    QAction* stitches = view->addAction("All stitch lines");
    stitches->setObjectName("allStitchLines");
    stitches->setCheckable(true);
    stitches->setChecked(table_->allStitchesShown());
    stitches->setToolTip("Draws the stitch lines of every seam on the table, and the numbers of its stretches, to see the whole picture.\n"
                         "Off, only the seam under the pointer, the selected seams and the one being sewn show theirs.");
    connect(stitches, &QAction::triggered, this, [this](bool on) { table_->setAllStitchesShown(on); });
    view->addAction(shelf_->mesh());
    view->addSeparator();
    // For finding what is slow: the frames as this window and this screen have them.
    QAction* frameTimes = view->addAction("Frame times");
    frameTimes->setObjectName("showFrameTimes");
    frameTimes->setCheckable(true);
    connect(frameTimes, &QAction::toggled, this, [this](bool on) {
        frameTimesLine_->setVisible(on);
        frameTimesShownAt_.reset();  // at once, not at the next quarter second
        showFrameTimes();
    });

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

} // namespace twintailor::ui
