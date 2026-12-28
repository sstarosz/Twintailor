#include <cstdint>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <numbers>
#include <string>
#include <thread>
#include <type_traits>
#include <variant>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "Limb.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/File.h"
#include "twintailor/session/Samples.h"
#include "twintailor/session/Session.h"
#include "twintailor/session/SimulationController.h"
#include "twintailor/sim/AvatarImport.h"
#include "twintailor/sim/Export.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/ObjRead.h"

namespace twintailor::session::testing {

namespace {

struct Skirt {
    Document doc;
    Param length;
    PanelId panel;
    OpRef<Rect> rect;
    Skirt() {
        length = doc.add(Parameter{.name = "length", .value = 40});
        panel = doc.add(Panel{.name = "skirt"});
        rect = doc.add(panel, Rect{.width = 40_cm, .height = length});
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 140, 40}});
    }
};

inline void frames(Session& session,
                   int count) {
    for (int i = 0; i < count; ++i) {
        session.update();
    }
}

inline double heightOf(const std::vector<Vec3>& points) {
    double low = 1e9;
    double high = -1e9;
    for (const Vec3& p : points) {
        low = std::min(low, p.y), high = std::max(high, p.y);
    }
    return high - low;
}

// Two panels sewn along their sides, and a ball under them.
struct Pair {
    Skirt start;
    PanelId other;
    SeamId seam;
    Pair() {
        other = start.doc.add(Panel{.name = "other"});
        const OpRef<Rect> rect = start.doc.add(other, Rect{.width = 40_cm, .height = 40_cm});
        start.doc.arrange(other, Arrangement{.placed = true, .at = {0, 140, -40}});
        seam = start.doc.add(Seam::between({start.panel, start.rect.right()}, {other, rect.left()}));
    }
};

inline double furthest(const sim::Placement& a,
                       const sim::Placement& b) {
    double most = a.size() == b.size() ? 0.0 : 1e9;
    for (std::size_t p = 0; p < a.size() && p < b.size(); ++p) {
        if (a[p].size() != b[p].size()) {
            return 1e9;
        }
        for (std::size_t i = 0; i < a[p].size(); ++i) {
            most = std::max(most, length(a[p][i] - b[p][i]));
        }
    }
    return most;
}

}  // namespace

}  // namespace twintailor::session::testing

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

// The open document is changed through the session alone.
static_assert(std::is_same_v<decltype(std::declval<Session&>().editor()), const Editor&>,
              "the editor is handed out for reading");

TEST_CASE("the mesh is made again only when the outlines change") {
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    const auto made = session.meshesMade();
    const auto mesh = session.mesh();
    EXPECT((mesh && mesh->panels.size() == 1U), "the panel is meshed");

    REQUIRE(tests::change(session, [&](Document& doc) { doc.place(start.panel, {50, 50}); }, {.touches = Touches::PlacementOnly}));
    session.update();
    EXPECT(session.meshesMade() == made, "moving the panel on the table does not mesh it again");

    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(50)); }));
    session.update();
    EXPECT(session.meshesMade() == made + 1, "changing its length does");
    EXPECT((mesh->panels.size() == 1U), "a view that kept the old mesh still has it whole");

    const std::size_t particles = session.mesh()->panels[0].points.size();
    REQUIRE(tests::change(session, [&](Document& doc) { doc.setParticleDistance(start.panel, 3.0); }));
    session.update();
    EXPECT(session.meshesMade() == made + 2, "so does a new particle distance of the panel");
    EXPECT(session.mesh()->panels[0].points.size() < particles, "and a coarser one makes fewer particles");
}

TEST_CASE("left alone for a while, fine cloth has its first step ready for Play, and Play never waits for one being worked out") {
    Skirt start;
    start.doc.setParticleDistance(start.panel, 0.5);
    Session session(start.doc, Threading::OwnThread);
    const auto clock = [] { return std::chrono::steady_clock::now(); };
    const auto since = [&](std::chrono::steady_clock::time_point then) {
        return std::chrono::duration<double, std::milli>(clock() - then).count();
    };
    const auto frames = [&](auto done) {
        for (const auto began = clock(); !done() && since(began) < 60000.0;) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        REQUIRE(done());
    };
    const auto waited = [&](double pause) {  // from Play to the first step, `pause` ms after the last change
        const auto changed = clock();
        frames([&] { return since(changed) > pause; });
        const auto played = clock();
        session.play();
        const double told = since(played);
        frames([&] { return session.clothShown() && session.cloth().state->time > 0.0; });
        return std::pair{since(played), told};
    };
    frames([&] { return session.meshesMade() == 1 && session.bodyReady(); });
    const double notReady = waited(0.0).first;
    const double step = session.cloth().step.whole();
    session.run(ResetCloth{});
    const auto [halfWay, told] = waited(500.0 + step / 3.0);
    session.run(ResetCloth{});
    const double ready = waited(1000.0 + 5.0 * notReady).first;
    std::printf("      Play to the first step: %.0f ms, %.0f ms with it half worked out, %.0f ms with it ready\n", notReady, halfWay,
                ready);
    session.run(ResetCloth{});
    const auto reset = clock();
    frames([&] { return since(reset) > 500.0 + step / 3.0; });
    REQUIRE(session.undo());
    session.update();
    const auto undone = clock();
    session.play();
    const double heldUp = since(undone);
    std::printf("      Play after the drape was brought back: %.0f ms, a step takes %.0f ms\n", heldUp, step);
    EXPECT((heldUp < step / 2.0), "nor does a drape brought back meanwhile wait for it");
    EXPECT((ready < notReady / 2.0), "it is there at once");
    EXPECT((told < step / 3.0), "and pressed while it is being worked out, Play does not hold the window up");
}

TEST_CASE("a pattern opened over one that was made ready and never played has its own first step ready for Play") {
    Skirt start;
    start.doc.setParticleDistance(start.panel, 0.5);
    Session session(start.doc, Threading::OwnThread);
    const auto clock = [] { return std::chrono::steady_clock::now(); };
    const auto since = [&](std::chrono::steady_clock::time_point then) {
        return std::chrono::duration<double, std::milli>(clock() - then).count();
    };
    const auto frames = [&](auto done) {
        for (const auto began = clock(); !done() && since(began) < 60000.0;) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        REQUIRE(done());
    };
    const auto waited = [&](double pause) {
        const auto changed = clock();
        frames([&] { return since(changed) > pause; });
        const auto played = clock();
        session.play();
        frames([&] { return session.clothShown() && session.cloth().state->time > 0.0; });
        return since(played);
    };
    frames([&] { return session.meshesMade() == 1 && session.bodyReady(); });
    const double notReady = waited(0.0);
    const double alone = 1000.0 + 5.0 * notReady;
    session.run(ResetCloth{});
    const auto reset = clock();
    frames([&] { return since(reset) > alone; });
    REQUIRE(session.open(start.doc));
    const double ready = waited(alone);
    std::printf("      Play to the first step: %.0f ms, %.0f ms in a pattern opened and left alone\n", notReady, ready);
    EXPECT((ready < notReady / 2.0), "it is there at once");
}

TEST_CASE("on its own thread the mesh is made in the background and catches up") {
    Skirt start;
    Session session(start.doc, Threading::OwnThread);
    const auto meshed = [&](int frames) {
        for (int i = 0; i < frames; ++i) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    const auto height = [&] {
        double low = 1e9;
        double high = -1e9;
        for (const auto& p : session.mesh()->panels.front().points) {
            low = std::min(low, p.y), high = std::max(high, p.y);
        }
        return high - low;
    };
    for (int i = 0; i < 400 && session.meshesMade() == 0; ++i) {
        meshed(1);
    }
    REQUIRE(session.mesh()->panels.size() == 1U);

    // A drag: the length changes every frame, faster than meshes are made.
    for (int frame = 0; frame < 20; ++frame) {
        REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(41 + frame)); }));
        session.update();
    }
    for (int i = 0; i < 400 && std::abs(height() - 60.0) > 1e-9; ++i) {
        meshed(1);
    }
    EXPECT_NEAR(height(), 60.0, "after the drag the mesh is of the newest outline");
    const auto made = session.meshesMade();
    meshed(10);
    EXPECT((session.meshesMade() == made), "and then nothing more is made");

    // A panel taken away leaves the mesh in the same update, though meshes are made in the background.
    REQUIRE(tests::change(session, [&](Document& doc) {
        const PanelId added = doc.add(Panel{.name = "second"});
        doc.add(added, Rect{.width = 10_cm, .height = 10_cm});
    }));
    for (int i = 0; i < 400 && session.mesh()->panels.size() < 2U; ++i) {
        meshed(1);
    }
    REQUIRE(session.mesh()->panels.size() == 2U);
    REQUIRE(tests::change(session, [&](Document& doc) { doc.remove(start.panel); }));
    session.update();
    EXPECT((session.mesh()->panels.size() == 1U && session.mesh()->panels.front().panel != start.panel),
           "a removed panel is out of the mesh at once");
}

