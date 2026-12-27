#include <algorithm>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Lines.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Locks.h"

using namespace twintailor;

TEST_CASE("the ends of an edge whose length a formula gives are locked; the other corners are not") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const auto lockOf = [&](const CornerRef& corner) { return session::cornerLock(doc, evaluate(doc), panel, corner); };
    EXPECT((lockOf(rect.topRight()).empty() && lockOf(rect.topLeft()).empty()), "nothing is locked while the shape is plain numbers");

    const OpRef<SetLength> top = doc.add(panel, SetLength{.edge = rect.top(), .length = waist / 2});
    EXPECT((lockOf(rect.topRight()).find("formula") != std::string::npos && lockOf(rect.topLeft()).find("formula") != std::string::npos),
           "both ends of the top are locked, and it says a formula is why");
    EXPECT((lockOf(rect.bottomRight()).empty() && lockOf(rect.bottomLeft()).empty()), "the other corners can still be dragged");

    doc.setEnabled(top, false);
    EXPECT((lockOf(rect.topRight()).empty()), "a length that is switched off locks nothing");
    doc.setEnabled(top, true);
    doc.set(top, &SetLength::length, Expr(35_cm));
    EXPECT((lockOf(rect.topRight()).empty() && lockOf(rect.topLeft()).empty()),
           "a length typed as a number does not lock: dragging then simply changes it");
}

TEST_CASE("on a symmetric panel the mirror image of a locked corner is locked too") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "half"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 10_cm, .height = 20_cm});
    const OpRef<Mirror> fold = doc.add(panel, Mirror{.across = rect.left()});
    doc.add(panel, SetLength{.edge = rect.top(), .length = waist / 4, .keeping = SetLength::Keeping::End});
    const Result shapes = evaluate(doc);
    EXPECT((!session::cornerLock(doc, shapes, panel, rect.topRight()).empty()), "the drawn end is locked");
    EXPECT((!session::cornerLock(doc, shapes, panel, fold.image(rect.topRight())).empty()), "and so is its mirror image");
    EXPECT((session::cornerLock(doc, shapes, panel, rect.bottomRight()).empty()), "a corner of no such edge is free");
}

TEST_CASE("only the length that is in force locks: a formula that a later length or a moved corner has overruled holds nothing") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<SetLength> formula = doc.add(panel, SetLength{.edge = rect.top(), .length = waist / 2});
    const auto lockOf = [&](const CornerRef& corner) { return session::cornerLock(doc, evaluate(doc), panel, corner); };
    EXPECT((!lockOf(rect.topRight()).empty()), "the formula holds the ends while it is the length in force");

    const OpRef<SetLength> typed = doc.add(panel, SetLength{.edge = rect.top(), .length = 40_cm});
    EXPECT((lockOf(rect.topRight()).empty() && lockOf(rect.topLeft()).empty()),
           "a later length of the same edge wins: the corners are free, and not told to change a formula that has no effect");
    doc.remove(typed);
    EXPECT((!lockOf(rect.topRight()).empty()), "and the formula holds them again once that is gone");

    doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 3_cm, .dy = 0_cm});
    EXPECT((lockOf(rect.topRight()).empty() && lockOf(rect.topLeft()).empty()),
           "a corner moved after it leaves the formula with nothing to hold");
    (void)formula;
}

