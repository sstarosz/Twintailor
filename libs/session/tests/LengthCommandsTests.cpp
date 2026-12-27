#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Editor.h"
#include "CommandsHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

static_assert(SetKeeping{.layer = {},
                         .grows = Grows::WhereDragged}
                      .rules()
                      .grows == Grows::WhereDragged,
              "a length's layer grows as it is told to");

}  // namespace

TEST_CASE("an edge is given a length of its own, as long as it is now, and gives it up again") {
    Plain start;
    Editor editor(start.doc);
    const auto layers = [&] { return editor.document().operations(start.panel).size(); };
    const auto top = [&] { return editor.shapes()[start.panel].length(start.rect.top()); };
    const auto none = editor.run(RemoveEdgeLength{start.panel, start.rect.top()});
    EXPECT((!none && !editor.canUndo()), "an edge without a length of its own has none to give up");

    const auto given = editor.run(GiveEdgeLength{start.panel, start.rect.top()});
    REQUIRE(given.has_value());
    EXPECT((layers() == 2 && top() == 20.0 && editor.document().get(given->layer).keeping == SetLength::Keeping::Middle),
           "a layer, as long as the edge is");
    REQUIRE(editor.run(SetField{OperationField{given->layer, FieldId{0}}, 12_cm}));
    EXPECT((top() == 12.0 && editor.shapes()[start.panel].position(start.rect.topLeft()).x == 4.0), "both ends moved in");
    REQUIRE(editor.run(SetKeeping{given->layer, SetLength::Keeping::Start}));
    const Pattern& shape = editor.shapes()[start.panel];
    const Edge& edge = shape.edge(start.rect.top());
    EXPECT((shape.position(shape.vertices[edge.start].name).x == 20.0), "the end it keeps is where it was before the length");

    REQUIRE(editor.run(RemoveEdgeLength{start.panel, start.rect.top()}));
    EXPECT((layers() == 1 && top() == 20.0), "the rectangle's width again");
}

TEST_CASE("an edge whose corners were moved keeps its own length: the shape's setting would not give it one") {
    Plain start;
    start.doc.add(start.panel, AdjustPoint{.corner = start.rect.topRight(), .dx = -3_cm, .dy = -4_cm});
    Editor editor(start.doc);
    REQUIRE(editor.run(GiveEdgeLength{start.panel, start.rect.top()}));
    const std::uint64_t version = editor.version();
    const auto refused = editor.run(RemoveEdgeLength{start.panel, start.rect.top()});
    EXPECT((!refused && refused.error().find("corners were moved") != std::string::npos), "it says why");
    EXPECT((editor.version() == version && editor.document().operations(start.panel).size() == 3), "and nothing is taken away");
}

TEST_CASE("a length typed on the table leaves a panel without seams where it is, and a sewn one grows away from its seams") {
    Plain start;
    const SetField taller{OperationField{start.rect, FieldId{1}}, 50_cm, Grows::InPlaceUnlessSewn};
    const auto placeAfter = [&](const Document& doc, const SetField& command) {
        Editor editor(doc);
        REQUIRE(editor.run(command));
        return editor.document().get(start.panel);
    };
    const Panel before = Editor(start.doc).document().get(start.panel);

    const Panel alone = placeAfter(start.doc, taller);
    EXPECT((alone.at.x == before.at.x && alone.at.y == before.at.y && alone.arrangement == before.arrangement),
           "without seams it stays, on the table and in space");

    Document sewnDoc = start.doc;
    const PanelId band = sewnDoc.add(Panel{.name = "band", .at = {50, 0}});
    const OpRef<Rect> bandRect = sewnDoc.add(band, Rect{.width = 20_cm, .height = 4_cm});
    sewnDoc.add(Seam{.a = {SeamStretch::whole({start.panel, start.rect.top()})}, .b = {SeamStretch::whole({band, bandRect.bottom()})}});
    SetField anywhere = taller;
    anywhere.grows = Grows::AwayFromSeams;
    const Panel sewn = placeAfter(sewnDoc, taller), grown = placeAfter(sewnDoc, anywhere);
    EXPECT((sewn.at.y == grown.at.y && sewn.arrangement == grown.arrangement), "sewn, it grows as it does for a formula or a field");
    EXPECT((sewn.at.y != alone.at.y), "which moves it on the table, so that the seam stays");
}