TEST_CASE("the scene version goes up only when something to draw changed") {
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

TEST_CASE("a seam added, twisted or taken away is something new to draw") {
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
    REQUIRE(tests::change(session,
                          [&](Document& doc) { seam = doc.add(Seam::between({start.panel, start.rect.right()}, {other, rect.left()})); }));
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

//----------------------------------------------------------------------------
// The cloth, pulled and reset, and its drapes in the history.

namespace {

// How far apart two placements are at most; infinite if they do not fit together.
double apart(const sim::Placement& a,
             const sim::Placement& b) {
    if (a.size() != b.size()) {
        return 1e300;
    }
    double most = 0.0;
    for (std::size_t p = 0; p < a.size(); ++p) {
        if (a[p].size() != b[p].size()) {
            return 1e300;
        }
        for (std::size_t i = 0; i < a[p].size(); ++i) {
            most = std::max(most, length(a[p][i] - b[p][i]));
        }
    }
    return most;
}

// A skirt that has hung for a while and been paused.
struct Hung {
    Skirt start;
    Session session{start.doc, Threading::OneStepPerAdvance};
    sim::Placement drape;
    double time = 0.0;
    Hung() {
        session.play();
        frames(session, 40);
        session.pause();
        session.update();
        drape = session.cloth().state->positions;
        time = session.cloth().state->time;
    }
    bool asHung() const {
        return session.clothShown() && session.cloth().state->time == time && apart(session.cloth().state->positions, drape) == 0.0;
    }
};

}  // namespace

TEST_CASE("simulating moves the cloth, and an edit keeps it draped") {
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    EXPECT(!session.clothShown(), "before simulating, the panels are shown where they are arranged");
    session.play();
    frames(session, 40);
    EXPECT(session.clothShown(), "simulating, the cloth is shown");
    const double time = session.cloth().state->time;
    EXPECT(time > 0.6, "and it has moved on in time");

    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(45)); }));
    session.update();
    EXPECT(session.cloth().state->time >= time, "an edit does not start the cloth again");
    EXPECT(session.shownMesh().panels.front().points.size() == session.shownPositions().front().size(), "what is shown fits together");

    session.run(ResetCloth{});
    session.update();
    EXPECT((!session.clothShown() && !session.simulating()), "reset, the panels are back where they are arranged");
}

TEST_CASE("a change to the pattern, a place or what takes part, and undo, pause the cloth") {
    Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    const PanelId panel = two.start.panel;
    const auto play = [&] {
        session.play();
        frames(session, 5);
        REQUIRE((session.simulating() && session.clothShown()));
    };
    // The change has stopped the cloth, and frames after it let no time pass.
    const auto paused = [&] {
        if (session.simulating()) {
            return false;
        }
        session.update();
        const double time = session.cloth().state->time;
        frames(session, 5);
        return session.clothShown() && session.cloth().state->time == time;
    };

    play();
    REQUIRE(session.run(SetField{two.start.length, 45_cm}));
    EXPECT(paused(), "a command pauses it");
    play();
    EXPECT(session.cloth().state->time > 0.0, "and Play goes on with it");
    REQUIRE(session.undo());
    EXPECT(paused(), "so does undo");  // Play is a step: playing, there is nothing to redo

    play();
    const Edit drag = session.begin();
    REQUIRE(session.preview(drag, MovePanelInSpace{panel, {0, 1, 0}}));
    EXPECT(paused(), "a drag pauses it as it begins");
    play();
    REQUIRE(session.preview(drag, MovePanelInSpace{panel, {0, 2, 0}}));
    EXPECT(paused(), "and each of its steps");
    session.commit(drag);
    play();
    const Edit typing = session.begin();
    REQUIRE(session.run(typing, MovePanels{{panel}, {1, 0}}));
    EXPECT(paused(), "a command in an edit pauses it, on the table too");
    session.commit(typing);

    play();
    REQUIRE(session.run(RemoveSeam{two.seam}));
    EXPECT(paused(), "a change of the seams");
    play();
    session.setPanelActive(panel, false);
    EXPECT(paused(), "deactivating a panel");
    play();
    session.setPanelActive(panel, true);
    EXPECT(paused(), "activating it");
    play();
    session.setBodyPresent(false);
    EXPECT(paused(), "taking the body out");

    // What changes nothing of the cloth leaves it playing.
    play();
    session.setPanelShown(panel, false);
    session.setPanelActive(panel, true);  // as it is already
    session.setBodySeeThrough(true);
    EXPECT(!session.run(SetField{two.start.length, Expr(-1)}), "a refused change");
    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{panel, 0, session.cloth().state->positions.front()[0] + Vec3{0, 0, 5}}));
    frames(session, 5);
    session.commit(pull);
    EXPECT(session.simulating(), "what is only looked at, a change that is refused and a pull of the cloth do not pause it");
}

TEST_CASE("a change before there is any cloth leaves Play as it was told") {
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    REQUIRE(session.run(SetField{start.length, 45_cm}));
    frames(session, 5);
    EXPECT((session.simulating() && session.clothShown()), "there was nothing it could disturb");
}

TEST_CASE("which cloth is draped is kept through undo and in a file while a new seam closes") {
    // A skirt and two panels that are sewn only once all of it hangs.
    Skirt start;
    const PanelId left = start.doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = start.doc.add(left, Rect{.width = 10_cm, .height = 10_cm});
    start.doc.arrange(left, Arrangement{.placed = true, .at = {60, 140, 0}});
    const PanelId right = start.doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = start.doc.add(right, Rect{.width = 10_cm, .height = 10_cm});
    start.doc.arrange(right, Arrangement{.placed = true, .at = {90, 140, 0}});
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 5);
    const std::vector<std::uint32_t> all{0, 1, 2};
    REQUIRE((!session.cloth().state->sewing && session.cloth().state->draped == all));

    REQUIRE(session.run(AddSeam{Seam::between({left, leftRect.right()}, {right, rightRect.left()})}));
    session.update();
    REQUIRE((session.cloth().state->sewing && session.cloth().state->draped == all));
    const SceneState saved = session.state();
    REQUIRE(saved.drape);
    EXPECT(std::ranges::all_of(saved.drape->panels, &DrapedPanel::draped), "the file says what is draped");
    Session again({}, Threading::OneStepPerAdvance);
    again.open(session.document(), saved);
    again.update();
    EXPECT((again.cloth().state->sewing && again.cloth().state->draped == all), "opened, it still is");

    REQUIRE(session.run(MovePanels{{left}, {1, 0}}));
    session.update();
    REQUIRE(session.undo());
    session.update();
    EXPECT((session.cloth().state->sewing && session.cloth().state->draped == all), "and an undo brings it back so");

    REQUIRE(session.run(ResetCloth{}));
    session.play();
    session.update();
    REQUIRE((session.clothShown() && session.cloth().state->sewing));
    const SceneState fresh = session.state();
    REQUIRE(fresh.drape);
    EXPECT((session.cloth().state->draped.empty() && std::ranges::none_of(fresh.drape->panels, &DrapedPanel::draped)),
           "a cloth started where it is arranged is not draped while it is first sewn");
}

TEST_CASE("a seam that cannot close is in the cloth's news, until it closes or the cloth is reset",
          "[slow]") {
    const Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 1);
    // One stitched point held under the floor, where the one sewn to it cannot follow.
    const sim::Stitch stitch = session.cloth().state->mesh->stitches.front();
    const Edit held = session.begin();
    session.preview(held, PullCloth{session.cloth().state->mesh->panels[stitch.panelA].panel, stitch.pointA, {0, -40, 0}});
    frames(session, 600);
    REQUIRE(!session.cloth().state->sewing);
    REQUIRE(session.cloth().open.size() == 1);
    EXPECT((session.cloth().open[0].seam == two.seam && session.cloth().open[0].widest > 30.0), "the seam, and how far apart it is");

    session.pause();
    frames(session, 2);
    session.commit(held);
    session.play();
    frames(session, 240);
    EXPECT(session.cloth().open.empty(), "let go, it closes and is not reported");

    session.run(ResetCloth{});
    session.play();
    frames(session, 1);
    session.preview(session.begin(), PullCloth{session.cloth().state->mesh->panels[stitch.panelA].panel, stitch.pointA, {0, -40, 0}});
    frames(session, 600);
    REQUIRE(!session.cloth().open.empty());
    session.run(ResetCloth{});
    EXPECT(session.cloth().open.empty(), "no cloth, no open seam");
}

TEST_CASE("a panel activated over cloth that hangs is sewn over it, also in a project that was opened, changed or undone meanwhile") {
    // Two sleeves on an arm. The first is draped; the second lies through it, its edges nearly together.
    Document doc;
    doc.setAvatar(std::make_shared<const Avatar>(Avatar{.name = "arm.obj", .surface = tests::limb({0, 100, -40}, {0, 100, 40}, 5, 5, 48)}));
    const Param longer = doc.add(Parameter{.name = "longer", .value = 24_cm});
    const auto sleeve = [&](const char* name, double round, double wrap) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> rect = doc.add(panel, Rect{.width = 2.0 * std::numbers::pi * round, .height = longer});
        doc.add(Seam::between({panel, rect.right()}, {panel, rect.left()}));
        doc.arrange(panel, Arrangement{.placed = true, .at = {0, 100.0 - round * 360.0 / wrap, 0}, .tilt = 90, .wrap = wrap});
        return panel;
    };
    sleeve("shirt", 6.3, 311);
    const PanelId jacket = sleeve("jacket", 6.5, 357);
    Session first(doc, Threading::OneStepPerAdvance);
    const auto awaitBody = [](Session& session) {
        for (int i = 0; i < 3000 && !session.bodyReady(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10)), session.update();
        }
        return session.bodyReady();
    };
    first.setPanelActive(jacket, false);
    first.update();
    REQUIRE(awaitBody(first));
    first.play();
    frames(first, 122);
    first.pause();
    first.update();
    const std::vector<std::uint32_t> shirtOnly{0};
    REQUIRE((!first.cloth().state->sewing && first.cloth().state->draped == shirtOnly));
    const std::string saved = toText(first.document(), first.state());

    enum class Meanwhile : uint8_t { Nothing, Changed, Undone };
    for (const Meanwhile what : {Meanwhile::Nothing, Meanwhile::Changed, Meanwhile::Undone}) {
        const auto read = fromText(saved);
        const SavedScene* opened = std::get_if<SavedScene>(&read);
        REQUIRE(opened);
        Session session({}, Threading::OneStepPerAdvance);
        session.open(opened->document, opened->state);
        session.update();
        REQUIRE(awaitBody(session));
        if (what != Meanwhile::Nothing) {
            REQUIRE(tests::change(session, [&](Document& changed) { changed.set(longer, Expr(24.5)); }));
            session.update();
        }
        if (what == Meanwhile::Undone) {
            REQUIRE(session.undo());
            session.update();
        }
        REQUIRE(session.clothShown());
        EXPECT((session.cloth().state->draped == shirtOnly), "what never hung is not said to have");
        // Below the arm, where both hang: how far the second is under the first, which it is worn over.
        const auto under = [&] {
            const auto lowest = [&](std::size_t panel) {
                return std::ranges::min(session.cloth().state->positions[panel], {}, &Vec3::y).y;
            };
            return lowest(0) - lowest(1);
        };
        const double laid = under();
        session.setPanelActive(jacket, true);
        session.play();
        frames(session, 150);
        EXPECT((laid < -0.5 && !session.cloth().state->sewing && under() > 0.0), "laid through the first, the second is worn over it");
    }
}

