// Unit tests of SessionCloth.cpp: the cloth, pulled and reset, and its drapes in the history.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Session.h"
#include "twintailor/sim/Layout.h"
#include "SessionHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

// How far apart two placements are at most; infinite if they do not fit together.
static double apart(const sim::Placement& a, const sim::Placement& b) {
    if (a.size() != b.size()) return 1e300;
    double most = 0.0;
    for (std::size_t p = 0; p < a.size(); ++p) {
        if (a[p].size() != b[p].size()) return 1e300;
        for (std::size_t i = 0; i < a[p].size(); ++i) most = std::max(most, length(a[p][i] - b[p][i]));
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
        session.simulate(true);
        frames(session, 40);
        session.simulate(false);
        session.update();
        drape = session.cloth().positions;
        time = session.cloth().time;
    }
    bool asHung() const { return session.clothShown() && session.cloth().time == time && apart(session.cloth().positions, drape) == 0.0; }
};

} // namespace

TEST_CASE("simulating moves the cloth, and an edit keeps it draped")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    EXPECT(!session.clothShown(), "before simulating, the panels are shown where they are arranged");
    session.simulate(true);
    frames(session, 40);
    EXPECT(session.clothShown(), "simulating, the cloth is shown");
    const double time = session.cloth().time;
    EXPECT(time > 0.6, "and it has moved on in time");

    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(45)); }));
    session.update();
    EXPECT(session.cloth().time >= time, "an edit does not start the cloth again");
    EXPECT(session.shownMesh().panels.front().points.size() == session.shownPositions().front().size(), "what is shown fits together");

    session.run(ResetCloth{});
    session.update();
    EXPECT((!session.clothShown() && !session.simulating()), "reset, the panels are back where they are arranged");
}

TEST_CASE("a change to the pattern, a place or what takes part, and undo, pause the cloth")
{
    Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    const PanelId panel = two.start.panel;
    const auto play = [&] {
        session.simulate(true);
        frames(session, 5);
        REQUIRE((session.simulating() && session.clothShown()));
    };
    // The change has stopped the cloth, and frames after it let no time pass.
    const auto paused = [&] {
        if (session.simulating()) return false;
        session.update();
        const double time = session.cloth().time;
        frames(session, 5);
        return session.clothShown() && session.cloth().time == time;
    };

    play();
    REQUIRE(session.run(SetField{two.start.length, 45_cm}));
    EXPECT(paused(), "a command pauses it");
    play();
    EXPECT(session.cloth().time > 0.0, "and Play goes on with it");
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
    REQUIRE(session.preview(pull, PullCloth{panel, 0, session.cloth().positions.front()[0] + Vec3{0, 0, 5}}));
    frames(session, 5);
    session.commit(pull);
    EXPECT(session.simulating(), "what is only looked at, a change that is refused and a pull of the cloth do not pause it");
}

TEST_CASE("a change before there is any cloth leaves Play as it was told")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    REQUIRE(session.run(SetField{start.length, 45_cm}));
    frames(session, 5);
    EXPECT((session.simulating() && session.clothShown()), "there was nothing it could disturb");
}

