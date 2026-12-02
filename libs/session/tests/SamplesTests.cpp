// Unit tests of Samples.cpp: what every sample holds, so that it can be worked on.

#include <string>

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
