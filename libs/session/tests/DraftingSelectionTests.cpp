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
    drafting.handle(session, SelectCorners{{{box, a}}, Pick::Replace});
    drafting.handle(session, SelectCorners{{{box, b}, {box, c}}, Pick::Replace});
    EXPECT((drafting.selection.corners == std::vector<PanelCorner>{{box, b}, {box, c}}), "Replace leaves only what was picked");
    drafting.handle(session, SelectCorners{{{box, b}}, Pick::Add});
    EXPECT((drafting.selection.corners.size() == 2), "Add of a corner already selected keeps it: a box over one corner does not take it out");
    drafting.handle(session, SelectCorners{{{box, a}, {box, b}}, Pick::Add});
    EXPECT((drafting.selection.corners == std::vector<PanelCorner>{{box, b}, {box, c}, {box, a}}), "Add joins the new ones");
    drafting.handle(session, SelectCorners{{{box, b}, {box, rect.bottomLeft()}}, Pick::Toggle});
    EXPECT((drafting.selection.corners == std::vector<PanelCorner>{{box, c}, {box, a}, {box, rect.bottomLeft()}}), "Toggle takes out the one selected and puts in the other");
}

TEST_CASE("several panels are selected by Add and Toggle; the last one added is the one shown")
{
    Row row;
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, SelectPanel{row.a});
    drafting.handle(session, SelectCorners{{{row.a, OpRef<Rect>(session.document().operations(row.a)[0]).topRight()}}, Pick::Replace});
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
    const SeamId seam = doc.add(Seam::between({a, first.right()}, {b, second.left()}));
    Session session(doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, SelectPanel{a});
    drafting.handle(session, SelectPanel{b, Pick::Add});
    drafting.handle(session, SelectSeams{{seam}});
    EXPECT((drafting.selection.seams == std::vector<SeamId>{seam} && drafting.selection.panels().empty()), "the seam, and no panel");
    EXPECT(!session.editor().canUndo(), "selecting changes no document");

    drafting.handle(session, SelectPanel{a});
    EXPECT((drafting.selection.seams.empty() && drafting.selection.panel == a), "a panel selected lets the seam go");
    drafting.handle(session, SelectSeams{{seam}});
    drafting.handle(session, SelectPanel{b, Pick::Toggle});
    EXPECT((drafting.selection.seams.empty() && drafting.selection.panel == b), "also one added with Ctrl");
    drafting.handle(session, SelectSeams{{seam}});
    drafting.handle(session, SelectPanel{std::nullopt});
    EXPECT(drafting.selection.seams.empty(), "a click on nothing lets it go");
    drafting.handle(session, SelectSeams{{seam}});
    drafting.handle(session, SelectPanels{{}, Pick::Replace});
    EXPECT(drafting.selection.seams.empty(), "so does a box over nothing");

    drafting.handle(session, SelectSeams{{seam}});
    REQUIRE(tests::change(session, [&](Document& d) { d.remove(seam); }, {.ifItBreaks = IfItBreaks::Allow}));
    drafting.forget(session.document());
    EXPECT(drafting.selection.seams.empty(), "a seam that is gone is not selected");
    drafting.handle(session, SelectSeams{{seam}});
    EXPECT(drafting.selection.seams.empty(), "and cannot be");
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
    const auto withCorners = [&] { drafting.handle(session, SelectCorners{{{left, leftRect.topRight()}}, Pick::Replace}); };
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
    EXPECT((drafting.selection.panel == right && drafting.selection.corners == std::vector<PanelCorner>{{right, rect.bottomRight()}}), "dragged, it is selected on its panel");
}

