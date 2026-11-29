// Unit tests of DraftingSelection.cpp: what is selected.

#include <algorithm>

#include <catch2/catch_test_macros.hpp>

#include "Change.h"
#include "Expect.h"
#include "twintailor/session/Drafting.h"
#include "DraftingHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

TEST_CASE("corners are picked to replace, to add or to toggle what is selected")
{
    Document doc;
    const PanelId box = doc.add(Panel{.name = "box"});
    const OpRef<Rect> rect = doc.add(box, Rect{.width = 20_cm, .height = 10_cm});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const CornerRef a = rect.topRight(), b = rect.bottomRight(), c = rect.topLeft();
    drafting.handle(session, SelectCorners{box, {a}, Pick::Replace});
    drafting.handle(session, SelectCorners{box, {b, c}, Pick::Replace});
    EXPECT((drafting.selection.corners == std::vector<CornerRef>{b, c}), "Replace leaves only what was picked");
    drafting.handle(session, SelectCorners{box, {b}, Pick::Add});
    EXPECT((drafting.selection.corners.size() == 2), "Add of a corner already selected keeps it: a box over one corner does not take it out");
    drafting.handle(session, SelectCorners{box, {a, b}, Pick::Add});
    EXPECT((drafting.selection.corners == std::vector<CornerRef>{b, c, a}), "Add joins the new ones");
    drafting.handle(session, SelectCorners{box, {b, rect.bottomLeft()}, Pick::Toggle});
    EXPECT((drafting.selection.corners == std::vector<CornerRef>{c, a, rect.bottomLeft()}), "Toggle takes out the one selected and puts in the other");
}

TEST_CASE("several panels are selected by Add and Toggle; the last one added is the one shown")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanel{row.a});
    drafting.handle(session, SelectCorners{row.a, {OpRef<Rect>(session.document().operations(row.a)[0]).topRight()}, Pick::Replace});
    drafting.handle(session, SelectPanel{row.b, Pick::Add});
    EXPECT((drafting.selection.panel == row.b && drafting.selection.others == std::vector<PanelId>{row.a}), "Add makes the clicked panel the shown one and keeps the other");
    EXPECT((drafting.selection.corners.empty()), "the corners belonged to the panel that is no longer shown");
    EXPECT((drafting.selection.panels() == std::vector<PanelId>{row.b, row.a} && drafting.selection.has(row.a) && !drafting.selection.has(row.c)), "panels() lists the shown one first");

    drafting.handle(session, SelectPanel{row.b, Pick::Add});
    EXPECT((drafting.selection.panels().size() == 2), "Add of a panel already shown changes nothing");
    drafting.handle(session, SelectPanel{row.a, Pick::Toggle});
    EXPECT((drafting.selection.panel == row.b && drafting.selection.others.empty()), "Toggle takes a selected panel out");
    drafting.handle(session, SelectPanel{row.b, Pick::Toggle});
    EXPECT((!drafting.selection.panel && drafting.selection.others.empty()), "and the last one leaves nothing selected");

    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    EXPECT((drafting.selection.panels().size() == 2 && drafting.selection.has(row.a) && drafting.selection.has(row.b)), "a box over two panels selects both");
    drafting.handle(session, SelectPanels{{row.c}, Pick::Add});
    EXPECT((drafting.selection.panels().size() == 3), "a box with Add joins what is selected");
    drafting.handle(session, SelectPanels{{row.a}, Pick::Replace});
    EXPECT((drafting.selection.panels() == std::vector<PanelId>{row.a}), "a plain box replaces it");
    drafting.handle(session, SelectPanels{{}, Pick::Replace});
    EXPECT((!drafting.selection.panel && drafting.selection.others.empty()), "a box over nothing chooses nothing");
    drafting.handle(session, SelectPanels{{row.a, PanelId{999}}, Pick::Replace});
    EXPECT((drafting.selection.panels() == std::vector<PanelId>{row.a}), "a panel that does not exist is not selected");

    drafting.handle(session, SelectPanel{row.b});
    EXPECT((drafting.selection.panels() == std::vector<PanelId>{row.b}), "a plain click on a panel replaces the whole selection");
    EXPECT((!session.editor().canUndo()), "selecting changes no document");
}

TEST_CASE("a selected panel that no longer exists is dropped, and another selected one is shown")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanels{{row.a, row.b, row.c}, Pick::Replace});
    const PanelId shown = *drafting.selection.panel;
    drafting.handle(session, DeletePanel{shown});
    EXPECT((drafting.selection.panels().size() == 2 && !drafting.selection.has(shown) && drafting.selection.panel.has_value()), "a deleted panel leaves the others selected, one of them shown");
    session.undo();
    REQUIRE(tests::change(session, [&](Document& d) { d.remove(row.c); }, {.ifItBreaks = IfItBreaks::Allow}).has_value());
    drafting.forget(session.document());
    EXPECT((!drafting.selection.has(row.c)), "forget drops a panel that is gone from the document");
}

