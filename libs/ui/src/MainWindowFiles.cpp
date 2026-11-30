// Documents opened, saved and exported, and what the program remembers between
// runs: where the file dialogs start, and View > Instances in violet.

#include "twintailor/ui/MainWindow.h"

#include <QAction>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <array>
#include <new>

#include "twintailor/core/File.h"
#include "twintailor/session/Samples.h"
#include "twintailor/ui/TableView.h"
#include "MainWindowShared.h"

namespace twintailor::ui {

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

} // namespace twintailor::ui
