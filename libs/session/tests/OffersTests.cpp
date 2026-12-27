#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Offers.h"
#include "Offering.h"

using namespace twintailor;
using namespace twintailor::session;

TEST_CASE("an empty panel is offered shapes; a panel with a shape is offered changes") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "piece"});
    bool shapes = true;
    for (const Offered& offer : offersFor(doc, panel)) {
        shapes = shapes && offer.starting;
    }
    EXPECT((shapes && offersFor(doc, panel).size() == 4), "four shapes, nothing else");

    addOffered(doc, panel, Offer::Rectangle);
    bool changes = true;
    for (const Offered& offer : offersFor(doc, panel)) {
        changes = changes && !offer.starting;
    }
    EXPECT((changes && offersFor(doc, panel).size() == 13), "then thirteen changes, no shape");
}

TEST_CASE("an added shape works at once; a change that needs an edge asks for it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "piece"});
    const Added rect = addOffered(doc, panel, Offer::Rectangle);
    EXPECT((std::holds_alternative<Rect>(doc.get(rect.operation)) && !rect.toChoose), "a rectangle needs nothing chosen");
    EXPECT((evaluate(doc).errors.empty()), "and it is not an error");

    const Added curve = addOffered(doc, panel, Offer::Curve);
    EXPECT((std::holds_alternative<Curve>(doc.get(curve.operation))), "a curve is added");
    EXPECT((curve.toChoose.has_value()), "and its edge is to be chosen next");
}

TEST_CASE("an instance follows another panel; a cut is along the panel's latest line") {
    Document doc;
    const PanelId source = doc.add(Panel{.name = "source"});
    const OpRef<Rect> r = doc.add(source, Rect{.width = 40_cm, .height = 30_cm});
    const PanelId copy = doc.add(Panel{.name = "copy"});
    const Added instance = addOffered(doc, copy, Offer::Instance);
    EXPECT((std::get<Instance>(doc.get(instance.operation)).source == source), "the instance follows the other panel");

    const OpRef<Line> line = doc.add(source, Line{.from = r.bottomLeft(), .angle = 30_deg});
    const Added cut = addOffered(doc, source, Offer::Cut);
    EXPECT((std::get<Cut>(doc.get(cut.operation)).along == line.line()), "the cut is along the line");
    EXPECT((!cut.toChoose), "so nothing is left to choose");
}

TEST_CASE("a scale can be added from the list, and starts at the size the panel has") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "piece"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 20_cm});
    bool offered = false;
    for (const Offered& offer : offersFor(doc, panel)) {
        offered = offered || offer.offer == Offer::Scale;
    }
    EXPECT(offered, "a panel with a shape is offered a scale");
    const Added scale = addOffered(doc, panel, Offer::Scale);
    EXPECT((std::holds_alternative<Scale>(doc.get(scale.operation)) && !scale.toChoose), "it needs nothing chosen");
    const Result result = evaluate(doc);
    EXPECT((result.ok() && std::abs(result[panel].length(rect.bottom()) - 30.0) < 1e-9), "and changes nothing until it is set");
}

TEST_CASE("a length for one edge is offered for a shape, and asks for its edge") {
    Document doc;
    const PanelId empty = doc.add(Panel{.name = "empty"});
    const PanelId panel = doc.add(Panel{.name = "piece"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 20_cm});
    const auto offeredFor = [&](PanelId p) {
        for (const Offered& offer : offersFor(doc, p)) {
            if (offer.offer == Offer::SetLength) {
                return true;
            }
        }
        return false;
    };
    EXPECT((offeredFor(panel) && !offeredFor(empty)), "a panel with a shape is offered it, an empty one is not");

    const Added added = addOffered(doc, panel, Offer::SetLength);
    EXPECT((std::holds_alternative<SetLength>(doc.get(added.operation)) && added.toChoose.has_value()),
           "it is added, and its edge is to be chosen next");
    doc.set(added.operation, *added.toChoose, Reference(rect.top()));
    const Result result = evaluate(doc);
    EXPECT((result.ok() && std::get<SetLength>(doc.get(added.operation)).edge == rect.top()), "once the edge is chosen it works");
    EXPECT_NEAR((result[panel].length(rect.top())), (20.0), "the top gets the 20 cm the added length starts at");
}