TEST_CASE("a seam is selected instead of panels, and let go of when a panel is selected or it is gone")
{
    Document doc;
    const PanelId a = doc.add(Panel{.name = "a"});
    const OpRef<Rect> first = doc.add(a, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId b = doc.add(Panel{.name = "b", .at = {40, 0}});
    const OpRef<Rect> second = doc.add(b, Rect{.width = 20_cm, .height = 30_cm});
    const SeamId seam = doc.add(Seam{.a = {a, first.right()}, .b = {b, second.left()}});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, SelectPanel{a});
    drafting.handle(session, SelectPanel{b, Pick::Add});
    drafting.handle(session, SelectSeam{seam});
    EXPECT((drafting.selection.seam == seam && drafting.selection.panels().empty()), "the seam, and no panel");
    EXPECT(!session.editor().canUndo(), "selecting changes no document");

    drafting.handle(session, SelectPanel{a});
    EXPECT((!drafting.selection.seam && drafting.selection.panel == a), "a panel selected lets the seam go");
    drafting.handle(session, SelectSeam{seam});
    drafting.handle(session, SelectPanel{b, Pick::Toggle});
    EXPECT((!drafting.selection.seam && drafting.selection.panel == b), "also one added with Ctrl");
    drafting.handle(session, SelectSeam{seam});
    drafting.handle(session, SelectPanel{std::nullopt});
    EXPECT(!drafting.selection.seam, "a click on nothing lets it go");
    drafting.handle(session, SelectSeam{seam});
    drafting.handle(session, SelectPanels{{}, Pick::Replace});
    EXPECT(!drafting.selection.seam, "so does a box over nothing");

    drafting.handle(session, SelectSeam{seam});
    REQUIRE(tests::change(session, [&](Document& d) { d.remove(seam); }, {.ifItBreaks = IfItBreaks::Allow}));
    drafting.forget(session.document());
    EXPECT(!drafting.selection.seam, "a seam that is gone is not selected");
    drafting.handle(session, SelectSeam{seam});
    EXPECT(!drafting.selection.seam, "and cannot be");
}

TEST_CASE("selected corners stay with their panel: work on another panel lets go of them")
{
    Document doc;
    const PanelId left = doc.add(Panel{.name = "left"});
    const OpRef<Rect> leftRect = doc.add(left, Rect{.width = 10_cm, .height = 10_cm});
    const PanelId right = doc.add(Panel{.name = "right", .at = {30, 0}});
    const OpRef<Rect> rect = doc.add(right, Rect{.width = 10_cm, .height = 10_cm});
    const OpRef<Line> line = doc.add(right, Line{.from = rect.bottomLeft(), .angle = 45_deg});
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const auto withCorners = [&] { drafting.handle(session, SelectCorners{left, {leftRect.topRight()}, Pick::Replace}); };
    const OutlinePoint bottom{.edge = rect.bottom(), .along = 0.5, .position = {}}, top{.edge = rect.top(), .along = 0.5, .position = {}};
    const std::vector<Gesture> work{BendEdge{right, rect.top()},      AddPointOn{right, bottom},     DrawLine{right, bottom, top},
                                    CutAway{right, line.line(), Cut::Side::Left}, SplitAt{right, line.line()}, MirrorAcross{right, rect.left()},
                                    EditLength{right, rect.top()},     UseShapeLength{right, rect.top()}};
    for (const Gesture& gesture : work) {
        withCorners();
        drafting.handle(session, gesture);
        INFO("gesture " << gesture.index());
        EXPECT((drafting.selection.panel == right && drafting.selection.corners.empty()), "the panel worked on is shown, with no corners of another");
        EXPECT((drafting.selection.panels() == std::vector<PanelId>{right}), "and it is the one selected, so Delete is about it");
        drafting.cancelTyping(session);
        while (session.undo()) {}
    }

    // On a panel that is selected too, the others stay selected.
    drafting.handle(session, SelectPanel{right});
    drafting.handle(session, SelectPanel{left, Pick::Add});
    withCorners();
    drafting.handle(session, AddPointOn{right, bottom});
    EXPECT((drafting.selection.panel == right && drafting.selection.others == std::vector<PanelId>{left} && drafting.selection.corners.empty()),
           "shown in place of the one that was");

    // A corner dragged is a corner of the panel that is shown.
    withCorners();
    drag(drafting, session, MoveCorner{right, rect.bottomRight(), {}, DragPhase::Begin}, 1.0, 0.0);
    EXPECT((drafting.selection.panel == right && drafting.selection.corners == std::vector<CornerRef>{rect.bottomRight()}), "dragged, it is selected on its panel");
}
