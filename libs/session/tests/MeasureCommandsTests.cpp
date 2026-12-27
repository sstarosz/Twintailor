#include <cmath>
#include <memory>
#include <numbers>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Limb.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Editor.h"
#include "twintailor/sim/Measure.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// An upright limb of this radius, as an avatar.
std::shared_ptr<const Avatar> limb(double radius,
                                   int around = 64) {
    return std::make_shared<const Avatar>(
        Avatar{.name = "limb.obj", .surface = tests::limb({0, 10, 0}, {0, 150, 0}, radius, radius, around)});
}

// A spot on its side, halfway up.
SurfaceSpot onItsSide(const Avatar& avatar) {
    SurfaceSpot best{0, 1.0 / 3.0, 1.0 / 3.0};
    const Vec3 wanted{20, 80, 0};
    for (std::uint32_t t = 1; t < avatar.surface.triangles.size(); ++t) {
        const SurfaceSpot here{t, 1.0 / 3.0, 1.0 / 3.0};
        if (length(*sim::placeOf(avatar.surface, here) - wanted) < length(*sim::placeOf(avatar.surface, best) - wanted)) {
            best = here;
        }
    }
    return best;
}

double roundOf(double radius,
               int sides) {
    return 2.0 * sides * radius * std::sin(std::numbers::pi / sides);
}

}  // namespace

// #250
TEST_CASE("a measurement is made with its length, named in turn, placed again, renamed and removed, one undo step each") {
    const auto body = limb(8);
    Document doc;
    doc.setAvatar(body);
    Editor editor(doc);
    const std::uint64_t shapes = editor.shapesVersion();
    const SurfaceSpot spot = onItsSide(*body);

    const auto first = editor.run(AddMeasurement{.spots = {spot}});
    const auto second = editor.run(AddMeasurement{.spots = {spot}, .lie = TapeLie::Across});
    REQUIRE((first && second));
    const Measurement made = editor.document().get(first->measurement);
    EXPECT((made.name == "measure1" && editor.document().get(second->measurement).name == "measure2"), "named in turn");
    EXPECT((std::abs(made.length - roundOf(8, 64)) < 0.1 && made.spots == std::vector<SurfaceSpot>{spot} && made.lie == TapeLie::Level),
           "as far round as the limb, level");
    EXPECT(editor.shapesVersion() == shapes, "no outline is worked out again");

    REQUIRE(editor.run(RenameMeasurement{first->measurement, "thigh"}));
    EXPECT(editor.document().get(first->measurement).name == "thigh", "renamed");
    const auto nameless = editor.run(RenameMeasurement{first->measurement, ""});
    EXPECT((!nameless && nameless.error().find("needs a name") != std::string::npos), "not to nothing");
    REQUIRE(editor.run(PlaceMeasurement{first->measurement, {spot}, TapeLie::Across}));
    EXPECT((editor.document().get(first->measurement).lie == TapeLie::Across && editor.document().get(first->measurement).name == "thigh"),
           "laid the other way");
    REQUIRE(editor.run(RemoveMeasurement{first->measurement}));
    EXPECT(editor.document().measurements().size() == 1, "removed");
    EXPECT((editor.undo() && editor.document().measurements().size() == 2), "and back");

    const SurfaceSpot beyond{static_cast<std::uint32_t>(body->surface.triangles.size()), 0.2, 0.2};
    const auto missed = editor.run(AddMeasurement{.spots = {beyond}});
    EXPECT((!missed && missed.error().find("Click the body") != std::string::npos), "a spot the body has not is refused, with what to do");
}

TEST_CASE("without a body there is nothing to measure") {
    Editor editor{Document{}};
    EXPECT(!editor.run(AddMeasurement{.spots = {{0, 0.2, 0.2}}}), "refused");
}

TEST_CASE("another avatar of the same shape is measured at once; on another shape a measurement waits to be placed") {
    const auto thin = limb(8);
    Document doc;
    doc.setAvatar(thin);
    Editor editor(doc);
    const auto made = editor.run(AddMeasurement{.spots = {onItsSide(*thin)}});
    REQUIRE(made);

    REQUIRE(editor.run(SetAvatar{limb(11)}));
    const Measurement thicker = editor.document().get(made->measurement);
    EXPECT((thicker.placed() && std::abs(thicker.length - roundOf(11, 64)) < 0.1), "the same triangles, reshaped: measured again");
    REQUIRE(editor.run(SetAvatar{limb(11, 24)}));
    const Measurement waiting = editor.document().get(made->measurement);
    EXPECT((!waiting.placed() && waiting.length == thicker.length && waiting.name == "measure1"),
           "another mesh: it keeps its length and is to be placed");
    EXPECT((editor.undo() && editor.document().get(made->measurement).placed()), "undo has it placed again");
}