TEST_CASE("an edge's length is named: the parameter holds what set it, and a number given to the parameter is the edge's length") {
    Front start;
    Editor editor(start.doc);
    const auto top = editor.run(NameEdgeLength{start.panel, start.rect.top()});
    EXPECT((!top && top.error().contains("width already") && editor.document().parameters().size() == 1),
           "an edge whose length was a parameter's name is named already");

    const auto named = editor.run(NameEdgeLength{start.panel, start.rect.left()});
    REQUIRE(named.has_value());
    const Param left = named->parameter;
    EXPECT((editor.document().get(left).name == "length1" && asNumber(editor.document().get(left).value) == 40.0),
           "length1, holding the 40 cm the edge had");
    REQUIRE(editor.run(SetField{left, 55_cm}).has_value());
    EXPECT_NEAR(editor.shapes()[start.panel].length(start.rect.left()), 55.0, "a number given to the parameter is the edge's length");
    EXPECT(editor.shapes().ok(), "with no problem");

    const auto again = editor.run(NameEdgeLength{start.panel, start.rect.left()});
    EXPECT((!again && again.error().contains("length1 already") && editor.document().parameters().size() == 2),
           "an edge named already keeps its name, and no second name is made");
}

TEST_CASE("only the edge is named: a rectangle's bottom named, its top keeps the width") {
    Front start;
    Editor editor(start.doc);
    // A formula that set the edge goes to the parameter, so that nothing is lost.
    REQUIRE(editor.run(SetField{OperationField{start.rect, FieldId{0}}, start.width * 2}).has_value());
    const auto bottom = editor.run(NameEdgeLength{start.panel, start.rect.bottom()});
    REQUIRE(bottom.has_value());
    const OpData& last = editor.document().get(editor.document().operations(start.panel).back());
    EXPECT((std::holds_alternative<SetLength>(last) && asParameter(std::get<SetLength>(last).length) == bottom->parameter),
           "the bottom is given a length of its own, which is the name");
    const Expr kept = editor.document().get(bottom->parameter).value;
    EXPECT((!asNumber(kept) && !asParameter(kept)), "length1 holds the formula, as the width did");
    EXPECT((!asNumber(editor.document().get(start.rect).width) && !asParameter(editor.document().get(start.rect).width)),
           "and the rectangle's width, which the top uses, keeps it");
    REQUIRE(editor.run(SetField{start.width, 15_cm}).has_value());
    EXPECT_NEAR(editor.shapes()[start.panel].length(start.rect.bottom()), 30.0, "the bottom still follows the width");
    EXPECT_NEAR(editor.shapes()[start.panel].length(start.rect.top()), 30.0, "as the top does");

    REQUIRE(editor.run(SetField{bottom->parameter, 20_cm}).has_value());
    EXPECT_NEAR(editor.shapes()[start.panel].length(start.rect.bottom()), 20.0, "a number given to the name changes the bottom");
    EXPECT_NEAR(editor.shapes()[start.panel].length(start.rect.top()), 30.0, "and the top stays");
}

TEST_CASE("an edge that nothing sets is given a length of its own, and that is named") {
    Front start;
    start.doc.add(start.panel, AdjustPoint{.corner = start.rect.topRight(), .dx = -3_cm, .dy = -4_cm});  // the shoulder slopes
    Editor editor(start.doc);
    const double before = editor.shapes()[start.panel].length(start.rect.top());
    const auto named = editor.run(NameEdgeLength{start.panel, start.rect.top()});
    REQUIRE(named.has_value());
    const OpData& last = editor.document().get(editor.document().operations(start.panel).back());
    EXPECT((std::holds_alternative<SetLength>(last) && asParameter(std::get<SetLength>(last).length) == named->parameter),
           "a length of its own, which is the parameter's name");
    EXPECT_NEAR(editor.shapes()[named->parameter], before, "as long as the edge was");
    EXPECT_NEAR(editor.shapes()[start.panel].length(start.rect.top()), before, "and the shape has not changed");
}
