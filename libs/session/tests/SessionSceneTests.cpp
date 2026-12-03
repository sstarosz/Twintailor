// Unit tests of SessionScene.cpp: the body, and what is hidden and frozen.

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Session.h"
#include "SessionHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

// An avatar made in memory, as one read from a file is: a ball at chest height.
std::shared_ptr<const Avatar> ball(double radius) {
    return std::make_shared<const Avatar>(sim::avatarOf(tests::limb({0, 100, 0}, {0, 100, 0}, radius, radius), "ball.obj"));
}

// Puts another avatar into the document, as loading one does.
void putOn(Session& session, std::shared_ptr<const Avatar> avatar) {
    REQUIRE(tests::change(session, [&](Document& doc) { doc.setAvatar(avatar); }, {.touches = Touches::PlacementOnly}));
}

void waitForTheBody(Session& session) {
    for (int i = 0; i < 3000 && !session.bodyReady(); ++i) {  // a large body takes many seconds in a Debug build
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(session.bodyReady());
}

} // namespace

TEST_CASE("the body is the document's avatar: shown at once, and collided with a moment later")
{
    const std::shared_ptr<const Avatar> avatar = ball(15);
    Session session;
    EXPECT((session.bodySurface().triangles.empty() && session.bodyReady()), "a new session has no body");
    const auto version = session.sceneVersion();
    putOn(session, avatar);
    EXPECT((!session.bodyReady()), "a body the session has not seen yet is not ready");
    session.update();
    EXPECT((session.bodySurface().triangles.size() == avatar->surface.triangles.size()), "its surface is there at the next frame");
    EXPECT((session.sceneVersion() > version), "and is something new to draw");
    waitForTheBody(session);

    putOn(session, std::make_shared<const Avatar>(*avatar));
    session.update();
    EXPECT((session.bodyReady()), "the same shape read again is the body that is there: nothing is worked out again");

    Document doc;
    doc.setAvatar(ball(20));
    session.open(doc);
    EXPECT((session.bodySurface().points.size() == doc.avatar()->surface.points.size()), "a document that is opened has its body at once");
    EXPECT((Session(doc).bodySurface().points.size() == doc.avatar()->surface.points.size()), "as has one the session starts with");
    session.open(Document{});
    EXPECT((session.bodySurface().triangles.empty() && session.bodyReady()), "and one without an avatar has none");
}

TEST_CASE("a body shown while another is chosen is only drawn: the document, the cloth and what it meets stay")
{
    Skirt start;
    start.doc.setAvatar(ball(15));
    Session session(start.doc, Threading::OneStepPerAdvance);
    waitForTheBody(session);
    session.simulate(true);
    frames(session, 10);
    session.simulate(false);
    session.update();
    session.markSaved();
    const double time = session.cloth().time;
    const std::uint64_t step = session.editor().step();
    const std::size_t worn = session.bodySurface().points.size();
    EXPECT((!session.previewingBody() && session.shownBody().points.size() == worn), "the avatar's is shown");

    const std::shared_ptr<const BodySurface> own = session.sharedBody();
    frames(session, 2);
    EXPECT(session.sharedBody() == own, "the same body is the same snapshot, frame after frame");
    const auto other = std::make_shared<const BodySurface>(
        BodySurface{.points = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}}, .triangles = {{0, 1, 2}}});
    const std::uint64_t before = session.sceneVersion();
    session.previewBody(other);
    EXPECT((session.previewingBody() && &session.shownBody() == other.get() && session.sceneVersion() > before), "the other one is shown, and drawn anew");
    session.update();
    EXPECT((session.bodySurface().points.size() == worn && session.bodyReady()), "the body is the avatar's still");
    EXPECT((session.document().avatar() == start.doc.avatar() && !session.unsaved() && session.editor().step() == step), "nothing has changed");
    EXPECT((session.clothShown() && session.cloth().time == time), "and the cloth hangs as it did");
    const std::uint64_t shown = session.sceneVersion();
    session.previewBody(other);
    EXPECT(session.sceneVersion() == shown, "the same one again is nothing to draw");

    session.previewBody(nullptr);
    EXPECT((!session.previewingBody() && session.shownBody().points.size() == worn && session.sceneVersion() > shown), "back to the avatar's");
    EXPECT(session.sharedBody() == own, "the very one");
    session.previewBody(other);
    session.open(Document{});
    EXPECT((!session.previewingBody() && session.shownBody().points.empty()), "another document ends it");
}