// #198
TEST_CASE("a point put on an edge whose length a formula gives leaves its ends locked, and is free itself") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId panel = doc.add(Panel{.name = "trousers"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(panel, SetLength{.edge = rect.top(), .length = waist / 2});
    const OpRef<AddPoint> dart = doc.add(panel, AddPoint{.at = {rect.top(), 0.5}});
    const auto lockOf = [&](const CornerRef& corner) { return session::cornerLock(doc, evaluate(doc), panel, corner); };
    EXPECT((lockOf(rect.topRight()).contains("formula") && lockOf(rect.topLeft()).contains("formula")),
           "the corners the formula moved are still locked");
    EXPECT((lockOf(dart.corner()).empty()), "the new point is not");
    EXPECT((lockOf(rect.bottomRight()).empty() && lockOf(rect.bottomLeft()).empty()), "nor are the other corners");

    const OpRef<AddPoint> second = doc.add(panel, AddPoint{.at = {dart.after(rect.top()), 0.5}});
    EXPECT((!lockOf(rect.topRight()).empty() && !lockOf(rect.topLeft()).empty() && lockOf(second.corner()).empty()),
           "a second point on the same edge changes nothing of that");

    const Result shapes = evaluate(doc);
    const std::vector<std::string> all = session::cornerLocks(doc, shapes, panel);
    REQUIRE(all.size() == shapes[panel].vertices.size());
    bool same = true;
    for (std::size_t i = 0; i < all.size(); ++i) {
        same = same && all[i] == session::cornerLock(doc, shapes, panel, shapes[panel].vertices[i].name);
    }
    EXPECT((same && std::ranges::count_if(all, [](const std::string& lock) { return !lock.empty(); }) == 2),
           "asked for the whole panel at once, the answers are the same: two corners locked");

    doc.add(panel, AdjustPoint{.corner = dart.corner(), .dx = 0_cm, .dy = 2_cm});
    EXPECT((!lockOf(rect.topRight()).empty()), "the point moved leaves the ends where the formula put them: still locked");
    doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = 3_cm, .dy = 0_cm});
    EXPECT((lockOf(rect.topRight()).empty() && lockOf(rect.topLeft()).empty()),
           "an end moved after it leaves the formula with nothing to hold");
}

TEST_CASE("a formula adjustment locks the corner it moves: not while it is off, and not from a panel made after this one") {
    Document doc;
    const Param move = doc.add(Parameter{.name = "move", .value = 1_cm});
    const PanelId source = doc.add(Panel{.name = "source"});
    const OpRef<Rect> rect = doc.add(source, Rect{.width = 20_cm, .height = 30_cm});
    const PanelId follower = doc.add(Panel{.name = "follower"});
    doc.add(follower, Instance{.source = source});
    const auto locked = [&](PanelId panel) { return !session::cornerLock(doc, evaluate(doc), panel, rect.topRight()).empty(); };

    const OpRef<AdjustPoint> later = doc.add(follower, AdjustPoint{.corner = rect.topRight(), .dx = move, .dy = 0_cm});
    EXPECT((locked(follower) && !locked(source)), "an instance's own adjustment does not move its source");
    doc.setEnabled(later, false);
    EXPECT((!locked(follower)), "switched off, it locks nothing");
    doc.remove(later);

    const OpRef<AdjustPoint> earlier = doc.add(source, AdjustPoint{.corner = rect.topRight(), .dx = move, .dy = 0_cm});
    EXPECT((locked(source) && !locked(follower)),
           "a source's adjustment locks it, not its instance: a drag there adds a layer to the instance");
    doc.setEnabled(earlier, false);
    EXPECT((!locked(source) && !locked(follower)), "switched off, neither");
}

// #192
TEST_CASE("an instance's corner can be dragged though a formula shapes its source; on an exact copy every corner and handle is locked") {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const PanelId source = doc.add(Panel{.name = "front"});
    const OpRef<Rect> rect = doc.add(source, Rect{.width = waist / 2, .height = 30_cm});
    doc.add(source, AdjustPoint{.corner = rect.bottomRight(), .dx = waist / 10, .dy = 0_cm});
    const PanelId copy = doc.add(Panel{.name = "back"});
    const OpRef<Instance> instance = doc.add(copy, Instance{.source = source});
    const auto lockOf = [&](PanelId panel, const CornerRef& corner) { return session::cornerLock(doc, evaluate(doc), panel, corner); };

    EXPECT((!lockOf(source, rect.topRight()).empty() && !lockOf(source, rect.bottomRight()).empty()),
           "on the source, the formulas lock their corners");
    EXPECT((lockOf(copy, rect.topRight()).empty() && lockOf(copy, rect.bottomRight()).empty()),
           "on its instance they lock nothing: it can be drafted further");
    const OpRef<AdjustPoint> own = doc.add(copy, AdjustPoint{.corner = rect.topLeft(), .dx = waist / 20, .dy = 0_cm});
    EXPECT((!lockOf(copy, rect.topLeft()).empty()), "a formula in the instance's own layers locks as in any panel");
    doc.remove(own);

    doc.set(instance, &Instance::exact, true);
    const std::string said = lockOf(copy, rect.bottomLeft());
    EXPECT((said.find("exact copy of front") != std::string::npos),
           "on an exact copy every corner is locked, and it says whose copy it is");
    EXPECT((session::handleLock(doc, copy, rect.top(), false).find("exact copy") != std::string::npos), "and so is every handle");
}

