#include <array>
#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Editor.h"
#include "CommandsHelpers.h"

using namespace twintailor;
using namespace twintailor::session;
using namespace twintailor::session::testing;

namespace {

struct Box {
    Document doc;
    PanelId panel;
    Box() {
        panel = doc.add(Panel{.name = "box"});
        doc.add(panel, Rect{.width = 20_cm, .height = 10_cm});
    }
};

}  // namespace

TEST_CASE("a parameter or a layer's field is set by one command, one undo step") {
    Front start;
    Editor editor(start.doc);
    REQUIRE(editor.run(SetField{start.width, 30_cm}));
    EXPECT((editor.shapes()[start.panel].length(start.rect.bottom()) == 30.0), "the outlines follow the parameter");
    REQUIRE(editor.run(SetField{OperationField{start.rect, FieldId{1}}, 50_cm}));
    EXPECT((editor.shapes()[start.panel].length(start.rect.left()) == 50.0), "a field of a layer is set the same way");
    EXPECT((editor.undo() && editor.shapes()[start.panel].length(start.rect.left()) == 40.0), "each command is one undo step");
    EXPECT((editor.undo() && !editor.canUndo()), "and there are no others");
}

TEST_CASE("a panel is renamed, but not to nothing") {
    const Box start;
    Editor editor(start.doc);
    REQUIRE(editor.run(RenamePanel{start.panel, "bodice"}));
    EXPECT((editor.document().get(start.panel).name == "bodice"), "renamed");
    const auto empty = editor.run(RenamePanel{start.panel, "  "});
    EXPECT((!empty && empty.error().contains("needs a name") && editor.document().get(start.panel).name == "bodice"),
           "a name of spaces is none");
}

TEST_CASE("a panel is made a base for instances, and given a particle distance within its limits") {
    Box start;
    Editor editor(start.doc);
    REQUIRE(editor.run(SetConstruction{start.panel, true}));
    EXPECT((editor.document().get(start.panel).construction), "a base");
    REQUIRE(editor.run(SetParticleDistance{{start.panel}, 1.5_cm}));
    EXPECT((editor.document().get(start.panel).particleDistance == 1.5), "finer");
    const auto fine = editor.run(SetParticleDistance{{start.panel}, 0.1_cm});
    EXPECT((!fine && fine.error().find("Between") == 0), "too fine");
    const Param wide = start.doc.add(Parameter{.name = "wide", .value = 2.0});
    EXPECT((!editor.run(SetParticleDistance{{start.panel}, wide}) && editor.document().get(start.panel).particleDistance == 1.5),
           "a formula is not taken");
}

// #24
TEST_CASE("panels are given a particle distance together, in one undo step, and no outline is worked out again") {
    Box start;
    const PanelId sleeve = start.doc.add(Panel{.name = "sleeve", .particleDistance = 3.0});
    const PanelId other = start.doc.add(Panel{.name = "other"});
    Editor editor(start.doc);
    const std::uint64_t outlines = editor.shapesVersion();
    const std::uint64_t mesh = editor.meshVersion();
    const auto of = [&](PanelId panel) { return editor.document().get(panel).particleDistance; };
    REQUIRE(editor.run(SetParticleDistance{{start.panel, sleeve}, 1_cm}));
    EXPECT((of(start.panel) == 1.0 && of(sleeve) == 1.0 && !of(other)), "both are finer, the panel not named is as it was");
    EXPECT((editor.shapesVersion() == outlines && editor.meshVersion() > mesh), "another mesh of the same outlines");
    EXPECT((!editor.run(SetParticleDistance{{start.panel, sleeve}, 9_cm}) && of(start.panel) == 1.0 && of(sleeve) == 1.0),
           "one out of range changes none of them");
    EXPECT((editor.undo() && !of(start.panel) && of(sleeve) == 3.0 && !editor.canUndo()), "one undo gives each its own back");
}