TEST_CASE("seams are selected to replace, to add or to toggle, and Delete removes them all as one undo step")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]), b(row.doc.operations(row.b)[0]), c(row.doc.operations(row.c)[0]);
    const SeamId first = row.doc.add(Seam::between({row.a, a.right()}, {row.b, b.left()}));
    const SeamId second = row.doc.add(Seam::between({row.b, b.right()}, {row.c, c.left()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;

    drafting.handle(session, SelectSeams{{first}});
    drafting.handle(session, SelectSeams{{first, second}, Pick::Add});
    EXPECT((drafting.selection.seams == std::vector<SeamId>{first, second}), "Add joins the new one and keeps the other");
    drafting.handle(session, SelectSeams{{first}, Pick::Toggle});
    EXPECT((drafting.selection.seams == std::vector<SeamId>{second}), "Toggle takes out the one selected");
    drafting.handle(session, SelectSeams{{first}, Pick::Toggle});
    EXPECT((drafting.selection.seams == std::vector<SeamId>{second, first}), "and puts it back");
    drafting.handle(session, SelectSeams{{}, Pick::Add});
    EXPECT((drafting.selection.seams.size() == 2), "a box with Add over no seam changes nothing");
    drafting.handle(session, SelectSeams{{second, SeamId{999}}});
    EXPECT((drafting.selection.seams == std::vector<SeamId>{second}), "Replace leaves only what was picked and is there");

    drafting.handle(session, SelectSeams{{first}, Pick::Add});
    const Outcome done = drafting.handle(session, DeleteSelection{});
    EXPECT((!done.refused && session.document().seams().empty()), "Delete removes the selected seams");
    EXPECT((drafting.selection.seams.empty() && session.document().panels().size() == 3), "nothing is left selected, and the panels stay");
    session.undo();
    EXPECT((session.document().seams().size() == 2 && !session.editor().canUndo()), "one undo step brings both back");

    drafting.handle(session, SelectSeams{{first}});
    drafting.handle(session, DeleteSelection{.wholePanels = true});  // as from the 3D view
    EXPECT((!session.document().contains(first) && session.document().contains(second)), "also when asked to delete whole panels");
}

TEST_CASE("the seam mode lets go of the panels and takes the Select tool; a tool with a gizmo goes back to the panel mode")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]), b(row.doc.operations(row.b)[0]);
    const SeamId seam = row.doc.add(Seam::between({row.a, a.right()}, {row.b, b.left()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    EXPECT(drafting.mode() == SelectionMode::Panel, "a new drafting is in the panel mode");

    drafting.use(Tool::Move);
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, ChooseMode{SelectionMode::Seam});
    EXPECT((drafting.mode() == SelectionMode::Seam && drafting.tool == Tool::Select), "the seam mode, with the Select tool");
    EXPECT(drafting.selection.panels().empty(), "the panels are let go");

    drafting.handle(session, SelectSeams{{seam}});
    drafting.use(Tool::Sew);
    drafting.use(Tool::Select);
    EXPECT((drafting.mode() == SelectionMode::Seam && drafting.selection.seams.size() == 1), "a drawing tool and Select leave the mode and the seam");
    drafting.use(Tool::Rotate);
    EXPECT((drafting.mode() == SelectionMode::Panel && drafting.selection.seams.empty() && drafting.tool == Tool::Rotate),
           "Rotate works on panels: the panel mode, and the seam is let go");

    drafting.handle(session, SelectSeams{{seam}});  // its row in the Outliner
    drafting.use(Tool::Scale);
    EXPECT(drafting.selection.seams.size() == 1, "in the panel mode already, a seam stays selected");
    drafting.handle(session, ChooseMode{SelectionMode::Panel});
    EXPECT((drafting.selection.seams.empty() && drafting.tool == Tool::Scale), "choosing the panel mode lets the seam go and keeps the tool");
    EXPECT(!session.editor().canUndo(), "no mode changes the document");
}

// #201
TEST_CASE("edges are picked to replace, to add or to toggle what is selected; edges, panels and seams are not selected together")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]), b(row.doc.operations(row.b)[0]);
    const SeamId seam = row.doc.add(Seam::between({row.a, a.right()}, {row.b, b.left()}));
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const PanelEdge top{row.a, a.top()}, bottom{row.a, a.bottom()}, other{row.b, b.top()};

    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.handle(session, SelectEdges{{top}});
    drafting.handle(session, SelectEdges{{bottom, other}});
    EXPECT((drafting.selection.edges == std::vector<PanelEdge>{bottom, other}), "Replace leaves only what was picked, on any panels");
    drafting.handle(session, SelectEdges{{other, top}, Pick::Add});
    EXPECT((drafting.selection.edges == std::vector<PanelEdge>{bottom, other, top}), "Add joins the new one and keeps the one selected");
    drafting.handle(session, SelectEdges{{other}, Pick::Toggle});
    EXPECT((drafting.selection.edges == std::vector<PanelEdge>{bottom, top}), "Toggle takes out the one selected");
    drafting.handle(session, SelectEdges{{other}, Pick::Toggle});
    EXPECT((drafting.selection.edges == std::vector<PanelEdge>{bottom, top, other}), "and puts it back");
    drafting.handle(session, SelectEdges{{}, Pick::Add});
    EXPECT(drafting.selection.edges.size() == 3, "a box with Add over no edge changes nothing");
    drafting.handle(session, SelectEdges{{top, {PanelId{999}, a.top()}, {row.b, a.top()}}});
    EXPECT((drafting.selection.edges == std::vector<PanelEdge>{top}), "only an edge that is there is picked");

    drafting.handle(session, SelectPanel{row.a});
    EXPECT((drafting.selection.edges.empty() && drafting.selection.panel == row.a), "a panel selected lets the edges go");
    drafting.handle(session, SelectEdges{{top}, Pick::Add});
    EXPECT((!drafting.selection.panel && drafting.selection.edges.size() == 1), "and edges let the panel go");
    drafting.handle(session, SelectSeams{{seam}});
    EXPECT((drafting.selection.edges.empty() && drafting.selection.seams.size() == 1), "as seams do");
    drafting.handle(session, SelectEdges{{top}});
    EXPECT(drafting.selection.seams.empty(), "and the other way round");
    drafting.handle(session, SelectEdges{{}});
    EXPECT(drafting.selection.edges.empty(), "Replace with none chooses nothing");
    EXPECT(!session.editor().canUndo(), "selecting changes nothing");
}