TEST_CASE("a draped panel moved in space takes its drape along; nothing starts again") {
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 60);
    session.pause();
    session.update();
    const sim::Placement draped = session.cloth().state->positions;
    const double time = session.cloth().state->time;

    Arrangement higher = session.document().get(start.panel).arrangement;
    higher.at.y += 20.0;
    REQUIRE(tests::change(session, [&](Document& doc) { doc.arrange(start.panel, higher); }, {.touches = Touches::PlacementOnly}));
    session.update();
    double off = 0.0;
    for (std::size_t i = 0; i < draped.front().size(); ++i) {
        off = std::max(off, length(session.cloth().state->positions.front()[i] - (draped.front()[i] + Vec3{0, 20, 0})));
    }
    EXPECT((off < 1e-9), "every particle is 20 cm higher: the drape went with it");
    EXPECT((session.cloth().state->time == time), "and the cloth did not start again");
}

TEST_CASE("cloth pulled by hand runs while it is held, even when paused") {
    const Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 30);
    session.pause();
    session.update();
    const double time = session.cloth().state->time;
    frames(session, 5);
    REQUIRE(session.cloth().state->time == time);

    const Vec3 corner = session.cloth().state->positions.front()[0];
    const Edit pull = session.begin();
    session.preview(pull, PullCloth{start.panel, 0, corner + Vec3{0, 0, 15}});
    EXPECT((session.pulling()), "it is held");
    frames(session, 30);
    EXPECT((session.cloth().state->time > time), "held, the cloth runs though it is paused");
    EXPECT((length(session.cloth().state->positions.front()[0] - (corner + Vec3{0, 0, 15})) < 1e-6),
           "and the held particle is where the hand is");
    session.preview(pull, PullCloth{start.panel, 0, corner + Vec3{0, 10, 15}});
    frames(session, 30);
    EXPECT((length(session.cloth().state->positions.front()[0] - (corner + Vec3{0, 10, 15})) < 1e-6),
           "the hand moves on, and the particle follows");
    session.commit(pull);
    frames(session, 2);
    const double after = session.cloth().state->time;
    frames(session, 5);
    EXPECT((!session.pulling() && session.cloth().state->time == after), "let go, the cloth is paused again");
}

TEST_CASE("pausing in the middle of a pull lets the cloth go, and it stands still") {
    const Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 30);
    const PullCloth up{start.panel, 0, session.cloth().state->positions.front()[0] + Vec3{0, 0, 15}};
    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, up));
    frames(session, 5);
    session.pause();
    frames(session, 2);
    const double paused = session.cloth().state->time;
    EXPECT((!session.pulling() && !session.preview(pull, up)), "the hand has let go, and moving on takes no hold");
    frames(session, 5);
    EXPECT(session.cloth().state->time == paused, "and the cloth stands still");
    session.commit(pull);
}

TEST_CASE("a pull of the cloth is one undo step: undo brings back the drape as it was, and the document stays") {
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 60);
    session.pause();
    session.update();
    REQUIRE(session.run(SetField{start.length, 55_cm}));
    frames(session, 2);
    const std::uint64_t changed = session.editor().step();
    const sim::Placement before = session.cloth().state->positions;

    const Vec3 corner = before.front()[0];
    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{start.panel, 0, corner + Vec3{0, 0, 15}}));
    frames(session, 20);
    session.preview(pull, PullCloth{start.panel, 0, corner + Vec3{0, 10, 15}});
    frames(session, 20);
    session.commit(pull);
    frames(session, 1);
    const sim::Placement pulled = session.cloth().state->positions;
    REQUIRE(apart(pulled, before) > 1.0);
    EXPECT((session.unsaved()), "the file would hold the pulled cloth");

    REQUIRE(session.undo());
    session.update();
    EXPECT((apart(session.cloth().state->positions, before) < 1e-5), "the whole pull is taken back at once");
    EXPECT((session.editor().step() == changed && session.editor().shapes()[start.panel].length(start.rect.left()) == 55.0),
           "and only the pull: the change before it stays");
    REQUIRE(session.redo());
    session.update();
    EXPECT((apart(session.cloth().state->positions, pulled) < 1e-5), "redo brings the pulled drape back");
}

TEST_CASE("a pull that is cancelled leaves the drape as it was and no undo step") {
    const Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 30);
    session.pause();
    session.update();
    const sim::Placement before = session.cloth().state->positions;
    const std::uint64_t step = session.editor().step();

    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{start.panel, 0, before.front()[0] + Vec3{0, 0, 15}}));
    frames(session, 20);
    EXPECT((session.cancel(pull) && !session.pulling()), "let go, and taken back");
    session.update();
    EXPECT((apart(session.cloth().state->positions, before) < 1e-5), "the drape is as before the pull");
    EXPECT((session.editor().step() == step && !session.editor().canRedo()), "and the history holds nothing of it");
}

TEST_CASE("with no cloth there is nothing to pull, and no undo step") {
    const Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    const Edit pull = session.begin();
    EXPECT((!session.preview(pull, PullCloth{start.panel, 0, {0, 100, 0}}) && !session.editor().canUndo()), "nothing is taken hold of");
    session.commit(pull);
}

TEST_CASE("a held particle is let go once something else is done, however it is done") {
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 30);
    const PullCloth up{start.panel, 0, session.cloth().state->positions.front()[0] + Vec3{0, 0, 15}};

    const Edit first = session.begin();
    REQUIRE(session.preview(first, up));
    REQUIRE(session.run(SetField{start.length, 55_cm}));
    EXPECT((!session.pulling() && !session.preview(first, up)), "a command lets go, and that pull is over");
    EXPECT((session.undo() && session.undo() && session.undo() && !session.editor().canUndo()),
           "the pull and the command are an undo step each, after Play's");
    REQUIRE(session.redo());
    session.update();

    session.update();
    const Edit second = session.begin();
    REQUIRE(session.preview(second, up));
    REQUIRE(session.undo());
    EXPECT((!session.pulling() && !session.editing(second)), "undo lets go at once");
    session.update();
    REQUIRE(session.preview(session.begin(), up));
    REQUIRE(session.undo());
    REQUIRE(session.preview(session.begin(), up));
    EXPECT((session.undo() && session.redo() && !session.pulling()), "and so does redo");
}

TEST_CASE("Reset is one undo step: undo brings the drape back as it hung, and redo takes it off again") {
    Hung hung;
    Session& session = hung.session;
    session.markSaved();
    const std::uint64_t played = session.editor().step();
    REQUIRE(session.run(ResetCloth{}));
    session.update();
    EXPECT((!session.clothShown() && session.editor().canUndo() && !session.editor().unsaved()),
           "the cloth is off, and the pattern is as it was");
    EXPECT(session.unsaved(), "the saved cloth is gone");
    REQUIRE(session.undo());
    session.update();
    EXPECT((hung.asHung() && !session.simulating() && session.editor().step() == played),
           "back, every particle where it was, standing still");
    EXPECT((!session.unsaved()), "as saved");
    REQUIRE(session.redo());
    session.update();
    EXPECT((!session.clothShown() && !session.simulating()), "redone, it is off again");
    REQUIRE(session.undo());
    session.update();
    EXPECT((hung.asHung()), "and back again");

    REQUIRE((session.redo() && session.undo()));
    EXPECT((session.run(ResetCloth{}) && !session.run(ResetCloth{})),
           "also before a frame has shown it; with no cloth there is nothing to reset");
    EXPECT((session.undo() && session.editor().step() == played), "and no undo step for it");
}

TEST_CASE("a Reset while the cloth runs stops it, and undo brings it back as it was taken off") {
    Hung hung;
    Session& session = hung.session;
    session.play();
    frames(session, 5);
    const sim::Placement running = session.cloth().state->positions;
    REQUIRE(session.run(ResetCloth{}));
    EXPECT((!session.simulating() && !session.clothShown()), "stopped at once");
    REQUIRE(session.undo());
    frames(session, 3);
    EXPECT((apart(session.cloth().state->positions, running) == 0.0), "the drape as it was when it was taken off, standing still");
}

TEST_CASE("after a Reset and a new drape, undo goes back to the old drape and redo to the new one") {
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(ResetCloth{}));
    session.play();
    frames(session, 10);
    session.pause();
    session.update();
    const sim::Placement second = session.cloth().state->positions;
    REQUIRE(session.undo());
    session.update();
    EXPECT((!session.clothShown()), "undo takes the Play back: no cloth, as the Reset left it");
    REQUIRE(session.undo());
    session.update();
    EXPECT((hung.asHung()), "the drape from before the Reset");
    REQUIRE((session.redo() && session.redo()));
    session.update();
    EXPECT((session.clothShown() && apart(session.cloth().state->positions, second) == 0.0), "and the one made after it");
}

TEST_CASE("a state that a Reset left with no cloth comes back with none") {
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(ResetCloth{}));
    REQUIRE(session.run(SetField{hung.start.length, 55_cm}));
    session.play();
    frames(session, 10);
    session.pause();
    session.update();
    const sim::Placement longer = session.cloth().state->positions;
    REQUIRE((session.undo() && session.undo()));  // the Play, then the change
    session.update();
    EXPECT((!session.clothShown()), "before the change there was no cloth");
    REQUIRE((session.redo() && session.redo()));
    session.update();
    EXPECT((apart(session.cloth().state->positions, longer) == 0.0), "redone, the cloth that was made after it");
    REQUIRE((session.undo() && session.undo() && session.undo()));
    session.update();
    EXPECT((hung.asHung()), "and one more undo takes the Reset back");
}

