#include <algorithm>
#include <array>
#include <cstdio>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/session/Editor.h"
#include "twintailor/session/SettingCommands.h"
#include "twintailor/sim/Layout.h"
#include "CommandsHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

static_assert(DeletePanels::rules().ifItBreaks == IfItBreaks::Allow,
              "what used a deleted panel shows a problem");

}  // namespace

TEST_CASE("a mirrored instance is a command that hands back the new panels and how they were sewn") {
    Front start;
    const PanelId back = start.doc.add(Panel{.name = "back", .at = {40, 0}});
    const OpRef<Rect> backRect = start.doc.add(back, Rect{.width = start.width, .height = 40_cm});
    start.doc.add(Seam::between({start.panel, start.rect.right()}, {back, backRect.left()}));
    Editor editor(start.doc);
    const auto made = editor.run(DuplicatePanels{.panels = {start.panel, back}, .how = Follow::MirroredInstance});
    REQUIRE((made.has_value() && made->panels.size() == 2));
    const Document& doc = editor.document();
    EXPECT((doc.get(made->panels[0]).name == "front mirrored" && doc.instanceOf(made->panels[0])->mirrored),
           "named after its source, mirrored");
    EXPECT((made->seams == 1 && doc.seams().size() == 2), "sewn as the sources are");
    EXPECT((editor.undo() && editor.document().panels().size() == 2 && editor.document().seams().size() == 1 && !editor.canUndo()),
           "all in one undo step");
}

TEST_CASE("an instance, a mirrored one and a copy are worn as their source is") {
    Front start;
    start.doc.setWearOrder(start.panel, 2);
    Editor editor(start.doc);
    for (const Follow how : {Follow::Instance, Follow::MirroredInstance, Follow::Copy}) {
        const auto made = editor.run(DuplicatePanels{.panels = {start.panel}, .how = how});
        REQUIRE((made.has_value() && made->panels.size() == 1));
        EXPECT((editor.document().get(made->panels[0]).wearOrder == 2), "over the same cloth as its source");
    }
}

TEST_CASE("panels are deleted by one command; what used them shows a problem, and undo brings all back") {
    Front start;
    const PanelId copy = start.doc.add(Panel{.name = "copy"});
    start.doc.add(copy, Instance{.source = start.panel});
    Editor editor(start.doc);
    REQUIRE(editor.run(DeletePanels{{start.panel}}));
    EXPECT((!editor.document().contains(start.panel) && !editor.shapes().errors.empty()),
           "allowed, though the instance has lost its source");
    EXPECT((editor.undo() && editor.document().contains(start.panel) && editor.shapes().errors.empty()), "undo brings it back");
}

namespace {

// A front drafted as one mirrored panel: a half 25 cm wide, mirrored across its left edge, with the neck lowered
// by `neck` at the middle, and a back sewn to the mirrored half's side.
struct MirroredFront {
    Document doc;
    Param neck = doc.add(Parameter{.name = "neck", .value = 8_cm});
    PanelId front = doc.add(Panel{.name = "front", .at = {10, 0}});
    OpRef<Rect> rect = doc.add(front, Rect{.width = 25_cm, .height = 60_cm});
    OpRef<AdjustPoint> lowered = doc.add(front, AdjustPoint{.corner = rect.topLeft(), .dx = 0_cm, .dy = -Expr(neck)});
    OpRef<Mirror> mirror = doc.add(front, Mirror{.across = rect.left()});
    PanelId back = doc.add(Panel{.name = "back", .at = {80, 0}});
    OpRef<Rect> backRect = doc.add(back, Rect{.width = 50_cm, .height = 60_cm});
    SeamId side = doc.add(Seam::between({front, mirror.image(rect.right())}, {back, backRect.right()}));
    // The top over the middle, from the half's corner at the side to the mirrored half's.
    SeamId over = doc.add(Seam{.a = {SeamStretch{front, {rect.top(), 0.0}, {mirror.image(rect.top()), 1.0}}},
                               .b = {SeamStretch::whole({back, backRect.top()}, false)}});
};

// Where the corners of a panel lie on the table.
std::vector<Vec2> cornersOnTable(const Document& doc,
                                 const Result& shapes,
                                 PanelId panel) {
    std::vector<Vec2> corners;
    for (const Vertex& corner : shapes[panel].vertices) {
        corners.push_back(turned(corner.position, doc.get(panel).angle) + doc.get(panel).at);
    }
    return corners;
}

bool eachIsIn(const std::vector<Vec2>& these,
              const std::vector<Vec2>& those) {
    return std::ranges::all_of(these, [&](Vec2 p) { return std::ranges::any_of(those, [&](Vec2 q) { return length(p - q) < 1e-6; }); });
}

}  // namespace

