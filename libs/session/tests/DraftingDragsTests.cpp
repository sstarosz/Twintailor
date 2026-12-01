// Unit tests of DraftingDrags.cpp: what is dragged on the table and in space.

#include <algorithm>
#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/session/TableGizmo.h"
#include "Drags.h"
#include "twintailor/sim/Layout.h"
#include "twintailor/sim/Mesh.h"
#include "DraftingHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

TEST_CASE("on a symmetric panel a mirrored corner moves its original, the mirrored way")
{
    Half half;
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drag(drafting, session, MoveCorner{half.panel, half.fold.image(half.rect.bottomRight()), {}, DragPhase::Begin}, -4.0, 0.0);
    const Document& doc = session.document();
    EXPECT((count<AdjustPoint>(doc, half.panel) == 1 && last<AdjustPoint>(doc, half.panel).corner == half.rect.bottomRight()), "the drawn corner is adjusted");
    const Pattern& shape = session.editor().shapes()[half.panel];
    const double drawn = shape.position(half.rect.bottomRight()).x, image = shape.position(half.fold.image(half.rect.bottomRight())).x;
    EXPECT((std::abs(drawn - 14.0) < 1e-9 && std::abs(drawn + image) < 1e-9), "dragged 4 cm out on the mirrored side, both sides grow 4 cm: it stays symmetric");
    EXPECT((session.undo() && count<AdjustPoint>(session.document(), half.panel) == 0), "the drag is one undo step");
}

TEST_CASE("a corner on the mirror's axis only slides along it")
{
    Half half;
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drag(drafting, session, MoveCorner{half.panel, half.rect.topLeft(), {}, DragPhase::Begin}, 5.0, 3.0);
    const Vec2 top = session.editor().shapes()[half.panel].position(half.rect.topLeft());
    EXPECT((session.editor().shapes().ok() && std::abs(top.x) < 1e-9 && std::abs(top.y - 23.0) < 1e-9), "it goes up with the mouse, and not off the axis");
    EXPECT((session.editor().shapes()[half.panel].axes.size() == 1), "the mirror still holds");
}

TEST_CASE("a panel turns about the middle of its box; a corner of a turned panel follows the mouse")
{
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box", .at = {10, 10}});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, RotatePanel{box, 0.0, DragPhase::Begin});
    drafting.handle(session, RotatePanel{box, -90.0, DragPhase::End});
    const Panel& turned = session.document().get(box);
    const Vec2 middle = twintailor::turned(Vec2{10.0, 5.0}, turned.angle);
    EXPECT((std::abs(turned.angle + 90.0) < 1e-9), "it turns by the angle given");
    EXPECT((std::abs(turned.at.x + middle.x - 20.0) < 1e-9 && std::abs(turned.at.y + middle.y - 15.0) < 1e-9), "about the middle of its box, which stays put");
    EXPECT((session.document().operations(box).size() == 1), "turning only places it");

    // Turned a quarter clockwise, the panel's own +x points down the table.
    const Vec2 before = session.editor().shapes()[box].position(rect.topRight());
    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin}, 0.0, -3.0);
    const Vec2 after = session.editor().shapes()[box].position(rect.topRight());
    EXPECT((std::abs(after.x - before.x - 3.0) < 1e-9 && std::abs(after.y - before.y) < 1e-9), "dragged down the table, the corner moves along the panel's own x");
}