// #331
TEST_CASE("panels are given a wear order together, a whole number within its limits") {
    Box start;
    const PanelId sleeve = start.doc.add(Panel{.name = "sleeve"});
    Editor editor(start.doc);
    REQUIRE(editor.run(SetWearOrder{{start.panel, sleeve}, Expr(1.0)}));
    EXPECT((editor.document().get(start.panel).wearOrder == 1 && editor.document().get(sleeve).wearOrder == 1),
           "both are worn over cloth next to the body");
    for (const double refused : {-1.0, 0.5, 10.0}) {
        INFO(refused);
        const auto answer = editor.run(SetWearOrder{{start.panel}, Expr(refused)});
        EXPECT((!answer && answer.error().find("A whole number from 0") == 0 && editor.document().get(start.panel).wearOrder == 1),
               "is refused, and says what is taken");
    }
}

// #307
TEST_CASE("the fabric is given a thickness and its other numbers within their limits, and an undo takes it back") {
    const Box start;
    Editor editor(start.doc);
    REQUIRE(editor.run(SetFabricNumber{FabricId{}, &Fabric::thickness, 0.4}));
    EXPECT((editor.document().get(FabricId{}).thickness == 0.4), "a wool");
    const auto thick = editor.run(SetFabricNumber{FabricId{}, &Fabric::thickness, 2.0});
    EXPECT((!thick && thick.error().find("Between") == 0 && editor.document().get(FabricId{}).thickness == 0.4), "too thick");
    for (const FabricNumber& each : fabricNumbers) {
        const Fabric before = editor.document().get(FabricId{});
        EXPECT((!editor.run(SetFabricNumber{FabricId{}, each.number, each.most * 1.01}) && editor.document().get(FabricId{}) == before),
               "no number past its most");
        REQUIRE(editor.run(SetFabricNumber{FabricId{}, each.number, each.most}));
        Fabric expected = before;
        expected.*each.number = each.most;
        EXPECT((editor.document().get(FabricId{}) == expected), "its most is taken, and nothing else changes");
        REQUIRE(editor.undo());
    }
    REQUIRE(editor.undo());
    EXPECT((editor.document().get(FabricId{}) == Fabric{}), "undone");
}

TEST_CASE("the grain of several panels is set together: one that follows another of them follows it still") {
    Box start;
    const PanelId mirrored = start.doc.add(Panel{.name = "mirrored"});
    const PanelId other = start.doc.add(Panel{.name = "other"});
    start.doc.add(mirrored, Instance{.source = start.panel, .mirrored = true});
    Editor editor(start.doc);
    EXPECT(!editor.run(SetGrain{{start.panel}, 181.0}), "no angle past half a turn");
    REQUIRE(editor.run(SetGrain{{start.panel, mirrored, other}, 45.0}));
    EXPECT((editor.document().grainOf(start.panel) == 45.0 && editor.document().grainOf(other) == 45.0 &&
            editor.document().grainOf(mirrored) == -45.0),
           "the mirrored half is cut as the mirror of the other");
    REQUIRE(editor.run(SetGrain{{mirrored}, 0.0}));
    EXPECT((editor.document().grainOf(mirrored) == 0.0 && editor.document().grainOf(start.panel) == 45.0), "alone, it has its own");
    REQUIRE((editor.undo() && editor.undo()));
    EXPECT(editor.document().grainOf(start.panel) == 0.0, "undone");
}

TEST_CASE("a fabric is added like another, named, coloured and given to panels, and removed unless it is the only one; each is one undo") {
    Box start;
    Editor editor(start.doc);
    EXPECT(!editor.run(RemoveFabric{FabricId{}}), "the only fabric is not removed");
    const auto outlines = editor.shapesVersion();
    const auto added = editor.run(AddFabric{Fabric{}});
    REQUIRE(added);
    const FabricId red = added->fabric;
    EXPECT(editor.document().get(red).name == "Cotton Poplin 2", "it has the first free name");
    EXPECT(editor.document().fabricOf(start.panel) == FabricId{}, "no panel is cut from it yet");
    REQUIRE(editor.run(RenameFabric{red, "Red"}));
    EXPECT(!editor.run(RenameFabric{red, "  "}), "a name of spaces is refused");
    REQUIRE(editor.run(ColourFabric{red, {200, 20, 30}, FabricColour{255, 255, 255}}));
    EXPECT((editor.document().get(red) == Fabric{.name = "Red", .front = {200, 20, 30}, .back = FabricColour{255, 255, 255}}),
           "named and coloured");
    EXPECT(editor.shapesVersion() == outlines, "none of it makes the outlines, or the cloth, again");

    REQUIRE(editor.run(SetPanelFabric{{start.panel}, red}));
    EXPECT(editor.document().fabricOf(start.panel) == red, "the panel is cut from it");
    REQUIRE(editor.run(RemoveFabric{red}));
    EXPECT(editor.document().fabricOf(start.panel) == FabricId{}, "removed, the panel is cut from the one that is left");
    REQUIRE(editor.undo());
    EXPECT(editor.document().fabricOf(start.panel) == red, "undone, from the red one again");
    REQUIRE(editor.run(SetPanelFabric{{start.panel}, std::nullopt}));
    EXPECT(!editor.document().get(start.panel).fabric, "and the choice can be taken back");
}

