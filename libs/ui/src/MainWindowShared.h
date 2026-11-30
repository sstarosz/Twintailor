#pragma once
// Private to the library: what the files of MainWindow share.
//
//   const Waiting waiting;  // the pointer says "wait" until the end of the block

#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QString>

namespace twintailor::ui {

// The avatars that come with the program: the build and an installed
// package put the project's assets/ beside it (cmake/Twintailor.cmake).
inline QString assetsFolder() { return QCoreApplication::applicationDirPath() + "/assets"; }

inline constexpr const char* patternFiles = "Patterns (*.twintail)";

// A file named in a folder; the name alone where there is no folder to name.
inline QString inFolder(const QString& folder, const QString& name) { return folder.isEmpty() ? name : QDir(folder).filePath(name); }

// The pointer that says "wait", for as long as this is there.
struct Waiting {
    Waiting() { QGuiApplication::setOverrideCursor(Qt::WaitCursor); }
    ~Waiting() { QGuiApplication::restoreOverrideCursor(); }
    Waiting(const Waiting&) = delete;
    Waiting& operator=(const Waiting&) = delete;
};

// The help line while the cloth plays, and while Play waits for a new body.
inline constexpr const char* playingHint = "Playing: drag the cloth in 3D to pull it.";
inline constexpr const char* waitingHint = "Preparing the avatar. The cloth starts when it is ready.";
// After a change has paused the cloth (Session).
inline constexpr const char* pausedHint = "The change paused the cloth: press Space to play it again.";

} // namespace twintailor::ui