TEST_CASE("a cut is along the latest line that is on, however it was drawn") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "piece"});
    const OpRef<Rect> r = doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});
    const OpRef<Line> angled = doc.add(panel, Line{.from = r.bottomLeft(), .angle = 30_deg});
    const OpRef<LineBetween> between = lineOnEdges(doc, panel, EdgePoint{r.bottom(), 0.5}, EdgePoint{r.top(), 0.5});
    const Added first = addOffered(doc, panel, Offer::Cut);
    EXPECT((std::get<Cut>(doc.get(first.operation)).along == between.line() && !first.toChoose), "the line drawn between two points");
    doc.remove(first.operation);
    doc.setEnabled(between, false);
    const Added second = addOffered(doc, panel, Offer::Cut);
    EXPECT((std::get<Cut>(doc.get(second.operation)).along == angled.line()), "switched off, the one before it");
}

TEST_CASE("a dart is offered for a shape, asks for its edge, and once it is chosen is a V into it") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "back"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 40_cm, .height = 30_cm});
    const Added added = addOffered(doc, panel, Offer::Dart);
    EXPECT((std::holds_alternative<Dart>(doc.get(added.operation)) && added.toChoose.has_value()),
           "it is added, and its edge is to be chosen next");
    doc.set(added.operation, *added.toChoose, Reference(rect.top()));
    const Result result = evaluate(doc);
    REQUIRE(result.ok());
    EXPECT_NEAR((result[panel].position(OpRef<Dart>(added.operation).tip()).y), 20.0, "10 cm deep, in from the top");
}

TEST_CASE("every kind of operation can be added from the list, but for a piece cut off and a line's length") {
    // A new kind of operation fails here until it is offered, or named here with why it is not.
    Document doc;
    const PanelId other = doc.add(Panel{.name = "other"});
    doc.add(other, Rect{.width = 10_cm, .height = 10_cm});
    std::vector<std::size_t> kinds;
    for (const bool empty : {true, false}) {
        const PanelId panel = doc.add(Panel{.name = "panel"});
        if (!empty) {
            doc.add(panel, Rect{.width = 20_cm, .height = 20_cm});
        }
        for (const Offered& offered : offersFor(doc, panel)) {
            const PanelId tried = doc.add(Panel{.name = "tried"});
            const std::size_t kind = doc.get(addOffered(doc, tried, offered.offer).operation).index();
            if (!std::ranges::contains(kinds, kind)) {
                kinds.push_back(kind);
            }
        }
    }
    // An Offcut is made by Split alone, and a line's length by the Length tool on the line.
    EXPECT((kinds.size() == std::variant_size_v<OpData> - 2), "all the others are offered");
    EXPECT((!std::ranges::contains(kinds, OpData(Offcut{}).index()) && !std::ranges::contains(kinds, OpData(SetLineLength{}).index())),
           "those two are not");
}

TEST_CASE("pleats are offered for a shape, ask for their edge, and once it is chosen widen the panel") {
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 30_cm, .height = 20_cm});
    const Added added = addOffered(doc, panel, Offer::Pleats);
    EXPECT((std::holds_alternative<Pleats>(doc.get(added.operation)) && added.toChoose.has_value()),
           "they are added, and their edge is to be chosen next");
    doc.set(added.operation, *added.toChoose, Reference(rect.top()));
    const Result result = evaluate(doc);
    EXPECT_NEAR((result[panel].length(rect.top())), (30.0 + 6 * 4.0), "six pleats 2 cm deep take 24 cm more cloth");
}