TEST_CASE("a corner held to one axis does not move along the other, even on a turned panel")
{
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box", .at = {3, 4}, .angle = 30.0});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    // Where a corner is on the table.
    const auto onTable = [&](CornerRef corner) {
        const Vec2 own = turned(session.editor().shapes()[box].position(corner), session.document().get(box).angle);
        return own + session.document().get(box).at;
    };
    const Vec2 before = onTable(rect.topRight());

    // The pointer wanders in y as well, but only x counts.
    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin, Along::X}, 5.0, 2.7);
    Vec2 after = onTable(rect.topRight());
    EXPECT((std::abs(after.x - before.x - 5.0) < 1e-9), "it follows the pointer along x");
    EXPECT((std::abs(after.y - before.y) < 1e-9), "and its y on the table does not change by even 1e-9 cm");
    EXPECT((count<AdjustPoint>(session.document(), box) == 1), "as one layer, in one undo step");
    EXPECT((session.undo() && count<AdjustPoint>(session.document(), box) == 0), "which one undo takes back");

    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin, Along::Y}, 1.9, -4.0);
    after = onTable(rect.topRight());
    EXPECT((std::abs(after.x - before.x) < 1e-9 && std::abs(after.y - before.y + 4.0) < 1e-9), "held to y, only y changes");
    EXPECT((session.undo()), "and one undo takes it back");

    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin}, 1.9, -4.0);
    after = onTable(rect.topRight());
    EXPECT((std::abs(after.x - before.x - 1.9) < 1e-9 && std::abs(after.y - before.y + 4.0) < 1e-9), "not held, it goes both ways");
}

TEST_CASE("selected corners held to one axis all keep their other coordinate")
{
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectCorners{{{box, rect.topRight()}, {box, rect.bottomRight()}}, Pick::Replace});
    const Vec2 top = session.editor().shapes()[box].position(rect.topRight()), bottom = session.editor().shapes()[box].position(rect.bottomRight());
    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin, Along::Y}, 3.3, 2.0);
    const Vec2 top2 = session.editor().shapes()[box].position(rect.topRight()), bottom2 = session.editor().shapes()[box].position(rect.bottomRight());
    EXPECT((top2.x == top.x && bottom2.x == bottom.x), "neither corner moves sideways");
    EXPECT((std::abs(top2.y - top.y - 2.0) < 1e-9 && std::abs(bottom2.y - bottom.y - 2.0) < 1e-9), "both move up together");
}

TEST_CASE("the axis a drag went furthest along")
{
    EXPECT((axisOf({5.0, 1.0}) == Along::X && axisOf({-5.0, 1.0}) == Along::X), "sideways, either way, is x");
    EXPECT((axisOf({1.0, -5.0}) == Along::Y && axisOf({0.0, 2.0}) == Along::Y), "up or down is y");
    EXPECT((axisOf({3.0, 3.0}) == Along::X), "a tie is x");
}

TEST_CASE("selected corners move together, as one undo step")
{
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectCorners{{{box, rect.topRight()}}, Pick::Replace});
    drafting.handle(session, SelectCorners{{{box, rect.bottomRight()}}, Pick::Add});
    EXPECT((drafting.selection.corners.size() == 2 && drafting.selection.panel == box), "a second corner is added");
    drag(drafting, session, MoveCorner{box, rect.topRight(), {}, DragPhase::Begin}, 5.0, 0.0);
    EXPECT((count<AdjustPoint>(session.document(), box) == 2 && std::abs(session.editor().shapes()[box].length(rect.bottom()) - 25.0) < 1e-9), "dragging one moves both");
    EXPECT((session.undo() && count<AdjustPoint>(session.document(), box) == 0), "and one undo takes them both back");
    drafting.handle(session, SelectCorners{{{box, rect.topRight()}}, Pick::Toggle});
    EXPECT((drafting.selection.corners.size() == 1), "clicking a selected corner with Shift takes it out");
}