TEST_CASE("which cloth is draped is kept through undo and in a file while a new seam closes")
{
    // A skirt and two panels that are sewn only once all of it hangs.
    Skirt start;
    const PanelId left = start.doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = start.doc.add(left, Rect{.width = 10_cm, .height = 10_cm});
    start.doc.arrange(left, Arrangement{.placed = true, .at = {60, 140, 0}});
    const PanelId right = start.doc.add(Panel{.name = "right"});
    const OpRef<Rect> rightRect = start.doc.add(right, Rect{.width = 10_cm, .height = 10_cm});
    start.doc.arrange(right, Arrangement{.placed = true, .at = {90, 140, 0}});
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 5);
    const std::vector<std::uint32_t> all{0, 1, 2};
    REQUIRE((!session.cloth().sewing && session.cloth().draped == all));

    REQUIRE(session.run(AddSeam{Seam::between({left, leftRect.right()}, {right, rightRect.left()})}));
    session.update();
    REQUIRE((session.cloth().sewing && session.cloth().draped == all));
    const SceneState saved = session.state();
    REQUIRE(saved.drape);
    EXPECT(std::ranges::all_of(saved.drape->panels, &DrapedPanel::draped), "the file says what is draped");
    Session again({}, Threading::OneStepPerAdvance);
    again.open(session.document(), saved);
    again.update();
    EXPECT((again.cloth().sewing && again.cloth().draped == all), "opened, it still is");

    REQUIRE(session.run(MovePanels{{left}, {1, 0}}));
    session.update();
    REQUIRE(session.undo());
    session.update();
    EXPECT((session.cloth().sewing && session.cloth().draped == all), "and an undo brings it back so");

    REQUIRE(session.run(ResetCloth{}));
    session.simulate(true);
    session.update();
    REQUIRE((session.clothShown() && session.cloth().sewing));
    const SceneState fresh = session.state();
    REQUIRE(fresh.drape);
    EXPECT((session.cloth().draped.empty() && std::ranges::none_of(fresh.drape->panels, &DrapedPanel::draped)),
           "a cloth started where it is arranged is not draped while it is first sewn");
}

TEST_CASE("a seam that cannot close is in the cloth's news, until it closes or the cloth is reset")
{
    Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 1);
    // One stitched point held under the floor, where the one sewn to it cannot follow.
    const sim::Stitch stitch = session.cloth().mesh->stitches.front();
    const Edit held = session.begin();
    session.preview(held, PullCloth{session.cloth().mesh->panels[stitch.panelA].panel, stitch.pointA, {0, -40, 0}});
    frames(session, 600);
    REQUIRE(!session.cloth().sewing);
    REQUIRE(session.cloth().open.size() == 1);
    EXPECT((session.cloth().open[0].seam == two.seam && session.cloth().open[0].widest > 30.0), "the seam, and how far apart it is");

    session.simulate(false);
    frames(session, 2);
    session.commit(held);
    session.simulate(true);
    frames(session, 240);
    EXPECT(session.cloth().open.empty(), "let go, it closes and is not reported");

    session.run(ResetCloth{});
    session.simulate(true);
    frames(session, 1);
    session.preview(session.begin(), PullCloth{session.cloth().mesh->panels[stitch.panelA].panel, stitch.pointA, {0, -40, 0}});
    frames(session, 600);
    REQUIRE(!session.cloth().open.empty());
    session.run(ResetCloth{});
    EXPECT(session.cloth().open.empty(), "no cloth, no open seam");
}

TEST_CASE("a draped panel moved in space takes its drape along; nothing starts again")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 60);
    session.simulate(false);
    session.update();
    const sim::Placement draped = session.cloth().positions;
    const double time = session.cloth().time;

    Arrangement higher = session.document().get(start.panel).arrangement;
    higher.at.y += 20.0;
    REQUIRE(tests::change(session, [&](Document& doc) { doc.arrange(start.panel, higher); }, {.touches = Touches::PlacementOnly}));
    session.update();
    double off = 0.0;
    for (std::size_t i = 0; i < draped.front().size(); ++i) off = std::max(off, length(session.cloth().positions.front()[i] - (draped.front()[i] + Vec3{0, 20, 0})));
    EXPECT((off < 1e-9), "every particle is 20 cm higher: the drape went with it");
    EXPECT((session.cloth().time == time), "and the cloth did not start again");
}