TEST_CASE("the edge mode takes the Select tool and keeps its edges until a gizmo tool or another mode is chosen; Delete does not remove an edge")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Move);
    drafting.handle(session, SelectPanel{row.a});
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    EXPECT((drafting.mode() == SelectionMode::Edge && drafting.tool == Tool::Select), "the edge mode, with the Select tool");
    EXPECT(drafting.selection.panels().empty(), "the panels are let go");

    drafting.handle(session, SelectEdges{{{row.a, a.top()}}});
    for (const bool wholePanels : {false, true}) {  // from the table and from the 3D view
        const Outcome refused = drafting.handle(session, DeleteSelection{.wholePanels = wholePanels});
        EXPECT((refused.refused && refused.notice.contains("Delete does not remove an edge")), "it says so");
    }
    EXPECT((!session.editor().canUndo() && drafting.selection.edges.size() == 1), "nothing changes, and the edge stays selected");

    drafting.use(Tool::Point);
    EXPECT((drafting.mode() == SelectionMode::Edge && drafting.selection.edges.size() == 1), "a drawing tool keeps the mode and the edge");
    drafting.handle(session, ChooseMode{SelectionMode::Seam});
    EXPECT(drafting.selection.edges.empty(), "another mode lets the edge go");
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.handle(session, SelectEdges{{{row.a, a.top()}}});
    drafting.use(Tool::Rotate);
    EXPECT((drafting.mode() == SelectionMode::Panel && drafting.selection.edges.empty()), "Rotate works on panels");
}

