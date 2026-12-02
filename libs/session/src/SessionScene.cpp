#include "twintailor/session/Session.h"

#include <algorithm>

#include "SessionState.h"

namespace twintailor::session {

namespace {

// Puts `id` into the list or takes it out; whether that changed anything.
template <class Id>
bool keep(std::vector<Id>& list, Id id, bool in) {
    if (std::ranges::contains(list, id) == in) return false;
    if (in) list.push_back(id);
    else std::erase(list, id);
    return true;
}

} // namespace

// ---- Panels hidden and deactivated, seams hidden ---------------------------------

void Session::setPanelShown(PanelId panel, bool shown) {
    if (!document().contains(panel) || !keep(state_->scene.hidden, panel, !shown)) return;
    note(shown ? "Show a panel" : "Hide a panel");
    ++state_->sceneVersion;
}

bool Session::panelShown(PanelId panel) const { return !std::ranges::contains(state_->scene.hidden, panel); }
const std::vector<PanelId>& Session::hiddenPanels() const { return state_->scene.hidden; }

void Session::setPanelActive(PanelId panel, bool active) {
    if (!document().contains(panel) || !keep(state_->scene.frozen, panel, !active)) return;
    note(active ? "Activate a panel" : "Deactivate a panel");
    pauseForChange();
    if (!active && state_->held && state_->cloth.mesh->panels[state_->held->panel].panel == panel) release();
    state_->simulation->leaveOut(state_->scene.frozen);
    ++state_->sceneVersion;
}

bool Session::panelActive(PanelId panel) const { return !std::ranges::contains(state_->scene.frozen, panel); }
const std::vector<PanelId>& Session::inactivePanels() const { return state_->scene.frozen; }

void Session::setSeamShown(SeamId seam, bool shown) {
    if (!document().contains(seam) || !keep(state_->scene.hiddenSeams, seam, !shown)) return;
    note(shown ? "Show a seam" : "Hide a seam");
    ++state_->sceneVersion;
}

bool Session::seamShown(SeamId seam) const { return !std::ranges::contains(state_->scene.hiddenSeams, seam); }
const std::vector<SeamId>& Session::hiddenSeams() const { return state_->scene.hiddenSeams; }

// A panel or seam that is gone takes with it what was set for it: its id may be given out again.
void Session::forgetTheGone() {
    if (eraseGone(state_->scene.hidden, document()) > 0) ++state_->sceneVersion;
    if (eraseGone(state_->scene.hiddenSeams, document()) > 0) ++state_->sceneVersion;
    if (eraseGone(state_->scene.frozen, document()) > 0) {
        state_->simulation->leaveOut(state_->scene.frozen);
        ++state_->sceneVersion;
    }
}

// ---- The body --------------------------------------------------------------------

bool Session::bodyReady() const { return state_->body.readyFor(document().avatar()); }
const std::optional<std::string>& Session::bodyProblem() const { return state_->body.problem(); }
std::optional<double> Session::bodyProgress() const { return state_->body.progress(); }
const BodySurface& Session::bodySurface() const { return state_->body.surface(); }
bool Session::bodyPresent() const { return !state_->scene.bodyHidden; }
bool Session::bodySeeThrough() const { return state_->scene.bodySeeThrough; }
bool Session::previewingBody() const { return state_->body.showingInstead(); }
const std::shared_ptr<const BodySurface>& Session::sharedBody() const { return state_->body.shown(); }

void Session::setBodyPresent(bool present) {
    if (bodyPresent() == present) return;
    note(present ? "Show the body" : "Hide the body");
    pauseForChange();  // hidden, the body takes no part
    state_->scene.bodyHidden = !present;
    ++state_->sceneVersion;
}

void Session::setBodySeeThrough(bool seeThrough) {
    if (bodySeeThrough() == seeThrough) return;
    note(seeThrough ? "See through the body" : "Make the body solid");
    state_->scene.bodySeeThrough = seeThrough;
    ++state_->sceneVersion;
}

bool Session::groundPresent() const { return !state_->scene.groundOff; }

void Session::setGroundPresent(bool present) {
    if (groundPresent() == present) return;
    note(present ? "Show the ground" : "Hide the ground");
    pauseForChange();  // the cloth meets another floor
    state_->scene.groundOff = !present;
    ++state_->sceneVersion;
}

void Session::previewBody(std::shared_ptr<const BodySurface> body) {
    if (state_->body.showInstead(std::move(body))) ++state_->sceneVersion;
}

void Session::followAvatar() {
    if (!state_->body.follow(document().avatar())) return;
    // The cloth starts again on another body; the drape on the one before is kept for undo.
    keepDrape();
    dropCloth();
    ++state_->sceneVersion;
}

} // namespace twintailor::session