TEST_CASE("a Reset follows a change not looked at yet first, and undo brings back the cloth on it") {
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(SetField{hung.start.length, 55_cm}));
    session.update(false);  // the 3D view is hidden
    REQUIRE(session.run(ResetCloth{}));
    REQUIRE(session.undo());
    session.update();
    EXPECT((session.clothShown() && session.cloth().state->mesh == session.mesh()), "the drape is back, on the longer skirt");
}

TEST_CASE("a pull just after a redo to a Reset, before a frame has shown it, takes hold of nothing") {
    Hung hung;
    Session& session = hung.session;
    const PullCloth up{hung.start.panel, 0, hung.drape.front()[0] + Vec3{0, 0, 15}};
    REQUIRE((session.run(ResetCloth{}) && session.undo()));
    session.update();
    REQUIRE(session.redo());  // no update(): the cloth shown is still the one that the redo takes off
    EXPECT((!session.preview(session.begin(), up) && !session.pulling() && !session.clothShown()), "there is no cloth to take hold of");
    REQUIRE(session.undo());
    session.update();
    EXPECT((hung.asHung()), "and undo brings the drape back");
}

TEST_CASE("a pull just after an undo, before a frame has shown it, takes hold of the drape that came back") {
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(SetField{hung.start.length, 55_cm}));
    session.update();
    REQUIRE(session.undo());
    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{hung.start.panel, 0, hung.drape.front()[0] + Vec3{0, 0, 15}}));
    EXPECT((session.cloth().state->mesh->panels.front().points.size() == hung.drape.front().size()),
           "the cloth held is the one of the shorter skirt");
    REQUIRE(session.cancel(pull));
    session.update();
    EXPECT((apart(session.cloth().state->positions, hung.drape) < 1e-5), "taken back, it hangs as it did");
}

TEST_CASE("drapes of states that undo and redo cannot reach take none of the places of those that they can") {
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    const auto change = [&](double length) {
        REQUIRE(session.run(SetField{start.length, Expr(length)}));
        frames(session, 2);
    };
    frames(session, 20);
    const sim::Placement first = session.cloth().state->positions;  // as the first state is left
    for (int i = 1; i <= 10; ++i) {
        change(40.0 + 0.1 * i);
    }
    // 70 changes that are each taken back: more than the drapes that are kept, and the history stays 10 long.
    for (int i = 0; i < 70; ++i) {
        change(50.0 + 0.1 * i);
        REQUIRE(session.undo());
        session.update();
    }
    session.pause();
    for (int i = 1; i <= 10; ++i) {
        REQUIRE(session.undo());
        session.update();
    }
    EXPECT((apart(session.cloth().state->positions, first) == 0.0), "the state Play made comes back with its drape");
}

TEST_CASE("undo and redo bring the drape back") {
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 60);
    session.pause();
    session.update();
    const sim::Placement before = session.cloth().state->positions;
    const double timeBefore = session.cloth().state->time;

    // A change, then the cloth runs on and drapes differently.
    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(55)); }));
    session.play();
    frames(session, 60);
    session.pause();
    session.update();
    const sim::Placement after = session.cloth().state->positions;

    REQUIRE((session.undo() && session.undo()));  // the Play, then the change
    session.update();
    EXPECT((apart(session.cloth().state->positions, before) == 0.0 && session.cloth().state->time == timeBefore),
           "undo puts the drape back exactly as it was before the change");
    REQUIRE((session.redo() && session.redo()));
    session.update();
    EXPECT((apart(session.cloth().state->positions, after) == 0.0), "redo brings back the drape as it was left");

    // Simulating on after an undo works as ever.
    REQUIRE(session.undo());
    session.play();
    frames(session, 10);
    EXPECT((session.cloth().state->time > timeBefore &&
            session.shownMesh().panels.front().points.size() == session.shownPositions().front().size()),
           "and the cloth runs on from there");
}

TEST_CASE(
    "Play is an undo step: undo puts the cloth back as it hung before it, and keeps the change made before it; played again with nothing done since, it goes on in that one") {
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(SetField{hung.start.length, 55_cm}));
    session.update();
    const sim::Placement beforePlay = session.cloth().state->positions;
    session.play();
    frames(session, 30);
    session.pause();
    session.update();
    REQUIRE(apart(session.cloth().state->positions, beforePlay) > 0.1);

    REQUIRE(session.undo());
    session.update();
    EXPECT((apart(session.cloth().state->positions, beforePlay) == 0.0 && !session.simulating()),
           "undo puts the cloth back as it hung before Play");
    EXPECT((session.editor().shapes()[hung.start.panel].length(hung.start.rect.left()) == 55.0), "and the change before it stays");
    REQUIRE(session.undo());
    session.update();
    EXPECT((hung.asHung()), "the next undo takes the change back");

    const Skirt start;
    Session fresh(start.doc, Threading::OneStepPerAdvance);
    fresh.play();
    frames(fresh, 10);
    REQUIRE(fresh.clothShown());
    fresh.pause();
    fresh.play();  // nothing done between: the same run
    frames(fresh, 5);
    REQUIRE(fresh.undo());
    fresh.update();
    EXPECT((!fresh.clothShown() && !fresh.editor().canUndo()),
           "the first Play undone, there is no cloth, as before it: paused and played again, it was one step");
}

TEST_CASE("a draped panel's change of wrap is applied: it bends where it hangs, and nothing starts again") {
    Skirt start;
    const PanelId other = start.doc.add(Panel{.name = "other"});
    start.doc.add(other, Rect{.width = 10_cm, .height = 10_cm});
    start.doc.arrange(other, Arrangement{.placed = true, .at = {60, 140, 40}});
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 20);
    session.pause();
    session.update();
    const sim::Placement draped = session.cloth().state->positions;
    const double time = session.cloth().state->time;
    const sim::Placement flat = sim::arranged(session.document(), *session.mesh());

    Arrangement wrapped = session.document().get(start.panel).arrangement;
    wrapped.wrap = 120.0;
    REQUIRE(tests::change(session, [&](Document& doc) { doc.arrange(start.panel, wrapped); }, {.touches = Touches::PlacementOnly}));
    session.update();
    const sim::Placement bent = sim::arranged(session.document(), *session.mesh());
    REQUIRE((draped.size() == 2U && bent.size() == 2U && session.cloth().state->positions.size() == 2U));
    // Where the new wrap puts each spot, plus how far it hung from where the old arrangement put it.
    sim::Placement expected = draped;
    for (std::size_t i = 0; i < expected[0].size(); ++i) {
        expected[0][i] = bent[0][i] + (draped[0][i] - flat[0][i]);
    }
    EXPECT((apart(bent, flat) > 5.0), "the wrap bends the panel a good way");
    EXPECT((apart(session.cloth().state->positions, expected) < 1e-6), "the draped panel is bent by as much; the other is where it was");
    EXPECT((session.cloth().state->time == time), "and the cloth did not start again");
}

TEST_CASE("a corner dragged past the opposite side stops at the last good shape, and the drape stays as it was") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 40_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 80, .anchor = Vec2{20, 20}});
    Session session(doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 120);
    session.pause();
    session.update();
    const std::vector<Vec3> draped = session.cloth().state->positions.at(0);

    const Edit drag = session.begin();
    const auto across = session.preview(drag, MoveCorners{{{panel, rect.topRight()}}, {-60.0, 0.0}});
    EXPECT((!across && across.error().contains("cross itself")), "the outline would cross itself: the drag is refused, and says why");
    session.update();
    EXPECT((session.mesh()->panels.at(0).problem.empty()), "the panel keeps its cloth");
    REQUIRE(session.preview(drag, MoveCorners{{{panel, rect.topRight()}}, {0.0, 0.0}}));
    session.update();
    session.commit(drag);
    session.update();

    REQUIRE(session.cloth().state->positions.at(0).size() == draped.size());
    double off = 0.0;
    for (std::size_t i = 0; i < draped.size(); ++i) {
        off = std::max(off, length(session.cloth().state->positions[0][i] - draped[i]));
    }
    EXPECT(off < 1e-6, "every particle where it hung");
}

TEST_CASE("an undo brings its drape back also where nothing shows the cloth, so that a save writes it") {
    const Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 30);
    session.pause();
    session.update();
    const sim::Placement before = session.cloth().state->positions;
    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{start.panel, 0, before.front()[0] + Vec3{0, 0, 15}}));
    frames(session, 20);
    session.commit(pull);
    session.update();
    REQUIRE(apart(session.cloth().state->positions, before) > 1.0);

    REQUIRE(session.undo());
    session.update(false);  // the 3D view is hidden
    const SceneState saved = session.state();
    EXPECT((saved.drape && apart({saved.drape->panels.front().at}, before) < 1e-5), "the file holds the drape of the state there is");
}

TEST_CASE(
    "a panel of the Fitted shirt and trousers carried to another start moves no other panel and starts no cloth, and after Play a Reset brings the others back to where they started") {
    const auto sample =
        std::ranges::find_if(samples(), [](const Sample& each) { return std::string(each.name).contains("Fitted shirt and trousers"); });
    REQUIRE(sample != samples().end());
    Session session(sample->build(), Threading::OneStepPerAdvance);
    session.update();
    const sim::Placement start = session.shownPositions();
    const std::vector<PanelId> panels = session.document().panels();
    // How far the panels but one are from where they started, at most.
    const auto othersMoved = [&](PanelId but) {
        double most = 0.0;
        for (std::size_t p = 0; p < start.size(); ++p) {
            if (session.shownMesh().panels[p].panel != but) {
                for (std::size_t i = 0; i < start[p].size(); ++i) {
                    most = std::max(most, length(session.shownPositions()[p][i] - start[p][i]));
                }
            }
        }
        return most;
    };
    for (const PanelId panel : panels) {
        INFO(session.document().get(panel).name);
        REQUIRE(session.run(MovePanelInSpace{panel, {0, 0, 8}}));
        session.update();
        EXPECT(!session.clothShown(), "arranging starts no cloth");
        EXPECT(othersMoved(panel) == 0.0, "the other panels stay where they start");
        REQUIRE(session.undo());
        session.update();
        EXPECT(othersMoved(PanelId{}) == 0.0, "undone, all of them are where they started");
    }
    const auto sleeve = std::ranges::find_if(panels, [&](PanelId panel) { return session.document().get(panel).name == "left sleeve"; });
    REQUIRE(sleeve != panels.end());
    session.play();
    for (int frame = 0; frame < 5; ++frame) {
        session.update();
    }
    REQUIRE(othersMoved(*sleeve) > 1.0);
    REQUIRE(session.run(MovePanelInSpace{*sleeve, {0, 0, 8}}));
    session.update();
    REQUIRE(session.run(ResetCloth{}));
    session.update();
    EXPECT(othersMoved(*sleeve) == 0.0, "Reset puts them back where they started");
}

