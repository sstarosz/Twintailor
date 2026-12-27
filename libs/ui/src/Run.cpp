#include "twintailor/ui/Run.h"

#include <QMessageBox>
#include <QStandardPaths>
#include <cstddef>
#include <cstdlib>
#include <exception>

#include "twintailor/session/CrashDump.h"
#include "twintailor/ui/Application.h"
#include "twintailor/ui/MainWindow.h"
#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

namespace {

constexpr std::size_t tShirtBody = 5;  // its place in session::samples()

}  // namespace

int run(int argc,
        char** argv) {
    Application app(argc, argv);
    // A crash writes a dump, once the window has said where (keepRecoveryIn).
    session::catchCrashes();
    QApplication::setApplicationName("Twintailor");
    try {
        theme::apply(app);
        MainWindow window;
        // An error nothing else handles: the work is copied, the window says so,
        // and the program ends. At once: what may be broken is not closed down
        // in order, and the copy stays for the next start.
        QObject::connect(&window, &MainWindow::mustEnd, &window, [] { std::_Exit(EXIT_FAILURE); });
        app.handleErrors([&window](const QString& error) { window.cannotGoOn(error); });
        try {
            window.openSample(tShirtBody);
            window.show();
            const QString own = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
            window.keepSettingsIn(own + "/settings.ini");
            // Unsaved work is copied here after every change, and offered again if the program stopped before it was saved.
            window.keepRecoveryIn(own + "/recovery");
        } catch (const std::exception& problem) {
            window.show();
            window.cannotGoOn(QString::fromUtf8(problem.what()));
        }
        const int ended = QApplication::exec();
        app.handleErrors({});  // the window it goes to is about to go
        return ended;
    } catch (const std::exception& problem) {
        QMessageBox::critical(nullptr, "Twintailor", QString("Twintailor could not start (%1).").arg(QString::fromUtf8(problem.what())));
        return EXIT_FAILURE;
    }
}

}  // namespace twintailor::ui
