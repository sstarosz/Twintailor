#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Lengths.h"
#include "LengthSettings.h"

using namespace twintailor;

TEST_CASE("each edge's length is labelled; a formula that sets it is shown with it") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "band"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = waist / 2, .height = 4_cm});
    const Result shapes = evaluate(doc);
    const std::vector<session::EdgeLength> lengths = session::lengthsOf(doc, shapes, panel);
    REQUIRE(lengths.size() == 4);
    const auto of = [&](EdgeRef edge) {
        for (const session::EdgeLength& l : lengths) {
            if (l.edge == edge) {
                return l;
            }
        }
        throw std::runtime_error("no such edge");
    };
    EXPECT((of(rect.bottom()).length == 35.0 && of(rect.bottom()).formula == "waist / 2"), "the width follows the waist, and says so");
    EXPECT((of(rect.left()).length == 4.0 && of(rect.left()).formula.empty()), "a typed number has no formula");

    // A cut changes the bottom: its length no longer comes from the formula.
    const OpRef<LineBetween> line = lineOnEdges(doc, panel, EdgePoint{rect.left(), 0.5}, EdgePoint{rect.bottom(), 0.5});
    doc.add(panel, Cut{.along = line.line(), .keep = Cut::Side::Right});
    const Result cut = evaluate(doc);
    bool anyFormula = false;
    for (const session::EdgeLength& l : session::lengthsOf(doc, cut, panel)) {
        anyFormula = anyFormula || (l.formula == "waist / 2" && std::abs(l.length - 35.0) > 1e-6);
    }
    EXPECT((!anyFormula), "an edge a cut has shortened shows no formula that would be wrong");
    EXPECT((session::lengthsOf(doc, shapes, PanelId{999}).empty()), "an unknown panel has none");
}

TEST_CASE("the legs of a dart are not labelled with their length; the edge on either side of it is") {
    Document doc;
    const PanelId back = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(back, Rect{.width = 40_cm, .height = 50_cm});
    const OpRef<Dart> into = doc.add(back, Dart{.at = {rect.top(), 20_cm}});
    const OpRef<Dart> inside = doc.add(back, Dart{.at = {rect.bottom(), 10_cm}, .fromEdge = 20_cm});
    const std::vector<session::EdgeLength> lengths = session::lengthsOf(doc, evaluate(doc), back);
    EXPECT((lengths.size() == 6), "the four sides, and the parts of the top and of the hem after the darts");
    for (const session::EdgeLength& length : lengths) {
        EXPECT((length.edge.op != into.id && length.edge.op != inside.id), "no leg of a dart, and no way in to one");
    }
    EXPECT((std::ranges::any_of(
               lengths,
               [&](const session::EdgeLength& l) { return l.edge == inside.after(rect.bottom()) && std::abs(l.length - 30.0) < 1e-9; })),
           "the hem after the foot of the dart inside is 30 cm");
}

TEST_CASE("what sets an edge's length: the last length given to it, else the shape; a later step takes it away") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const auto setBy = [&](const EdgeRef& edge) { return session::lengthSetBy(doc, evaluate(doc), panel, edge); };
    const auto formulaOf = [&](const EdgeRef& edge) {
        for (const session::EdgeLength& l : session::lengthsOf(doc, evaluate(doc), panel)) {
            if (l.edge == edge) {
                return l.formula;
            }
        }
        return std::string("no such edge");
    };

    EXPECT((setBy(rect.top()) && setBy(rect.top())->operation == OpId(rect) && setBy(rect.top())->field == FieldId{0}),
           "at first the rectangle's width sets the top");

    const OpRef<SetLength> first = doc.add(panel, SetLength{.edge = rect.top(), .length = waist / 2});
    EXPECT((setBy(rect.top()) && setBy(rect.top())->operation == OpId(first) && setBy(rect.top())->field == FieldId{0}),
           "a length given to the top sets it instead");
    EXPECT((formulaOf(rect.top()) == "waist / 2"), "and its formula is the one shown with the length");
    EXPECT((setBy(rect.bottom()) && setBy(rect.bottom())->operation == OpId(rect) && formulaOf(rect.bottom()).empty()),
           "the bottom is still the rectangle's width");

    const OpRef<SetLength> second = doc.add(panel, SetLength{.edge = rect.top(), .length = 40_cm});
    EXPECT((setBy(rect.top())->operation == OpId(second) && formulaOf(rect.top()).empty()),
           "the last one wins, and a typed number has no formula");
    doc.setEnabled(second, false);
    EXPECT((setBy(rect.top())->operation == OpId(first)), "one that is switched off does not count");
    doc.setEnabled(second, true);

    doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 5_cm, .dy = 0_cm});
    EXPECT((!setBy(rect.top()) && formulaOf(rect.top()).empty()), "a corner moved afterwards: nothing sets the top any more");

    EXPECT((!session::lengthSetBy(doc, evaluate(doc), PanelId{999}, rect.top()) && !setBy(EdgeRef{})),
           "an unknown panel or edge has no setting");
}

TEST_CASE("a length given to a drawn edge also sets its mirror image") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "half"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 10_cm, .height = 20_cm});
    const OpRef<Mirror> fold = doc.add(panel, Mirror{.across = rect.left()});
    const OpRef<SetLength> top = doc.add(panel, SetLength{.edge = rect.top(), .length = 15_cm, .keeping = SetLength::Keeping::End});
    const Result shapes = evaluate(doc);
    const std::optional<session::LengthSetting> image = session::lengthSetBy(doc, shapes, panel, fold.image(rect.top()));
    EXPECT((image && image->operation == OpId(top)), "the mirrored top is as long as the drawn one, and it is the same setting");
}

TEST_CASE("each line drawn between two points is labelled with the distance between its ends; a formula that sets it is shown") {
    Document doc;
    const Param knee = doc.add(Parameter{.name = "knee", .value = 30_cm});
    const PanelId panel = doc.add(Panel{.name = "leg"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 60_cm});
    const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
    const std::vector<session::LineLength> plain = session::lineLengthsOf(doc, evaluate(doc), panel);
    REQUIRE(plain.size() == 1);
    EXPECT((plain.front().line == across.line.line() && std::abs(plain.front().length - 20.0) < 1e-9 && plain.front().formula.empty()),
           "as long as it is, with no formula");

    const OpRef<SetLineLength> width = doc.add(panel, SetLineLength{.line = across.line.line(), .length = knee});
    const Result shapes = evaluate(doc);
    const std::vector<session::LineLength> set = session::lineLengthsOf(doc, shapes, panel);
    EXPECT((std::abs(set.front().length - 30.0) < 1e-9 && set.front().formula == "knee"), "the formula that sets it is shown");
    const std::optional<session::LengthSetting> setting = session::lineLengthSetBy(doc, shapes, panel, across.line.line());
    EXPECT((setting && setting->operation == OpId(width)), "and the layer that sets it is found");
    EXPECT((!session::lineLengthSetBy(doc, shapes, PanelId{999}, across.line.line()) &&
            session::lineLengthsOf(doc, shapes, PanelId{999}).empty()),
           "an unknown panel has none");
}

TEST_CASE("a length that is a parameter alone is named by it") {
    Document doc;
    const Param hem = doc.add(Parameter{.name = "hem", .value = 30_cm});
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = hem, .height = hem / 2});
    for (const session::EdgeLength& l : session::lengthsOf(doc, evaluate(doc), panel)) {
        EXPECT((l.named == (l.edge == rect.top() || l.edge == rect.bottom() ? "hem" : "")),
               "the width is hem; the height computes, and has no name");
    }
}