TEST_CASE("the scale gizmo scales a Rect, a Circle or a RingSector itself and adds no layer, one undo step a drag")
{
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box", .at = {10, 10}});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto scaleBy = [&](PanelId panel, double x, double y) {
        drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
        drafting.handle(session, ScalePanel{panel, x, y, DragPhase::Continue});
        return drafting.handle(session, ScalePanel{panel, x, y, DragPhase::End});
    };
    scaleBy(box, 1.5, 1.0);
    EXPECT((count<Scale>(session.document(), box) == 0), "no Scale layer is added: the rectangle itself changes");
    EXPECT((asNumber(session.document().get(rect).width) == 30.0 && asNumber(session.document().get(rect).height) == 10.0), "half as wide again, as tall");
    const auto middleOf = [&]() {
        const Bounds own = *bounds(session.editor().shapes()[box]);
        return session.document().get(box).at + own.middle();
    };
    EXPECT_NEAR((middleOf().x), (20.0), "the middle of the panel's box stays where it was on the table (10 + 10)");
    EXPECT_NEAR((middleOf().y), (15.0), "in y as well");
    scaleBy(box, 1.0, 2.0);
    EXPECT((asNumber(session.document().get(rect).width) == 30.0 && asNumber(session.document().get(rect).height) == 20.0), "a second drag goes on from what it had");
    EXPECT((session.undo() && asNumber(session.document().get(rect).height) == 10.0), "one undo takes back the second drag");
    EXPECT((session.undo() && asNumber(session.document().get(rect).width) == 20.0), "and one more the first");
    EXPECT((session.document().get(box).at.x == 10.0 && session.document().get(box).at.y == 10.0), "and one undo gave the place back with the shape");

    // A circle's radius, and a ring's two lengths, grow evenly; stretching one way is refused and changes nothing.
    Document round;
    const PanelId circle = round.add(Panel{.name = "circle"});
    const OpRef<Circle> disc = round.add(circle, Circle{.radius = 10_cm});
    const PanelId skirt = round.add(Panel{.name = "skirt"});
    const OpRef<RingSector> ring = round.add(skirt, RingSector{.innerLength = 60_cm, .sweep = 180_deg, .depth = 30_cm});
    Session roundSession(round, Threading::OneStepPerAdvance);
    drafting.handle(roundSession, ScalePanel{circle, 1.0, 1.0, DragPhase::Begin});
    const Outcome oval = drafting.handle(roundSession, ScalePanel{circle, 1.5, 1.0, DragPhase::Continue});
    EXPECT((oval.refused && oval.notice.find("evenly") != std::string::npos), "a circle is not stretched one way only");
    EXPECT((count<Scale>(roundSession.document(), circle) == 0 && asNumber(roundSession.document().get(disc).radius) == 10.0), "and nothing was changed or added");
    drafting.handle(roundSession, ScalePanel{circle, 1.5, 1.5, DragPhase::End});
    EXPECT((asNumber(roundSession.document().get(disc).radius) == 15.0 && count<Scale>(roundSession.document(), circle) == 0), "but it is scaled evenly, by its radius");
    drafting.handle(roundSession, ScalePanel{skirt, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(roundSession, ScalePanel{skirt, 2.0, 2.0, DragPhase::End});
    EXPECT((asNumber(roundSession.document().get(ring).innerLength) == 120.0 && asNumber(roundSession.document().get(ring).depth) == 60.0 && asNumber(roundSession.document().get(ring).sweep) == 180.0),
           "a ring's waist and depth double, its sweep stays");
}

TEST_CASE("a shape that a formula sets, or an instance, is scaled by a Scale layer, which the next drag keeps changing")
{
    Document doc;
    const Param wide = doc.add(Parameter{.name = "wide", .value = 20.0, .unit = Unit::Length});
    const PanelId box = doc.add(Panel{.name = "box", .at = {10, 10}});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = wide, .height = 10_cm});
    const PanelId twin = doc.add(Panel{.name = "twin"});
    doc.add(twin, Instance{.source = box});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto scaleBy = [&](PanelId panel, double x, double y) {
        drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
        drafting.handle(session, ScalePanel{panel, x, y, DragPhase::Continue});
        return drafting.handle(session, ScalePanel{panel, x, y, DragPhase::End});
    };
    scaleBy(box, 1.5, 1.0);
    EXPECT((count<Scale>(session.document(), box) == 1), "the first drag adds a Scale at the end");
    EXPECT((!asNumber(session.document().get(rect).width).has_value()), "the formula is still what sets the width");
    EXPECT_NEAR((session.editor().shapes()[box].length(rect.bottom())), (30.0), "half as wide again");
    EXPECT_NEAR((session.editor().shapes()[box].position(rect.bottomLeft()).x), (-5.0), "about the middle of its box");
    EXPECT((session.document().get(box).at.x == 10.0), "the layer keeps the middle where it was, so the place stays");
    scaleBy(box, 1.0, 2.0);
    EXPECT((count<Scale>(session.document(), box) == 1), "a second drag changes the same Scale");
    EXPECT((asNumber(last<Scale>(session.document(), box).x) == 1.5 && asNumber(last<Scale>(session.document(), box).y) == 2.0), "on top of what it had");
    EXPECT((session.undo() && asNumber(last<Scale>(session.document(), box).y) == 1.0), "one undo takes back the second drag");
    EXPECT((session.undo() && count<Scale>(session.document(), box) == 0), "and one more the first, with its layer");
    scaleBy(twin, 2.0, 2.0);
    EXPECT((count<Scale>(session.document(), twin) == 1), "an instance has no lengths of its own: it is scaled by a layer too");

    // A Scale that a formula drives is not dragged.
    Document driven = doc;
    driven.add(box, Scale{.x = wide, .y = 1.0});
    Session locked(driven, Threading::OneStepPerAdvance);
    const Outcome refused = drafting.handle(locked, ScalePanel{box, 2.0, 2.0, DragPhase::Begin});
    EXPECT((refused.refused && refused.notice.find("formula") != std::string::npos), "it says a formula sets it");

    // A change that would break the outline is refused, and says why.
    Document round;
    const Param radius = round.add(Parameter{.name = "radius", .value = 10.0, .unit = Unit::Length});
    const PanelId circle = round.add(Panel{.name = "circle"});
    round.add(circle, Circle{.radius = radius});
    Session circleSession(round, Threading::OneStepPerAdvance);
    drafting.handle(circleSession, ScalePanel{circle, 1.0, 1.0, DragPhase::Begin});
    const Outcome oval = drafting.handle(circleSession, ScalePanel{circle, 1.5, 1.0, DragPhase::Continue});
    EXPECT((oval.refused && oval.notice.find("evenly") != std::string::npos), "a whole circle is not stretched one way only");
    EXPECT((count<Scale>(circleSession.document(), circle) == 0), "a refused first change leaves no empty Scale layer behind");
    drafting.handle(circleSession, ScalePanel{circle, 1.5, 1.5, DragPhase::End});
    EXPECT((asNumber(last<Scale>(circleSession.document(), circle).x) == 1.5), "but it is scaled evenly");
}