TEST_CASE("Play asked while the body is being worked out is kept: the cloth starts when the body is ready, and meets it")
{
    Skirt start;
    start.doc.arrange(start.panel, Arrangement{.placed = true, .at = {0, 200, 0}, .tilt = 90});  // flat, above the ball
    Session session(start.doc, Threading::OneStepPerAdvance);
    putOn(session, ball(80));  // large, so that working it out takes a moment: its top is at 180 cm
    session.update();
    REQUIRE(!session.bodyReady());
    session.simulate(true);
    session.update();
    EXPECT((session.simulating() && !session.clothShown()), "asked for, and waiting: there is nothing to meet yet");
    waitForTheBody(session);
    frames(session, 60);
    REQUIRE((session.simulating() && session.clothShown()));
    EXPECT(session.cloth().time > 0.5, "it runs, without being asked again");
    double lowest = 1e9;
    for (const Vec3& p : session.cloth().positions.front()) lowest = std::min(lowest, std::hypot(p.x, p.y - 100.0, p.z));
    EXPECT(lowest > 76.0, "and rests on the body (its flat faces come to 78 cm): it did not start before there was one");

    // Pressed and let go again while the next one is worked out: nothing runs.
    putOn(session, ball(70));
    session.update();
    REQUIRE(!session.bodyReady());
    session.simulate(true);
    session.update();
    session.simulate(false);
    waitForTheBody(session);
    frames(session, 5);
    EXPECT((!session.simulating() && !session.clothShown()), "taken back, it stays back");
}

TEST_CASE("a body being worked out says how far it is; another avatar gives it up at once")
{
    Session session(Document{}, Threading::OneStepPerAdvance);
    EXPECT(!session.bodyProgress(), "no avatar: nothing to work out");
    // Large, so that working it out takes a while.
    const auto large = ball(120);
    putOn(session, large);
    session.update();
    REQUIRE(!session.bodyReady());
    double furthest = 0.0;
    bool forward = true;
    for (int i = 0; i < 20; ++i) {
        const std::optional<double> now = session.bodyProgress();
        if (!now) break;
        forward = forward && *now >= furthest && *now <= 1.0;
        furthest = std::max(furthest, *now);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT(forward, "from 0 to 1, going up");

    const auto changed = std::chrono::steady_clock::now();
    putOn(session, ball(15));
    session.update();
    const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - changed).count();
    waitForTheBody(session);
    EXPECT(!session.bodyProgress(), "ready: nothing is being worked out");
    EXPECT((session.bodySurface().points.size() == ball(15)->surface.points.size()), "the small one is the body");

    // The same large one worked out to the end, to know how long that is here.
    const auto whole = std::chrono::steady_clock::now();
    putOn(session, large);
    session.update();
    waitForTheBody(session);
    const double takes = std::chrono::duration<double>(std::chrono::steady_clock::now() - whole).count();
    std::printf("      a large body takes %.3f s; changed away from it in %.3f s\n", takes, waited);
    EXPECT(waited < takes / 2.0, "changing the avatar did not wait for it");
    // A session thrown away does not wait for the rest either.
    const auto before = std::chrono::steady_clock::now();
    {
        Session brief(Document{}, Threading::OneStepPerAdvance);
        putOn(brief, large);
        brief.update();
    }
    EXPECT(std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count() < takes / 2.0, "nor does closing");
}

TEST_CASE("another body ends the cloth; undo and redo bring back the drape that hung on their body")
{
    Skirt start;
    start.doc.setAvatar(ball(15));
    Session session(start.doc, Threading::OneStepPerAdvance);
    waitForTheBody(session);
    session.simulate(true);
    frames(session, 40);
    session.simulate(false);
    session.update();
    const sim::Placement onFirst = session.cloth().positions;
    const double firstTime = session.cloth().time;
    const std::size_t firstBody = session.bodySurface().points.size();
    const auto asOnFirst = [&] {
        if (!session.clothShown() || session.cloth().time != firstTime) return false;
        for (std::size_t i = 0; i < onFirst.front().size(); ++i)
            if (length(session.cloth().positions.front()[i] - onFirst.front()[i]) > 1e-9) return false;
        return true;
    };

    putOn(session, ball(25));
    session.update();
    EXPECT((!session.clothShown() && !session.simulating()), "on another body the cloth starts again");
    waitForTheBody(session);
    session.simulate(true);
    frames(session, 10);
    session.simulate(false);
    session.update();
    const double secondTime = session.cloth().time;

    REQUIRE((session.undo() && session.undo()));  // the Play, then the other body
    session.update();
    EXPECT((asOnFirst() && session.bodySurface().points.size() == firstBody), "undone, the first body and the drape on it are back");
    EXPECT((!session.simulating()), "standing still");
    REQUIRE((session.redo() && session.redo()));
    session.update();
    EXPECT((session.clothShown() && session.cloth().time == secondTime), "redone, the drape on the second one");

    // With nothing drawing the cloth (the 3D view hidden), the drape is kept all the same.
    REQUIRE((session.undo() && session.undo()));
    session.update(false);
    session.update();
    EXPECT((asOnFirst()), "undone while the cloth was not looked at, it is back when it is");

    // The same after a Reset on the first body.
    REQUIRE(session.run(ResetCloth{}));
    REQUIRE(session.undo());
    session.update();
    EXPECT((asOnFirst()), "a Reset on a body is undone like any other");
}

