// Unit tests of Session.cpp: what is worked out from the document, and kept
// up to date with it.

#include <type_traits>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Session.h"
#include "SessionHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

// The open document is changed through the session alone.
static_assert(std::is_same_v<decltype(std::declval<Session&>().editor()), const Editor&>, "the editor is handed out for reading");

TEST_CASE("the mesh is made again only when the outlines change")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    const auto made = session.meshesMade();
    const auto mesh = session.mesh();
    EXPECT((mesh && mesh->panels.size() == 1u), "the panel is meshed");

    REQUIRE(tests::change(session, [&](Document& doc) { doc.place(start.panel, {50, 50}); }, {.touches = Touches::PlacementOnly}));
    session.update();
    EXPECT(session.meshesMade() == made, "moving the panel on the table does not mesh it again");

    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(50)); }));
    session.update();
    EXPECT(session.meshesMade() == made + 1, "changing its length does");
    EXPECT((mesh->panels.size() == 1u), "a view that kept the old mesh still has it whole");

    const std::size_t particles = session.mesh()->panels[0].points.size();
    REQUIRE(tests::change(session, [&](Document& doc) { doc.setParticleDistance(start.panel, 3.0); }));
    session.update();
    EXPECT(session.meshesMade() == made + 2, "so does a new particle distance of the panel");
    EXPECT(session.mesh()->panels[0].points.size() < particles, "and a coarser one makes fewer particles");
}

TEST_CASE("on its own thread the mesh is made in the background and catches up")
{
    Skirt start;
    Session session(start.doc, Threading::OwnThread);
    const auto meshed = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    const auto height = [&] {
        double low = 1e9, high = -1e9;
        for (const auto& p : session.mesh()->panels.front().points) low = std::min(low, p.y), high = std::max(high, p.y);
        return high - low;
    };
    for (int i = 0; i < 400 && session.meshesMade() == 0; ++i) meshed(1);
    REQUIRE(session.mesh()->panels.size() == 1u);

    // A drag: the length changes every frame, faster than meshes are made.
    for (int frame = 0; frame < 20; ++frame) {
        REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(41 + frame)); }));
        session.update();
    }
    for (int i = 0; i < 400 && std::abs(height() - 60.0) > 1e-9; ++i) meshed(1);
    EXPECT_NEAR(height(), 60.0, "after the drag the mesh is of the newest outline");
    const auto made = session.meshesMade();
    meshed(10);
    EXPECT((session.meshesMade() == made), "and then nothing more is made");

    // A panel taken away leaves the mesh in the same update, though meshes are made in the background.
    REQUIRE(tests::change(session, [&](Document& doc) {
        const PanelId added = doc.add(Panel{.name = "second"});
        doc.add(added, Rect{.width = 10_cm, .height = 10_cm});
    }));
    for (int i = 0; i < 400 && session.mesh()->panels.size() < 2u; ++i) meshed(1);
    REQUIRE(session.mesh()->panels.size() == 2u);
    REQUIRE(tests::change(session, [&](Document& doc) { doc.remove(start.panel); }));
    session.update();
    EXPECT((session.mesh()->panels.size() == 1u && session.mesh()->panels.front().panel != start.panel), "a removed panel is out of the mesh at once");
}

TEST_CASE("the scene version goes up only when something to draw changed")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    const auto version = session.sceneVersion();
    frames(session, 5);
    EXPECT(session.sceneVersion() == version, "nothing changed, nothing to draw again");
    REQUIRE(tests::change(session, [&](Document& doc) { doc.arrange(start.panel, Arrangement{.placed = true, .at = {10, 140, 40}}); },
                                   {.touches = Touches::PlacementOnly}));
    session.update();
    EXPECT(session.sceneVersion() > version, "arranging the panel elsewhere is something to draw");
}

TEST_CASE("a seam added, twisted or taken away is something new to draw")
{
    Skirt start;
    const PanelId other = start.doc.add(Panel{.name = "other"});
    const OpRef<Rect> rect = start.doc.add(other, Rect{.width = 40_cm, .height = 40_cm});
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    std::uint64_t version = session.sceneVersion();
    const auto drawnAgain = [&] {
        session.update();
        return std::exchange(version, session.sceneVersion()) < session.sceneVersion();
    };

    SeamId seam{};
    REQUIRE(tests::change(session, [&](Document& doc) { seam = doc.add(Seam::between({start.panel, start.rect.right()}, {other, rect.left()})); }));
    EXPECT(drawnAgain(), "sewn");
    REQUIRE(tests::change(session, [&](Document& doc) {
        Seam twisted = doc.get(seam);
        twisted.b = {twisted.b.front().turned()};
        doc.set(seam, twisted);
    }));
    EXPECT(drawnAgain(), "twisted");
    REQUIRE(tests::change(session, [&](Document& doc) { doc.remove(seam); }));
    EXPECT(drawnAgain(), "taken away");
}
