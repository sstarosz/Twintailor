#include "AvatarBody.h"

#include <chrono>
#include <exception>
#include <format>
#include <utility>

namespace twintailor::session {

namespace {

// The avatar's own surface, which lasts as long as it is held; an empty one for no avatar.
std::shared_ptr<const BodySurface> surfaceOf(const std::shared_ptr<const Avatar>& avatar) {
    if (!avatar) return std::make_shared<const BodySurface>();
    return {avatar, &avatar->surface};
}

} // namespace

AvatarBody::~AvatarBody() { giveUp(); }  // the future waits for its work, which now ends soon

void AvatarBody::giveUp() {
    if (progress_) progress_->stop = true;
}

bool AvatarBody::follow(const std::shared_ptr<const Avatar>& avatar) {
    if (avatar == of_) return false;
    // The same shape read again (a sample opened after another) is the body that is there already.
    const bool same = avatar && of_ && avatar->surface == of_->surface;
    of_ = avatar;
    if (same) return false;
    problem_.reset();
    prepared_ = sim::Body{};
    surface_ = surfaceOf(avatar);
    giveUp();  // first: replacing its future waits for the work to end
    progress_ = avatar ? std::make_shared<sim::Progress>() : nullptr;
    // The background work holds the surface too, which never changes; and how it gets on.
    preparing_ = avatar ? std::async(std::launch::async,
                                     [surface = surface_, progress = progress_] { return sim::bodyFrom(*surface, progress.get()); })
                        : std::future<sim::Body>{};
    return true;
}

std::optional<std::string> AvatarBody::takeIfReady() {
    if (!preparing_.valid() || preparing_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return std::nullopt;
    try {
        prepared_ = preparing_.get();
        return std::nullopt;
    } catch (const std::exception& problem) {
        problem_ = std::format("The avatar could not be made ready for the cloth ({}), so the cloth waits. Save your work and start Twintailor again.",
                               problem.what());
        return problem_;
    }
}

std::optional<double> AvatarBody::progress() const {
    if (!preparing_.valid() || !progress_) return std::nullopt;
    return static_cast<double>(progress_->done.load());
}

bool AvatarBody::showInstead(std::shared_ptr<const BodySurface> other) {
    if (instead_ == other) return false;
    instead_ = std::move(other);
    return true;
}

} // namespace twintailor::session