// #250
TEST_CASE("a parameter that uses a measurement follows it when it is placed again or the body is measured again") {
    const auto thin = limb(8);
    Document doc;
    doc.setAvatar(thin);
    const PanelId band = doc.add(Panel{.name = "band"});
    Editor editor(doc);
    const auto made = editor.run(AddMeasurement{.spots = {onItsSide(*thin)}});
    REQUIRE(made);

    const auto parameter = editor.run(AddParameter{.name = "girth", .value = Expr(made->measurement)});
    REQUIRE(parameter);
    EXPECT_NEAR((editor.shapes()[parameter->parameter]), (roundOf(8, 64)), "worth how far round the limb is");

    OpRef<Rect> rect;
    REQUIRE(editor.change([&](Document& d) { rect = d.add(band, Rect{.width = Expr(made->measurement), .height = 4_cm}); }));
    EXPECT_NEAR((editor.shapes()[band].length(rect.bottom())), (roundOf(8, 64)), "a field takes the measurement too");

    const std::uint64_t before = editor.shapesVersion();
    REQUIRE(editor.run(SetAvatar{limb(11)}));
    EXPECT(editor.shapesVersion() > before, "a body that measures otherwise works the outlines out again");
    EXPECT_NEAR((editor.shapes()[parameter->parameter]), (roundOf(11, 64)), "the parameter follows");
    EXPECT_NEAR((editor.shapes()[band].length(rect.bottom())), (roundOf(11, 64)), "and so does the outline");
    EXPECT((editor.undo() && std::abs(editor.shapes()[parameter->parameter] - roundOf(8, 64)) < 0.1), "undo has it back");
}

TEST_CASE("a measurement that nothing uses leaves the outlines alone when the body changes") {
    const auto thin = limb(8);
    Document doc;
    doc.setAvatar(thin);
    Editor editor(doc);
    REQUIRE(editor.run(AddMeasurement{.spots = {onItsSide(*thin)}}));
    const std::uint64_t shapes = editor.shapesVersion();
    REQUIRE(editor.run(SetAvatar{limb(11)}));
    EXPECT(editor.shapesVersion() == shapes, "no outline is worked out again");
}

TEST_CASE("a measurement and a parameter cannot share a name, since formulas use both by name") {
    const auto thin = limb(8);
    Document doc;
    doc.setAvatar(thin);
    doc.add(Parameter{.name = "measure1", .value = 5_cm});
    Editor editor(doc);
    const auto made = editor.run(AddMeasurement{.spots = {onItsSide(*thin)}});
    REQUIRE(made);
    EXPECT(editor.document().get(made->measurement).name == "measure2", "a new one skips the name a parameter has");

    const auto taken = editor.run(RenameMeasurement{made->measurement, "measure1"});
    EXPECT((!taken && taken.error().find("already a parameter named 'measure1'") != std::string::npos),
           "not renamed to a parameter's name");
    const auto untypable = editor.run(RenameMeasurement{made->measurement, "upper arm"});
    EXPECT((!untypable && untypable.error().find("can't be a measurement name") != std::string::npos), "nor to a name formulas cannot use");
    const auto parameter = editor.run(RenameParameter{editor.document().parameters().front(), "measure2"});
    EXPECT((!parameter && parameter.error().find("already a measurement named 'measure2'") != std::string::npos),
           "and a parameter not to a measurement's");
}

TEST_CASE("a measurement removed leaves a formula that used it without a value, and undo brings it back") {
    const auto thin = limb(8);
    Document doc;
    doc.setAvatar(thin);
    Editor editor(doc);
    const auto made = editor.run(AddMeasurement{.spots = {onItsSide(*thin)}});
    REQUIRE(made);
    const auto parameter = editor.run(AddParameter{.name = "girth", .value = Expr(made->measurement)});
    REQUIRE(parameter);
    REQUIRE(editor.run(RemoveMeasurement{made->measurement}));
    EXPECT(editor.shapes().failed(parameter->parameter), "the parameter has no value, shown and not refused");
    EXPECT((editor.undo() && !editor.shapes().failed(parameter->parameter)), "undo has it");
}