TEST_CASE("cloth pulled by hand runs while it is held, even when paused")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 30);
    session.simulate(false);
    session.update();
    const double time = session.cloth().time;
    frames(session, 5);
    REQUIRE(session.cloth().time == time);

    const Vec3 corner = session.cloth().positions.front()[0];
    const Edit pull = session.begin();
    session.preview(pull, PullCloth{start.panel, 0, corner + Vec3{0, 0, 15}});
    EXPECT((session.pulling()), "it is held");
    frames(session, 30);
    EXPECT((session.cloth().time > time), "held, the cloth runs though it is paused");
    EXPECT((length(session.cloth().positions.front()[0] - (corner + Vec3{0, 0, 15})) < 1e-6), "and the held particle is where the hand is");
    session.preview(pull, PullCloth{start.panel, 0, corner + Vec3{0, 10, 15}});
    frames(session, 30);
    EXPECT((length(session.cloth().positions.front()[0] - (corner + Vec3{0, 10, 15})) < 1e-6), "the hand moves on, and the particle follows");
    session.commit(pull);
    frames(session, 2);
    const double after = session.cloth().time;
    frames(session, 5);
    EXPECT((!session.pulling() && session.cloth().time == after), "let go, the cloth is paused again");
}

TEST_CASE("a pull of the cloth is one undo step: undo brings back the drape as it was, and the document stays")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 60);
    session.simulate(false);
    session.update();
    REQUIRE(session.run(SetField{start.length, 55_cm}));
    frames(session, 2);
    const std::uint64_t changed = session.editor().step();
    const sim::Placement before = session.cloth().positions;

    const Vec3 corner = before.front()[0];
    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{start.panel, 0, corner + Vec3{0, 0, 15}}));
    frames(session, 20);
    session.preview(pull, PullCloth{start.panel, 0, corner + Vec3{0, 10, 15}});
    frames(session, 20);
    session.commit(pull);
    frames(session, 1);
    const sim::Placement pulled = session.cloth().positions;
    REQUIRE(apart(pulled, before) > 1.0);
    EXPECT((session.unsaved()), "the file would hold the pulled cloth");

    REQUIRE(session.undo());
    session.update();
    EXPECT((apart(session.cloth().positions, before) < 1e-5), "the whole pull is taken back at once");
    EXPECT((session.editor().step() == changed && session.editor().shapes()[start.panel].length(start.rect.left()) == 55.0),
           "and only the pull: the change before it stays");
    REQUIRE(session.redo());
    session.update();
    EXPECT((apart(session.cloth().positions, pulled) < 1e-5), "redo brings the pulled drape back");
}

TEST_CASE("a pull that is cancelled leaves the drape as it was and no undo step")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 30);
    session.simulate(false);
    session.update();
    const sim::Placement before = session.cloth().positions;
    const std::uint64_t step = session.editor().step();

    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{start.panel, 0, before.front()[0] + Vec3{0, 0, 15}}));
    frames(session, 20);
    EXPECT((session.cancel(pull) && !session.pulling()), "let go, and taken back");
    session.update();
    EXPECT((apart(session.cloth().positions, before) < 1e-5), "the drape is as before the pull");
    EXPECT((session.editor().step() == step && !session.editor().canRedo()), "and the history holds nothing of it");
}

TEST_CASE("with no cloth there is nothing to pull, and no undo step")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    const Edit pull = session.begin();
    EXPECT((!session.preview(pull, PullCloth{start.panel, 0, {0, 100, 0}}) && !session.editor().canUndo()), "nothing is taken hold of");
    session.commit(pull);
}

TEST_CASE("a held particle is let go once something else is done, however it is done")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 30);
    const PullCloth up{start.panel, 0, session.cloth().positions.front()[0] + Vec3{0, 0, 15}};

    const Edit first = session.begin();
    REQUIRE(session.preview(first, up));
    REQUIRE(session.run(SetField{start.length, 55_cm}));
    EXPECT((!session.pulling() && !session.preview(first, up)), "a command lets go, and that pull is over");
    EXPECT((session.undo() && session.undo() && session.undo() && !session.editor().canUndo()), "the pull and the command are an undo step each, after Play's");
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

