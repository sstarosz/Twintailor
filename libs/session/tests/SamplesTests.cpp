// Unit tests of Samples.cpp: what every sample holds, so that it can be worked on.

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Samples.h"

using namespace twintailor;

TEST_CASE("every sample is whole: no problem in its layers, and every parameter and measurement has a name that a formula can use")
{
    for (const session::Sample& sample : session::samples()) {
        const Document doc = sample.build();
        INFO(sample.name);
        EXPECT((evaluate(doc).ok()), "it has no problem");
        for (const Param parameter : doc.parameters())
            EXPECT((canBeTypedInFormulas(doc.get(parameter).name)), "a parameter is named so that it can be typed in a formula: " + doc.get(parameter).name);
        for (const MeasurementId measurement : doc.measurements())
            EXPECT((canBeTypedInFormulas(doc.get(measurement).name)), "a measurement is named so that it can be typed in a formula: " + doc.get(measurement).name);
    }
}

TEST_CASE("the stockings sample is measured on the avatar: its girths are eased, and its widths and heights come from the measurements")
{
    const session::Sample& sample = session::samples()[9];
    const Document doc = sample.build();
    std::size_t eased = 0;
    for (const MeasurementId measurement : doc.measurements()) {
        const Measurement& tape = doc.get(measurement);
        EXPECT((tape.placed()), "each is placed on the avatar: " + tape.name);
        eased += tape.ease != 0.0 && tape.easeInPercent;
    }
    EXPECT((doc.measurements().size() == 7 && eased == 4), "four girths with an ease, and three distances along the skin");
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const PanelId right = doc.panels().front();
    const std::optional<Bounds> box = bounds(shapes[right]);
    REQUIRE(box.has_value());
    EXPECT((std::abs(box->max.y - box->min.y - 52.0) < 1e-6), "it is as tall as the way along the skin from the ankle to the thigh");
    EXPECT((std::abs(box->max.x - box->min.x - 47.5 * 0.97) < 1e-6), "and as wide at the top as the thigh with its ease");
}

// #232
TEST_CASE("the pleated skirt sample: each half is half the waist with its pleats folded, so 108 cm of cloth, fitted to 110 cm hips, and follows the waist")
{
    Document doc = session::samples()[10].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 3);  // the waistband, the front and the back
    const auto widthOf = [&](const Result& shapes, PanelId panel) {
        const std::optional<Bounds> box = bounds(shapes[panel]);
        return box ? box->max.x - box->min.x : 0.0;
    };
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT((std::abs(widthOf(shapes, panels[0]) - 72.0) < 1e-6), "the band is as long as the waist");
    for (const PanelId half : {panels[1], panels[2]}) {
        EXPECT((std::abs(widthOf(shapes, half) - 108.0) < 1e-6), "each half is 36 cm and 12 pleats of 2 x 3 cm");
        EXPECT((shapes[half].pleats.size() == 12), "with its 12 pleats");
        const Pleat& pleat = shapes[half].pleats.front();
        EXPECT((std::abs(length(pleat.hipEnd - pleat.hipStart) - (108.0 - 55.0) / 12.0) < 1e-6 && std::abs(pleat.start.y - pleat.hipStart.y - 14.0) < 1e-6),
               "14 cm down, at the hip line, each half is 55 cm wide: each pleat hides (108 - 55) / 12 cm there");
    }
    for (const Param parameter : doc.parameters())
        if (doc.get(parameter).name == "waist") doc.set(parameter, 66_cm);
    const Result smaller = evaluate(doc);
    REQUIRE(smaller.ok());
    EXPECT((std::abs(widthOf(smaller, panels[0]) - 66.0) < 1e-6 && std::abs(widthOf(smaller, panels[2]) - 105.0) < 1e-6),
           "a 66 cm waist gives a 66 cm band and halves of 105 cm, the back following the front's formulas");
}

