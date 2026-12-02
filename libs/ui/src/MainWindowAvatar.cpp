// The avatar: read from a file, chosen in its dialog while the 3D view shows it,
// put on, and brought by a sample.

#include "twintailor/ui/MainWindow.h"

#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
#include <QMenuBar>
#include <QToolBar>
#include <new>

#include "twintailor/session/Samples.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/ObjRead.h"
#include "twintailor/ui/AttributeEditor.h"
#include "twintailor/ui/AvatarDialog.h"
#include "twintailor/ui/TableView.h"
#include "MainWindowShared.h"

namespace twintailor::ui {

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

} // namespace twintailor::ui