TEST_CASE("a parameter is added with the first free name, renamed to one that formulas can use, and removed") {
    const Box start;
    Editor editor(start.doc);
    const auto first = editor.run(AddParameter{});
    const auto second = editor.run(AddParameter{});
    const auto waist = editor.run(AddParameter{.name = "waist", .value = 70_cm});
    REQUIRE((first && second && waist));
    EXPECT((editor.document().get(first->parameter).name == "p1" && editor.document().get(second->parameter).name == "p2"), "numbered");
    EXPECT((editor.shapes().ok() && editor.document().get(waist->parameter).name == "waist" &&
            asNumber(editor.document().get(waist->parameter).value) == 70.0),
           "or as asked");

    const auto taken = editor.run(RenameParameter{first->parameter, "waist"});
    EXPECT((!taken && taken.error().contains("already a parameter")), "a name is used once");
    const auto odd = editor.run(RenameParameter{first->parameter, "two words"});
    EXPECT((!odd && odd.error().contains("can't be a parameter name")), "and a formula must be able to say it");
    EXPECT((!editor.run(AddParameter{.name = "pi"})), "also for a new one");
    REQUIRE(editor.run(RenameParameter{first->parameter, "hip"}));
    REQUIRE(editor.run(RemoveParameter{first->parameter}));
    EXPECT((editor.document().parameters().size() == 2), "removed");
}

TEST_CASE("a number pulled past a limit of a layer's field stays at the limit; typed, it is refused (#341)") {
    Front start;
    const OpId pleats = start.doc.add(start.panel, Pleats{.edge = start.rect.bottom(), .count = 3, .depth = 2_cm}).id;
    Editor editor(start.doc);
    const OperationField hold{pleats, FieldId{6}};
    const OperationField depth{pleats, FieldId{1}};
    const auto numberOf = [&](FieldId id) { return asNumber(fields(editor.document().get(pleats))[id.index].value); };

    REQUIRE(editor.run(SetField{.field = hold, .value = 0.5, .pulled = true}));
    REQUIRE(editor.run(SetField{.field = hold, .value = 1.004, .pulled = true}));
    EXPECT((numberOf(hold.field) == 1.0), "pulled past the most it may be, it is that");
    REQUIRE(editor.run(SetField{.field = hold, .value = -0.3, .pulled = true}));
    EXPECT((numberOf(hold.field) == 0.0), "and past the least, that");
    EXPECT((!editor.run(SetField{.field = hold, .value = 1.004})), "typed, a number past the limit is refused");
    EXPECT((!editor.run(SetField{.field = depth, .value = -1.0, .pulled = true}) && numberOf(depth.field) == 2.0),
           "a limit the field may not be, as a depth of nothing, is no place to stop at");
}

TEST_CASE("a count pulled to a fraction is the nearest whole number") {
    Front start;
    const OpId pleats = start.doc.add(start.panel, Pleats{.edge = start.rect.bottom(), .count = 3, .depth = 1_cm}).id;
    Editor editor(start.doc);
    const OperationField count{pleats, FieldId{0}};
    REQUIRE(editor.run(SetField{.field = count, .value = 4.4, .pulled = true}));
    EXPECT((asNumber(fields(editor.document().get(pleats)).front().value) == 4.0), "pulled to 4.4 pleats, there are 4");
}