TEST_CASE("a rectangle of plain numbers is scaled about the middle of its box in space, as one with a Scale layer is")
{
    // The same rectangle twice: of plain numbers, and with a formula (so that it is scaled by a layer).
    // With the anchor in the middle, away from it (as a seam may leave it), and with none said.
    for (const std::optional<Vec2> anchor : {std::optional<Vec2>(Vec2{10, 5}), std::optional<Vec2>(Vec2{4, 9}), std::optional<Vec2>()}) {
        Document doc;
        const Param wide = doc.add(Parameter{.name = "wide", .value = 20.0, .unit = Unit::Length});
        const PanelId plain = doc.add(Panel{.name = "plain"});
        doc.add(plain, Rect{.width = 20_cm, .height = 10_cm});
        const PanelId driven = doc.add(Panel{.name = "driven", .at = {40, 0}});
        doc.add(driven, Rect{.width = wide, .height = 10_cm});
        for (PanelId panel : {plain, driven})
            doc.arrange(panel, Arrangement{.placed = true, .at = {5, 100, 20}, .turn = 30, .tilt = 10, .roll = 20, .anchor = anchor});
        Session session(doc, Threading::OneStepPerAdvance);
        Drafting drafting;
        // The middle of a flat panel's particles in space.
        const auto middleInSpace = [&](PanelId panel) {
            const sim::ClothMesh mesh = sim::meshOf(session.document(), session.editor().shapes());
            const sim::Placement placed = sim::arranged(session.document(), mesh);
            for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
                if (!(mesh.panels[p].panel == panel)) continue;
                Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
                for (const Vec3& at : placed[p]) {
                    low = {std::min(low.x, at.x), std::min(low.y, at.y), std::min(low.z, at.z)};
                    high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)};
                }
                return (low + high) * 0.5;
            }
            return Vec3{1e9, 0, 0};
        };
        for (PanelId panel : {plain, driven}) {
            const Vec3 before = middleInSpace(panel);
            const Arrangement was = session.document().get(panel).arrangement;
            drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
            drafting.handle(session, ScalePanel{panel, 1.5, 1.2, DragPhase::Continue});
            drafting.handle(session, ScalePanel{panel, 2.0, 2.0, DragPhase::End});
            EXPECT((length(middleInSpace(panel) - before) < 1e-6), "the middle of the panel stays at the same point in space");
            const Arrangement now = session.document().get(panel).arrangement;
            EXPECT((now.at.x == was.at.x && now.at.y == was.at.y && now.at.z == was.at.z && now.turn == was.turn), "its place in space is not what moved");
            EXPECT((session.undo() && session.document().get(panel).arrangement == was), "one undo gives the anchor back with the shape");
            // Out and back again within one drag: exactly as it was.
            drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
            drafting.handle(session, ScalePanel{panel, 1.7, 1.7, DragPhase::Continue});
            drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::End});
            EXPECT((session.document().get(panel).arrangement == was), "a drag back to where it began leaves the arrangement exactly as it was");
        }
        EXPECT((count<Scale>(session.document(), plain) == 0), "no layer was added to the plain one");
    }
}