// #250
TEST_CASE(
    "a measurement along the skin goes through two or more spots, is measured again on a body of the same shape and waits to be placed on another") {
    const auto thin = limb(8);
    const auto spotAt = [](const Avatar& avatar, Vec3 wanted) {
        SurfaceSpot best{0, 1.0 / 3.0, 1.0 / 3.0};
        for (std::uint32_t t = 1; t < avatar.surface.triangles.size(); ++t) {
            const SurfaceSpot here{t, 1.0 / 3.0, 1.0 / 3.0};
            if (length(*sim::placeOf(avatar.surface, here) - wanted) < length(*sim::placeOf(avatar.surface, best) - wanted)) {
                best = here;
            }
        }
        return best;
    };
    const SurfaceSpot low = spotAt(*thin, {8, 30, 0}), high = spotAt(*thin, {8, 70, 0});
    Document doc;
    doc.setAvatar(thin);
    Editor editor(doc);
    const std::uint64_t shapes = editor.shapesVersion();

    const auto made = editor.run(AddMeasurement{.spots = {low, high}, .lie = TapeLie::Along});
    REQUIRE(made);
    const Measurement along = editor.document().get(made->measurement);
    const double straight = length(*sim::placeOf(thin->surface, low) - *sim::placeOf(thin->surface, high));
    EXPECT((along.name == "measure1" && along.lie == TapeLie::Along && along.spots == std::vector<SurfaceSpot>{low, high}),
           "made, named in turn");
    EXPECT((along.length >= straight - 1e-9 && along.length < straight * 1.05),
           "about as long as the straight line, which the limb's side nearly is");
    EXPECT(editor.shapesVersion() == shapes, "no outline is worked out again");

    const auto one = editor.run(AddMeasurement{.spots = {low}, .lie = TapeLie::Along});
    EXPECT((!one && one.error().find("does not join") != std::string::npos),
           "one spot is no way along the skin, and it says what to click");
    const auto two = editor.run(AddMeasurement{.spots = {low, high}, .lie = TapeLie::Level});
    EXPECT((!two && two.error().find("nothing to measure") != std::string::npos), "a tape round is laid at one spot");

    const auto thick = limb(11);
    REQUIRE(editor.run(SetAvatar{thick}));
    const Measurement again = editor.document().get(made->measurement);
    EXPECT((again.placed() && again.length != along.length), "the same triangles, reshaped: measured again");
    REQUIRE(editor.run(SetAvatar{limb(11, 24)}));
    const Measurement waiting = editor.document().get(made->measurement);
    EXPECT((!waiting.placed() && waiting.length == again.length && waiting.lie == TapeLie::Along),
           "another mesh: it keeps its length and is to be placed");

    const auto fresh = limb(11, 24);
    const SurfaceSpot there = spotAt(*fresh, {11, 30, 0}), further = spotAt(*fresh, {11, 70, 0});
    REQUIRE(editor.run(PlaceMeasurement{made->measurement, {there, further}, TapeLie::Along}));
    EXPECT((editor.document().get(made->measurement).placed() && editor.document().get(made->measurement).spots.size() == 2),
           "placed again with two clicks");
    EXPECT((editor.undo() && !editor.document().get(made->measurement).placed()), "one undo step");
}

TEST_CASE(
    "an ease changes what formulas get from a measurement, and one undo takes it back; a name changed is changed wherever a formula uses it") {
    const auto body = limb(8);
    Document doc;
    doc.setAvatar(body);
    const SurfaceSpot spot = onItsSide(*body);
    const MeasurementId calf = doc.add(Measurement{.name = "calf", .lie = TapeLie::Level, .spots = {spot}, .length = 50.0});
    const Param half = doc.add(Parameter{.name = "half", .value = Expr(calf) / 2});
    const PanelId panel = doc.add(Panel{.name = "stocking"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = Expr(calf) / 2, .height = 10_cm});
    Editor editor(doc);
    const std::uint64_t shapes = editor.shapesVersion();

    REQUIRE(editor.run(EaseMeasurement{calf, -10.0, true}));
    EXPECT_NEAR((editor.shapes()[panel].length(rect.top())), (22.5), "ten per cent less, the formula gets 45 cm");
    EXPECT_NEAR((editor.shapes()[half]), (22.5), "and so does a parameter");
    EXPECT((editor.shapesVersion() > shapes && editor.document().get(calf).length == 50.0),
           "the outlines are worked out again; the length is what was measured");
    REQUIRE(editor.run(EaseMeasurement{calf, 4.0, false}));
    EXPECT_NEAR((editor.shapes()[panel].length(rect.top())), (27.0), "four centimetres more");
    EXPECT((editor.undo() && std::abs(editor.shapes()[panel].length(rect.top()) - 22.5) < 1e-9), "one undo takes it back");
    const auto all = editor.run(EaseMeasurement{calf, -100.0, true});
    EXPECT((!all && all.error().find("-100 %") != std::string::npos), "a share that takes all of the length is refused, with why");
    EXPECT((!editor.run(EaseMeasurement{calf, std::nan(""), false})), "and so is no number");

    REQUIRE(editor.run(RenameMeasurement{calf, "calf_girth"}));
    EXPECT((formatExpr(editor.document().get(half).value, editor.document()) == "calf_girth / 2"),
           "a formula that used it shows the new name");
    EXPECT((formatExpr(std::get<Rect>(editor.document().get(OpId(rect))).width, editor.document()) == "calf_girth / 2"), "in a layer too");
    EXPECT_NEAR((editor.shapes()[panel].length(rect.top())), (22.5), "and still has its value");
}