TEST_CASE("a parameter is duplicated with its formula and kind, named with _copy, numbered if that is taken (#342)") {
    Front start;
    const Param half = start.doc.add(Parameter{.name = "half", .value = start.width / 2});
    const Param share = start.doc.add(Parameter{.name = "share", .value = 0.25, .unit = Unit::Fraction});
    Editor editor(start.doc);
    const auto first = editor.run(AddParameter{.copyOf = half});
    const auto second = editor.run(AddParameter{.copyOf = half});
    const auto third = editor.run(AddParameter{.copyOf = share});
    REQUIRE((first && second && third));
    const Document& doc = editor.document();
    EXPECT((doc.get(first->parameter).name == "half_copy" && doc.get(second->parameter).name == "half_copy2"),
           "named after it, numbered when taken");
    EXPECT((formatExpr(doc.get(first->parameter).value, doc) == formatExpr(doc.get(half).value, doc)), "a formula stays a formula");
    EXPECT((doc.get(third->parameter).unit == Unit::Fraction && asNumber(doc.get(third->parameter).value) == 0.25), "of the same kind");
    REQUIRE(editor.undo());
    EXPECT((editor.document().parameters().size() == 5), "each is one undo step");
}

TEST_CASE("putting on an avatar is a command and an undo step, and no outline is worked out again") {
    const Box start;
    Editor editor(start.doc);
    const std::uint64_t shapes = editor.shapesVersion();
    const auto avatar = std::make_shared<const Avatar>();
    REQUIRE(editor.run(SetAvatar{avatar}));
    EXPECT((editor.document().avatar() == avatar && editor.shapesVersion() == shapes), "worn");
    EXPECT((editor.undo() && !editor.document().avatar()), "undo takes it off");
}

// #147
TEST_CASE("an avatar with more than a file holds is refused with why, and the pattern stays as it was") {
    const Box start;
    Editor editor(start.doc);
    const std::uint64_t version = editor.version();
    const auto with = [](std::size_t triangles) {
        return std::make_shared<const Avatar>(
            Avatar{.name = "huge.obj",
                   .surface = {.points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}},
                               .triangles = std::vector<std::array<std::uint32_t, 3>>(triangles, {0, 1, 2})}});
    };
    const auto refused = editor.run(SetAvatar{with(mostOfAnAvatar + 1)});
    EXPECT((!refused && refused.error().contains("Reduce the model")), "refused, with what to do");
    EXPECT((!editor.document().avatar() && editor.version() == version && !editor.canUndo()), "nothing is changed");
    EXPECT((editor.run(SetAvatar{with(mostOfAnAvatar)}).has_value()), "as many as a file holds is taken");
}

TEST_CASE("a number of a panel's place is set by its name; a formula for it is worked out once") {
    Two start;
    const Param wide = start.doc.add(Parameter{.name = "wide", .value = 30.0, .unit = Unit::Length});
    Editor editor(start.doc);
    const std::uint64_t shapes = editor.shapesVersion();
    REQUIRE(editor.run(SetField{PanelField{start.a, SpaceField::Wrap}, 120_deg}));
    REQUIRE(editor.run(SetField{PanelField{start.a, SpaceField::Y}, wide}));
    REQUIRE(editor.run(SetField{PanelField{start.a, TableField::X}, 7_cm}));
    REQUIRE(editor.run(SetField{PanelField{start.a, TableField::Angle}, 45_deg}));
    const Panel& placed = editor.document().get(start.a);
    EXPECT((placed.arrangement.wrap == 120.0 && placed.arrangement.at.y == 30.0), "in space");
    EXPECT((placed.at.x == 7.0 && placed.at.y == 0.0 && placed.angle == 45.0), "and on the table, the other numbers as they were");
    EXPECT((editor.shapesVersion() == shapes), "no outline is worked out again");
    REQUIRE(editor.run(SetField{wide, 50_cm}));
    EXPECT((editor.document().get(start.a).arrangement.at.y == 30.0), "the place keeps the number the formula came to");
}
