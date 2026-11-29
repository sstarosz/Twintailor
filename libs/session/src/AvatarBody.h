#pragma once
// Private to the library: the body of a session. The document's avatar is made
// ready for the cloth to meet, in the background, and another may be shown in
// its place while one is being chosen.
//
//   if (body.follow(doc.avatar())) startTheClothAgain();  // another body
//   if (std::optional<std::string> failed = body.takeIfReady()) tell(*failed);
//   if (body.readyFor(doc.avatar())) simulation.setBody(body.prepared());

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
    std::optional<std::string> takeIfReady();

    // Whether this avatar can be collided with now (none always can).
    bool readyFor(const std::shared_ptr<const Avatar>& avatar) const { return !preparing_.valid() && !problem_ && of_ == avatar; }
    // Why there will be no body to collide with.
    const std::optional<std::string>& problem() const { return problem_; }
    // How far the work has got, from 0 to 1; empty while none is under way.
    std::optional<double> progress() const;
    // What the cloth collides with: nothing until it is ready.
    const sim::Body& prepared() const { return prepared_; }
    // The avatar's surface, there from the moment it is followed.
    const BodySurface& surface() const { return *surface_; }

    // A body shown in place of the avatar's; null: the avatar's own. Whether that is another one to show.
    bool showInstead(std::shared_ptr<const BodySurface> other);
    bool showingInstead() const { return instead_ != nullptr; }
    const std::shared_ptr<const BodySurface>& shown() const { return instead_ ? instead_ : surface_; }

private:
    void giveUp();

    std::shared_ptr<const Avatar> of_;  // the avatar the body is of
    sim::Body prepared_;
    std::shared_ptr<const BodySurface> surface_ = std::make_shared<const BodySurface>();
    std::shared_ptr<const BodySurface> instead_;
    std::future<sim::Body> preparing_;
    std::shared_ptr<sim::Progress> progress_;  // of the body being worked out; the work holds it too
    std::optional<std::string> problem_;       // why that work failed
};

} // namespace twintailor::session
