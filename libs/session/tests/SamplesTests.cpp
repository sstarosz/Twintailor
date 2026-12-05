// Unit tests of Samples.cpp: what every sample holds, so that it can be worked on.

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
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
    REQUIRE(panels.size() == 4);  // the waistband, the front, the back and the red pleat
    const auto widthOf = [&](const Result& shapes, PanelId panel) {
        const std::optional<Bounds> box = bounds(shapes[panel]);
        return box ? box->max.x - box->min.x : 0.0;
    };
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT((std::abs(widthOf(shapes, panels[0]) - 72.0) < 1e-6), "the band is as long as the waist");
    EXPECT((std::abs(widthOf(shapes, panels[2]) - 108.0) < 1e-6 && shapes[panels[2]].pleats.size() == 12), "the back is 36 cm and 12 pleats of 2 x 3 cm");
    EXPECT((std::abs(widthOf(shapes, panels[1]) + widthOf(shapes, panels[3]) - 108.0) < 1e-6 && shapes[panels[1]].pleats.size() == 11 &&
            shapes[panels[3]].pleats.size() == 1),
           "the front and the red pleat are as much: 11 pleats and one");
    for (const PanelId panel : {panels[1], panels[2], panels[3]}) {
        const Pleat& pleat = shapes[panel].pleats.front();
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

// #320, #228
TEST_CASE("the pleated skirt sample's red pleat is a panel of its own, its seams hidden behind folds: each panel's last pleat comes out at its left side, sewn to the next one's face")
{
    const Document doc = session::samples()[10].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 4);
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const Pattern& red = shapes[panels[3]];
    const Bounds box = bounds(red).value();
    EXPECT((std::abs(box.max.x - box.min.x - 9.0) < 1e-6), "the red pleat is 9 cm wide: a 3 cm face and its pleat's 6 cm of cloth");
    for (const PanelId panel : {panels[1], panels[2], panels[3]}) {
        const Pattern& pattern = shapes[panel];
        const PleatLines first = linesOf(pattern.pleats.front()), last = linesOf(pattern.pleats.back());
        const Bounds outline = bounds(pattern).value();
        EXPECT((std::abs(first.fold[0].x - (outline.max.x - 3.0)) < 1e-6), "a panel starts at its right side with a 3 cm face");
        EXPECT((std::abs(last.laidOn[0].x - outline.min.x) < 1e-6 && std::abs(last.laidOn[2].x - outline.min.x) < 1e-6),
               "and its last pleat's cloth comes out at its left side, from the top to the hem");
    }
    // Every side seam sews a side where a pleat's cloth comes out to one that starts with a face, the whole
    // of each; the band sews the three tops folded.
    std::size_t sides = 0;
    for (const SeamId seam : doc.seams()) {
        const SeamResult& sewn = shapes[seam];
        REQUIRE(sewn.sewn());
        if (sewn.partsB.size() == 1 && sewn.partsA.size() == 1 && sewn.partsA[0].edge.panel != panels[0]) {
            ++sides;
            EXPECT((std::abs(sewn.lengthA - sewn.lengthB) < 1e-6), "a side seam's two sides are as long");
        }
        if (sewn.partsA.size() == 1 && sewn.partsA[0].edge.panel == panels[0] && sewn.partsB.size() > 1)
            EXPECT((std::abs(sewn.lengthB - 72.0) < 1e-6), "the three tops, folded, are as long as the band");
    }
    EXPECT((sides == 3), "three side seams: front to red pleat, red pleat to back, back to front");
}

// How far under the top each side of a skirt half ends: the lowest point at its left and at its right.
struct Sides {
    double left = 0.0, right = 0.0;
};

static Sides sidesOf(const Pattern& pattern) {
    const Bounds box = bounds(pattern).value();
    Sides sides;
    for (const Edge& edge : pattern.edges)
        for (const Vec2 p : edgePoints(pattern, edge)) {
            if (std::abs(p.x - box.min.x) < 1e-6) sides.left = std::max(sides.left, box.max.y - p.y);
            if (std::abs(p.x - box.max.x) < 1e-6) sides.right = std::max(sides.right, box.max.y - p.y);
        }
    return sides;
}

static bool near(double a, double b) { return std::abs(a - b) < 1e-6; }

// #228
TEST_CASE("the pleated skirt sample's hem slants round the body after its pleats: 37.5 cm long at the wearer's right side and 42.5 cm at the left, trued across the pleats")
{
    Document doc = session::samples()[10].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 4);
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    // The front's left side and the back's right side are the wearer's right.
    const Sides front = sidesOf(shapes[panels[1]]), back = sidesOf(shapes[panels[2]]), red = sidesOf(shapes[panels[3]]);
    EXPECT((near(front.left, 37.5) && near(back.right, 37.5)), "the skirt is 37.5 cm long at the wearer's right side, on the front and on the back");
    EXPECT((near(front.right, 42.5) && near(back.left, 42.5)), "and 42.5 cm at the left, so the side seams fit");
    EXPECT((near(red.left, 42.5) && near(red.right, 42.5)), "the red pleat between them is as long");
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
TEST_CASE("the pleated skirt sample has a ribbon's two lines along its hem, 4 and 6 cm above it, trued across the pleats so that every layer of a pleat is marked where the ribbon goes over it")
{
    Document doc = session::samples()[10].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 4);
    const auto set = [&](const char* name, double value) {
        for (const Param parameter : doc.parameters())
            if (doc.get(parameter).name == name) doc.set(parameter, value);
    };
    // Each half's ribbon lines, lower and upper, after its rectangle, pleats, hem line and cut.
    const auto expectRibbon = [&](double lower, double upper, const std::string& when) {
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        for (const PanelId half : {panels[1], panels[2]}) {
            const Pattern& pattern = shapes[half];
            const std::vector<OpId> layers = doc.operations(half);
            REQUIRE(layers.size() == 6);
            const Sides hem = sidesOf(pattern);
            const double top = bounds(pattern).value().max.y;
            for (const auto& [layer, above] : {std::pair{layers[4], lower}, std::pair{layers[5], upper}}) {
                const InternalLine& line = pattern.line(OpRef<LineBetween>(layer).line());
                EXPECT((near(hem.left - (top - line.start.y), above) && near(hem.right - (top - line.end.y), above)),
                       "a ribbon line is " + std::to_string(above) + " cm above the hem at both sides" + when);
                REQUIRE(!line.flat.empty());
                // How high the flat line is where it meets one of a pleat's lines below the hip line.
                const auto heightAt = [&](double x) {
                    std::optional<double> y;
                    for (const Vec2 p : line.flat)
                        if (std::abs(p.x - x) < 1e-6) y = p.y;
                    return y;
                };
                for (const Pleat& pleat : pattern.pleats) {
                    const PleatLines lines = linesOf(pleat);
                    const std::optional<double> fold = heightAt(lines.fold[2].x), laidOn = heightAt(lines.laidOn[2].x);
                    EXPECT((fold && laidOn && near(*fold, *laidOn)), "it is trued: a pleat's fold and the line it is laid on are marked as high" + when);
                }
            }
        }
    };
    expectRibbon(4.0, 6.0, "");
    set("ribbon_height", 5.0);
    set("ribbon_width", 3.0);
    set("hem_slant", 4.0);
    expectRibbon(5.0, 8.0, ", with ribbon_height 5 cm, ribbon_width 3 cm and hem_slant 4 cm");
}