TEST_CASE("two selected edges are sewn when the Sew tool is chosen; one is curved, given a length or mirrored across by its tool")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]), b(row.doc.operations(row.b)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    const PanelEdge right{row.a, a.right()}, left{row.b, b.left()};
    const auto choose = [&](std::vector<PanelEdge> edges, Tool tool) {
        drafting.handle(session, ChooseMode{SelectionMode::Edge});
        drafting.handle(session, SelectEdges{std::move(edges)});
        drafting.use(tool);
        return drafting.onSelectedEdges(session.editor().shapes());
    };

    EXPECT((!choose({right, left}, Tool::Select) && !choose({right, left}, Tool::Curve) && !choose({right, left}, Tool::Point)), "Select and Point do nothing, nor Curve to two");
    EXPECT((!choose({}, Tool::Sew) && !choose({}, Tool::Curve) && !choose({right}, Tool::Point)), "Sew needs an edge, and Curve one");
    const std::optional<Gesture> side = choose({right}, Tool::Sew);
    EXPECT((side && std::holds_alternative<SewSides>(*side)), "one edge is the first side of a seam to several");

    std::optional<Gesture> act = choose({right, left}, Tool::Sew);
    REQUIRE((act && std::holds_alternative<SewEdges>(*act)));
    Outcome done = drafting.handle(session, *act);
    REQUIRE(session.document().seams().size() == 1);
    const Seam sewn = session.document().get(session.document().seams()[0]);
    EXPECT((sewn.a.front().edge == right && sewn.b.front().edge == left && !sewn.reversed), "as pieces lying side by side meet");
    EXPECT((!done.refused && done.notice.contains("twist") && drafting.selection.edges.empty()), "it says how to turn it round, and lets the edges go");
    done = drafting.handle(session, *choose({right, left}, Tool::Sew));
    EXPECT((done.refused && drafting.selection.edges.size() == 2), "refused, they stay selected");
    session.undo();

    act = choose({right}, Tool::Curve);
    REQUIRE(act.has_value());
    done = drafting.handle(session, *act);
    EXPECT(count<Bezier>(session.document(), row.a) == 1, "curved");
    EXPECT((drafting.mode() == SelectionMode::Panel && drafting.tool == Tool::Select && drafting.selection.panel == row.a),
           "in the panel mode, where its handles are dragged");
    EXPECT(done.notice.contains("handles"), "and it says so");
    done = drafting.handle(session, *choose({right}, Tool::Curve));
    EXPECT((count<Bezier>(session.document(), row.a) == 1 && drafting.mode() == SelectionMode::Panel), "a free curve already is only shown with its handles");
    session.undo();

    act = choose({{row.a, a.top()}}, Tool::Length);
    REQUIRE(act.has_value());
    done = drafting.handle(session, *act);
    EXPECT((done.typeLength && done.typeLength->ownLength && drafting.tool == Tool::Select), "a length of its own is there to type");
    drafting.commitTyping(session);
    session.undo();

    act = choose({right}, Tool::Mirror);
    REQUIRE(act.has_value());
    done = drafting.handle(session, *act);
    EXPECT((count<Mirror>(session.document(), row.a) == 1 && drafting.selection.panel == row.a && done.notice.contains("Mirrored")), "mirrored across it");
}

TEST_CASE("a selected edge that is gone counts for nothing, and a mirror refuses a curved one")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]), b(row.doc.operations(row.b)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.handle(session, SelectEdges{{{row.a, a.right()}, {row.b, b.left()}}});
    drafting.use(Tool::Sew);
    REQUIRE(session.run(DeletePanels{{row.b}}).has_value());
    const std::optional<Gesture> left = drafting.onSelectedEdges(session.editor().shapes());
    EXPECT((left && std::holds_alternative<SewSides>(*left) && std::get<SewSides>(*left).edges == std::vector<PanelEdge>{{row.a, a.right()}}), "one of the two is left: it is not sewn to anything, and is only a first side");
    drafting.forget(session.document());
    EXPECT(drafting.selection.edges.size() == 1, "the edge of the panel that is gone is let go");

    REQUIRE(session.run(CurveEdge{row.a, a.right()}).has_value());
    const std::uint64_t before = session.editor().version();
    const Outcome refused = drafting.handle(session, MirrorAcross{row.a, a.right()});
    EXPECT((refused.refused && refused.notice.contains("straight") && session.editor().version() == before), "a mirror needs a straight edge");
}

