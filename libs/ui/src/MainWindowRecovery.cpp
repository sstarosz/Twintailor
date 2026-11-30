// Recovery copies: kept while a run lasts, offered after one that stopped, and
// made one last time after an error the window cannot go on from. Each run
// holds its folder until the window goes.

#include "twintailor/ui/MainWindow.h"

#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QUuid>

#include "twintailor/session/CrashDump.h"
#include "twintailor/session/CrashReport.h"
#include "twintailor/ui/Version.h"

namespace twintailor::ui {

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
