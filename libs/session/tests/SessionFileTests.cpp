// Unit tests of SessionFile.cpp: another document, what is saved, and the export.

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Session.h"
#include "twintailor/sim/ObjRead.h"
#include "SessionHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

// The particles' places an OBJ's text holds.
std::vector<Vec3> verticesOf(const std::expected<sim::Obj, std::string>& obj) {
    REQUIRE(obj.has_value());
    return sim::readObj(obj->text).value().points;
}

// Whether an OBJ's particles are where these are, one by one.
bool alike(const std::vector<Vec3>& written, const sim::Placement& at) {
    std::size_t k = 0;
    for (const auto& panel : at)
        for (const Vec3& p : panel)
            if (k >= written.size() || length(written[k++] - p) > 1e-5) return false;
    return k == written.size();
}

} // namespace

TEST_CASE("opening another document ends the cloth and the history")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 5);
    REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(45)); }));
    session.open(Document{});
    session.update();
    EXPECT((!session.clothShown() && !session.editor().canUndo() && session.document().panels().empty()), "all of it is gone");
}

TEST_CASE("the scene a file keeps comes back as it was left: what is frozen and hidden, the body's looks and the cloth")
{
    Pair two;
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 40);
    session.setPanelActive(two.other, false);
    frames(session, 5);
    session.simulate(false);
    session.setPanelShown(two.start.panel, false);
    session.setSeamShown(two.seam, false);
    session.setBodyPresent(false);
    session.setBodySeeThrough(true);
    session.update();
    const SceneState left = session.state();
    REQUIRE(left.drape.has_value());
    EXPECT((left.frozen == std::vector<PanelId>{two.other} && left.hidden == std::vector<PanelId>{two.start.panel} &&
            left.hiddenSeams == std::vector<SeamId>{two.seam} && left.bodyHidden && left.bodySeeThrough && left.drape->panels.size() == 2),
           "all of it is in the state");

    for (const Threading threading : {Threading::OneStepPerAdvance, Threading::OwnThread}) {
        Session again({}, threading);
        again.open(session.document(), left);
        EXPECT((again.clothShown() && !again.simulating() && !again.unsaved()), "the cloth is there at once, standing still, and saved");
        EXPECT((furthest(again.cloth().positions, session.cloth().positions) == 0.0 && again.cloth().time == session.cloth().time),
               "every particle where it was");
        for (int i = 0; i < 10; ++i) {
            again.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        EXPECT((again.clothShown() && furthest(again.cloth().positions, session.cloth().positions) == 0.0 && !again.unsaved()),
               "and stays there, as saved");
        EXPECT((!again.panelActive(two.other) && !again.panelShown(two.start.panel) && !again.seamShown(two.seam) && !again.bodyPresent() &&
                again.bodySeeThrough()),
               "frozen, hidden and shown as it was left");
        EXPECT((again.state() == left), "and it would be saved the same");
    }

    session.open(session.document(), SceneState{});
    EXPECT((!session.clothShown() && session.panelActive(two.other) && session.bodyPresent() && !session.bodySeeThrough()),
           "a state that says nothing shows everything, with no cloth");
}

TEST_CASE("unsaved is the document, what is hidden and frozen, the body's looks and the cloth, until put back or saved")
{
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

    session.simulate(true);
    frames(session, 10);
    session.simulate(false);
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
    session.simulate(true);
    frames(session, 2);
    EXPECT(session.unsaved(), "the cloth moved on");
    session.run(ResetCloth{});
    EXPECT(session.unsaved(), "gone, where the file has one");
    session.markSaved();
    session.markUnsaved();
    EXPECT(session.unsaved(), "and a recovered copy is in no file");
}

TEST_CASE("a drape saved from a mesh made otherwise is carried over to the one made now")
{
    Pair two;
    two.start.doc.remove(two.seam);  // sewn, a finer panel would remesh its neighbour too
    Session session(two.start.doc, Threading::OneStepPerAdvance);
    session.simulate(true);
    frames(session, 60);
    const SceneState left = session.state();
    Document finer = session.document();
    finer.setParticleDistance(two.start.panel, 1.5);
    Session again({}, Threading::OneStepPerAdvance);
    again.open(finer, left);
    REQUIRE((again.clothShown() && again.cloth().positions.size() == 2));
    REQUIRE(again.cloth().positions[0].size() > session.cloth().positions[0].size());
    double furthestFromThen = 0.0;
    for (const Vec3& at : again.cloth().positions[0]) {
        double nearest = 1e9;
        for (const Vec3& was : session.cloth().positions[0]) nearest = std::min(nearest, length(at - was));
        furthestFromThen = std::max(furthestFromThen, nearest);
    }
    EXPECT((furthestFromThen < 2.0), "every new particle hangs where the cloth hung");
    EXPECT((furthest({again.cloth().positions[1]}, {session.cloth().positions[1]}) == 0.0), "the panel meshed as before is exactly as it was");
}