TEST_CASE("Reset is one undo step: undo brings the drape back as it hung, and redo takes it off again")
{
    Hung hung;
    Session& session = hung.session;
    session.markSaved();
    const std::uint64_t played = session.editor().step();
    REQUIRE(session.run(ResetCloth{}));
    session.update();
    EXPECT((!session.clothShown() && session.editor().canUndo() && !session.editor().unsaved()), "the cloth is off, and the pattern is as it was");
    EXPECT(session.unsaved(), "the saved cloth is gone");
    REQUIRE(session.undo());
    session.update();
    EXPECT((hung.asHung() && !session.simulating() && session.editor().step() == played), "back, every particle where it was, standing still");
    EXPECT((!session.unsaved()), "as saved");
    REQUIRE(session.redo());
    session.update();
    EXPECT((!session.clothShown() && !session.simulating()), "redone, it is off again");
    REQUIRE(session.undo());
    session.update();
    EXPECT((hung.asHung()), "and back again");

    REQUIRE((session.redo() && session.undo()));
    EXPECT((session.run(ResetCloth{}) && !session.run(ResetCloth{})), "also before a frame has shown it; with no cloth there is nothing to reset");
    EXPECT((session.undo() && session.editor().step() == played), "and no undo step for it");
}

TEST_CASE("a Reset while the cloth runs stops it, and undo brings it back as it was taken off")
{
    Hung hung;
    Session& session = hung.session;
    session.simulate(true);
    frames(session, 5);
    const sim::Placement running = session.cloth().positions;
    REQUIRE(session.run(ResetCloth{}));
    EXPECT((!session.simulating() && !session.clothShown()), "stopped at once");
    REQUIRE(session.undo());
    frames(session, 3);
    EXPECT((apart(session.cloth().positions, running) == 0.0), "the drape as it was when it was taken off, standing still");
}

TEST_CASE("after a Reset and a new drape, undo goes back to the old drape and redo to the new one")
{
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(ResetCloth{}));
    session.simulate(true);
    frames(session, 10);
    session.simulate(false);
    session.update();
    const sim::Placement second = session.cloth().positions;
    REQUIRE(session.undo());
    session.update();
    EXPECT((!session.clothShown()), "undo takes the Play back: no cloth, as the Reset left it");
    REQUIRE(session.undo());
    session.update();
    EXPECT((hung.asHung()), "the drape from before the Reset");
    REQUIRE((session.redo() && session.redo()));
    session.update();
    EXPECT((session.clothShown() && apart(session.cloth().positions, second) == 0.0), "and the one made after it");
}

TEST_CASE("a state that a Reset left with no cloth comes back with none")
{
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(ResetCloth{}));
    REQUIRE(session.run(SetField{hung.start.length, 55_cm}));
    session.simulate(true);
    frames(session, 10);
    session.simulate(false);
    session.update();
    const sim::Placement longer = session.cloth().positions;
    REQUIRE((session.undo() && session.undo()));  // the Play, then the change
    session.update();
    EXPECT((!session.clothShown()), "before the change there was no cloth");
    REQUIRE((session.redo() && session.redo()));
    session.update();
    EXPECT((apart(session.cloth().positions, longer) == 0.0), "redone, the cloth that was made after it");
    REQUIRE((session.undo() && session.undo() && session.undo()));
    session.update();
    EXPECT((hung.asHung()), "and one more undo takes the Reset back");
}

TEST_CASE("a Reset follows a change not looked at yet first, and undo brings back the cloth on it")
{
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(SetField{hung.start.length, 55_cm}));
    session.update(false);  // the 3D view is hidden
    REQUIRE(session.run(ResetCloth{}));
    REQUIRE(session.undo());
    session.update();
    EXPECT((session.clothShown() && session.cloth().mesh == session.mesh()), "the drape is back, on the longer skirt");
}