TEST_CASE("played before the mesh of the last change is there, the cloth waits for it, also when a frozen panel had kept its particles") {
    Pair two;
    for (const PanelId panel : {two.start.panel, two.other}) {
        two.start.doc.setParticleDistance(panel, 0.6);
    }
    Session session(two.start.doc, Threading::OwnThread);
    const auto frame = [&] {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    };
    // Plays at once, and says whether the cloth was of no other mesh than the pattern gives.
    const auto playedRight = [&] {
        const sim::ClothMesh right = sim::meshOf(session.document(), session.editor().shapes());
        session.play();
        for (int i = 0; i < 5000 && (!session.clothShown() || session.cloth().state->time <= 0.0); ++i) {
            frame();
            if (!session.clothShown()) {
                continue;
            }
            for (std::size_t p = 0; p < right.panels.size(); ++p) {
                if (session.cloth().state->mesh->panels[p].points != right.panels[p].points) {
                    return false;
                }
            }
        }
        return session.clothShown() && session.cloth().state->time > 0.0;
    };
    for (int i = 0; i < 5000 && (session.meshesMade() != 1 || !session.bodyReady()); ++i) {
        frame();
    }
    REQUIRE(tests::change(session, [&](Document& doc) { doc.setParticleDistance(two.other, 0.5); }));
    EXPECT(playedRight(), "just after a change it starts on the mesh of that change");

    session.pause();
    session.setPanelFrozen(two.start.panel, true);
    const std::uint64_t made = session.meshesMade();
    REQUIRE(tests::change(session, [&](Document& doc) { doc.setParticleDistance(two.other, 0.7); }));
    for (int i = 0; i < 5000 && session.meshesMade() == made; ++i) {
        frame();
    }
    REQUIRE(session.mesh()->panels[0].points != sim::meshOf(session.document(), session.editor().shapes()).panels[0].points);
    session.run(ResetCloth{});
    EXPECT(playedRight(), "and just after a Reset not on the particles that the frozen panel had kept");
}

TEST_CASE("undone twice before the cloth has told of the first, each state keeps its own drape") {
    Skirt start;
    start.doc.setParticleDistance(start.panel, 0.7);  // enough particles that the cloth is not done at once
    Session session(start.doc, Threading::OwnThread);
    // Frames until the cloth holds still. It counts as still only once it has told of something since: a cloth
    // thread slow to begin, on a busy computer, tells nothing for a while and is not still.
    const auto settle = [&] {
        const std::uint64_t before = session.cloth().version;
        std::uint64_t version = before;
        for (int still = 0, frame = 0; still < 20 && frame < 2000; ++frame) {
            session.update();
            still = session.cloth().version == version && version != before ? still + 1 : 0;
            version = session.cloth().version;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    // Played before its first mesh is made, the cloth would have no panels.
    for (int frame = 0; frame < 2000 && session.mesh()->panels.empty(); ++frame) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(!session.mesh()->panels.empty());
    session.play();
    for (int frame = 0; frame < 2000 && (!session.clothShown() || session.cloth().state->time <= 0.2); ++frame) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    session.pause();
    settle();
    const auto pullBy = [&](Vec3 by) {
        const Edit pull = session.begin();
        REQUIRE(session.preview(pull, PullCloth{start.panel, 0, session.cloth().state->positions.front()[0] + by}));
        for (int frame = 0; frame < 30; ++frame) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        session.commit(pull);
        settle();
    };
    pullBy({0, 0, 15});
    const sim::Placement once = session.cloth().state->positions;
    pullBy({0, 10, 5});
    REQUIRE(apart(session.cloth().state->positions, once) > 1.0);

    REQUIRE(session.undo());
    session.update();
    REQUIRE(session.undo());
    session.update();
    settle();
    REQUIRE(session.redo());
    session.update();
    settle();
    EXPECT((apart(session.cloth().state->positions, once) < 1e-5), "the state between comes back as it was left");
}

// #212
TEST_CASE("resetting the cloth of one panel puts that panel back where it is arranged and leaves the other's drape") {
    Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    session.play();
    for (int round = 0; round < 60 && (round == 0 || session.cloth().state->sewing); ++round) {
        frames(session, 10);
    }
    session.pause();
    session.update();
    REQUIRE((session.clothShown() && !session.cloth().state->sewing));
    const sim::Placement hung = session.cloth().state->positions;
    const double time = session.cloth().state->time;
    const auto indexOf = [&](PanelId panel) {
        return static_cast<std::size_t>(std::ranges::find(session.cloth().state->mesh->panels, panel, &sim::PanelMesh::panel) -
                                        session.cloth().state->mesh->panels.begin());
    };
    const std::size_t skirt = indexOf(two.start.panel);
    const std::size_t other = indexOf(two.other);
    const sim::Placement arranged = sim::arranged(session.document(), *session.cloth().state->mesh);
    REQUIRE(furthest({hung[other]}, {arranged[other]}) > 1.0);  // it has moved from where it was arranged

    REQUIRE(session.run(ResetCloth{.panels = {two.other}}));
    session.update();
    REQUIRE(session.clothShown());
    EXPECT(furthest({session.cloth().state->positions[other]}, {arranged[other]}) == 0.0, "the panel is back where it is arranged");
    EXPECT(furthest({session.cloth().state->positions[skirt]}, {hung[skirt]}) == 0.0, "the other keeps its drape, particle for particle");
    EXPECT((session.cloth().state->time == time && !session.simulating()), "the cloth is at rest, paused");
    EXPECT((session.cloth().state->sewing && std::ranges::count(session.cloth().state->draped, static_cast<std::uint32_t>(other)) == 0 &&
            std::ranges::count(session.cloth().state->draped, static_cast<std::uint32_t>(skirt)) == 1),
           "the seam to the reset panel is drawn closed again, and only the other counts as draped");

    REQUIRE(session.undo());
    session.update();
    EXPECT(furthest(session.cloth().state->positions, hung) == 0.0, "undo brings back the drape of both as it hung");
    REQUIRE(session.redo());
    session.update();
    EXPECT(furthest({session.cloth().state->positions[other]}, {arranged[other]}) == 0.0, "redo resets the panel again");

    session.play();
    frames(session, 120);
    EXPECT(furthest({session.cloth().state->positions[other]}, {arranged[other]}) > 1.0, "played, it drapes again");
}

TEST_CASE("resetting panels that have no cloth does nothing, and every panel the cloth has is a reset of all of it") {
    Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    EXPECT(!session.run(ResetCloth{.panels = {two.other}}), "with no cloth there is nothing to reset");
    session.play();
    frames(session, 10);
    const std::uint64_t played = session.editor().step();
    EXPECT(!session.run(ResetCloth{.panels = {PanelId{999}}}), "nor for a panel that does not exist");
    EXPECT(session.editor().step() == played, "and no step is made of it");
    REQUIRE(session.run(ResetCloth{.panels = {two.start.panel, two.other}}));
    EXPECT(!session.clothShown(), "naming them all takes the whole cloth off");
}

// #212
TEST_CASE("resetting the cloth of one panel while the cloth plays leaves the panel flat at once, with nothing run on after it") {
    Pair two;
    Session session(two.start.doc, Threading::OwnThread);
    session.play();
    for (int round = 0;
         round < 300 && (!session.clothShown() || session.cloth().state->mesh->panels.size() != 2 || session.cloth().state->sewing);
         ++round) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        session.update();
    }
    REQUIRE((session.clothShown() && session.simulating()));
    const auto& panels = session.cloth().state->mesh->panels;
    const std::size_t other = static_cast<std::size_t>(std::ranges::find(panels, two.other, &sim::PanelMesh::panel) - panels.begin());
    const sim::Placement arranged = sim::arranged(session.document(), *session.cloth().state->mesh);

    REQUIRE(session.run(ResetCloth{.panels = {two.other}}));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));  // a thread still running would step the cloth several times
    session.update();
    EXPECT(!session.simulating(), "the cloth is paused");
    REQUIRE((session.clothShown() && session.cloth().state->positions.size() > other));
    EXPECT(furthest({session.cloth().state->positions[other]}, {arranged[other]}) == 0.0, "the panel is flat where it is arranged");
}

// #251
TEST_CASE("without the ground the cloth falls through y = 0, and the setting pauses the cloth") {
    Skirt start;
    start.doc.arrange(start.panel, Arrangement{.placed = true, .at = {0, 60, 40}, .tilt = 90});  // lying flat above the floor
    const auto lowest = [](const Session& session) {
        double low = 1e9;
        for (const auto& panel : session.cloth().state->positions) {
            for (const Vec3& p : panel) {
                low = std::min(low, p.y);
            }
        }
        return low;
    };

    Session on(start.doc, Threading::OneStepPerAdvance);
    on.play();
    frames(on, 200);
    EXPECT((on.clothShown() && lowest(on) >= 0.0), "with the ground the cloth stops at the floor");

    Session off(start.doc, Threading::OneStepPerAdvance);
    off.setGroundPresent(false);
    off.play();
    frames(off, 200);
    EXPECT((off.clothShown() && lowest(off) < -5.0), "without it the cloth goes through y = 0");

    on.setGroundPresent(false);
    EXPECT(!on.simulating(), "switching the ground pauses the cloth");
    on.play();
    frames(on, 200);
    EXPECT(lowest(on) < -5.0, "and the cloth that lay on the floor goes on falling");
}

