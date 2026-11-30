#include "twintailor/session/Session.h"

#include <filesystem>
#include <format>
#include <system_error>

#include "twintailor/core/File.h"
#include "SessionState.h"

namespace twintailor::session {

Session::Session(Document document, Threading threading) : editor_(std::move(document)), state_(std::make_unique<State>(threading)) {
    followAvatar();
}

Session::~Session() = default;

// ---- The log -------------------------------------------------------------------------

void Session::keepLog(std::string file, std::string heading) { state_->log.emplace(std::move(file), std::move(heading)); }

void Session::note(std::string_view what) {
    if (state_->log) state_->log->note(what);
}

void Session::endLog() {
    if (!state_->log) return;
    const std::string file = state_->log->file();
    state_->log.reset();
    std::error_code ignored;
    std::filesystem::remove(filePath(file), ignored);
}

void Session::noteCommand(std::string_view name) { note(name); }

void Session::notePreview(Edit edit, std::string_view name) {
    const std::pair shown{edit.number, name};
    if (!state_->log || state_->previewed == shown) return;
    state_->previewed = shown;
    note(std::format("{}, previewed", name));
}

// ---- Commands, edits and the history -------------------------------------------------

Edit Session::begin() {
    const Edit edit = editor_.begin();
    letGoAfterThePull();
    return edit;
}

void Session::commit(Edit edit) {
    if (editor_.editing(edit) && editor_.unfinished()) note("Commit");
    editor_.commit(edit);
    letGoAfterThePull();
}

bool Session::cancel(Edit edit) {
    if (editor_.editing(edit) && editor_.unfinished()) note("Cancel");
    const bool taken = editor_.cancel(edit);  // the drape of the state before comes back at the next update
    letGoAfterThePull();
    return taken;
}

bool Session::undo() {
    if (editor_.canUndo()) note("Undo");
    const bool moved = editor_.undo();
    if (moved) pauseForChange();
    letGoAfterThePull();
    return moved;
}

bool Session::redo() {
    if (editor_.canRedo()) note("Redo");
    const bool moved = editor_.redo();
    if (moved) pauseForChange();
    letGoAfterThePull();
    return moved;
}

// ---- Following the document ----------------------------------------------------------

std::optional<std::string> Session::update(bool meshWanted) {
    followBody();
    std::optional<std::string> news;
    if (meshWanted) {
        followShapes(false);
        state_->simulation->run(simulating() && bodyReady());  // and while the cloth is held: the simulation sees to that
        state_->simulation->advance();
        news = takeNews();
    } else {
        state_->simulation->run(false);
        // An undo or redo brings its drape back all the same: a file holds the cloth there is.
        if (editor_.step() != state_->shownStep) followShapes(false);
        news = takeNews();
    }
    if (!news) news = std::exchange(state_->toTell, std::nullopt);  // anything else is told next time
    if (news) {
        note("A problem to tell:");  // two lines: nothing is put together while memory may be short
        note(*news);
    }
    return news;
}

void Session::followBody() {
    followAvatar();
    if (std::optional<std::string> failed = state_->body.takeIfReady()) state_->toTell = std::move(failed);
    forgetTheGone();
}

} // namespace twintailor::session