TEST_CASE("a piece cut off is locked by what moved its corner before the cut, not after") {
    Document doc;
    const Param move = doc.add(Parameter{.name = "move", .value = 1_cm});
    const PanelId source = doc.add(Panel{.name = "source"});
    const OpRef<Rect> rect = doc.add(source, Rect{.width = 20_cm, .height = 30_cm});
    const OpRef<Line> line = doc.add(source, Line{.from = rect.bottomLeft(), .angle = 45_deg});
    const OpRef<Cut> cut = doc.add(source, Cut{.along = line.line(), .keep = Cut::Side::Left});
    const PanelId piece = doc.add(Panel{.name = "piece"});
    doc.add(piece, Offcut{.of = cut});
    const auto locked = [&] { return !session::cornerLock(doc, evaluate(doc), piece, rect.bottomRight()).empty(); };
    REQUIRE(evaluate(doc)[piece].contains(rect.bottomRight()));

    const OpRef<AdjustPoint> adjust = doc.add(source, AdjustPoint{.corner = rect.bottomRight(), .dx = move, .dy = 0_cm});
    EXPECT((!locked()), "after the cut it is the source's alone");
    doc.move(adjust, 1);
    EXPECT((locked()), "before the cut it moved the piece's corner too");
}

TEST_CASE("the ends of a line whose length a formula gives are locked; with a plain number they are free") {
    Document doc;
    const Param knee = doc.add(Parameter{.name = "knee", .value = 30_cm});
    const PanelId panel = doc.add(Panel{.name = "leg"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 60_cm});
    const LineOnEdges across = lineOnEdges(doc, panel, {rect.left(), 0.5}, {rect.right(), 0.5});
    const auto lockOf = [&](const CornerRef& corner) { return session::cornerLock(doc, evaluate(doc), panel, corner); };
    const OpRef<SetLineLength> width = doc.add(panel, SetLineLength{.line = across.line.line(), .length = 30_cm});
    EXPECT((lockOf(across.first.corner()).empty() && lockOf(across.second.corner()).empty()),
           "a typed number leaves the ends to be dragged");
    doc.set(width, &SetLineLength::length, Expr(knee));
    EXPECT((lockOf(across.first.corner()).find("knee") != std::string::npos &&
            lockOf(across.second.corner()).find("knee") != std::string::npos),
           "a formula locks both, and says which parameter");
    EXPECT((lockOf(rect.bottomLeft()).empty()), "the corners of the rectangle are free");
}

TEST_CASE("a corner held by a named length says which parameter, and that the length is typed on the table") {
    Document doc;
    const Param hem = doc.add(Parameter{.name = "hem", .value = 30_cm});
    const PanelId panel = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
    doc.add(panel, SetLength{.edge = rect.top(), .length = hem});
    const PanelId other = doc.add(Panel{.name = "band"});
    const OpRef<Rect> band = doc.add(other, Rect{.width = hem, .height = hem / 10});
    const Result shapes = evaluate(doc);
    const std::string held = session::cornerLock(doc, shapes, panel, rect.topRight());
    EXPECT((held.contains("hem") && held.contains("Double-click a length")),
           "an end of the hem edge names hem, and says where to change it");
    EXPECT((session::cornerLock(doc, shapes, other, band.topRight()).contains("formula")),
           "a corner placed by a formula over hem says formula");
}