// #307
TEST_CASE("a new thickness of the fabric reaches the cloth, which stays draped; an undo brings the drape back") {
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(SetFabricNumber{FabricId{}, &Fabric::thickness, 0.4}));
    session.update();
    EXPECT((session.shownMesh().panels.front().thickness == 0.4), "the cloth's mesh has the new thickness");
    EXPECT((session.clothShown() && session.cloth().state->time >= hung.time),
           "and the cloth carries on from its drape: it does not start again");
    REQUIRE(session.undo());
    session.update();
    EXPECT((session.shownMesh().panels.front().thickness == Fabric{}.thickness && hung.asHung()),
           "undone, the thickness and the drape are as they were");
}

//----------------------------------------------------------------------------
// The body, and what is hidden and frozen.

namespace {

// An avatar made in memory, as one read from a file is: a ball at chest height.
std::shared_ptr<const Avatar> ball(double radius) {
    return std::make_shared<const Avatar>(sim::avatarOf(tests::limb({0, 100, 0}, {0, 100, 0}, radius, radius), "ball.obj"));
}

// Puts another avatar into the document, as loading one does.
void putOn(Session& session,
           std::shared_ptr<const Avatar> avatar) {
    REQUIRE(tests::change(session, [&](Document& doc) { doc.setAvatar(avatar); }, {.touches = Touches::PlacementOnly}));
}

void waitForTheBody(Session& session) {
    for (int i = 0; i < 3000 && !session.bodyReady(); ++i) {  // a large body takes many seconds in a Debug build
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    REQUIRE(session.bodyReady());
}

}  // namespace

TEST_CASE("the body is the document's avatar: shown at once, and collided with a moment later") {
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

TEST_CASE("a body shown while another is chosen is only drawn: the document, the cloth and what it meets stay") {
    Skirt start;
    start.doc.setAvatar(ball(15));
    Session session(start.doc, Threading::OneStepPerAdvance);
    waitForTheBody(session);
    session.play();
    frames(session, 10);
    session.pause();
    session.update();
    session.markSaved();
    const double time = session.cloth().state->time;
    const std::uint64_t step = session.editor().step();
    const std::size_t worn = session.bodySurface().points.size();
    EXPECT((!session.previewingBody() && session.shownBody().points.size() == worn), "the avatar's is shown");

    const std::shared_ptr<const BodySurface> own = session.sharedBody();
    frames(session, 2);
    EXPECT(session.sharedBody() == own, "the same body is the same snapshot, frame after frame");
    const auto other =
        std::make_shared<const BodySurface>(BodySurface{.points = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}}, .triangles = {{0, 1, 2}}});
    const std::uint64_t before = session.sceneVersion();
    session.previewBody(other);
    EXPECT((session.previewingBody() && &session.shownBody() == other.get() && session.sceneVersion() > before),
           "the other one is shown, and drawn anew");
    session.update();
    EXPECT((session.bodySurface().points.size() == worn && session.bodyReady()), "the body is the avatar's still");
    EXPECT((session.document().avatar() == start.doc.avatar() && !session.unsaved() && session.editor().step() == step),
           "nothing has changed");
    EXPECT((session.clothShown() && session.cloth().state->time == time), "and the cloth hangs as it did");
    const std::uint64_t shown = session.sceneVersion();
    session.previewBody(other);
    EXPECT(session.sceneVersion() == shown, "the same one again is nothing to draw");

    session.previewBody(nullptr);
    EXPECT((!session.previewingBody() && session.shownBody().points.size() == worn && session.sceneVersion() > shown),
           "back to the avatar's");
    EXPECT(session.sharedBody() == own, "the very one");
    session.previewBody(other);
    session.open(Document{});
    EXPECT((!session.previewingBody() && session.shownBody().points.empty()), "another document ends it");
}

TEST_CASE("Play asked while the body is being worked out is kept: the cloth starts when the body is ready, and meets it") {
    Skirt start;
    start.doc.arrange(start.panel, Arrangement{.placed = true, .at = {0, 200, 0}, .tilt = 90});  // flat, above the ball
    Session session(start.doc, Threading::OneStepPerAdvance);
    putOn(session, ball(80));  // large, so that working it out takes a moment: its top is at 180 cm
    session.update();
    REQUIRE(!session.bodyReady());
    session.play();
    session.update();
    EXPECT((session.simulating() && !session.clothShown()), "asked for, and waiting: there is nothing to meet yet");
    waitForTheBody(session);
    frames(session, 60);
    REQUIRE((session.simulating() && session.clothShown()));
    EXPECT(session.cloth().state->time > 0.5, "it runs, without being asked again");
    double lowest = 1e9;
    for (const Vec3& p : session.cloth().state->positions.front()) {
        lowest = std::min(lowest, std::hypot(p.x, p.y - 100.0, p.z));
    }
    EXPECT(lowest > 76.0, "and rests on the body (its flat faces come to 78 cm): it did not start before there was one");

    // Pressed and let go again while the next one is worked out: nothing runs.
    putOn(session, ball(70));
    session.update();
    REQUIRE(!session.bodyReady());
    session.play();
    session.update();
    session.pause();
    waitForTheBody(session);
    frames(session, 5);
    EXPECT((!session.simulating() && !session.clothShown()), "taken back, it stays back");
}