// #271
TEST_CASE("the corner mode selects corners of any panels, and keeps no panel without a corner")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]), b(row.doc.operations(row.b)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.use(Tool::Move);
    drafting.handle(session, SelectPanels{{row.a, row.b}, Pick::Replace});
    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    EXPECT((drafting.mode() == SelectionMode::Corner && drafting.tool == Tool::Select), "the corner mode, with the Select tool");
    EXPECT(drafting.selection.panels().empty(), "panels with no corner selected are let go");

    drafting.handle(session, SelectCorners{{{row.a, a.topRight()}}, Pick::Toggle});
    EXPECT((drafting.selection.panel == row.a && drafting.selection.corners == std::vector<PanelCorner>{{row.a, a.topRight()}}), "a corner, with its panel");
    drafting.handle(session, SelectCorners{{{row.a, a.topLeft()}}, Pick::Toggle});
    EXPECT(drafting.selection.corners.size() == 2, "another of the same panel joins");
    drafting.handle(session, SelectCorners{{{row.b, b.topLeft()}}, Pick::Toggle});
    EXPECT((drafting.selection.panel == row.b && drafting.selection.corners.size() == 3), "one of another panel joins them, and its panel is shown");
    drag(drafting, session, MoveCorner{row.a, a.topLeft(), {}, DragPhase::Begin}, 0.0, 1.0);
    EXPECT((drafting.selection.corners.size() == 3 && drafting.selection.panel == row.a), "dragging one of them keeps them all selected");
    EXPECT((count<AdjustPoint>(session.document(), row.a) == 2 && count<AdjustPoint>(session.document(), row.b) == 1), "and moves them all");
    EXPECT((session.undo() && count<AdjustPoint>(session.document(), row.b) == 0), "as one undo step");
    drafting.handle(session, ChooseMode{SelectionMode::Panel});
    EXPECT((drafting.selection.panel == row.a && drafting.selection.corners.size() == 2), "the panel mode keeps the shown panel's corners only");
    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    drafting.handle(session, SelectCorners{{{row.b, b.topLeft()}}, Pick::Toggle});
    drafting.handle(session, SelectCorners{{{row.b, b.topLeft()}}, Pick::Toggle});
    EXPECT((drafting.selection.panel == row.a && drafting.selection.corners.size() == 2), "taken out again, the panel of one still selected is shown");
    drafting.handle(session, SelectCorners{{{row.a, a.topRight()}, {row.a, a.topLeft()}}, Pick::Toggle});
    EXPECT((!drafting.selection.panel && drafting.selection.corners.empty()), "with the last one taken out, nothing is selected");
    const Outcome nothing = drafting.handle(session, DeleteSelection{});
    EXPECT((nothing.refused && session.document().panels().size() == 3), "so Delete removes no panel");

    drafting.handle(session, SelectCorners{{{row.a, a.topRight()}}, Pick::Replace});
    drafting.handle(session, ChooseMode{SelectionMode::Panel});
    EXPECT((drafting.selection.panel == row.a && drafting.selection.corners.size() == 1), "the panel mode shows corners, and keeps them");
    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    EXPECT(drafting.selection.corners.size() == 1, "and so does the way back");
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    EXPECT((!drafting.selection.panel && drafting.selection.corners.empty()), "the edge mode does not");
    EXPECT(!session.editor().canUndo(), "selecting changes nothing");

    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    drag(drafting, session, MoveCorner{row.a, a.topRight(), {}, {}}, 1.0, 0.0);
    session.undo();
    drafting.forget(session.document());
    EXPECT((!drafting.selection.panel && drafting.selection.corners.empty()), "undo lets the corners go, and their panel with them");
}

TEST_CASE("in the corner mode a point added is selected, and Delete takes it out and leaves nothing selected")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ChooseMode{SelectionMode::Corner});
    drafting.use(Tool::Point);
    drafting.handle(session, AddPointOn{row.a, OutlinePoint{a.top(), 0.5, {10, 10}}});
    REQUIRE(count<AddPoint>(session.document(), row.a) == 1);
    EXPECT((drafting.mode() == SelectionMode::Corner && drafting.tool == Tool::Select), "the mode has corners, and stays");
    EXPECT((drafting.selection.panel == row.a && drafting.selection.corners.size() == 1), "the new corner is selected");

    drafting.handle(session, DeleteSelection{});
    EXPECT((count<AddPoint>(session.document(), row.a) == 0 && !drafting.selection.panel), "Delete takes it out, and nothing is left selected");
    drafting.handle(session, DeleteSelection{});
    EXPECT(session.document().panels().size() == 3, "pressed again, it removes no panel");

    drafting.handle(session, SelectCorners{{{row.a, a.topRight()}}, Pick::Replace});
    const Outcome refused = drafting.handle(session, DeleteSelection{});
    EXPECT((refused.refused && drafting.selection.corners.size() == 1), "a shape's own corner is not removed, and stays selected");
}