TEST_CASE("a switched-off Scale is not the one the gizmo changes")
{
    Document doc;
    const Param wide = doc.add(Parameter{.name = "wide", .value = 20.0, .unit = Unit::Length});
    const PanelId box = doc.add(Panel{.name = "box"});
    doc.add(box, Rect{.width = wide, .height = 10_cm});
    const OpRef<Scale> off = doc.add(box, Scale{.x = 1.5, .y = 1.5});
    doc.setEnabled(off.id, false);
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ScalePanel{box, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{box, 2.0, 2.0, DragPhase::End});
    EXPECT((count<Scale>(session.document(), box) == 2), "a new Scale is added instead");
    EXPECT((asNumber(session.document().get(off).x) == 1.5), "the switched-off one is left as it was");
}

TEST_CASE("a refused scale change does not take the next accepted one into an earlier undo step")
{
    Document doc;
    const PanelId circle = doc.add(Panel{.name = "circle"});
    doc.add(circle, Circle{.radius = 10_cm});
    const OpRef<Scale> layer = doc.add(circle, Scale{.x = 1.2, .y = 1.2});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, DrawRect{{50.0, 50.0}, 5.0, 5.0});  // an earlier step, which must stay
    drafting.handle(session, ScalePanel{circle, 1.0, 1.0, DragPhase::Begin});
    EXPECT((drafting.handle(session, ScalePanel{circle, 1.5, 1.0, DragPhase::Continue}).refused), "stretching one way is refused");
    drafting.handle(session, ScalePanel{circle, 1.5, 1.5, DragPhase::End});
    EXPECT_NEAR((*asNumber(session.document().get(layer).x)), (1.8), "then the even change is accepted");
    EXPECT((session.undo() && session.document().panels().size() == 2 && asNumber(session.document().get(layer).x) == 1.2), "one undo takes back only the drag");
}

TEST_CASE("a handle dragged under a later Scale follows the pointer")
{
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, BendEdge{box, rect.bottom()});
    const OpRef<Bezier> curve = *curveOf(session.document(), box, rect.bottom());
    const double before = *asNumber(session.document().get(curve).startHandle.x);
    EXPECT((tests::change(session, [&](Document& d) { d.add(box, Scale{.x = 2.0, .y = 1.0}); }).has_value()), "a Scale after the curve");
    drag(drafting, session, MoveHandle{box, rect.bottom(), false, {}, DragPhase::Begin}, 4.0, 0.0);
    EXPECT_NEAR((*asNumber(session.document().get(curve).startHandle.x) - before), (2.0), "4 cm of drag moves a handle that is drawn twice as wide by 2 cm of offset");
}