TEST_CASE("an export is the panels where they are arranged until simulated, then the cloth as it hangs")
{
    Skirt start;
    Session session(start.doc, Threading::OneStepPerAdvance);
    EXPECT(session.hasGarment(), "there is a panel to export");
    session.update();
    const sim::Placement arranged = session.shownPositions();  // with no cloth, where the panels are arranged
    EXPECT(alike(verticesOf(session.obj()), arranged), "flat, where it is arranged");

    session.simulate(true);
    frames(session, 40);
    session.simulate(false);
    session.update();
    const sim::Placement draped = session.cloth().positions;
    const double time = session.cloth().time;
    const std::vector<Vec3> written = verticesOf(session.obj());
    EXPECT(alike(written, draped), "as it hangs");
    EXPECT(!alike(written, arranged), "which is not where it started");
    session.simulate(true);
    verticesOf(session.obj());
    EXPECT(session.cloth().time == time, "exporting does not step the cloth");
}

TEST_CASE("an export is of the pattern as it is now, also when nothing has shown it in space")
{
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
        for (const Vec3& p : moved) middle += p.x / static_cast<double>(moved.size());
        EXPECT(std::abs(middle - 70.0) < 1.0, "and so is a move in space");
    }
}

TEST_CASE("a draped cloth catches up with the pattern before it is exported")
{
    for (const Threading threading : {Threading::OneStepPerAdvance, Threading::OwnThread}) {
        Skirt start;
        Session session(start.doc, threading);
        session.simulate(true);
        for (int i = 0; i < 1000 && !(session.clothShown() && session.cloth().time > 0.2); ++i) {
            session.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        REQUIRE(session.clothShown());
        session.simulate(false);
        session.update();
        const std::size_t before = verticesOf(session.obj()).size();
        REQUIRE(tests::change(session, [&](Document& doc) { doc.set(start.length, Expr(70)); }));
        session.update(false);  // the 3D view is not shown
        const std::vector<Vec3> written = verticesOf(session.obj());
        EXPECT(written.size() > before, "the longer panel has more particles");
        EXPECT((session.cloth().mesh->panels.front().points.size() == written.size()), "those of the cloth, which has followed");
        EXPECT(alike(written, session.cloth().positions), "where it hangs");
    }
}

TEST_CASE("an export leaves out hidden panels, keeps deactivated ones, and says why when nothing is left")
{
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
    EXPECT((one->text.find("\ng other\n") != std::string::npos && one->text.find("skirt") == std::string::npos), "by name");

    session.setPanelShown(other, false);
    const auto none = session.obj();
    REQUIRE(!none.has_value());
    EXPECT(none.error().find("hidden") != std::string::npos, "all hidden: it says to show one");

    Session empty(Document{}, Threading::OneStepPerAdvance);
    EXPECT(!empty.hasGarment(), "an empty table has nothing");
    const auto nothing = empty.obj();
    REQUIRE(!nothing.has_value());
    EXPECT(nothing.error().find("Draw a panel") != std::string::npos, "and says what to do");

    Document base;
    const PanelId construction = base.add(Panel{.name = "base", .construction = true});
    base.add(construction, Rect{.width = 20_cm, .height = 20_cm});
    EXPECT(!Session(base, Threading::OneStepPerAdvance).hasGarment(), "a construction panel is not cut from cloth");
}

TEST_CASE("another document's mesh is there as it is opened, so that Play starts from it")
{
    Skirt start, other;
    other.doc.set(other.length, Expr(80));
    Session session(start.doc, Threading::OneStepPerAdvance);
    session.update();
    const std::size_t shorter = session.mesh()->panels.front().points.size();
    session.open(other.doc);
    EXPECT((session.mesh()->panels.size() == 1 && session.mesh()->panels.front().points.size() > shorter), "before any frame");
    session.simulate(true);
    session.update();
    EXPECT((session.cloth().mesh && session.cloth().mesh->panels.front().points.size() == session.mesh()->panels.front().points.size()),
           "and the cloth is of it");
}

// #251
TEST_CASE("the ground is part of the scene a file keeps, and switching it is unsaved work")
{
    Skirt start;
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