TEST_CASE("Measure with one edge selected names its length; an edge named already keeps its name")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]), b(row.doc.operations(row.b)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.use(Tool::Measure);
    EXPECT(!drafting.onSelectedEdges(session.editor().shapes()), "with no edge selected the tool waits for the body");
    drafting.handle(session, SelectEdges{{{row.a, a.top()}, {row.b, b.top()}}});
    EXPECT(!drafting.onSelectedEdges(session.editor().shapes()), "two edges have no one length to name");

    drafting.handle(session, SelectEdges{{{row.a, a.top()}}});
    const std::optional<Gesture> act = drafting.onSelectedEdges(session.editor().shapes());
    REQUIRE((act && std::holds_alternative<NameLength>(*act)));
    const Outcome done = drafting.handle(session, *act);
    REQUIRE(session.document().parameters().size() == 1);
    const Param named = session.document().parameters()[0];
    EXPECT((!done.refused && done.notice.contains("length1") && drafting.tool == Tool::Select), "it says the name, and is back to Select");
    EXPECT_NEAR(session.editor().shapes()[named], 20.0, "as long as the top was");
    REQUIRE(done.nameLength.has_value());
    EXPECT((done.nameLength->parameter == named && done.nameLength->name == "length1" && done.nameLength->edge == PanelEdge{row.a, a.top()}), "it asks for a name, for this edge's label");

    // A name asked for is made in the same edit, so that the naming and the name are one undo step.
    const auto renamed = session.run(drafting.typingIn(session), RenameParameter{named, "hem"});
    REQUIRE(renamed.has_value());
    drafting.commitTyping(session);
    EXPECT(session.document().get(named).name == "hem", "the parameter has the name that was asked for");
    EXPECT((drafting.handle(session, NameLength{row.a, a.top()}).notice.contains("hem already")), "and an edge named already says its new name");
    drafting.commitTyping(session);

    const Outcome typed = drafting.handle(session, EditLength{row.a, a.top()});
    EXPECT((typed.typeLength && typed.typeLength->parameter == named && typed.typeLength->parameterName == "hem"), "a length typed on the table is the parameter's");

    const Outcome again = drafting.handle(session, NameLength{row.a, a.top()});
    EXPECT((again.refused && again.notice.contains("hem already") && session.document().parameters().size() == 1), "an edge named already keeps its name, and no second is made");
    drafting.commitTyping(session);
    session.undo();
    EXPECT(session.document().parameters().empty(), "undo takes the length's naming and its name away in one step");
}

TEST_CASE("with the Sew tool, two selected edges are a seam; one, or three or more, are a side; with a first side chosen, any are the other")
{
    Row row;
    const OpRef<Rect> a(row.doc.operations(row.a)[0]), b(row.doc.operations(row.b)[0]), c(row.doc.operations(row.c)[0]);
    Session session(row.doc, Threading::OneStepPerAdvance);
    Drafting drafting;
    drafting.handle(session, ChooseMode{SelectionMode::Edge});
    drafting.use(Tool::Sew);
    const std::vector<PanelEdge> chosen{{row.a, a.right()}, {row.a, a.top()}, {row.b, b.left()}, {row.b, b.top()}};
    EXPECT(!drafting.onSelectedEdges(session.editor().shapes()), "none waits for clicks");
    drafting.handle(session, SelectEdges{{chosen[0]}});
    const std::optional<Gesture> one = drafting.onSelectedEdges(session.editor().shapes());
    EXPECT((one && std::holds_alternative<SewSides>(*one)), "one is a first side");
    drafting.handle(session, SelectEdges{{chosen[1]}, Pick::Add});
    EXPECT((std::holds_alternative<SewEdges>(*drafting.onSelectedEdges(session.editor().shapes()))), "two are a seam");
    drafting.handle(session, SelectEdges{{chosen[2], chosen[3]}, Pick::Add});
    const std::optional<Gesture> four = drafting.onSelectedEdges(session.editor().shapes());
    REQUIRE((four && std::holds_alternative<SewSides>(*four)));
    EXPECT((std::get<SewSides>(*four).edges == chosen), "a side keeps the edges in the order they were chosen");
    drafting.handle(session, *four);
    drafting.handle(session, SelectEdges{{{row.c, c.top()}, {row.c, c.left()}}});
    drafting.use(Tool::Sew);
    EXPECT((std::holds_alternative<SewSides>(*drafting.onSelectedEdges(session.editor().shapes()))), "with a first side chosen, two are the other side and not a seam");
}