TEST_CASE("a symmetric panel is scaled before its mirror, and stays symmetric")
{
    Half half;
    Session session(half.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ScalePanel{half.panel, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{half.panel, 2.0, 1.0, DragPhase::End});
    const Pattern& shape = session.editor().shapes()[half.panel];
    EXPECT((session.editor().shapes().ok()), "nothing breaks");
    EXPECT_NEAR((shape.length(half.rect.bottom()) + shape.length(half.fold.image(half.rect.bottom()))), (40.0), "both halves are twice as wide");
    EXPECT_NEAR((shape.length(half.rect.bottom())), (shape.length(half.fold.image(half.rect.bottom()))), "and the same width");
    const double height = *asNumber(session.document().get(half.rect).height);
    drafting.handle(session, ScalePanel{half.panel, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{half.panel, 1.0, 0.5, DragPhase::End});
    EXPECT((count<Scale>(session.document(), half.panel) == 0 && asNumber(session.document().get(half.rect).height) == height * 0.5),
           "the mirror applied last is looked past: the Rect under it is what changes");
}

TEST_CASE("a panel carried and turned in space is placed, not reshaped, one undo step a drag")
{
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    doc.arrange(box, Arrangement{.placed = true, .at = {5, 100, 20}, .turn = 30});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const Arrangement was = session.document().get(box).arrangement;
    const std::uint64_t shapes = session.editor().shapesVersion();

    drafting.handle(session, MoveInSpace{box, {0, 0, 0}, DragPhase::Begin});
    drafting.handle(session, MoveInSpace{box, {3, -2, 1}, DragPhase::Continue});
    drafting.handle(session, MoveInSpace{box, {4, -2, 1}, DragPhase::End});
    const Arrangement moved = session.document().get(box).arrangement;
    EXPECT((moved.at.x == 9.0 && moved.at.y == 98.0 && moved.at.z == 21.0 && moved.turn == 30.0), "carried by how far it was dragged since the drag began");
    EXPECT((session.editor().shapesVersion() == shapes && std::abs(session.editor().shapes()[box].length(rect.bottom()) - 20.0) < 1e-9), "placing is not shape");
    EXPECT((session.undo() && session.document().get(box).arrangement == was), "the whole drag is one undo step");

    drafting.handle(session, TurnInSpace{box, {0, 1, 0}, 0.0, DragPhase::Begin});
    drafting.handle(session, TurnInSpace{box, {0, 1, 0}, 20.0, DragPhase::Continue});
    drafting.handle(session, TurnInSpace{box, {0, 1, 0}, 15.0, DragPhase::End});
    const Arrangement turned = session.document().get(box).arrangement;
    EXPECT((std::abs(turned.turn - 45.0) < 1e-9 && turned.at.x == was.at.x && turned.at.z == was.at.z), "turned about y by the angle since the drag began, about its anchor");
    EXPECT((session.undo() && session.document().get(box).arrangement == was), "one undo step too");
    EXPECT((!session.editor().canUndo()), "and nothing else was changed");
}

TEST_CASE("a turn in space about a point, as a gizmo on fallen cloth asks for, carries the anchor round it")
{
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    doc.arrange(box, Arrangement{.placed = true, .at = {10, 100, 20}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const Vec3 about{10, 60, 20};  // 40 cm below the anchor
    drafting.handle(session, TurnInSpace{box, {0, 0, 1}, 30.0, DragPhase::Begin, about});
    drafting.handle(session, TurnInSpace{box, {0, 0, 1}, 90.0, DragPhase::End, about});
    const Arrangement now = session.document().get(box).arrangement;
    EXPECT((std::abs(now.at.x + 30.0) < 1e-9 && std::abs(now.at.y - 60.0) < 1e-9 && std::abs(now.at.z - 20.0) < 1e-9), "the anchor went a quarter of the way round the point");
    EXPECT((std::abs(now.roll - 90.0) < 1e-9), "and the panel turned with it, by the angle since the drag began");
    EXPECT((session.undo() && session.document().get(box).arrangement.at.y == 100.0 && !session.editor().canUndo()), "one undo step");
}

TEST_CASE("several selected panels move together by as much as the one taken hold of, as one undo step")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, MovePanel{row.b, {40.0, 0.0}, DragPhase::Begin});
    drafting.handle(session, MovePanel{row.b, {52.0, -3.0}, DragPhase::Continue});
    drafting.handle(session, MovePanel{row.b, {52.0, -3.0}, DragPhase::End});
    const Document& doc = session.document();
    EXPECT((doc.get(row.b).at.x == 52.0 && doc.get(row.b).at.y == -3.0), "the panel taken hold of is where it was dragged");
    EXPECT((doc.get(row.a).at.x == 12.0 && doc.get(row.a).at.y == -3.0), "the other selected panel moved by the same");
    EXPECT((doc.get(row.c).at.x == 80.0 && doc.get(row.c).at.y == 0.0), "a panel not selected stays");
    EXPECT((session.undo() && session.document().get(row.a).at.x == 0.0 && session.document().get(row.b).at.x == 40.0), "one undo puts both back");

    // A panel that is not selected is moved alone, even if others are selected.
    drafting.handle(session, MovePanel{row.c, {80.0, 0.0}, DragPhase::Begin});
    drafting.handle(session, MovePanel{row.c, {90.0, 0.0}, DragPhase::End});
    EXPECT((session.document().get(row.c).at.x == 90.0 && session.document().get(row.a).at.x == 0.0 && session.document().get(row.b).at.x == 40.0), "a panel outside the selection moves alone");
}

TEST_CASE("several selected panels turn about the middle of the group; the shapes do not change")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    const std::optional<Vec2> middle = middleOfPanels(session.document(), session.editor().shapes(), {row.a, row.b});
    REQUIRE(middle.has_value());
    EXPECT((std::abs(middle->x - 30.0) < 1e-9 && std::abs(middle->y - 5.0) < 1e-9), "the middle of the box that holds a (0 to 20) and b (40 to 60)");
    EXPECT((!middleOfPanels(session.document(), session.editor().shapes(), {}).has_value()), "no panels have no middle");

    drafting.handle(session, RotatePanel{row.a, 0.0, DragPhase::Begin});
    drafting.handle(session, RotatePanel{row.a, 90.0, DragPhase::End});
    const Document& doc = session.document();
    EXPECT((std::abs(doc.get(row.a).angle - 90.0) < 1e-9 && std::abs(doc.get(row.b).angle - 90.0) < 1e-9), "both turn by the angle given");
    // The middle is (30, 5): a's origin is 30 left and 5 below it, and a quarter turn counter-clockwise puts it 5 right and 30 below.
    EXPECT((std::abs(doc.get(row.a).at.x - 35.0) < 1e-9 && std::abs(doc.get(row.a).at.y + 25.0) < 1e-9), "a's origin turned about the middle of the group");
    EXPECT((std::abs(doc.get(row.b).at.x - 35.0) < 1e-9 && std::abs(doc.get(row.b).at.y - 15.0) < 1e-9), "and so is b's");
    EXPECT((std::abs(session.editor().shapes()[row.a].length(OpRef<Rect>(doc.operations(row.a)[0]).bottom()) - 20.0) < 1e-9), "turning is not shape");
    EXPECT((session.undo() && session.document().get(row.a).angle == 0.0 && session.document().get(row.b).at.x == 40.0), "one undo turns them back");

}

TEST_CASE("several selected panels are scaled together about the middle of the group, evenly, one undo step")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    const auto widthOf = [&](PanelId panel) { return *asNumber(std::get<Rect>(session.document().get(session.document().operations(panel).front())).width); };

    drafting.handle(session, ScalePanel{row.a, 1.0, 1.0, DragPhase::Begin});
    const Outcome uneven = drafting.handle(session, ScalePanel{row.a, 1.5, 1.0, DragPhase::Continue});
    EXPECT((uneven.refused && !uneven.notice.empty() && !session.editor().canUndo()), "stretched one way, they are refused with a sentence and nothing changes");
    drafting.handle(session, ScalePanel{row.a, 1.5, 1.5, DragPhase::Continue});
    drafting.handle(session, ScalePanel{row.a, 1.5, 1.5, DragPhase::End});
    const Document& doc = session.document();
    EXPECT((widthOf(row.a) == 30.0 && widthOf(row.b) == 30.0 && widthOf(row.c) == 20.0), "both selected panels are half as big again; the third is left");
    EXPECT((count<Scale>(doc, row.a) == 0 && count<Scale>(doc, row.b) == 0), "no layer is added to either");
    // The middle of the group is (30, 5): a's origin was 30 left of it and 5 below, and is now 1.5 times as far.
    EXPECT((std::abs(doc.get(row.a).at.x + 15.0) < 1e-9 && std::abs(doc.get(row.a).at.y + 2.5) < 1e-9), "a's place moved away from the middle of the group");
    EXPECT((std::abs(doc.get(row.b).at.x - 45.0) < 1e-9 && std::abs(doc.get(row.b).at.y + 2.5) < 1e-9), "and so did b's");
    const std::optional<Vec2> middle = middleOfPanels(doc, session.editor().shapes(), {row.a, row.b});
    EXPECT((middle && std::abs(middle->x - 30.0) < 1e-9 && std::abs(middle->y - 5.0) < 1e-9), "the middle of the group stays where it was");
    EXPECT((session.undo() && widthOf(row.a) == 20.0 && widthOf(row.b) == 20.0 && session.document().get(row.b).at.x == 40.0), "one undo puts both back");
}