// #228
TEST_CASE("the pleated skirt sample's hem slants round the body after its pleats: 37.5 cm long at the wearer's right side and 42.5 cm at the left, trued across the pleats")
{
    Document doc = session::samples()[10].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 3);
    // How far under the top each side of a half ends: the lowest point at its left and at its right.
    struct Sides {
        double left = 0.0, right = 0.0;
    };
    const auto sidesOf = [&](const Pattern& pattern) {
        const Bounds box = bounds(pattern).value();
        Sides sides;
        for (const Edge& edge : pattern.edges)
            for (const Vec2 p : edgePoints(pattern, edge)) {
                if (std::abs(p.x - box.min.x) < 1e-6) sides.left = std::max(sides.left, box.max.y - p.y);
                if (std::abs(p.x - box.max.x) < 1e-6) sides.right = std::max(sides.right, box.max.y - p.y);
            }
        return sides;
    };
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-6; };
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    // The front's left side and the back's right side are the wearer's right.
    const Sides front = sidesOf(shapes[panels[1]]), back = sidesOf(shapes[panels[2]]);
    EXPECT((near(front.left, 37.5) && near(back.right, 37.5)), "the skirt is 37.5 cm long at the wearer's right side, on the front and on the back");
    EXPECT((near(front.right, 42.5) && near(back.left, 42.5)), "and 42.5 cm at the left, so the side seams fit");
    for (const PanelId half : {panels[1], panels[2]})
        for (const Pleat& pleat : shapes[half].pleats)
            EXPECT((std::abs(pleat.farStart.y - pleat.farEnd.y) < 1e-6), "the hem is trued: each pleat's fold and the line it is laid on end together");

    for (const Param parameter : doc.parameters())
        if (doc.get(parameter).name == "hem_slant") doc.set(parameter, 4_cm);
    const Result steeper = evaluate(doc);
    REQUIRE(steeper.ok());
    const Sides frontSteeper = sidesOf(steeper[panels[1]]), backSteeper = sidesOf(steeper[panels[2]]);
    EXPECT((near(frontSteeper.left, 36.0) && near(frontSteeper.right, 44.0) && near(backSteeper.right, 36.0) && near(backSteeper.left, 44.0)),
           "with hem_slant 4 cm the skirt is 36 cm at the right side and 44 cm at the left: both halves follow the one parameter");

    for (const Param parameter : doc.parameters())
        if (doc.get(parameter).name == "hem_slant") doc.set(parameter, 0_cm);
    const Result straight = evaluate(doc);
    REQUIRE(straight.ok());
    const Sides frontStraight = sidesOf(straight[panels[1]]), backStraight = sidesOf(straight[panels[2]]);
    EXPECT((near(frontStraight.left, 40.0) && near(frontStraight.right, 40.0) && near(backStraight.left, 40.0) && near(backStraight.right, 40.0)),
           "with hem_slant 0 the hem is straight, 40 cm long all round");
}

// #228
TEST_CASE("the pleated skirt sample has a zip where the band's ends meet: the top 18 cm of the side is a seam of its own, from the top to a notch on each side, whatever the skirt's length")
{
    Document doc = session::samples()[10].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 3);
    const PanelId front = panels[1], back = panels[2];
    const OpRef<Rect> frontRect(doc.operations(front)[0]), backRect(doc.operations(back)[0]);
    const OpRef<AddPoint> frontZip(doc.operations(front).back()), backZip(doc.operations(back).back());
    // The front's left side runs down from its top: its first piece is the zip's. The back's right side runs
    // up to its top: the zip's is the piece after its notch.
    const PanelEdge frontZipSide{front, frontRect.left()}, backZipSide{back, backZip.after(backRect.right())};
    const PanelEdge frontBelow{front, frontZip.after(frontRect.left())}, backBelow{back, backRect.right()};
    const auto seamOf = [&](const PanelEdge& side) {
        std::optional<SeamId> found;
        for (const SeamId id : doc.seams()) {
            const Seam& seam = doc.get(id);
            const auto on = [&](const SeamStretch& s) { return s.panel == side.panel && (s.from.edge == side.edge || s.to.edge == side.edge); };
            if (std::ranges::any_of(seam.a, on) || std::ranges::any_of(seam.b, on)) found = id;
        }
        return found;
    };
    const std::optional<SeamId> zipSeam = seamOf(frontZipSide), sideSeam = seamOf(frontBelow);
    REQUIRE((zipSeam && sideSeam));
    EXPECT((seamOf(backZipSide) == zipSeam && seamOf(backBelow) == sideSeam && zipSeam != sideSeam),
           "the zip sews the top of the front's side to the top of the back's, a seam apart from the side seam below the notches");
    EXPECT((doc.get(*zipSeam).on), "worn, the zip is closed: its seam is on");

    for (const double skirtLength : {40.0, 55.0}) {
        for (const Param parameter : doc.parameters())
            if (doc.get(parameter).name == "skirt_length") doc.set(parameter, skirtLength);
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        EXPECT((std::abs(shapes[front].length(frontZipSide.edge) - 18.0) < 1e-6 && std::abs(shapes[back].length(backZipSide.edge) - 18.0) < 1e-6),
               "the zip is 18 cm long on both sides, at a skirt length of " + std::to_string(skirtLength) + " cm");
        EXPECT((std::abs(shapes[front].length(frontBelow.edge) - shapes[back].length(backBelow.edge)) < 1e-6), "and the two sides sewn below it are as long");
    }
}