TEST_CASE("a pull just after a redo to a Reset, before a frame has shown it, takes hold of nothing")
{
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

TEST_CASE("a pull just after an undo, before a frame has shown it, takes hold of the drape that came back")
{
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(SetField{hung.start.length, 55_cm}));
    session.update();
    REQUIRE(session.undo());
    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{hung.start.panel, 0, hung.drape.front()[0] + Vec3{0, 0, 15}}));
    EXPECT((session.cloth().mesh->panels.front().points.size() == hung.drape.front().size()), "the cloth held is the one of the shorter skirt");
    REQUIRE(session.cancel(pull));
    session.update();
    EXPECT((apart(session.cloth().positions, hung.drape) < 1e-5), "taken back, it hangs as it did");
}

TEST_CASE("drapes of states that undo and redo cannot reach take none of the places of those that they can")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    const auto change = [&](double length) {
        REQUIRE(session.run(SetField{start.length, Expr(length)}));
        frames(session, 2);
    };
    frames(session, 20);
    const sim::Placement first = session.cloth().positions;  // as the first state is left
    for (int i = 1; i <= 10; ++i) change(40.0 + 0.1 * i);
    // 70 changes that are each taken back: more than the drapes that are kept, and the history stays 10 long.
    for (int i = 0; i < 70; ++i) {
        change(50.0 + 0.1 * i);
        REQUIRE(session.undo());
        session.update();
    }
    session.simulate(false);
    for (int i = 1; i <= 10; ++i) {
        REQUIRE(session.undo());
        session.update();
    }
    EXPECT((apart(session.cloth().positions, first) == 0.0), "the state Play made comes back with its drape");
}

TEST_CASE("undo and redo bring the drape back")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 60);
    session.simulate(false);
    session.update();
    const sim::Placement before = session.cloth().positions;
    const double timeBefore = session.cloth().time;

    // A change, then the cloth runs on and drapes differently.
    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(55)); }));
    session.simulate(true);
    frames(session, 60);
    session.simulate(false);
    session.update();
    const sim::Placement after = session.cloth().positions;

    REQUIRE((session.undo() && session.undo()));  // the Play, then the change
    session.update();
    EXPECT((apart(session.cloth().positions, before) == 0.0 && session.cloth().time == timeBefore), "undo puts the drape back exactly as it was before the change");
    REQUIRE((session.redo() && session.redo()));
    session.update();
    EXPECT((apart(session.cloth().positions, after) == 0.0), "redo brings back the drape as it was left");

    // Simulating on after an undo works as ever.
    REQUIRE(session.undo());
    session.simulate(true);
    frames(session, 10);
    EXPECT((session.cloth().time > timeBefore && session.shownMesh().panels.front().points.size() == session.shownPositions().front().size()),
           "and the cloth runs on from there");
}

TEST_CASE("Play is an undo step: undo puts the cloth back as it hung before it, and keeps the change made before it; played again with nothing done since, it goes on in that one")
{
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(SetField{hung.start.length, 55_cm}));
    session.update();
    const sim::Placement beforePlay = session.cloth().positions;
    session.simulate(true);
    frames(session, 30);
    session.simulate(false);
    session.update();
    REQUIRE(apart(session.cloth().positions, beforePlay) > 0.1);

    REQUIRE(session.undo());
    session.update();
    EXPECT((apart(session.cloth().positions, beforePlay) == 0.0 && !session.simulating()), "undo puts the cloth back as it hung before Play");
    EXPECT((session.editor().shapes()[hung.start.panel].length(hung.start.rect.left()) == 55.0), "and the change before it stays");
    REQUIRE(session.undo());
    session.update();
    EXPECT((hung.asHung()), "the next undo takes the change back");

    Skirt start;
    Session fresh(start.doc, Threading::OneStepPerAdvance);
    fresh.simulate(true);
    frames(fresh, 10);
    REQUIRE(fresh.clothShown());
    fresh.simulate(false);
    fresh.simulate(true);  // nothing done between: the same run
    frames(fresh, 5);
    REQUIRE(fresh.undo());
    fresh.update();
    EXPECT((!fresh.clothShown() && !fresh.editor().canUndo()), "the first Play undone, there is no cloth, as before it: paused and played again, it was one step");
}

