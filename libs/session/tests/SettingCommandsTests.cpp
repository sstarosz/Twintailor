// Unit tests of SettingCommands.cpp: names and settings, parameters, fields, a
// panel's place by its numbers, and the avatar.

#include <array>
#include <memory>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/Commands.h"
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

} // namespace

TEST_CASE("a parameter or a layer's field is set by one command, one undo step")
{
    Front start;
    Editor editor(start.doc);
    REQUIRE(editor.run(SetField{start.width, 30_cm}));
    EXPECT((editor.shapes()[start.panel].length(start.rect.bottom()) == 30.0), "the outlines follow the parameter");
    REQUIRE(editor.run(SetField{OperationField{start.rect, FieldId{1}}, 50_cm}));
    EXPECT((editor.shapes()[start.panel].length(start.rect.left()) == 50.0), "a field of a layer is set the same way");
    EXPECT((editor.undo() && editor.shapes()[start.panel].length(start.rect.left()) == 40.0), "each command is one undo step");
    EXPECT((editor.undo() && !editor.canUndo()), "and there are no others");
}

TEST_CASE("a panel is renamed, but not to nothing")
{
    Box start;
    Editor editor(start.doc);
    REQUIRE(editor.run(RenamePanel{start.panel, "bodice"}));
    EXPECT((editor.document().get(start.panel).name == "bodice"), "renamed");
    const auto empty = editor.run(RenamePanel{start.panel, "  "});
    EXPECT((!empty && empty.error().find("needs a name") != std::string::npos && editor.document().get(start.panel).name == "bodice"), "a name of spaces is none");
}

TEST_CASE("a panel is made a base for instances, and given a particle distance within its limits")
{
    Box start;
    Editor editor(start.doc);
    REQUIRE(editor.run(SetConstruction{start.panel, true}));
    EXPECT((editor.document().get(start.panel).construction), "a base");
    REQUIRE(editor.run(SetParticleDistance{start.panel, 1.5_cm}));
    EXPECT((editor.document().get(start.panel).particleDistance == 1.5), "finer");
    const auto fine = editor.run(SetParticleDistance{start.panel, 0.1_cm});
    EXPECT((!fine && fine.error().find("Between") == 0), "too fine");
    const Param wide = start.doc.add(Parameter{.name = "wide", .value = 2.0});
    EXPECT((!editor.run(SetParticleDistance{start.panel, wide}) && editor.document().get(start.panel).particleDistance == 1.5), "a formula is not taken");
}

TEST_CASE("a parameter is added with the first free name, renamed to one that formulas can use, and removed")
{
    Box start;
    Editor editor(start.doc);
    const auto first = editor.run(AddParameter{});
    const auto second = editor.run(AddParameter{});
    const auto waist = editor.run(AddParameter{.name = "waist", .value = 70_cm});
    REQUIRE((first && second && waist));
    EXPECT((editor.document().get(first->parameter).name == "p1" && editor.document().get(second->parameter).name == "p2"), "numbered");
    EXPECT((editor.shapes().ok() && editor.document().get(waist->parameter).name == "waist" && asNumber(editor.document().get(waist->parameter).value) == 70.0), "or as asked");

    const auto taken = editor.run(RenameParameter{first->parameter, "waist"});
    EXPECT((!taken && taken.error().find("already a parameter") != std::string::npos), "a name is used once");
    const auto odd = editor.run(RenameParameter{first->parameter, "two words"});
    EXPECT((!odd && odd.error().find("can't be a parameter name") != std::string::npos), "and a formula must be able to say it");
    EXPECT((!editor.run(AddParameter{.name = "pi"})), "also for a new one");
    REQUIRE(editor.run(RenameParameter{first->parameter, "hip"}));
    REQUIRE(editor.run(RemoveParameter{first->parameter}));
    EXPECT((editor.document().parameters().size() == 2), "removed");
}

TEST_CASE("putting on an avatar is a command and an undo step, and no outline is worked out again")
{
    Box start;
    Editor editor(start.doc);
    const std::uint64_t shapes = editor.shapesVersion();
    const auto avatar = std::make_shared<const Avatar>();
    REQUIRE(editor.run(SetAvatar{avatar}));
    EXPECT((editor.document().avatar() == avatar && editor.shapesVersion() == shapes), "worn");
    EXPECT((editor.undo() && !editor.document().avatar()), "undo takes it off");
}

// #147
TEST_CASE("an avatar with more than a file holds is refused with why, and the pattern stays as it was")
{
    Box start;
    Editor editor(start.doc);
    const std::uint64_t version = editor.version();
    const auto with = [](std::size_t triangles) {
        return std::make_shared<const Avatar>(Avatar{.name = "huge.obj", .surface = {.points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, .triangles = std::vector<std::array<std::uint32_t, 3>>(triangles, {0, 1, 2})}});
    };
    const auto refused = editor.run(SetAvatar{with(mostOfAnAvatar + 1)});
    EXPECT((!refused && refused.error().find("Reduce the model") != std::string::npos), "refused, with what to do");
    EXPECT((!editor.document().avatar() && editor.version() == version && !editor.canUndo()), "nothing is changed");
    EXPECT((editor.run(SetAvatar{with(mostOfAnAvatar)}).has_value()), "as many as a file holds is taken");
}

TEST_CASE("a number of a panel's place is set by its name; a formula for it is worked out once")
{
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

TEST_CASE("a parameter made to measure edges is named length1 and on, and a formula typed over it takes the measuring away")
{
    Box start;
    Editor editor(start.doc);
    const OpRef<Rect> rect(start.doc.operations(start.panel)[0]);
    const auto first = editor.run(AddParameter{.measures = {{start.panel, rect.top()}}});
    const auto second = editor.run(AddParameter{.measures = {{start.panel, rect.left()}}});
    REQUIRE((first && second));
    EXPECT((editor.document().get(first->parameter).name == "length1" && editor.document().get(second->parameter).name == "length2"), "named in turn");
    EXPECT_NEAR(editor.shapes()[first->parameter], editor.shapes()[start.panel].length(rect.top()), "as long as the top");
    EXPECT_NEAR(editor.shapes()[second->parameter], editor.shapes()[start.panel].length(rect.left()), "and as long as the left");
    REQUIRE(editor.run(SetField{first->parameter, 5_cm}).has_value());
    EXPECT((editor.document().get(first->parameter).measures.empty()), "a number typed over it is its value");
    EXPECT_NEAR(editor.shapes()[first->parameter], 5.0, "and it is that number");
}