TEST_CASE("a body being worked out says how far it is; another avatar gives it up at once") {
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
        if (!now) {
            break;
        }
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

TEST_CASE("another body ends the cloth; undo and redo bring back the drape that hung on their body") {
    Skirt start;
    start.doc.setAvatar(ball(15));
    Session session(start.doc, Threading::OneStepPerAdvance);
    waitForTheBody(session);
    session.play();
    frames(session, 40);
    session.pause();
    session.update();
    const sim::Placement onFirst = session.cloth().state->positions;
    const double firstTime = session.cloth().state->time;
    const std::size_t firstBody = session.bodySurface().points.size();
    const auto asOnFirst = [&] {
        if (!session.clothShown() || session.cloth().state->time != firstTime) {
            return false;
        }
        for (std::size_t i = 0; i < onFirst.front().size(); ++i) {
            if (length(session.cloth().state->positions.front()[i] - onFirst.front()[i]) > 1e-9) {
                return false;
            }
        }
        return true;
    };

    putOn(session, ball(25));
    session.update();
    EXPECT((!session.clothShown() && !session.simulating()), "on another body the cloth starts again");
    waitForTheBody(session);
    session.play();
    frames(session, 10);
    session.pause();
    session.update();
    const double secondTime = session.cloth().state->time;

    REQUIRE((session.undo() && session.undo()));  // the Play, then the other body
    session.update();
    EXPECT((asOnFirst() && session.bodySurface().points.size() == firstBody), "undone, the first body and the drape on it are back");
    EXPECT((!session.simulating()), "standing still");
    REQUIRE((session.redo() && session.redo()));
    session.update();
    EXPECT((session.clothShown() && session.cloth().state->time == secondTime), "redone, the drape on the second one");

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

TEST_CASE("a panel is hidden without leaving the cloth; deactivated, it stands still in it") {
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
    EXPECT((!session.panelShown(start.panel) && session.panelShown(other) && session.sceneVersion() > version),
           "hidden is something to draw again");
    version = session.sceneVersion();
    session.setPanelShown(start.panel, false);
    EXPECT(session.sceneVersion() == version, "hidden again changes nothing");
    session.play();
    frames(session, 20);
    EXPECT(heightOf(start.panel) < arrangedAt - 1.0, "a hidden panel falls like any other");

    version = session.sceneVersion();
    session.setPanelActive(start.panel, false);
    EXPECT((!session.panelActive(start.panel) && session.sceneVersion() > version), "deactivated is something to draw again");
    session.play();  // the change paused the cloth
    frames(session, 2);
    const double stoodAt = heightOf(start.panel);
    const double othersAt = heightOf(other);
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
    session.play();
    frames(session, 20);
    EXPECT(heightOf(start.panel) == standsAt, "in a new cloth it stands where it is arranged");
    session.setPanelActive(start.panel, true);
    const double before = heightOf(start.panel);
    session.play();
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

// #211
TEST_CASE("a frozen panel stands still with other cloth resting on it, through an edit and undo; it is either frozen or deactivated") {
    Document doc;
    const Param width = doc.add(Parameter{.name = "width", .value = 25});
    const PanelId lower = doc.add(Panel{.name = "lower"});
    const PanelId upper = doc.add(Panel{.name = "upper"});
    doc.add(lower, Rect{.width = 40_cm, .height = 40_cm});
    doc.add(upper, Rect{.width = width, .height = 25_cm});
    doc.arrange(lower, Arrangement{.placed = true, .at = {60, 60, 60}, .tilt = 90});
    doc.arrange(upper, Arrangement{.placed = true, .at = {60, 65, 60}, .tilt = 90});
    Session session(doc, Threading::OneStepPerAdvance);
    session.update();
    const auto at = [&](PanelId panel) {
        const sim::ClothMesh& mesh = session.shownMesh();
        return session.shownPositions()[static_cast<std::size_t>(mesh.find(panel) - mesh.panels.data())];
    };
    const auto lies = [&] { return std::ranges::all_of(at(upper), [&](const Vec3& p) { return p.y > 60.0 && p.y < 60.5; }); };
    const std::vector<Vec3> stood = at(lower);
    const std::uint64_t version = session.sceneVersion();
    session.setPanelFrozen(lower, true);
    EXPECT((session.panelFrozen(lower) && session.panelActive(lower) && session.sceneVersion() > version),
           "frozen is something to draw again");
    EXPECT(session.unsaved(), "and to save");
    session.play();
    frames(session, 90);
    EXPECT((at(lower) == stood && lies()), "the other has come down on it, and it has not moved");
    session.preview(session.begin(), PullCloth{lower, 0, {60, 120, 60}});
    EXPECT(!session.pulling(), "it cannot be pulled");

    REQUIRE(tests::change(session, [&](Document& changed) { changed.set(width, Expr(20)); }));
    session.play();
    frames(session, 60);
    EXPECT((at(lower) == stood && lies()), "nor after an edit of the pattern");
    REQUIRE(session.undo());
    session.play();
    frames(session, 60);
    EXPECT((session.panelFrozen(lower) && at(lower) == stood && lies()), "nor after undo");

    REQUIRE(tests::change(session,
                          [&](Document& changed) { changed.arrange(lower, Arrangement{.placed = true, .at = {60, 60, 70}, .tilt = 90}); }));
    session.play();
    frames(session, 20);
    EXPECT((std::ranges::equal(at(lower), stood,
                               [](const Vec3& now, const Vec3& before) { return length(now - before - Vec3{0, 0, 10}) < 0.01; })),
           "carried in 3D, it goes along and stays there");
    REQUIRE(session.undo());
    REQUIRE(session.undo());

    Session again(Document{}, Threading::OneStepPerAdvance);
    again.open(session.document(), session.state());
    EXPECT((again.panelFrozen(lower) && !again.panelFrozen(upper) && !again.unsaved()), "a file keeps it");

    session.setPanelActive(lower, false);
    EXPECT((!session.panelActive(lower) && !session.panelFrozen(lower)), "deactivated, it is no longer frozen");
    session.setPanelFrozen(lower, true);
    EXPECT((session.panelActive(lower) && session.panelFrozen(lower)), "frozen, it is no longer deactivated");
    session.setPanelFrozen(lower, false);
    session.play();
    frames(session, 20);
    EXPECT(at(lower).front().y < stood.front().y - 5.0, "unfrozen, it falls");

    session.setPanelFrozen(lower, true);
    REQUIRE(tests::change(session, [&](Document& changed) { changed.remove(lower); }));
    session.update();
    EXPECT(session.frozenPanels().empty(), "a panel that is gone is forgotten");
}

TEST_CASE(
    "a frozen panel keeps every particle where it is while the panel sewn to it changes, through undo and a file, until it is unfrozen") {
    Document doc;
    const Param height = doc.add(Parameter{.name = "height", .value = 40});
    const PanelId still = doc.add(Panel{.name = "still"});
    const PanelId other = doc.add(Panel{.name = "other"});
    const OpRef<Rect> stillRect = doc.add(still, Rect{.width = 30_cm, .height = 40_cm});
    const OpRef<Rect> otherRect = doc.add(other, Rect{.width = 30_cm, .height = height});
    doc.arrange(still, Arrangement{.placed = true, .at = {0, 3, 0}, .tilt = 80});
    doc.arrange(other, Arrangement{.placed = true, .at = {32, 3, 0}, .tilt = 80});
    doc.add(Seam::between({still, stillRect.right()}, {other, otherRect.left()}));
    Session session(doc, Threading::OneStepPerAdvance);
    session.update();
    const auto at = [](const Session& of, PanelId panel) {
        const sim::ClothMesh& mesh = of.shownMesh();
        return of.shownPositions()[static_cast<std::size_t>(mesh.find(panel) - mesh.panels.data())];
    };
    const auto near = [](const std::vector<Vec3>& now, const std::vector<Vec3>& then) {
        return std::ranges::equal(now, then, [](const Vec3& a, const Vec3& b) { return length(a - b) < 1e-9; });
    };
    session.play();
    frames(session, 60);
    session.setPanelFrozen(still, true);
    const std::vector<Vec3> stood = at(session, still);
    const sim::PanelMesh made = *session.shownMesh().find(still);

    for (const double distance : {1.0, 1.7, 0.8}) {
        REQUIRE(session.run(SetParticleDistance{{other}, Expr(distance)}));
        session.play();
        frames(session, 10);
        EXPECT((near(at(session, still), stood) && session.shownMesh().find(still)->triangles == made.triangles), "finer cloth beside it");
    }
    REQUIRE(tests::change(session, [&](Document& changed) { changed.set(height, Expr(55)); }));
    session.play();
    frames(session, 10);
    EXPECT(near(at(session, still), stood), "a longer edge sewn to it");
    REQUIRE(session.undo());
    frames(session, 5);
    EXPECT(near(at(session, still), stood), "undone");

    Session again(Document{}, Threading::OneStepPerAdvance);
    again.open(session.document(), session.state());
    EXPECT((near(at(again, still), stood) && again.shownMesh().find(still)->triangles == made.triangles), "from a file");
    REQUIRE(tests::change(again, [&](Document& changed) { changed.set(height, Expr(52)); }));
    again.play();
    frames(again, 10);
    EXPECT(near(at(again, still), stood), "and changed after that");

    session.setPanelFrozen(still, false);
    session.update();
    EXPECT((session.shownMesh().find(still)->along(stillRect.right())->points.size() == 51),
           "unfrozen, its edge is as fine as the finer cloth asks");

    session.setPanelFrozen(still, true);
    const std::vector<Vec3> then = at(session, still);
    REQUIRE(tests::change(session, [&](Document& changed) { changed.remove(other); }));
    session.update();
    EXPECT(near(at(session, still), then), "frozen again, it keeps them when the other panel is gone");
}

TEST_CASE("a seam is hidden and shown again, and forgotten when it is gone") {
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

// #332
TEST_CASE("a measurement is hidden and shown again, which is work to save, and forgotten when it is gone") {
    Skirt start;
    const MeasurementId waist = start.doc.add(Measurement{.name = "waist", .spots = {SurfaceSpot{4, 0.25, 0.5}}, .length = 68.0});
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    const std::uint64_t version = session.sceneVersion();
    EXPECT((session.measurementShown(waist) && !session.unsaved()), "shown to begin with");
    session.setMeasurementShown(waist, false);
    EXPECT((!session.measurementShown(waist) && session.sceneVersion() > version), "hidden is something to draw again");
    EXPECT((session.unsaved() && !session.editor().canUndo()), "and to save, with the document untouched");
    EXPECT((session.state().hiddenMeasurements == std::vector<MeasurementId>{waist}), "the file says it is hidden");
    session.setMeasurementShown(waist, true);
    EXPECT(!session.unsaved(), "shown again, it is as it was saved");
    session.setMeasurementShown(waist, false);
    REQUIRE(tests::change(session, [&](Document& doc) { doc.remove(waist); }, {.touches = Touches::Measurements}));
    session.update();
    EXPECT(session.hiddenMeasurements().empty(), "a measurement that is gone is forgotten");
    session.setMeasurementShown(waist, false);
    EXPECT(session.hiddenMeasurements().empty(), "and cannot be hidden");
}

//----------------------------------------------------------------------------
// Another document, what is saved, and the export.

namespace {

// The particles' places an OBJ's text holds.
std::vector<Vec3> verticesOf(const std::expected<sim::Obj, std::string>& obj) {
    REQUIRE(obj.has_value());
    return sim::readObj(obj->text).value().points;
}

// Whether an OBJ's particles are where these are, one by one.
bool alike(const std::vector<Vec3>& written,
           const sim::Placement& at) {
    std::size_t k = 0;
    for (const auto& panel : at) {
        for (const Vec3& p : panel) {
            if (k >= written.size() || length(written[k] - p) > 1e-5) {
                return false;
            }
            ++k;
        }
    }
    return k == written.size();
}

}  // namespace

TEST_CASE("opening another document ends the cloth and the history") {
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 5);
    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(45)); }));
    session.open(Document{});
    session.update();
    EXPECT((!session.clothShown() && !session.editor().canUndo() && session.document().panels().empty()), "all of it is gone");
}

TEST_CASE("the scene a file keeps comes back as it was left: what is deactivated and hidden, the body's looks and the cloth") {
    const Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 40);
    session.setPanelActive(two.other, false);
    frames(session, 5);
    session.pause();
    session.setPanelShown(two.start.panel, false);
    session.setSeamShown(two.seam, false);
    session.setBodyPresent(false);
    session.setBodySeeThrough(true);
    session.update();
    const SceneState left = session.state();
    REQUIRE(left.drape.has_value());
    EXPECT((left.inactive == std::vector<PanelId>{two.other} && left.hidden == std::vector<PanelId>{two.start.panel} &&
            left.hiddenSeams == std::vector<SeamId>{two.seam} && left.bodyHidden && left.bodySeeThrough && left.drape->panels.size() == 2),
           "all of it is in the state");

    for (const Threading threading : {Threading::OneStepPerAdvance, Threading::OwnThread}) {
        Session again({}, threading);
        again.open(session.document(), left);
        EXPECT((again.clothShown() && !again.simulating() && !again.unsaved()), "the cloth is there at once, standing still, and saved");
        EXPECT((furthest(again.cloth().state->positions, session.cloth().state->positions) == 0.0 &&
                again.cloth().state->time == session.cloth().state->time),
               "every particle where it was");
        for (int i = 0; i < 10; ++i) {
            again.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        EXPECT(
            (again.clothShown() && furthest(again.cloth().state->positions, session.cloth().state->positions) == 0.0 && !again.unsaved()),
            "and stays there, as saved");
        EXPECT((!again.panelActive(two.other) && !again.panelShown(two.start.panel) && !again.seamShown(two.seam) && !again.bodyPresent() &&
                again.bodySeeThrough()),
               "deactivated, hidden and shown as it was left");
        EXPECT((again.state() == left), "and it would be saved the same");
    }

    session.open(session.document(), SceneState{});
    EXPECT((!session.clothShown() && session.panelActive(two.other) && session.bodyPresent() && !session.bodySeeThrough()),
           "a state that says nothing shows everything, with no cloth");
}