TEST_CASE("a draped panel's change of wrap is applied: it bends where it hangs, and nothing starts again")
{
    Skirt start;
    const PanelId other = start.doc.add(Panel{.name = "other"});
    start.doc.add(other, Rect{.width = 10_cm, .height = 10_cm});
    start.doc.arrange(other, Arrangement{.placed = true, .at = {60, 140, 40}});
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 20);
    session.simulate(false);
    session.update();
    const sim::Placement draped = session.cloth().positions;
    const double time = session.cloth().time;
    const sim::Placement flat = sim::arranged(session.document(), *session.mesh());

    Arrangement wrapped = session.document().get(start.panel).arrangement;
    wrapped.wrap = 120.0;
    REQUIRE(tests::change(session, [&](Document& doc) { doc.arrange(start.panel, wrapped); }, {.touches = Touches::PlacementOnly}));
    session.update();
    const sim::Placement bent = sim::arranged(session.document(), *session.mesh());
    REQUIRE((draped.size() == 2u && bent.size() == 2u && session.cloth().positions.size() == 2u));
    // Where the new wrap puts each spot, plus how far it hung from where the old arrangement put it.
    sim::Placement expected = draped;
    for (std::size_t i = 0; i < expected[0].size(); ++i) expected[0][i] = bent[0][i] + (draped[0][i] - flat[0][i]);
    EXPECT((apart(bent, flat) > 5.0), "the wrap bends the panel a good way");
    EXPECT((apart(session.cloth().positions, expected) < 1e-6), "the draped panel is bent by as much; the other is where it was");
    EXPECT((session.cloth().time == time), "and the cloth did not start again");
}

TEST_CASE("a corner dragged past the opposite side and back leaves the drape as it was")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "cloth"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 40_cm});
    doc.arrange(panel, Arrangement{.placed = true, .at = {0, 30, 0}, .tilt = 80, .anchor = Vec2{20, 20}});
    Session session(doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 120);
    session.simulate(false);
    session.update();
    const std::vector<Vec3> draped = session.cloth().positions.at(0);

    const Edit drag = session.begin();
    REQUIRE(session.preview(drag, MoveCorners{{{panel, rect.topRight()}}, {-60.0, 0.0}}));
    session.update();
    REQUIRE(!session.mesh()->panels.at(0).problem.empty());
    REQUIRE(session.preview(drag, MoveCorners{{{panel, rect.topRight()}}, {0.0, 0.0}}));
    session.update();
    session.commit(drag);
    session.update();

    REQUIRE(session.cloth().positions.at(0).size() == draped.size());
    double off = 0.0;
    for (std::size_t i = 0; i < draped.size(); ++i) off = std::max(off, length(session.cloth().positions[0][i] - draped[i]));
    EXPECT(off < 1e-6, "every particle where it hung");
}

TEST_CASE("an undo brings its drape back also where nothing shows the cloth, so that a save writes it")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 30);
    session.simulate(false);
    session.update();
    const sim::Placement before = session.cloth().positions;
    const Edit pull = session.begin();
    REQUIRE(session.preview(pull, PullCloth{start.panel, 0, before.front()[0] + Vec3{0, 0, 15}}));
    frames(session, 20);
    session.commit(pull);
    session.update();
    REQUIRE(apart(session.cloth().positions, before) > 1.0);

    REQUIRE(session.undo());
    session.update(false);  // the 3D view is hidden
    const SceneState saved = session.state();
    EXPECT((saved.drape && apart({saved.drape->panels.front().at}, before) < 1e-5), "the file holds the drape of the state there is");
}

