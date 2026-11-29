// Unit tests of AvatarBody.cpp: the avatar followed, made ready in the
// background, and another shown in its place.

#include <chrono>
#include <memory>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Limb.h"
#include "AvatarBody.h"
#include "twintailor/sim/AvatarImport.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

std::shared_ptr<const Avatar> ball(double radius) {
    return std::make_shared<const Avatar>(sim::avatarOf(tests::limb({0, 100, 0}, {0, 100, 0}, radius, radius), "ball.obj"));
}

} // namespace

TEST_CASE("another avatar is another body, there to be seen at once and ready to be met a moment later")
{
    AvatarBody body;
    EXPECT((body.readyFor(nullptr) && !body.follow(nullptr)), "no avatar is no work");
    const std::shared_ptr<const Avatar> small = ball(10);
    REQUIRE(body.follow(small));
    EXPECT((body.surface() == small->surface && body.progress().has_value()), "its surface is there while it is worked out");
    EXPECT((!body.follow(small) && !body.follow(std::make_shared<const Avatar>(*small))), "the same shape again is the body that is there");

    const std::shared_ptr<const Avatar> again = std::make_shared<const Avatar>(*small);
    body.follow(again);
    for (int i = 0; i < 500 && !body.readyFor(again); ++i) {
        REQUIRE(!body.takeIfReady());
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT((body.readyFor(again) && body.prepared().field && !body.progress() && !body.problem()), "ready");
    EXPECT((body.follow(ball(15)) && !body.prepared().field), "another takes its place: nothing to meet until it is ready");
}

TEST_CASE("a body shown in place of the avatar's is only shown")
{
    AvatarBody body;
    body.follow(ball(10));
    const auto other = std::make_shared<const BodySurface>(ball(20)->surface);
    EXPECT((body.showInstead(other) && !body.showInstead(other)), "another to show, once");
    EXPECT((body.showingInstead() && body.shown() == other && !(body.surface() == *other)), "the avatar's stays what it is");
    EXPECT((body.showInstead(nullptr) && !body.showingInstead() && *body.shown() == body.surface()), "its own again");
}
