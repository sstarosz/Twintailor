// Unit tests of Hips.cpp: what the tapes laid round the avatar say of its hips, and the hip line a new Pleats layer takes from them.

#include <cmath>
#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Limb.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Commands.h"
#include "twintailor/session/Editor.h"
#include "twintailor/session/Hips.h"
#include "twintailor/sim/Measure.h"

using namespace twintailor;
using namespace twintailor::session;

namespace {

// A body that is widest at 62 cm and narrower to 110 cm: hips below a waist, as a trunk is.
std::shared_ptr<const Avatar> trunk() {
    return std::make_shared<const Avatar>(Avatar{.name = "trunk.obj", .surface = tests::limb({0, 62, 0}, {0, 110, 0}, 15.3, 11.1, 64)});
}

// A spot on the side of the body at this height.
SurfaceSpot at(const Avatar& avatar, double height) {
    SurfaceSpot best{0, 1.0 / 3.0, 1.0 / 3.0};
    const Vec3 wanted{20, height, 0};
    for (std::uint32_t t = 1; t < avatar.surface.triangles.size(); ++t) {
        const SurfaceSpot here{t, 1.0 / 3.0, 1.0 / 3.0};
        if (length(*sim::placeOf(avatar.surface, here) - wanted) < length(*sim::placeOf(avatar.surface, best) - wanted)) best = here;
    }
    return best;
}

MeasurementId tape(Editor& editor, const Avatar& avatar, double height, TapeLie lie = TapeLie::Level) {
    const auto made = editor.run(AddMeasurement{.spots = {at(avatar, height)}, .lie = lie});
    REQUIRE(made.has_value());
    return made->measurement;
}

} // namespace

TEST_CASE("the hips are the widest level tape and the waist the narrowest one above it; no avatar or no tape says so")
{
    Document doc;
    EXPECT(!hipsMeasured(doc), "no avatar, no hips");
    const std::shared_ptr<const Avatar> body = trunk();
    doc.setAvatar(body);
    Editor editor(doc);
    EXPECT((!hipsMeasured(editor.document()) && inWords(hipsMeasured(editor.document())).starts_with("No hips are measured")), "an avatar with no tape says that, and what to do");

    const MeasurementId hips = tape(editor, *body, 64);
    const std::optional<Hips> alone = hipsMeasured(editor.document());
    REQUIRE(alone.has_value());
    EXPECT((std::abs(alone->girth - editor.document().get(hips).length) < 1e-9 && !alone->below && !alone->waist), "one tape is the hips, with no waist above");
    EXPECT(inWords(alone).find("No waist is measured") != std::string::npos, "and the words say the share is a guess");

    const MeasurementId waist = tape(editor, *body, 82);
    tape(editor, *body, 100, TapeLie::Across);  // narrower still, but not level round the body: not the waist
    tape(editor, *body, 66);  // 2 cm above the hips: too near to be a waist
    const std::optional<Hips> both = hipsMeasured(editor.document());
    REQUIRE(both.has_value());
    EXPECT((both->girth > *both->waist && std::abs(*both->waist - editor.document().get(waist).length) < 1e-9), "the waist is the narrowest level tape 8 to 40 cm above the hips");
    EXPECT_NEAR((*both->below), (18.0), "18 cm below the waist");
    EXPECT(inWords(both).find("18 cm below the waist") != std::string::npos, "and the words say so");

    EXPECT(editor.run(EaseMeasurement{hips, 2.0, false}).has_value(), "room is left for the garment");
    EXPECT_NEAR((hipsMeasured(editor.document())->girth), (editor.document().get(hips).length + 2.0), "the hips are as eased");
}

TEST_CASE("a new Pleats layer takes its hip line from the tapes round the avatar: how far below, and the share of the hips this edge has of the waist")
{
    // The skirt's front: 33 cm at the waist, 45 cm long; 8 knife pleats, as without hips.
    const std::shared_ptr<const Avatar> body = trunk();
    Document doc;
    doc.setAvatar(body);
    const PanelId panel = doc.add(Panel{.name = "skirt front"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 33_cm, .height = 45_cm});
    Editor editor(doc);

    const auto guessed = editor.run(AddPleats{panel, rect.top()});
    REQUIRE(guessed.has_value());
    const Pleats& guess = editor.document().get(guessed->pleats);
    EXPECT((asNumber(guess.hipDown) == 18.0 && asNumber(guess.hipWidth) == 49.0), "with no tape: 18 cm down, where the pleats are half as deep as at the edge: 33 cm and 8 x 2 cm");
    EXPECT((editor.shapes()[panel].pleats.size() == 8 && !editor.shapes().failed(OpId(guessed->pleats))), "and they work");
    REQUIRE(editor.undo());

    const MeasurementId hips = tape(editor, *body, 64);
    const MeasurementId waist = tape(editor, *body, 82);
    const double hipsRound = editor.document().get(hips).length, waistRound = editor.document().get(waist).length;
    const auto fitted = editor.run(AddPleats{panel, rect.top()});
    REQUIRE(fitted.has_value());
    const Pleats& pleats = editor.document().get(fitted->pleats);
    EXPECT_NEAR((*asNumber(pleats.hipDown)), (18.0), "18 cm below the edge, as the waist tape is above the hips");
    EXPECT_NEAR((*asNumber(pleats.hipWidth)), (std::round(hipsRound * 33.0 / waistRound * 10.0) / 10.0), "this edge's share of the hips: as much of them as it is of the waist");
    EXPECT((!editor.shapes().failed(OpId(fitted->pleats)) && asNumber(pleats.depth) >= 2.0), "the pleats are deep enough to reach it");
    const double hipDepth = (editor.shapes()[panel].pleats[0].hipEnd - editor.shapes()[panel].pleats[0].hipStart).x / 2.0;
    EXPECT(std::abs(hipDepth) >= 1.0 - 1e-9, "at the hip line each still hides at least 1 cm");
}

TEST_CASE("the hip line of new pleats stays within a short panel")
{
    Document doc;
    const PanelId panel = doc.add(Panel{.name = "yoke"});
    const OpRef<Rect> rect = doc.add(panel, Rect{.width = 33_cm, .height = 10_cm});
    Editor editor(doc);
    const auto added = editor.run(AddPleats{panel, rect.top()});
    REQUIRE(added.has_value());
    EXPECT_NEAR((*asNumber(editor.document().get(added->pleats).hipDown)), (4.5), "10 cm long: the hip line is 45 % of it down, not 18 cm, which is past the hem");
}
