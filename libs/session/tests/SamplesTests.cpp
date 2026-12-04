// Unit tests of Samples.cpp: what every sample holds, so that it can be worked on.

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