// #338
TEST_CASE(
    "a mirrored front split at its mirror is its half and a mirrored instance that lie where the whole did; the neck changes both; one undo brings the whole back") {
    MirroredFront start;
    Editor editor(start.doc);
    const std::vector<Vec2> whole = cornersOnTable(editor.document(), editor.shapes(), start.front);
    const auto made = editor.run(DuplicatePanels{.panels = {start.front}, .how = Follow::SplitAtMirror});
    REQUIRE((made.has_value() && made->panels.size() == 1));
    const PanelId other = made->panels.front();
    const Document& doc = editor.document();
    EXPECT((!doc.enabled(start.mirror.id) && doc.instanceOf(other) && doc.instanceOf(other)->source == start.front &&
            doc.instanceOf(other)->mirrored),
           "the mirror is switched off, and the other half is a mirrored instance of the drawn one");
    std::vector<Vec2> halves = cornersOnTable(doc, editor.shapes(), start.front);
    const std::vector<Vec2> image = cornersOnTable(doc, editor.shapes(), other);
    halves.insert(halves.end(), image.begin(), image.end());
    EXPECT((eachIsIn(whole, halves) && eachIsIn(halves, whole)), "the two lie on the table where the whole was");
    EXPECT((editor.shapes().errors.empty() && std::ranges::all_of(editor.shapes().seams, &SeamResult::sewn)), "nothing is broken");

    REQUIRE(editor.run(SetField{.field = start.neck, .value = 12_cm}));
    const auto neckOf = [&](PanelId panel) {
        for (const Vertex& corner : editor.shapes()[panel].vertices) {
            if (std::abs(corner.position.x) < 1e-6 && corner.position.y > 1.0) {
                return corner.position.y;
            }
        }
        return 0.0;
    };
    EXPECT((std::abs(neckOf(start.front) - 48.0) < 1e-6 && std::abs(neckOf(other) - 48.0) < 1e-6),
           "a deeper neck is deeper on both halves");

    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    EXPECT((editor.document().panels().size() == 2 && editor.document().enabled(start.mirror.id) && !editor.canUndo()),
           "one undo brings the mirrored panel back");
}

// #338
TEST_CASE("what was sewn to the mirrored half is sewn to the instance; a stretch over both halves is sewn in two parts") {
    MirroredFront start;
    Editor editor(start.doc);
    const auto made = editor.run(DuplicatePanels{.panels = {start.front}, .how = Follow::SplitAtMirror});
    REQUIRE(made.has_value());
    const PanelId other = made->panels.front();
    const Document& doc = editor.document();
    const Seam& side = doc.get(start.side);
    EXPECT((side.a.size() == 1 && side.a[0].panel == other && side.a[0].from.edge == start.rect.right() &&
            side.a[0].to.edge == start.rect.right()),
           "the side seam is the instance's side");
    const Seam& over = doc.get(start.over);
    REQUIRE(over.a.size() == 2);
    EXPECT((over.a[0] == SeamStretch{start.front, {start.rect.top(), 0.0}, {start.rect.top(), 1.0}, true}),
           "the half's part of the top, to the middle");
    EXPECT((over.a[1] == SeamStretch{other, {start.rect.top(), 0.0}, {start.rect.top(), 1.0}, true}),
           "then the instance's part, from the middle");
    EXPECT((made->seams == 0 && doc.seams().size() == 2 && std::ranges::all_of(editor.shapes().seams, &SeamResult::sewn)),
           "no seam is added or broken");
}

// #338
TEST_CASE("a split half stays where it stood in space, and the instance stands as its mirror image") {
    MirroredFront start;
    start.doc.arrange(start.front, Arrangement{.placed = true, .at = {0, 120, 15}, .wrap = 40.0});
    Editor editor(start.doc);
    const auto made = editor.run(DuplicatePanels{.panels = {start.front}, .how = Follow::SplitAtMirror});
    REQUIRE(made.has_value());
    const Arrangement& half = editor.document().get(start.front).arrangement;
    EXPECT((half.anchor && length(*half.anchor - Vec2{0, 30}) < 1e-6 && half.at == Vec3{0, 120, 15}),
           "the half's anchor is where the middle of the whole was, so it does not move");
    EXPECT((editor.document().get(made->panels.front()).arrangement == sim::mirrored(half)),
           "the instance is its mirror image across the body's middle");
}

// #338
TEST_CASE("whichever side a panel is mirrored across, and however it is turned on the table, its split halves lie where the whole did") {
    for (const double angle : {0.0, 30.0, -75.0, 180.0}) {
        for (const int side : {0, 1, 2, 3}) {
            Document doc;
            const PanelId panel = doc.add(Panel{.name = "front", .at = {10, -5}, .angle = angle});
            const OpRef<Rect> rect = doc.add(panel, Rect{.width = 20_cm, .height = 30_cm});
            doc.add(panel, AdjustPoint{.corner = rect.topRight(), .dx = -4_cm, .dy = 3_cm});  // a half that is not its own image
            const std::array<EdgeRef, 4> sides{rect.left(), rect.top(), rect.right(), rect.bottom()};
            const std::size_t across = static_cast<std::size_t>(side);
            // A corner moved off the edge mirrored across would leave the line: the corner moved is not on it.
            if (across == 1 || across == 2) {
                doc.remove(doc.operations(panel)[1]);
                doc.add(panel, AdjustPoint{.corner = rect.bottomLeft(), .dx = 3_cm, .dy = 2_cm});
            }
            doc.add(panel, Mirror{.across = sides[across]});
            Editor editor(doc);
            REQUIRE(editor.shapes().errors.empty());
            const std::vector<Vec2> whole = cornersOnTable(editor.document(), editor.shapes(), panel);
            const auto made = editor.run(DuplicatePanels{.panels = {panel}, .how = Follow::SplitAtMirror});
            REQUIRE(made.has_value());
            std::vector<Vec2> halves = cornersOnTable(editor.document(), editor.shapes(), panel);
            const std::vector<Vec2> image = cornersOnTable(editor.document(), editor.shapes(), made->panels.front());
            halves.insert(halves.end(), image.begin(), image.end());
            std::printf("      turned %g, mirrored across side %d: the instance is turned %g\n", angle, side,
                        editor.document().get(made->panels.front()).angle);
            EXPECT((eachIsIn(whole, halves) && eachIsIn(halves, whole)), "the two lie on the table where the whole was");
        }
    }
}

TEST_CASE("a panel with no mirror applied last is not split, and says why") {
    Front start;
    Editor editor(start.doc);
    const auto made = editor.run(DuplicatePanels{.panels = {start.panel}, .how = Follow::SplitAtMirror});
    EXPECT((!made && made.error().contains("no mirror") && editor.document().panels().size() == 1), "refused, and nothing is added");
}