TEST_CASE("undone twice before the cloth has told of the first, each state keeps its own drape")
{
    Skirt start;
    start.doc.setParticleDistance(start.panel, 0.7);  // enough particles that the cloth is not done at once
    Session session(start.doc, Threading::OwnThread);
    // Frames until the cloth holds still.
    const auto settle = [&] {
        std::uint64_t version = 0;
        for (int still = 0, frame = 0; still < 20 && frame < 2000; ++frame) {
            session.update();
            still = session.cloth().version == version ? still + 1 : 0;
            version = session.cloth().version;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    };
    session.simulate(true);
    for (int frame = 0; frame < 2000 && !(session.clothShown() && session.cloth().time > 0.2); ++frame) {
        session.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    session.simulate(false);
    settle();
    const auto pullBy = [&](Vec3 by) {
        const Edit pull = session.begin();
        REQUIRE(session.preview(pull, PullCloth{start.panel, 0, session.cloth().positions.front()[0] + by}));
        for (int frame = 0; frame < 30; ++frame) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        session.commit(pull);
        settle();
    };
    pullBy({0, 0, 15});
    const sim::Placement once = session.cloth().positions;
    pullBy({0, 10, 5});
    REQUIRE(apart(session.cloth().positions, once) > 1.0);

    REQUIRE(session.undo());
    session.update();
    REQUIRE(session.undo());
    session.update();
    settle();
    REQUIRE(session.redo());
    session.update();
    settle();
    EXPECT((apart(session.cloth().positions, once) < 1e-5), "the state between comes back as it was left");
}

// #212
TEST_CASE("resetting the cloth of one panel puts that panel back where it is arranged and leaves the other's drape")
{
    Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    for (int round = 0; round < 60 && (round == 0 || session.cloth().sewing); ++round) frames(session, 10);
    session.simulate(false);
    session.update();
    REQUIRE((session.clothShown() && !session.cloth().sewing));
    const sim::Placement hung = session.cloth().positions;
    const double time = session.cloth().time;
    const auto indexOf = [&](PanelId panel) {
        return static_cast<std::size_t>(std::ranges::find(session.cloth().mesh->panels, panel, &sim::PanelMesh::panel) - session.cloth().mesh->panels.begin());
    };
    const std::size_t skirt = indexOf(two.start.panel), other = indexOf(two.other);
    const sim::Placement arranged = sim::arranged(session.document(), *session.cloth().mesh);
    REQUIRE(furthest({hung[other]}, {arranged[other]}) > 1.0);  // it has moved from where it was arranged

    REQUIRE(session.run(ResetCloth{.panels = {two.other}}));
    session.update();
    REQUIRE(session.clothShown());
    EXPECT(furthest({session.cloth().positions[other]}, {arranged[other]}) == 0.0, "the panel is back where it is arranged");
    EXPECT(furthest({session.cloth().positions[skirt]}, {hung[skirt]}) == 0.0, "the other keeps its drape, particle for particle");
    EXPECT((session.cloth().time == time && !session.simulating()), "the cloth is at rest, paused");
    EXPECT((session.cloth().sewing && std::ranges::count(session.cloth().draped, static_cast<std::uint32_t>(other)) == 0 &&
            std::ranges::count(session.cloth().draped, static_cast<std::uint32_t>(skirt)) == 1),
           "the seam to the reset panel is drawn closed again, and only the other counts as draped");

    REQUIRE(session.undo());
    session.update();
    EXPECT(furthest(session.cloth().positions, hung) == 0.0, "undo brings back the drape of both as it hung");
    REQUIRE(session.redo());
    session.update();
    EXPECT(furthest({session.cloth().positions[other]}, {arranged[other]}) == 0.0, "redo resets the panel again");

    session.simulate(true);
    frames(session, 120);
    EXPECT(furthest({session.cloth().positions[other]}, {arranged[other]}) > 1.0, "played, it drapes again");
}

TEST_CASE("resetting panels that have no cloth does nothing, and every panel the cloth has is a reset of all of it")
{
    Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    EXPECT(!session.run(ResetCloth{.panels = {two.other}}), "with no cloth there is nothing to reset");
    session.simulate(true);
    frames(session, 10);
    const std::uint64_t played = session.editor().step();
    EXPECT(!session.run(ResetCloth{.panels = {PanelId{999}}}), "nor for a panel that does not exist");
    EXPECT(session.editor().step() == played, "and no step is made of it");
    REQUIRE(session.run(ResetCloth{.panels = {two.start.panel, two.other}}));
    EXPECT(!session.clothShown(), "naming them all takes the whole cloth off");
}

// #212
TEST_CASE("resetting the cloth of one panel while the cloth plays leaves the panel flat at once, with nothing run on after it")
{
    Pair two;
    Session session(two.start.doc, Threading::OwnThread);
    session.simulate(true);
    for (int round = 0; round < 300 && !(session.clothShown() && session.cloth().mesh->panels.size() == 2 && !session.cloth().sewing); ++round) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        session.update();
    }
    REQUIRE((session.clothShown() && session.simulating()));
    const auto& panels = session.cloth().mesh->panels;
    const std::size_t other = static_cast<std::size_t>(std::ranges::find(panels, two.other, &sim::PanelMesh::panel) - panels.begin());
    const sim::Placement arranged = sim::arranged(session.document(), *session.cloth().mesh);

    REQUIRE(session.run(ResetCloth{.panels = {two.other}}));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));  // a thread still running would step the cloth several times
    session.update();
    EXPECT(!session.simulating(), "the cloth is paused");
    REQUIRE((session.clothShown() && session.cloth().positions.size() > other));
    EXPECT(furthest({session.cloth().positions[other]}, {arranged[other]}) == 0.0, "the panel is flat where it is arranged");
}

