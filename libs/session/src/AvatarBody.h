#pragma once

#include <future>
#include <memory>
#include <optional>
#include <string>

#include "twintailor/core/Avatar.h"
#include "twintailor/sim/Body.h"

namespace twintailor::session {

class AvatarBody {
public:
    AvatarBody() = default;
    ~AvatarBody();  // work under way is given up
    AvatarBody(const AvatarBody&) = delete;
    AvatarBody& operator=(const AvatarBody&) = delete;

    // Takes the document's avatar; none: no body. True: it is another body than
    // the one there was, and the work on it has begun. Work on the one before is
    // given up: nothing waits for a body that is no longer wanted.
    bool follow(const std::shared_ptr<const Avatar>& avatar);
    // Takes the work if it is done. Returns why it failed, the one time it does.
    [[nodiscard]] std::optional<std::string> takeIfReady();

    // Whether this avatar can be collided with now (none always can).
    bool readyFor(const std::shared_ptr<const Avatar>& avatar) const { return !m_preparing.valid() && !m_problem && m_of == avatar; }
    // Why there will be no body to collide with.
    const std::optional<std::string>& problem() const { return m_problem; }
    // How far the work has got, from 0 to 1; empty while none is under way.
    std::optional<double> progress() const;
    // What the cloth collides with: nothing until it is ready.
    const sim::Body& prepared() const { return m_prepared; }
    // The avatar's surface, there from the moment it is followed.
    const BodySurface& surface() const { return *m_surface; }

    // A body shown in place of the avatar's; null: the avatar's own. Whether that is another one to show.
    bool showInstead(std::shared_ptr<const BodySurface> other);
    bool showingInstead() const { return m_instead != nullptr; }
    const std::shared_ptr<const BodySurface>& shown() const { return m_instead ? m_instead : m_surface; }

private:
    void giveUp();

    std::shared_ptr<const Avatar> m_of;  // the avatar the body is of
    sim::Body m_prepared;
    std::shared_ptr<const BodySurface> m_surface = std::make_shared<const BodySurface>();
    std::shared_ptr<const BodySurface> m_instead;
    std::future<sim::Body> m_preparing;
    std::shared_ptr<sim::Progress> m_progress;  // of the body being worked out; the work holds it too
    std::optional<std::string> m_problem;       // why that work failed
};

}  // namespace twintailor::session