TEST_CASE("cloth that goes through cloth moves on from a file exactly as it would have without") {
    // Two sheets sewn together at their upper edges stand through each other, and fall into a heap. They are of one garment: of two
    // it is worked out anew which is worn over which.
    Skirt start;
    const PanelId other = start.doc.add(Panel{.name = "other"});
    const OpRef<Rect> rect = start.doc.add(other, Rect{.width = 40_cm, .height = 40_cm});
    start.doc.arrange(other, Arrangement{.placed = true, .at = {3, 141, 43}, .turn = 50.0});
    start.doc.add(Seam::between({start.panel, start.rect.top()}, {other, rect.top()}));
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.play();
    SceneState left;
    const auto isStopped = [&] {
        return std::ranges::any_of(left.drape->panels, [](const DrapedPanel& panel) { return !panel.stopped.empty(); });
    };
    const auto goTogether = [&] {
        return std::ranges::all_of(left.drape->panels, [](const DrapedPanel& panel) { return panel.goesWith.has_value(); });
    };
    bool found = false;
    for (int look = 0; look < 120 && !found; ++look) {
        frames(session, 5);
        session.pause();
        session.update();
        left = session.state();
        REQUIRE((left.drape && left.drape->panels.size() == 2));
        found = isStopped() && goTogether();
        if (!found) {
            session.play();
        }
    }
    REQUIRE(found);  // some of it is stopped by the room it has, and the two go on together

    const std::variant<SavedScene, FileError> read = fromText(toText(session.document(), left));
    REQUIRE(std::holds_alternative<SavedScene>(read));
    Session again({}, Threading::OneStepPerAdvance);
    again.open(std::get<SavedScene>(read).document, std::get<SavedScene>(read).state);
    EXPECT((again.state() == left), "all of it is there");
    for (Session* one : {&session, &again}) {
        one->play(), frames(*one, 40);
    }
    EXPECT(session.cloth().state->time == again.cloth().state->time, "as long after,");
    EXPECT(furthest(session.cloth().state->positions, again.cloth().state->positions) == 0.0, "every particle is at the same place");
}

TEST_CASE("unsaved is the document, what is hidden and frozen, the body's looks and the cloth, until put back or saved") {
    Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    session.update();
    EXPECT((!session.unsaved()), "as it starts, it is saved");
    session.setPanelShown(two.other, false);
    EXPECT(session.unsaved(), "a panel hidden");
    session.setPanelShown(two.other, true);
    EXPECT((!session.unsaved()), "shown again, nothing has changed");
    session.setPanelActive(two.other, false);
    EXPECT(session.unsaved(), "frozen");
    session.markSaved();
    EXPECT((!session.unsaved()), "saved");
    session.setPanelActive(two.other, true);
    EXPECT(session.unsaved(), "taken back into the cloth");
    session.markSaved();
    session.setSeamShown(two.seam, false);
    EXPECT(session.unsaved(), "a seam hidden");
    session.setSeamShown(two.seam, true);
    session.setBodySeeThrough(true);
    EXPECT(session.unsaved(), "the body see-through");
    session.setBodySeeThrough(false);
    session.setBodyPresent(false);
    EXPECT(session.unsaved(), "or hidden");
    session.setBodyPresent(true);
    EXPECT((!session.unsaved()), "put back");

    session.play();
    frames(session, 10);
    session.pause();
    session.update();
    EXPECT(session.unsaved(), "cloth where there was none");
    session.markSaved();
    EXPECT((!session.unsaved()), "saved as it hangs");
    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(two.start.length, Expr(45)); }));
    session.update();
    EXPECT(session.unsaved(), "a change of the pattern");
    REQUIRE(session.undo());
    session.update();
    EXPECT((!session.unsaved()), "undone, with the drape that was saved");
    session.play();
    frames(session, 2);
    EXPECT(session.unsaved(), "the cloth moved on");
    session.run(ResetCloth{});
    EXPECT(session.unsaved(), "gone, where the file has one");
    session.markSaved();
    session.markUnsaved();
    EXPECT(session.unsaved(), "and a recovered copy is in no file");
}

TEST_CASE("a drape saved from a mesh made otherwise is carried over to the one made now") {
    Pair two;
    two.start.doc.remove(two.seam);  // sewn, a finer panel would remesh its neighbour too
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    session.play();
    frames(session, 60);
    const SceneState left = session.state();
    Document finer = session.document();
    finer.setParticleDistance(two.start.panel, 1.5);
    Session again({}, Threading::OneStepPerAdvance);
    again.open(finer, left);
    REQUIRE((again.clothShown() && again.cloth().state->positions.size() == 2));
    REQUIRE(again.cloth().state->positions[0].size() > session.cloth().state->positions[0].size());
    double furthestFromThen = 0.0;
    for (const Vec3& at : again.cloth().state->positions[0]) {
        double nearest = 1e9;
        for (const Vec3& was : session.cloth().state->positions[0]) {
            nearest = std::min(nearest, length(at - was));
        }
        furthestFromThen = std::max(furthestFromThen, nearest);
    }
    EXPECT((furthestFromThen < 2.0), "every new particle hangs where the cloth hung");
    EXPECT((furthest({again.cloth().state->positions[1]}, {session.cloth().state->positions[1]}) == 0.0),
           "the panel meshed as before is exactly as it was");
}

TEST_CASE("an export is the panels where they are arranged until simulated, then the cloth as it hangs") {
    const Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    EXPECT(session.hasGarment(), "there is a panel to export");
    session.update();
    const sim::Placement arranged = session.shownPositions();  // with no cloth, where the panels are arranged
    EXPECT(alike(verticesOf(session.obj()), arranged), "flat, where it is arranged");

    session.play();
    frames(session, 40);
    session.pause();
    session.update();
    const sim::Placement draped = session.cloth().state->positions;
    const double time = session.cloth().state->time;
    const std::vector<Vec3> written = verticesOf(session.obj());
    EXPECT(alike(written, draped), "as it hangs");
    EXPECT(!alike(written, arranged), "which is not where it started");
    session.play();
    verticesOf(session.obj());
    EXPECT(session.cloth().state->time == time, "exporting does not step the cloth");
}

TEST_CASE("an export is of the pattern as it is now, also when nothing has shown it in space") {
    for (const Threading threading : {Threading::OneStepPerAdvance, Threading::OwnThread}) {
        Skirt start;
        Session session(start.doc, threading);
        session.update(false);  // the table alone: no mesh has been made
        EXPECT_NEAR(heightOf(verticesOf(session.obj())), 40.0, "a mesh is made for it");
        REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(55)); }));
        session.update(false);
        EXPECT_NEAR(heightOf(verticesOf(session.obj())), 55.0, "an edit is in it");
        REQUIRE(tests::change(session, [&](Document& doc) { doc.arrange(start.panel, Arrangement{.placed = true, .at = {70, 140, 40}}); },
                              {.touches = Touches::PlacementOnly}));
        session.update(false);
        double middle = 0.0;
        const std::vector<Vec3> moved = verticesOf(session.obj());
        for (const Vec3& p : moved) {
            middle += p.x / static_cast<double>(moved.size());
        }
        EXPECT(std::abs(middle - 70.0) < 1.0, "and so is a move in space");
    }
}

TEST_CASE("a draped cloth catches up with the pattern before it is exported") {
    for (const Threading threading : {Threading::OneStepPerAdvance, Threading::OwnThread}) {
        Skirt start;
        Session session(start.doc, threading);
        session.play();
        for (int i = 0; i < 1000 && (!session.clothShown() || session.cloth().state->time <= 0.2); ++i) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        REQUIRE(session.clothShown());
        session.pause();
        session.update();
        const std::size_t before = verticesOf(session.obj()).size();
        REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(70)); }));
        session.update(false);  // the 3D view is not shown
        const std::vector<Vec3> written = verticesOf(session.obj());
        EXPECT(written.size() > before, "the longer panel has more particles");
        EXPECT((session.cloth().state->mesh->panels.front().points.size() == written.size()), "those of the cloth, which has followed");
        EXPECT(alike(written, session.cloth().state->positions), "where it hangs");
    }
}

TEST_CASE("an export leaves out hidden panels, keeps deactivated ones, and says why when nothing is left") {
    Skirt start;
    const PanelId other = start.doc.add(Panel{.name = "other"});
    start.doc.add(other, Rect{.width = 20_cm, .height = 20_cm});
    start.doc.arrange(other, Arrangement{.placed = true, .at = {60, 140, 40}});
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    session.setPanelActive(other, false);
    session.setPanelShown(start.panel, false);
    const auto one = session.obj();
    REQUIRE(one.has_value());
    EXPECT((one->panels == 1 && one->leftOut == 1), "the hidden one is left out, the deactivated one is in");
    EXPECT((one->text.contains("\ng other\n") && !one->text.contains("skirt")), "by name");

    session.setPanelShown(other, false);
    const auto none = session.obj();
    REQUIRE(!none.has_value());
    EXPECT(none.error().contains("hidden"), "all hidden: it says to show one");

    Session empty(Document{}, Threading::OneStepPerAdvance);
    EXPECT(!empty.hasGarment(), "an empty table has nothing");
    const auto nothing = empty.obj();
    REQUIRE(!nothing.has_value());
    EXPECT(nothing.error().contains("Draw a panel"), "and says what to do");

    Document base;
    const PanelId construction = base.add(Panel{.name = "base", .construction = true});
    base.add(construction, Rect{.width = 20_cm, .height = 20_cm});
    EXPECT(!Session(base, Threading::OneStepPerAdvance).hasGarment(), "a construction panel is not cut from cloth");
}

TEST_CASE("another document's mesh is there as it is opened, so that Play starts from it") {
    const Skirt start;
    Skirt other;
    other.doc.set(other.length, Expr(80));
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    const std::size_t shorter = session.mesh()->panels.front().points.size();
    session.open(other.doc);
    EXPECT((session.mesh()->panels.size() == 1 && session.mesh()->panels.front().points.size() > shorter), "before any frame");
    session.play();
    session.update();
    EXPECT((session.cloth().state->mesh &&
            session.cloth().state->mesh->panels.front().points.size() == session.mesh()->panels.front().points.size()),
           "and the cloth is of it");
}

// #251
TEST_CASE("the ground is part of the scene a file keeps, and switching it is unsaved work") {
    const Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    EXPECT((session.groundPresent() && !session.unsaved()), "there is ground to begin with");
    session.setGroundPresent(false);
    EXPECT((!session.groundPresent() && session.unsaved() && session.state().groundOff), "switched off, it is unsaved and in the state");
    Session again({}, Threading::OneStepPerAdvance);
    again.open(session.document(), session.state());
    EXPECT((!again.groundPresent() && !again.unsaved()), "a file opened has it off, and is saved");
    session.setGroundPresent(true);
    EXPECT(!session.unsaved(), "put back, nothing has changed");
    session.open(session.document(), SceneState{});
    EXPECT(session.groundPresent(), "a state that says nothing has the ground");
}