TEST_CASE("a group scales a panel that a formula sets by a layer, and keeps the middle of the group where it was")
{
    Document doc;
    const Param wide = doc.add(Parameter{.name = "wide", .value = 20.0, .unit = Unit::Length});
    const PanelId a = doc.add(Panel{.name = "a", .at = {0, 0}});
    doc.add(a, Rect{.width = 20_cm, .height = 10_cm});
    const PanelId b = doc.add(Panel{.name = "b", .at = {40, 0}});
    doc.add(b, Rect{.width = wide, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{a, b}, Pick::Replace});
    const auto box = [&](PanelId panel) {
        const Bounds own = *bounds(session.editor().shapes()[panel]);
        const Panel& placed = session.document().get(panel);
        return Bounds{own.min + placed.at, own.max + placed.at};
    };
    const Vec2 before = *middleOfPanels(session.document(), session.editor().shapes(), {a, b});
    drafting.handle(session, ScalePanel{a, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{a, 2.0, 2.0, DragPhase::End});
    EXPECT((count<Scale>(session.document(), a) == 0 && count<Scale>(session.document(), b) == 1), "a is scaled itself, b by a layer");
    const Vec2 after = *middleOfPanels(session.document(), session.editor().shapes(), {a, b});
    EXPECT((std::abs(after.x - before.x) < 1e-9 && std::abs(after.y - before.y) < 1e-9), "the middle of the group does not move");
    EXPECT((std::abs(box(a).min.x + 30.0) < 1e-9 && std::abs(box(b).max.x - 90.0) < 1e-9), "the whole arrangement is twice as big about it: 0 to 60 becomes -30 to 90");
    EXPECT((std::abs(box(b).max.x - box(b).min.x - 40.0) < 1e-9), "b is twice as wide");
}

TEST_CASE("the scale gizmo does not scale a rectangle's numbers past a length given to one of its edges")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(panel, SetLength{.edge = rect.top(), .length = 30_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ScalePanel{panel, 1.0, 1.0, DragPhase::Begin});
    drafting.handle(session, ScalePanel{panel, 2.0, 2.0, DragPhase::Continue});
    drafting.handle(session, ScalePanel{panel, 2.0, 2.0, DragPhase::End});
    EXPECT((count<Scale>(session.document(), panel) == 1 && asNumber(session.document().get(rect).width) == 20.0), "a Scale layer is added and the rectangle's own width is left alone");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.top())), (60.0), "so the top is scaled with the rest");
    EXPECT_NEAR((session.editor().shapes()[panel].length(rect.bottom())), (40.0), "and so is the bottom");
}
