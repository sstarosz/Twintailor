#include "AvatarBody.h"

#include <chrono>
#include <exception>
#include <format>
#include <utility>

namespace twintailor::session {

namespace {

// The avatar's own surface, which lasts as long as it is held; an empty one for no avatar.
std::shared_ptr<const BodySurface> surfaceOf(const std::shared_ptr<const Avatar>& avatar) {
    if (!avatar) {
        return std::make_shared<const BodySurface>();
    }
    return {avatar, &avatar->surface};
}

} // namespace

AvatarBody::~AvatarBody() { giveUp(); }  // the future waits for its work, which now ends soon

void AvatarBody::giveUp() {
    if (m_progress) {
        m_progress->stop = true;
    }
}

bool AvatarBody::follow(const std::shared_ptr<const Avatar>& avatar) {
    if (avatar == m_of) {
        return false;
    }
    // The same shape read again (a sample opened after another) is the body that is there already.
    const bool same = avatar && m_of && avatar->surface == m_of->surface;
    m_of = avatar;
    if (same) {
        return false;
    }
    m_problem.reset();
    m_prepared = sim::Body{};
    m_surface = surfaceOf(avatar);
    giveUp();  // first: replacing its future waits for the work to end
    m_progress = avatar ? std::make_shared<sim::Progress>() : nullptr;
    // The background work holds the surface too, which never changes; and how it gets on.
    m_preparing = avatar ? std::async(std::launch::async,
                                      [surface = m_surface, progress = m_progress] { return sim::bodyFrom(*surface, progress.get()); })
                        : std::future<sim::Body>{};
    return true;
}

std::optional<std::string> AvatarBody::takeIfReady() {
    if (!m_preparing.valid() || m_preparing.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return std::nullopt;
    }
    try {
        m_prepared = m_preparing.get();
        return std::nullopt;
    } catch (const std::exception& problem) {
        m_problem = std::format("The avatar could not be made ready for the cloth ({}), so the cloth waits. Save your work and start Twintailor again.",
                                problem.what());
        return m_problem;
    }
}

std::optional<double> AvatarBody::progress() const {
    if (!m_preparing.valid() || !m_progress) {
        return std::nullopt;
    }
    return static_cast<double>(m_progress->done.load());
}

bool AvatarBody::showInstead(std::shared_ptr<const BodySurface> other) {
    if (m_instead == other) {
        return false;
    }
    m_instead = std::move(other);
    return true;
}

} // namespace twintailor::session