TEST_CASE("a panel is hidden without leaving the cloth; deactivated, it stands still in it")
{
    Skirt start;
    const PanelId other = start.doc.add(Panel{.name = "other"});
    start.doc.add(other, Rect{.width = 20_cm, .height = 20_cm});
    start.doc.arrange(other, Arrangement{.placed = true, .at = {60, 140, 40}});
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    const auto heightOf = [&](PanelId panel) {
        const sim::PanelMesh* mesh = session.shownMesh().find(panel);
        REQUIRE(mesh);
        return session.shownPositions()[static_cast<std::size_t>(mesh - session.shownMesh().panels.data())][0].y;
    };
    const double arrangedAt = heightOf(start.panel);

    std::uint64_t version = session.sceneVersion();
    session.setPanelShown(start.panel, false);
    EXPECT((!session.panelShown(start.panel) && session.panelShown(other) && session.sceneVersion() > version), "hidden is something to draw again");
    version = session.sceneVersion();
    session.setPanelShown(start.panel, false);
    EXPECT(session.sceneVersion() == version, "hidden again changes nothing");
    session.simulate(true);
    frames(session, 20);
    EXPECT(heightOf(start.panel) < arrangedAt - 1.0, "a hidden panel falls like any other");

    version = session.sceneVersion();
    session.setPanelActive(start.panel, false);
    EXPECT((!session.panelActive(start.panel) && session.sceneVersion() > version), "deactivated is something to draw again");
    session.simulate(true);  // the change paused the cloth
    frames(session, 2);
    const double stoodAt = heightOf(start.panel), othersAt = heightOf(other);
    frames(session, 10);
    EXPECT(heightOf(start.panel) == stoodAt, "a deactivated panel stands where it was");
    EXPECT(heightOf(other) < othersAt, "the other goes on falling");
    session.preview(session.begin(), PullCloth{start.panel, 0, {0, 180, 0}});
    EXPECT(!session.pulling(), "it cannot be pulled");
    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(45)); }));
    frames(session, 5);
    const double afterEdit = heightOf(start.panel);
    frames(session, 5);
    EXPECT(heightOf(start.panel) == afterEdit, "an edit of the pattern leaves it standing");

    session.run(ResetCloth{});
    EXPECT((!session.panelActive(start.panel) && !session.panelShown(start.panel)), "Reset keeps both as they are");
    session.update();
    const double standsAt = heightOf(start.panel);  // with no cloth: where it is arranged
    session.simulate(true);
    frames(session, 20);
    EXPECT(heightOf(start.panel) == standsAt, "in a new cloth it stands where it is arranged");
    session.setPanelActive(start.panel, true);
    const double before = heightOf(start.panel);
    session.simulate(true);
    frames(session, 20);
    EXPECT(heightOf(start.panel) < before, "active again, it falls");

    session.setPanelActive(start.panel, false);
    REQUIRE(tests::change(session, [&](Document& doc) { doc.remove(start.panel); }));
    session.update();
    EXPECT((session.hiddenPanels().empty() && session.inactivePanels().empty()), "a panel that is gone is forgotten");
    session.setPanelShown(start.panel, false);
    EXPECT(session.hiddenPanels().empty(), "and cannot be hidden");
    session.setPanelShown(other, false);
    session.setPanelActive(other, false);
    session.open(Document{});
    EXPECT((session.hiddenPanels().empty() && session.inactivePanels().empty()), "another document starts with all shown and active");
}

TEST_CASE("a seam is hidden and shown again, and forgotten when it is gone")
{
    Skirt start;
    const PanelId other = start.doc.add(Panel{.name = "other"});
    const OpRef<Rect> rect = start.doc.add(other, Rect{.width = 40_cm, .height = 40_cm});
    const SeamId seam = start.doc.add(Seam::between({start.panel, start.rect.right()}, {other, rect.left()}));
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    std::uint64_t version = session.sceneVersion();
    EXPECT(session.seamShown(seam), "shown to begin with");
    session.setSeamShown(seam, false);
    EXPECT((!session.seamShown(seam) && session.sceneVersion() > version), "hidden is something to draw again");
    version = session.sceneVersion();
    session.setSeamShown(seam, false);
    EXPECT(session.sceneVersion() == version, "hidden again changes nothing");
    EXPECT(!session.editor().canUndo(), "and the document is untouched");
    REQUIRE(tests::change(session, [&](Document& doc) { doc.remove(seam); }));
    session.update();
    EXPECT(session.hiddenSeams().empty(), "a seam that is gone is forgotten");
    session.setSeamShown(seam, false);
    EXPECT(session.hiddenSeams().empty(), "and cannot be hidden");
    REQUIRE(session.undo());
    session.update();
    EXPECT(session.seamShown(seam), "brought back, it is shown");
    session.setSeamShown(seam, false);
    session.open(Document{});
    EXPECT(session.hiddenSeams().empty(), "another document starts with all shown");
}