// #251
TEST_CASE("without the ground the cloth falls through y = 0, and the setting pauses the cloth")
{
    Skirt start;
    start.doc.arrange(start.panel, Arrangement{.placed = true, .at = {0, 60, 40}, .tilt = 90});  // lying flat above the floor
    const auto lowest = [](const Session& session) {
        double low = 1e9;
        for (const auto& panel : session.cloth().positions)
            for (const Vec3& p : panel) low = std::min(low, p.y);
        return low;
    };

    Session on(start.doc, Threading::OneStepPerAdvance);
    on.simulate(true);
    frames(on, 200);
    EXPECT((on.clothShown() && lowest(on) >= 0.0), "with the ground the cloth stops at the floor");

    Session off(start.doc, Threading::OneStepPerAdvance);
    off.setGroundPresent(false);
    off.simulate(true);
    frames(off, 200);
    EXPECT((off.clothShown() && lowest(off) < -5.0), "without it the cloth goes through y = 0");

    on.setGroundPresent(false);
    EXPECT(!on.simulating(), "switching the ground pauses the cloth");
    on.simulate(true);
    frames(on, 200);
    EXPECT(lowest(on) < -5.0, "and the cloth that lay on the floor goes on falling");
}

// #307
TEST_CASE("a new thickness of the fabric reaches the cloth, which stays draped; an undo brings the drape back")
{
    Hung hung;
    Session& session = hung.session;
    REQUIRE(session.run(SetThickness{0.4_cm}));
    session.update();
    EXPECT((session.shownMesh().panels.front().thickness == 0.4), "the cloth's mesh has the new thickness");
    EXPECT((session.clothShown() && session.cloth().time >= hung.time), "and the cloth carries on from its drape: it does not start again");
    REQUIRE(session.undo());
    session.update();
    EXPECT((session.shownMesh().panels.front().thickness == Fabric{}.thickness && hung.asHung()), "undone, the thickness and the drape are as they were");
}
