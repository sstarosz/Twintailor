#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Fields.h"
#include "twintailor/core/Operations.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Samples.h"

using namespace twintailor;

TEST_CASE("every sample is whole: no problem in its layers, and every parameter and measurement has a name that a formula can use") {
    for (const session::Sample& sample : session::samples()) {
        const Document doc = sample.build();
        INFO(sample.name);
        EXPECT((evaluate(doc).ok()), "it has no problem");
        for (const Param parameter : doc.parameters()) {
            EXPECT((canBeTypedInFormulas(doc.get(parameter).name)),
                   "a parameter is named so that it can be typed in a formula: " + doc.get(parameter).name);
        }
        for (const MeasurementId measurement : doc.measurements()) {
            EXPECT((canBeTypedInFormulas(doc.get(measurement).name)),
                   "a measurement is named so that it can be typed in a formula: " + doc.get(measurement).name);
        }
    }
}

// #340
TEST_CASE("the garment samples call their layers for what they are for, and say it where a layer is used") {
    for (const session::Sample& sample : session::samples()) {
        const std::string name = sample.name;
        if (!name.contains("T-shirt") && !name.contains("Trousers") && !name.contains("Fitted shirt")) {
            continue;
        }
        INFO(name);
        const Document doc = sample.build();
        std::size_t named = 0;
        std::size_t all = 0;
        for (const PanelId panel : doc.panels()) {
            for (const OpId layer : doc.operations(panel)) {
                if (std::holds_alternative<Instance>(doc.get(layer))) {
                    continue;  // an instance is called by its source
                }
                ++all;
                if (!doc.name(layer).empty()) {
                    ++named;
                }
            }
        }
        EXPECT((named == all), "every layer drafted on its own has a name");
    }
    const auto body = std::ranges::find_if(session::samples(),
                                           [](const session::Sample& sample) { return std::string(sample.name).contains("T-shirt body"); });
    REQUIRE(body != session::samples().end());
    const Document shirt = body->build();
    const PanelId front = shirt.panels().front();
    bool armhole = false;
    for (const OpId layer : shirt.operations(front)) {
        armhole = armhole || layerName(layer, shirt).ends_with(". Armhole");
    }
    EXPECT(armhole, "the T-shirt's armhole is called so, by its place and its name");
}

namespace {

// Sets the parameter of that name, as one typed in the dock would.
void setParameter(Document& doc,
                  const std::string& name,
                  double value) {
    for (const Param parameter : doc.parameters()) {
        if (doc.get(parameter).name == name) {
            doc.set(parameter, value);
            return;
        }
    }
    FAIL("no parameter is named " + name);
}

// The layer at that place in a panel's list, under its own kind, so that its
// edges and corners can be named as the sample named them.
template <class Op>
OpRef<Op> layer(const Document& doc,
                PanelId panel,
                std::size_t at) {
    const std::vector<OpId> layers = doc.operations(panel);
    REQUIRE(at < layers.size());
    REQUIRE(std::holds_alternative<Op>(doc.get(layers[at])));
    return OpRef<Op>(layers[at]);
}

}  // namespace

TEST_CASE(
    "the waistband and skirt sample shares the waist: a wider waist widens both panels, the skirt gathered into the band, and the skirt keeps its length") {
    Document doc = session::samples()[0].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 2);
    const PanelId waistband = panels[0];
    const PanelId skirt = panels[1];
    const OpRef<Rect> band = layer<Rect>(doc, waistband, 0);
    const OpRef<Rect> skirtRect = layer<Rect>(doc, skirt, 0);

    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(shapes[waistband].length(band.top()), 70.0, "the waistband is as long as the waist");
    EXPECT_NEAR(shapes[waistband].length(band.left()), 4.0, "and 4 cm high");
    EXPECT_NEAR(shapes[skirt].length(skirtRect.top()), 70.0 * 1.6,
                "the skirt, a copy of the band, is as wide as the waist and its gathers");
    EXPECT_NEAR(shapes[skirt].length(skirtRect.left()), 60.0, "and as long as skirt_length");
    EXPECT((doc.seams().size() == 3), "the band and the skirt are each sewn shut, and the skirt to the band");
    for (const SeamId seam : doc.seams()) {
        EXPECT((shapes[seam].sewn()), "every seam is sewn");
    }

    setParameter(doc, "waist", 80_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(shapes[waistband].length(band.top()), 80.0, "with an 80 cm waist the waistband is 80 cm");
    EXPECT_NEAR(shapes[skirt].length(skirtRect.top()), 80.0 * 1.6,
                "and the skirt's top widens with it, since the copy still refers to the waist");
    EXPECT_NEAR(shapes[skirt].length(skirtRect.left()), 60.0, "the skirt stays 60 cm long");
}

TEST_CASE(
    "the circle skirt sample fits its waistband at every fullness: the radius changes, the two halves' waist edges stay as long as the band") {
    Document doc = session::samples()[1].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 3);
    const PanelId waistband = panels[0];
    const OpRef<Rect> band = layer<Rect>(doc, waistband, 0);
    const auto ring = [&](PanelId half) { return layer<RingSector>(doc, half, 0); };

    for (const double fullness : {1.0, 0.75, 0.5, 0.25}) {
        setParameter(doc, "fullness", fullness);
        const Result shapes = evaluate(doc);
        INFO("fullness " << fullness);
        REQUIRE(shapes.ok());
        for (const PanelId half : {panels[1], panels[2]}) {
            EXPECT_NEAR(shapes[half].length(ring(half).inner()), shapes[waistband].length(band.top()) / 2,
                        "each half's waist edge is half the waistband");
            EXPECT_NEAR(shapes[half].length(ring(half).startSide()), 60.0, "its side is as long as skirt_length");
            EXPECT_NEAR(shapes[half].edge(ring(half).inner()).arc->radius, 70.0 / (2 * std::numbers::pi * fullness),
                        "its inner radius is worked out from the waist and the fullness");
        }
        for (const SeamId seam : doc.seams()) {
            EXPECT((shapes[seam].sewn()), "every seam is sewn");
        }
    }

    setParameter(doc, "waist", 80_cm);
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(shapes[waistband].length(band.top()), 80.0, "with an 80 cm waist the waistband is 80 cm");
    EXPECT_NEAR(shapes[panels[2]].length(ring(panels[2]).inner()), 40.0, "and the skirt still fits it");
}

TEST_CASE(
    "the asymmetric hem sample is a cut that can be changed: too steep it runs out through the waist, at 25 degrees it slants the hem, and it follows the waist") {
    Document doc = session::samples()[2].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 1);
    const PanelId skirt = panels[0];
    const OpRef<Rect> rect = layer<Rect>(doc, skirt, 0);
    const OpRef<Cut> hem = layer<Cut>(doc, skirt, 2);
    const auto tan = [](double degrees) { return std::tan(degrees * std::numbers::pi / 180.0); };

    setParameter(doc, "hem_angle", 45_deg);
    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT((!shapes[skirt].contains(rect.right())), "at 45 degrees the cut is too deep: the right side is cut away");
    EXPECT_NEAR(shapes[skirt].length(rect.top()), 60.0, "and the cut runs out through the waist, leaving 60 of its 70 cm");
    EXPECT_NEAR(shapes[skirt].length(rect.left()), 60.0, "the long side stays");

    setParameter(doc, "hem_angle", 25_deg);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(shapes[skirt].length(rect.top()), 70.0, "at 25 degrees the rectangle is rebuilt and cut again: the waist is whole");
    EXPECT_NEAR(shapes[skirt].length(rect.left()), 60.0, "the long side is skirt_length");
    EXPECT_NEAR(shapes[skirt].length(rect.right()), 60.0 - 70.0 * tan(25.0), "the short side is shorter by how far the cut climbs");
    EXPECT_NEAR(shapes[skirt].length(hem.edge()), 70.0 / std::cos(25.0 * std::numbers::pi / 180.0), "the hem is the cut");
    EXPECT((!shapes[skirt].contains(rect.bottom())), "the rectangle's bottom edge is gone");

    setParameter(doc, "waist", 80_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(shapes[skirt].length(rect.top()), 80.0, "with an 80 cm waist the waist edge is 80 cm");
    EXPECT_NEAR(shapes[skirt].length(rect.right()), 60.0 - 80.0 * tan(25.0), "and the cut follows it");
}

TEST_CASE(
    "the mirrored sleeve sample is half a sleeve mirrored across its centre line, mirrored again for the other arm, and all four halves follow the bicep") {
    Document doc = session::samples()[3].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 2);
    const PanelId leftSleeve = panels[0];
    const PanelId rightSleeve = panels[1];
    const OpRef<Rect> half = layer<Rect>(doc, leftSleeve, 0);
    const OpRef<Bezier> cap = layer<Bezier>(doc, leftSleeve, 2);
    const OpRef<Mirror> fold = layer<Mirror>(doc, leftSleeve, 4);
    const OpRef<Instance> otherArm = layer<Instance>(doc, rightSleeve, 0);

    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const Pattern* left = &shapes[leftSleeve];
    const Pattern* right = &shapes[rightSleeve];
    EXPECT_NEAR(left->length(half.bottom()), 11.0, "the drawn half's hem is half the wrist");
    EXPECT_NEAR(left->length(fold.image(half.bottom())), 11.0, "and so is the mirrored half's");
    EXPECT_NEAR(left->length(fold.image(half.top())), left->length(half.top()), "the two halves of the cap are as long");
    EXPECT((left->length(half.top()) > std::hypot(15.0, 12.0)), "the cap is curved, longer than a straight line");
    EXPECT_NEAR(left->position(half.topLeft()).y, 72.0, "the crown is raised by cap_height");
    EXPECT_NEAR(left->edge(half.top()).cubic->control2.y, 72.0, "the cap arrives level at the crown, so the halves join smoothly");
    EXPECT((!left->contains(half.left())), "the centre line is no longer an edge");
    EXPECT_NEAR(left->length(fold.image(half.right())), std::hypot(4.0, 60.0), "the underarm seam narrows to the wrist");
    EXPECT((right->flipped), "the right sleeve is flipped");
    EXPECT_NEAR(right->length(half.bottom()), 11.0, "and has the same hem");
    EXPECT_NEAR(right->length(half.top()), left->length(half.top()), "and the same cap");
    EXPECT_NEAR(left->position(half.topRight()).x, 15.0, "the left sleeve's underarm is at +15 cm");
    EXPECT_NEAR(right->position(half.topRight()).x, -15.0, "the right sleeve's at -15 cm");

    setParameter(doc, "bicep", 36_cm);
    setParameter(doc, "cap_height", 14_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    left = &shapes[leftSleeve];
    right = &shapes[rightSleeve];
    EXPECT_NEAR(left->position(half.topRight()).x, 18.0, "with a 36 cm bicep the drawn half's underarm moves out to 18 cm");
    EXPECT_NEAR(left->position(fold.image(half.topRight())).x, -18.0, "the mirrored half's too");
    EXPECT_NEAR(right->position(half.topRight()).x, -18.0, "and the right sleeve's");
    EXPECT_NEAR(left->length(half.bottom()) + left->length(fold.image(half.bottom())), 22.0, "the hem still fits the wrist");
    EXPECT_NEAR(left->position(half.topLeft()).y, 74.0, "the crown follows cap_height");
    EXPECT_NEAR(left->edge(half.top()).cubic->control1.x, 18.0 - 9.0, "the cap's handles follow the bicep");
    EXPECT((!shapes.failed(OpId(cap))), "the free curve has no problem");
    EXPECT((!shapes.failed(OpId(otherArm))), "nor has the instance");
}

TEST_CASE(
    "the shared base sample keeps both fronts in step with one base, while the left front keeps its own slanted hem and lowered neck") {
    Document doc = session::samples()[4].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 3);
    const PanelId base = panels[0];
    const PanelId rightFront = panels[1];
    const PanelId leftFront = panels[2];
    const OpRef<Rect> body = layer<Rect>(doc, base, 0);
    const OpRef<Curve> scoop = layer<Curve>(doc, base, 1);
    const OpRef<Cut> hem = layer<Cut>(doc, leftFront, 2);
    const OpRef<AdjustPoint> neck = layer<AdjustPoint>(doc, leftFront, 3);
    const auto rise = [](double halfChest) { return halfChest * std::tan(15.0 * std::numbers::pi / 180.0); };

    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(shapes[leftFront].length(body.right()), shapes[rightFront].length(body.right()), "the armholes match");
    EXPECT((shapes[rightFront].length(body.right()) > 45.0), "the armhole is curved");
    EXPECT_NEAR(shapes[rightFront].length(body.bottom()), 25.0, "the right front's hem is half_chest");
    EXPECT_NEAR(shapes[rightFront].length(body.left()), 45.0, "its centre front is bodice_length");
    EXPECT((!shapes[rightFront].contains(hem.edge())), "the right front has no slanted hem");
    EXPECT((shapes[leftFront].contains(hem.edge())), "the left front has");
    EXPECT((!shapes[leftFront].contains(body.bottom())), "and no straight hem");
    EXPECT_NEAR(shapes[leftFront].length(body.left()), 45.0 - rise(25.0) - 3.0,
                "its centre front is shortened by the cut and the lowered neck");
    EXPECT_NEAR(shapes[leftFront].position(body.topLeft()).y, 42.0, "its neck corner is 3 cm lower");
    EXPECT_NEAR(shapes[rightFront].position(body.topLeft()).y, 45.0, "than the right front's");

    setParameter(doc, "armhole_depth", 4_cm);
    setParameter(doc, "half_chest", 30_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(shapes[leftFront].length(body.right()), shapes[rightFront].length(body.right()),
                "with the base changed the armholes still match");
    EXPECT_NEAR(shapes[rightFront].length(body.bottom()), 30.0, "the right front's hem follows half_chest");
    EXPECT((shapes[leftFront].length(body.top()) > 30.0), "the left front's shoulder is slanted by the lowered neck");
    EXPECT_NEAR(shapes[leftFront].length(body.left()), 45.0 - rise(30.0) - 3.0, "its cut and neck are applied again on top");
    EXPECT((shapes[leftFront].contains(hem.edge())), "it keeps its slanted hem");
    EXPECT((!shapes.failed(OpId(neck))), "the neck adjustment has no problem");
    EXPECT((!shapes.failed(OpId(scoop))), "nor has the armhole curve");
}

TEST_CASE(
    "the T-shirt body sample is shaped by added points, sewn at the sides and the shoulders, and a bigger chest widens it while the neck and the armholes keep their size") {
    Document doc = session::samples()[5].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 2);
    const PanelId front = panels[0];
    const PanelId back = panels[1];
    // Each half: its rectangle, the neck point, the underarm point, the shoulder, the armhole,
    // the neck's drop, the neckline, and the mirror.
    const OpRef<Rect> frontBody = layer<Rect>(doc, front, 0);
    const OpRef<Rect> backBody = layer<Rect>(doc, back, 0);
    const OpRef<AddPoint> neck = layer<AddPoint>(doc, front, 1);
    const OpRef<AddPoint> underarm = layer<AddPoint>(doc, front, 2);
    const OpRef<Mirror> backFold = layer<Mirror>(doc, back, 7);

    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const Pattern* f = &shapes[front];
    const Pattern* b = &shapes[back];
    EXPECT((f->vertices.size() == 10), "ten corners: six a half, two of them shared on the centre line");
    EXPECT_NEAR(f->position(neck.corner()).x, 8.0, "the neck point is neck_width from the centre");
    EXPECT_NEAR(f->position(underarm.corner()).y, 44.0, "the underarm is armhole_depth below the top");
    EXPECT_NEAR(f->position(frontBody.topRight()).x, 23.0, "the shoulder tip is moved 3 cm in");
    EXPECT_NEAR(f->position(frontBody.topRight()).y, 62.0, "and shoulder_drop down");
    EXPECT_NEAR(f->position(frontBody.topLeft()).y, 58.0, "the front neck is front_neck_drop deep at the centre");
    EXPECT_NEAR(b->position(backBody.topLeft()).y, 64.0, "the back neck back_neck_drop");
    EXPECT_NEAR(f->edge(neck.after(frontBody.top())).cubic->control2.y, 58.0, "the neckline arrives level at the centre");
    EXPECT((f->edge(underarm.after(frontBody.right())).arc.has_value()), "the armhole is curved");
    EXPECT_NEAR(f->length(frontBody.right()), b->length(backFold.image(backBody.right())), "the side seams match");
    EXPECT_NEAR(f->length(frontBody.top()), b->length(backFold.image(backBody.top())), "the shoulder seams match");
    EXPECT((shapes.seams.size() == 4), "four seams: two sides, two shoulders");

    setParameter(doc, "chest", 104_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    f = &shapes[front];
    b = &shapes[back];
    EXPECT_NEAR(f->position(frontBody.bottomRight()).x, 28.0, "with a 104 cm chest the half is 28 cm wide");
    EXPECT_NEAR(f->position(neck.corner()).x, 8.0, "the neck point stays");
    EXPECT_NEAR(f->position(underarm.corner()).y, 44.0, "the underarm stays as high");
    EXPECT_NEAR(f->position(frontBody.topRight()).x, 25.0, "the shoulder tip moves out");
    EXPECT_NEAR(f->length(frontBody.top()), b->length(backFold.image(backBody.top())), "the shoulder seams still match");
}

TEST_CASE(
    "the fitted shirt sample is taken in to the waist by its side seams and its darts, every dart sewn shut; each has numbers of its own, and a bigger bust widens it") {
    Document doc = session::samples()[11].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 8);
    const PanelId front = panels[0];
    const PanelId back = panels[1];
    const OpRef<Rect> frontBody = layer<Rect>(doc, front, 0);
    const OpRef<Rect> backBody = layer<Rect>(doc, back, 0);
    const OpRef<AddPoint> frontWaist = layer<AddPoint>(doc, front, 3);
    const OpRef<AddPoint> backWaist = layer<AddPoint>(doc, back, 3);
    const auto darts = [&](PanelId panel) {
        std::vector<OpRef<Dart>> found;
        for (const OpId op : doc.operations(panel)) {
            if (std::holds_alternative<Dart>(doc.get(op))) {
                found.emplace_back(op);
            }
        }
        return found;
    };
    REQUIRE((darts(front).size() == 2 && darts(back).size() == 1));
    const OpRef<Dart> frontWaistDart = darts(front)[0];
    const OpRef<Dart> backWaistDart = darts(back)[0];
    const auto wide = [](const Pattern& pattern, const OpRef<Dart>& dart) {
        return length(pattern.position(dart.end()) - pattern.position(dart.start()));
    };

    // The cloth round the waist when the darts are sewn: four halves, each less its waist dart.
    const auto roundTheWaist = [&](const Result& shapes) {
        return 2.0 * (shapes[front].position(frontWaist.corner()).x - wide(shapes[front], frontWaistDart) +
                      shapes[back].position(backWaist.corner()).x - wide(shapes[back], backWaistDart));
    };
    const auto allSewn = [](const Result& shapes) { return std::ranges::all_of(shapes.seams, &SeamResult::sewn); };
    // How much longer one side of the seams between the front and the back is than the other, for each side of the body.
    const auto sidesApart = [&](const Result& shapes) {
        double a = 0.0;
        double b = 0.0;
        for (const SeamResult& sewn : shapes.seams) {
            if (!sewn.partsA.empty() && !sewn.partsB.empty() && sewn.partsA.front().edge.panel == front &&
                sewn.partsB.front().edge.panel == back) {
                a += sewn.lengthA, b += sewn.lengthB;
            }
        }
        return std::abs(a - b) / 2.0;
    };

    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT(
        (shapes.seams.size() == 27 && allSewn(shapes)),
        "27 seams, all sewn: two sides in three parts each, two shoulders, the legs of six darts, ten of the sleeves and cuffs, and three of the collar");
    EXPECT_NEAR(shapes[front].position(frontWaist.corner()).x, 20.5,
                "the side seam is side_in further in at the waist than the bust is wide: 24 - 3.5 cm");
    EXPECT_NEAR(roundTheWaist(shapes), 60.4,
                "round the waist it is 60.4 cm: the bust and its ease, less the four side seams and the four waist darts");
    EXPECT_NEAR(shapes[front].position(frontBody.bottomRight()).x, 21.5, "the hem is a quarter of hem and the ease wide: 21.5 cm");
    EXPECT_NEAR(shapes[front].position(frontBody.topRight()).x, 17.0, "the shoulder's tip is half of shoulder_width from the centre");
    EXPECT_NEAR(shapes[front].position(frontWaistDart.foot()).x, 9.0,
                "the front's waist dart is front_dart_from_centre from the centre front");
    EXPECT_NEAR(shapes[back].position(backWaistDart.foot()).x, 8.0, "the back's is back_dart_from_centre from the centre back");
    EXPECT_NEAR(shapes[front].position(frontWaistDart.start()).y, 21.0, "its widest place is at the waist, waist_height over the hem");
    EXPECT_NEAR(shapes[back].position(backWaistDart.start()).y, 21.0, "the back's too");
    EXPECT_NEAR(wide(shapes[front], frontWaistDart), 2.5, "the front's is 2.5 cm wide");
    EXPECT_NEAR(wide(shapes[back], backWaistDart), 8.3, "the back's 8.3 cm");
    EXPECT_NEAR(shapes[front].position(frontBody.topRight()).y - shapes[back].position(backBody.topRight()).y, 7.5,
                "the front is longer than the back by its bust dart");
    EXPECT(
        (sidesApart(shapes) < 0.5),
        "so the side seams are the same length with the bust dart sewn, on either side to 5 mm, which the seam eases: the front's runs on a slant");
    EXPECT((shapes[front].vertices.size() > shapes[back].vertices.size()), "the bust darts are corners of the front only");

    setParameter(doc, "front_waist_dart", 4_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(wide(shapes[front], frontWaistDart), 4.0, "a front waist dart of 4 cm is 4 cm wide");
    EXPECT_NEAR(wide(shapes[back], backWaistDart), 8.3, "the back's stays as wide");
    EXPECT_NEAR(shapes[front].position(frontWaist.corner()).x, 20.5, "and the side seam where it was: only the dart is wider");
    EXPECT_NEAR(bounds(shapes[front])->max.x, 24.0, "the panel is as wide");
    setParameter(doc, "front_waist_dart", 2.5_cm);

    setParameter(doc, "bust", 96_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(shapes[front].position(frontWaist.corner()).x, 22.5,
                "with a 96 cm bust the half is 26 cm wide at the bust, and the side seam side_in further in at the waist");
    EXPECT_NEAR(shapes[front].position(frontBody.bottomRight()).x, 21.5, "the hem is as wide: it has a number of its own");
    EXPECT_NEAR(shapes[front].position(frontBody.topRight()).x, 17.0, "and the shoulders too");
    EXPECT((allSewn(shapes) && sidesApart(shapes) < 0.5), "every seam is sewn still, and the sides match");

    setParameter(doc, "bust_dart", 4_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(shapes[front].position(frontBody.topRight()).y - shapes[back].position(backBody.topRight()).y, 4.0,
                "a bust dart of 4 cm makes the front 4 cm longer");
    EXPECT((allSewn(shapes) && sidesApart(shapes) < 0.5), "and the sides match still");
}

namespace {

// How far the outline turns where one edge ends and the next begins, in degrees: the
// heading of the first's last piece against that of the second's first, each in pieces
// no further than 0.01 mm from the true curve.
double turnAt(const Pattern& pattern,
              const EdgeRef& before,
              const EdgeRef& after) {
    const std::vector<Vec2> first = edgePoints(pattern, pattern.edge(before), 0.001_cm);
    const std::vector<Vec2> second = edgePoints(pattern, pattern.edge(after), 0.001_cm);
    const auto heading = [](Vec2 from, Vec2 to) { return std::atan2(to.y - from.y, to.x - from.x); };
    const double turn = heading(second[0], second[1]) - heading(first[first.size() - 2], first.back());
    return std::abs(std::remainder(turn, 2.0 * std::numbers::pi)) * 180.0 / std::numbers::pi;
}

}  // namespace

TEST_CASE(
    "the trousers sample: a front and a back for each leg, the waist and the hem given lengths of their own, and a wider waist moves only the side") {
    Document doc = session::samples()[6].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 6);
    const PanelId front = panels[0];
    const PanelId back = panels[1];
    const PanelId leftFront = panels[2];
    const PanelId rightBand = panels[4];
    // The front's layers: its rectangle, the crotch point, the seat point where the crotch curve
    // begins, the hip point; the back's the same.
    const OpRef<Rect> frontBody = layer<Rect>(doc, front, 0);
    const OpRef<Rect> backBody = layer<Rect>(doc, back, 0);
    const OpRef<AddPoint> frontCrotch = layer<AddPoint>(doc, front, 1);
    const OpRef<AddPoint> frontSeat = layer<AddPoint>(doc, front, 2);
    const OpRef<AddPoint> frontHip = layer<AddPoint>(doc, front, 3);
    const OpRef<AddPoint> backCrotch = layer<AddPoint>(doc, back, 1);
    const OpRef<AddPoint> backSeat = layer<AddPoint>(doc, back, 2);
    const OpRef<AddPoint> backHip = layer<AddPoint>(doc, back, 3);
    // Its waist dart comes after the waist is given its length.
    const OpRef<Dart> frontDart = layer<Dart>(doc, front, 7);
    const OpRef<Dart> backDart = layer<Dart>(doc, back, 7);
    // The waist as sewn: the two parts of the waist edge, on either side of the dart.
    const auto sewnWaist = [](const Pattern& pattern, const OpRef<Rect>& body, const OpRef<Dart>& dart) {
        return pattern.length(body.top()) + pattern.length(dart.after(body.top()));
    };
    // The front has the side on its left and the inside of the leg on its right; the back the other way round.
    const EdgeRef frontUpperSide = frontBody.left();
    const EdgeRef frontLowerSide = frontHip.after(frontBody.left());
    const EdgeRef backUpperSide = backHip.after(backBody.right());
    const EdgeRef backLowerSide = backBody.right();
    const EdgeRef frontInseam = frontBody.right();
    const EdgeRef backInseam = backCrotch.after(backBody.left());
    const EdgeRef frontRise = frontCrotch.after(frontBody.right());

    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const Pattern* f = &shapes[front];
    const Pattern* b = &shapes[back];
    EXPECT_NEAR(sewnWaist(*f, frontBody, frontDart), 17.5, "the front's waist, its dart sewn, is a quarter of the waist");
    EXPECT_NEAR(sewnWaist(*b, backBody, backDart), 17.5, "the back's too");
    EXPECT_NEAR(f->position(frontDart.tip()).y, 84.0, "the front's dart is 8 cm deep");
    EXPECT_NEAR(b->position(backDart.tip()).y, 80.0, "the back's 12 cm, over the seat");
    const OpRef<RingSector> bandRing = layer<RingSector>(doc, rightBand, 0);
    EXPECT_NEAR(shapes[rightBand].length(bandRing.outer()), 35.0, "the waistband's bottom is half the waist");
    EXPECT_NEAR(shapes[rightBand].length(bandRing.inner()), 33.0,
                "and its top 2 cm shorter: it is cut curved, as the body narrows above the waist");
    EXPECT_NEAR(f->length(frontBody.bottom()), 17.0, "the front's hem is half the ankle");
    EXPECT_NEAR(b->length(backBody.bottom()), 17.0, "the back's too");
    EXPECT_NEAR(f->position(frontCrotch.corner()).x, 30.0, "the front's crotch point is moved front_crotch out");
    EXPECT_NEAR(f->position(frontCrotch.corner()).y, 64.0, "rise below the waist");
    EXPECT_NEAR(b->position(backCrotch.corner()).x, -12.0, "the back's back_crotch out");
    EXPECT_NEAR(b->position(backCrotch.corner()).y, 62.6, "and a little lower");
    EXPECT_NEAR(f->position(frontHip.corner()).y, 70.0, "the hip line is 22 cm below the waist");
    EXPECT_NEAR(f->position(frontSeat.corner()).x, 25.0,
                "the centre front is straight down to the hip line, where the crotch curve begins");
    EXPECT_NEAR(f->position(frontSeat.corner()).y, 70.0, "at the height of the hip point");
    EXPECT_NEAR(b->position(backSeat.corner()).x, 0.0, "the centre back too");
    EXPECT_NEAR(b->position(backSeat.corner()).y, 70.0, "at the same height");
    EXPECT((f->length(frontUpperSide) > std::hypot(4.5, 22.0) + 0.05), "the side above the hips is rounded");
    EXPECT((turnAt(*f, frontUpperSide, frontLowerSide) < 1.5), "with no corner at the hips: under 1.5 degrees");
    EXPECT_NEAR(f->length(frontUpperSide), b->length(backUpperSide), "the sides above the hips match");
    EXPECT_NEAR(f->length(frontLowerSide), b->length(backLowerSide), "the sides below the hips match");
    EXPECT((std::abs(f->length(frontInseam) - b->length(backInseam)) < 0.05), "the inseams are within 0.5 mm");
    EXPECT((f->edge(frontRise).arc.has_value()), "the crotch curve is an arc");
    EXPECT((shapes.seams.size() == 20),
           "twenty seams: on each leg three, the two darts and the band to the front and to the back; in front and behind "
           "the crotch and the centre above it; and the bands' ends");
    EXPECT_NEAR(sewnWaist(shapes[leftFront], frontBody, frontDart), 17.5, "the left front, a mirrored instance, has the same waist");
    EXPECT((shapes[leftFront].position(frontCrotch.corner()).x < shapes[leftFront].position(frontBody.topLeft()).x),
           "and its crotch on its left");

    setParameter(doc, "waist", 80_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    f = &shapes[front];
    b = &shapes[back];
    EXPECT_NEAR(sewnWaist(*f, frontBody, frontDart), 20.0, "with an 80 cm waist the front's waist widens");
    EXPECT_NEAR(f->position(frontBody.topRight()).x, 25.0, "the centre front stays");
    EXPECT_NEAR(f->length(frontBody.bottom()), 17.0, "the hem stays");
    EXPECT_NEAR(f->position(frontCrotch.corner()).x, 30.0, "the crotch point stays");
    EXPECT_NEAR(f->length(frontUpperSide), b->length(backUpperSide), "the sides above the hips still match");
    EXPECT_NEAR(sewnWaist(shapes[leftFront], frontBody, frontDart), 20.0, "the left leg follows");
    EXPECT_NEAR(shapes[rightBand].length(bandRing.outer()), 40.0, "and the band");
}

TEST_CASE("the stockings sample is measured on the avatar: its girths are eased, and its widths and heights come from the measurements") {
    const session::Sample& sample = session::samples()[9];
    const Document doc = sample.build();
    std::size_t eased = 0;
    for (const MeasurementId measurement : doc.measurements()) {
        const Measurement& tape = doc.get(measurement);
        EXPECT((tape.placed()), "each is placed on the avatar: " + tape.name);
        eased += static_cast<std::size_t>(tape.ease != 0.0 && tape.easeInPercent);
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
TEST_CASE(
    "the pleated skirt sample: each half is half the waist with its pleats folded, so 108 cm of cloth, fitted to 110 cm hips, and follows the waist") {
    Document doc = session::samples()[10].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 4);  // the waistband, the front, the back and the front's red piece
    const auto widthOf = [&](const Result& shapes, PanelId panel) {
        const std::optional<Bounds> box = bounds(shapes[panel]);
        return box ? box->max.x - box->min.x : 0.0;
    };
    const auto frontWidth = [&](const Result& shapes) { return widthOf(shapes, panels[1]) + widthOf(shapes, panels[3]); };
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT((std::abs(widthOf(shapes, panels[0]) - 72.0) < 1e-6), "the band is as long as the waist");
    EXPECT((std::abs(widthOf(shapes, panels[2]) - 108.0) < 1e-6 && std::abs(frontWidth(shapes) - 108.0) < 1e-6),
           "each half is 36 cm and 12 pleats of 2 x 3 cm, the front in two pieces");
    EXPECT((shapes[panels[2]].pleats.size() == 12), "with its 12 pleats");
    EXPECT((shapes[panels[1]].pleats.size() == 12 && shapes[panels[3]].pleats.size() == 12),
           "the front's pieces too, each with the lines on its side, so that they fold as the front would");
    // The red piece's seam: one straight line down the inner fold of the second pleat from the front's right side.
    const auto& red = std::get<Offcut>(doc.get(doc.operations(panels[3]).front()));
    const Edge& seamEdge = shapes[panels[3]].edge(red.of.edge());
    const Vec2 seamTop = shapes[panels[3]].vertices[seamEdge.start].position;
    const Vec2 seamHem = shapes[panels[3]].vertices[seamEdge.end].position;
    const PleatLines second = linesOf(shapes[panels[1]].pleats[1]);
    EXPECT((std::abs(seamTop.x - second.inner[0].x) < 1e-6 && std::abs(seamHem.x - second.inner[2].x) < 1e-6 &&
            std::abs(second.inner[0].x - second.inner[2].x) < 1e-6),
           "the red piece's seam runs straight down the inner fold of the second pleat from the side, hidden in the pleat");
    for (const SeamResult& seam : shapes.seams) {
        INFO(seam.problem);
        EXPECT((seam.sewn() && std::abs(seam.lengthA - seam.lengthB) < 1e-6), "every seam is sewn, its two sides as long: the splits' too");
    }
    const Pleat& pleat = shapes[panels[2]].pleats.front();
    EXPECT((std::abs(length(pleat.hipEnd - pleat.hipStart) - (108.0 - 55.0) / 12.0) < 1e-6 &&
            std::abs(pleat.start.y - pleat.hipStart.y - 14.0) < 1e-6),
           "14 cm down, at the hip line, each half is 55 cm wide: each pleat hides (108 - 55) / 12 cm there");
    setParameter(doc, "waist", 66_cm);
    const Result smaller = evaluate(doc);
    REQUIRE(smaller.ok());
    EXPECT((std::abs(widthOf(smaller, panels[0]) - 66.0) < 1e-6 && std::abs(widthOf(smaller, panels[2]) - 105.0) < 1e-6 &&
            std::abs(frontWidth(smaller) - 105.0) < 1e-6),
           "a 66 cm waist gives a 66 cm band and halves of 105 cm, the back following the front's formulas");
}

namespace {

// How far under the top each side of a skirt half ends: the lowest point at its left and at its right.
struct Sides {
    double left = 0.0, right = 0.0;
};

Sides sidesOf(const Pattern& pattern) {
    const Bounds box = bounds(pattern).value();
    Sides sides;
    for (const Edge& edge : pattern.edges) {
        for (const Vec2 p : edgePoints(pattern, edge)) {
            if (std::abs(p.x - box.min.x) < 1e-6) {
                sides.left = std::max(sides.left, box.max.y - p.y);
            }
            if (std::abs(p.x - box.max.x) < 1e-6) {
                sides.right = std::max(sides.right, box.max.y - p.y);
            }
        }
    }
    return sides;
}

bool near(double a,
          double b) {
    return std::abs(a - b) < 1e-6;
}

}  // namespace

// #228
// #322
TEST_CASE("the pleated skirt sample is navy with one pleat in red") {
    const Document doc = session::samples()[10].build();
    std::vector<std::string> red;
    for (const PanelId panel : doc.panels()) {
        if (doc.fabricOf(panel) != doc.fabrics().front()) {
            red.push_back(doc.get(panel).name);
        }
    }
    EXPECT((red == std::vector<std::string>{"red pleat"}), "one panel is not cut from the first fabric");
    EXPECT(doc.get(doc.fabrics().back()).front.red > 150, "it is cut from a red one");
}

TEST_CASE(
    "the flared pleated skirt sample: each half is a piece of a ring whose pleats fan out, half the waist folded, and a larger flare gives a longer hem from the same waist") {
    Document doc = session::samples()[12].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 3);  // the waistband, the front and the back
    const auto ringOf = [&](PanelId panel) { return OpRef<RingSector>(doc.operations(panel).front()); };
    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    for (const PanelId half : {panels[1], panels[2]}) {
        const Pattern& pattern = shapes[half];
        EXPECT((pattern.pleats.size() == 12), "a half has 12 pleats");
        EXPECT_NEAR((pattern.length(ringOf(half).inner())), (36.0 + 12 * 4.0), "36 cm of waist and 12 pleats 2 cm deep there");
        EXPECT((std::ranges::all_of(pattern.pleats, [](const Pleat& pleat) { return pleat.centre.has_value(); })),
               "and they fan out from the ring's centre");
    }
    for (const SeamId seam : doc.seams()) {
        EXPECT((shapes[seam].sewn()), "every seam is sewn");
    }
    const double radius = 36.0 / radians(60.0);
    const double hemAt60 = shapes[panels[1]].length(ringOf(panels[1]).outer());
    EXPECT_NEAR((hemAt60), (84.0 * (radius + 40.0) / radius),
                "the hem is longer than the waist as it is further from the centre: 181.7 cm of cloth");

    setParameter(doc, "flare", 90.0);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR((shapes[panels[1]].length(ringOf(panels[1]).inner())), (84.0), "with a flare of 90 degrees the waist is as it was");
    EXPECT((shapes[panels[1]].length(ringOf(panels[1]).outer()) > hemAt60 + 40.0), "and the hem much longer");

    EXPECT((shapes[panels[1]].pleats.front().pressed[0] == Fold{-145.0, 1.0, 0.0}),
           "as it opens its folds are pressed to 145 degrees all the way");
    setParameter(doc, "fold_opens", 60.0);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    for (const PanelId half : {panels[1], panels[2]}) {
        EXPECT((std::ranges::all_of(shapes[half].pleats,
                                    [](const Pleat& pleat) { return pleat.pressed[0].opens == 60.0 && pleat.pressed[1].opens == 60.0; })),
               "fold_opens opens every fold of both halves towards the hem");
    }
}

TEST_CASE(
    "the pleated skirt sample's hem slants round the body after its pleats: 37.5 cm long at the wearer's right side and 42.5 cm at the left, trued across the pleats") {
    Document doc = session::samples()[10].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 4);
    const Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    // The front's left side and the back's right side are the wearer's right; the front's right side is its
    // red piece's.
    const auto frontSides = [&](const Result& in) { return Sides{sidesOf(in[panels[1]]).left, sidesOf(in[panels[3]]).right}; };
    const Sides front = frontSides(shapes);
    const Sides back = sidesOf(shapes[panels[2]]);
    EXPECT((near(front.left, 37.5) && near(back.right, 37.5)),
           "the skirt is 37.5 cm long at the wearer's right side, on the front and on the back");
    EXPECT((near(front.right, 42.5) && near(back.left, 42.5)), "and 42.5 cm at the left, so the side seams fit");
    for (const PanelId half : {panels[1], panels[2], panels[3]}) {
        for (const Pleat& pleat : shapes[half].pleats) {
            EXPECT((std::abs(pleat.farStart.y - pleat.farEnd.y) < 1e-6),
                   "the hem is trued: each pleat's fold and the line it is laid on end together");
        }
    }

    setParameter(doc, "hem_slant", 4_cm);
    const Result steeper = evaluate(doc);
    REQUIRE(steeper.ok());
    const Sides frontSteeper = frontSides(steeper);
    const Sides backSteeper = sidesOf(steeper[panels[2]]);
    EXPECT(
        (near(frontSteeper.left, 36.0) && near(frontSteeper.right, 44.0) && near(backSteeper.right, 36.0) && near(backSteeper.left, 44.0)),
        "with hem_slant 4 cm the skirt is 36 cm at the right side and 44 cm at the left: both halves follow the one parameter");

    setParameter(doc, "hem_slant", 0_cm);
    const Result straight = evaluate(doc);
    REQUIRE(straight.ok());
    const Sides frontStraight = frontSides(straight);
    const Sides backStraight = sidesOf(straight[panels[2]]);
    EXPECT((near(frontStraight.left, 40.0) && near(frontStraight.right, 40.0) && near(backStraight.left, 40.0) &&
            near(backStraight.right, 40.0)),
           "with hem_slant 0 the hem is straight, 40 cm long all round");
}

// #228
TEST_CASE(
    "the pleated skirt sample has a ribbon's two lines along its hem, 4 and 6 cm above it, trued across the pleats so that every layer of a pleat is marked where the ribbon goes over it") {
    Document doc = session::samples()[10].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 4);
    // Each half's ribbon lines, lower and upper, after its rectangle, pleats, hem line and cut; the front's
    // are cut by its split, the line's start in the front and its end in the red piece.
    const auto expectRibbon = [&](double lower, double upper, const std::string& when) {
        const Result shapes = evaluate(doc);
        REQUIRE(shapes.ok());
        const std::vector<OpId> layers = doc.operations(panels[2]);
        REQUIRE(layers.size() == 6);
        for (const PanelId half : {panels[1], panels[2], panels[3]}) {
            const Pattern& pattern = shapes[half];
            const Sides hem = sidesOf(pattern);
            const double top = bounds(pattern).value().max.y;
            for (const auto& [layer, above] : {std::pair{layers[4], lower}, std::pair{layers[5], upper}}) {
                const std::vector<OpId> own = doc.operations(half == panels[2] ? panels[2] : panels[1]);
                const InternalLine& line = pattern.line(OpRef<LineBetween>(own[layer == layers[4] ? 4 : 5]).line());
                if (half != panels[3]) {
                    EXPECT((near(hem.left - (top - line.start.y), above)),
                           "a ribbon line is " + std::to_string(above) + " cm above the hem at the left side" + when);
                }
                if (half == panels[2] || half == panels[3]) {
                    EXPECT((near(hem.right - (top - line.end.y), above)), "and at the right" + when);
                }
                REQUIRE(!line.flat.empty());
                // How high the flat line is where it meets one of a pleat's lines below the hip line.
                const auto heightAt = [&](double x) {
                    std::optional<double> y;
                    for (const Vec2 p : line.flat) {
                        if (std::abs(p.x - x) < 1e-6) {
                            y = p.y;
                        }
                    }
                    return y;
                };
                for (const Pleat& pleat : pattern.pleats) {
                    const PleatLines lines = linesOf(pleat);
                    if (!lines.inPanel[0] || !lines.inPanel[2]) {
                        continue;  // a pleat a split goes through
                    }
                    const std::optional<double> fold = heightAt(lines.fold[2].x);
                    const std::optional<double> laidOn = heightAt(lines.laidOn[2].x);
                    EXPECT((fold && laidOn && near(*fold, *laidOn)),
                           "it is trued: a pleat's fold and the line it is laid on are marked as high" + when);
                }
            }
        }
    };
    expectRibbon(4.0, 6.0, "");
    setParameter(doc, "ribbon_height", 5.0);
    setParameter(doc, "ribbon_width", 3.0);
    setParameter(doc, "hem_slant", 4.0);
    expectRibbon(5.0, 8.0, ", with ribbon_height 5 cm, ribbon_width 3 cm and hem_slant 4 cm");
}

TEST_CASE(
    "the fitted shirt sample has long sleeves: each cap is as long as its two armholes and 1.5 cm of ease, the underarm seam closes the sleeve, and a cuff as long as the sleeve's hem is sewn round it") {
    Document doc = session::samples()[11].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 8);
    const PanelId front = panels[0];
    const PanelId back = panels[1];
    const PanelId leftSleeve = panels[2];
    const PanelId leftCuff = panels[3];
    const PanelId rightSleeve = panels[4];
    const PanelId rightCuff = panels[5];
    EXPECT((doc.get(leftSleeve).name == "left sleeve" && doc.get(leftCuff).name == "left cuff"), "the left sleeve and its cuff are drawn");
    REQUIRE((doc.instanceOf(rightSleeve) && doc.instanceOf(rightCuff)));
    EXPECT((doc.instanceOf(rightSleeve)->source == leftSleeve && doc.instanceOf(rightCuff)->source == leftCuff),
           "the right ones are instances of them");
    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const auto on = [](const std::vector<SewnPart>& side, PanelId panel) {
        return !side.empty() && std::ranges::all_of(side, [&](const SewnPart& part) { return part.edge.panel == panel; });
    };
    // The seams from one panel to another, and how long each side of them is in all.
    struct SewnSides {
        int seams = 0;
        double a = 0.0, b = 0.0;
    };
    const auto between = [&](const Result& in, PanelId a, PanelId b) {
        SewnSides found;
        for (const SeamResult& sewn : in.seams) {
            if (on(sewn.partsA, a) && on(sewn.partsB, b)) {
                ++found.seams, found.a += sewn.lengthA, found.b += sewn.lengthB;
            }
        }
        return found;
    };
    for (const PanelId sleeve : {leftSleeve, rightSleeve}) {
        const SewnSides toFront = between(shapes, front, sleeve);
        const SewnSides toBack = between(shapes, back, sleeve);
        REQUIRE((toFront.seams == 1 && toBack.seams == 1));
        EXPECT_NEAR(toFront.a, toBack.a, "the front's armhole and the back's are as long");
        EXPECT((std::abs(toFront.b + toBack.b - toFront.a - toBack.a - 1.5) < 0.1),
               "the cap is 1.5 cm longer than the two armholes, to 1 mm");
        EXPECT((between(shapes, sleeve, sleeve).seams == 1), "the underarm seam closes the sleeve");
    }
    for (const auto& [cuff, sleeve] : {std::pair{leftCuff, leftSleeve}, std::pair{rightCuff, rightSleeve}}) {
        const SewnSides round = between(shapes, cuff, sleeve);
        REQUIRE(round.seams == 1);
        EXPECT_NEAR(round.a, 21.0, "the cuff is wrist long: 21 cm");
        EXPECT_NEAR(round.b, 21.0, "and the sleeve's hem is as long");
        EXPECT((between(shapes, cuff, cuff).seams == 1), "the cuff is closed to a ring");
    }
    EXPECT_NEAR(bounds(shapes[leftSleeve])->max.y - bounds(shapes[leftSleeve])->min.y, 53.0,
                "the sleeve is sleeve_length under the arm and cap_height more at its middle: 53 cm");

    setParameter(doc, "wrist", 24_cm);
    setParameter(doc, "sleeve_length", 43_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(between(shapes, leftCuff, leftSleeve).b, 24.0, "a wider wrist widens the sleeve's hem with the cuff");
    EXPECT_NEAR(between(shapes, rightCuff, rightSleeve).b, 24.0, "on the right arm too");
    EXPECT_NEAR(bounds(shapes[rightSleeve])->max.y - bounds(shapes[rightSleeve])->min.y, 57.0,
                "and a longer sleeve is longer on both arms");
    EXPECT(std::ranges::all_of(shapes.seams, &SeamResult::sewn), "every seam is sewn still");
}

TEST_CASE(
    "the fitted shirt sample has a collar: a curved stand as long as the neckline, its top shorter, is sewn round the whole of it, a leaf as long is sewn to the stand's top and pressed down over it by the seam's fold, deeper at its points than at the back and curved so that its free edge is longer than its sewn one, the stand's two ends are sewn to each other at the centre front, and both are of finer cloth than the body") {
    Document doc = session::samples()[11].build();
    const std::vector<PanelId> panels = doc.panels();
    REQUIRE(panels.size() == 8);
    const PanelId front = panels[0];
    const PanelId back = panels[1];
    const PanelId stand = panels[6];
    const PanelId leaf = panels[7];
    EXPECT((doc.get(stand).name == "collar stand" && doc.get(leaf).name == "collar"), "the stand and the leaf are drawn");
    EXPECT((doc.get(stand).particleDistance == 1.0 && doc.get(leaf).particleDistance == 1.0),
           "both are of cloth with particles 1 cm apart");
    Result shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    const auto on = [](const std::vector<SewnPart>& side, PanelId panel) {
        return !side.empty() && std::ranges::all_of(side, [&](const SewnPart& part) { return part.edge.panel == panel; });
    };
    const auto roundTheNeck = [&](const Result& in) {
        return std::ranges::find_if(in.seams, [&](const SeamResult& sewn) {
            return on(sewn.partsA, stand) &&
                   std::ranges::any_of(sewn.partsB, [&](const SewnPart& part) { return part.edge.panel == front; }) &&
                   std::ranges::any_of(sewn.partsB, [&](const SewnPart& part) { return part.edge.panel == back; });
        });
    };
    const auto neck = roundTheNeck(shapes);
    REQUIRE(neck != shapes.seams.end());
    EXPECT((std::abs(neck->lengthA - neck->lengthB) < 0.15),
           "the stand is as long as the neckline it is sewn to: nothing is left over to crumple");
    EXPECT((std::abs(neck->lengthB - 38.84) < 0.05), "the neckline of the front and the back is 38.84 cm round");
    EXPECT(neck->sewn(), "the stand is sewn round the whole neckline");
    const auto turned =
        std::ranges::find_if(shapes.seams, [&](const SeamResult& sewn) { return on(sewn.partsA, stand) && on(sewn.partsB, leaf); });
    REQUIRE(turned != shapes.seams.end());
    EXPECT((neck->lengthA - turned->lengthA > 1.0 && neck->lengthA - turned->lengthA < 1.5),
           "the stand's top is a little more than 1 cm shorter than its neckline edge, as a neck is narrower higher up");
    EXPECT((turned->lengthB - turned->lengthA > 0.5 && turned->lengthB - turned->lengthA < 1.5),
           "and the leaf's edge sewn to it, curved, is a little longer and eased in");
    EXPECT((doc.get(turned->seam).fold == 95.0), "that seam folds the cloth 95 degrees: the leaf rolls down over the stand");
    const auto closed =
        std::ranges::find_if(shapes.seams, [&](const SeamResult& sewn) { return on(sewn.partsA, stand) && on(sewn.partsB, stand); });
    REQUIRE(closed != shapes.seams.end());
    EXPECT((closed->sewn() && std::abs(closed->lengthA - 3.0) < 0.1 && std::abs(closed->lengthB - closed->lengthA) < 1e-6),
           "the stand's two ends, each collar_stand long, are sewn to each other: the collar is closed at the centre front");
    EXPECT((std::abs(bounds(shapes[stand])->max.y - bounds(shapes[stand])->min.y - 5.0) < 0.05),
           "the stand is collar_stand high and rises collar_stand_curve to its ends: 3 + 2 cm");
    EXPECT_NEAR(shapes[leaf].position(layer<Rect>(doc, leaf, 0).topLeft()).y, 7.0, "the leaf is collar_point deep at its points: 7 cm");
    EXPECT_NEAR(shapes[leaf].position(layer<AddPoint>(doc, leaf, 1).corner()).y, 8.5,
                "and collar_leaf deep at the back, its middle, above the sewn edge that bows collar_curve up there: 4.5 + 4 cm");
    // The stand's top, from end to end: its ends lean in so that they are square to its curved edges.
    const auto topOfTheStand = [](double collar) { return collar - 2.0 * (3.0 * 2.0 * 4.0 / collar); };
    EXPECT_NEAR(bounds(shapes[leaf])->max.x - bounds(shapes[leaf])->min.x, topOfTheStand(38.5) + 5.6,
                "its free edge reaches 0.7 of collar_curve past the sewn one at each end: 42.9 cm from point to point");

    setParameter(doc, "collar", 42_cm);
    setParameter(doc, "collar_point", 9_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT((roundTheNeck(shapes)->lengthA > 42.0 && roundTheNeck(shapes)->lengthA < 42.5), "a longer collar lengthens the stand");
    EXPECT_NEAR(bounds(shapes[leaf])->max.x - bounds(shapes[leaf])->min.x, topOfTheStand(42.0) + 5.6, "and the leaf with it");
    EXPECT_NEAR(shapes[leaf].position(layer<Rect>(doc, leaf, 0).topLeft()).y, 9.0, "and longer points are longer");

    setParameter(doc, "collar_curve", 0_cm);
    shapes = evaluate(doc);
    REQUIRE(shapes.ok());
    EXPECT_NEAR(bounds(shapes[leaf])->max.x - bounds(shapes[leaf])->min.x, topOfTheStand(42.0),
                "with no curve the leaf is straight: as wide as the stand's top from point to point");
}

TEST_CASE(
    "the collar of the samples' shirts is cut from cloth many times stiffer than the shirt, as thick and of the same colour: a collar has interlining in it") {
    for (const std::string sampleName : {"12. Fitted shirt", "14. Fitted shirt and trousers", "15. School uniform"}) {
        const auto sample =
            std::ranges::find_if(session::samples(), [&](const session::Sample& candidate) { return candidate.name == sampleName; });
        REQUIRE(sample != session::samples().end());
        const Document doc = sample->build();
        const auto fabricOf = [&](const std::string& name) -> const Fabric& {
            for (const PanelId panel : doc.panels()) {
                if (doc.get(panel).name == name) {
                    return doc.get(doc.fabricOf(panel));
                }
            }
            throw std::runtime_error("no panel is named " + name);
        };
        const Fabric& shirt = fabricOf("front");
        for (const char* name : {"collar stand", "collar"}) {
            const Fabric& collar = fabricOf(name);
            EXPECT((collar.stiffnessWarp > 20.0 * shirt.stiffnessWarp && collar.stiffnessWeft > 20.0 * shirt.stiffnessWeft),
                   "it is many times stiffer both ways");
            EXPECT((collar.thickness == shirt.thickness && collar.front == shirt.front), "and looks as the shirt does");
        }
    }
}

TEST_CASE(
    "the school uniform sample is three garments of three fabrics, each of its own thickness: the fitted shirt, a flared pleated skirt with its band in two halves, and a cropped jacket whose sleeves are eased into its armholes") {
    const auto uniform = std::ranges::find_if(
        session::samples(), [](const session::Sample& sample) { return std::string(sample.name).contains("School uniform"); });
    REQUIRE(uniform != session::samples().end());
    Document doc = uniform->build();
    const auto named = [&](const std::string& name) {
        for (const PanelId panel : doc.panels()) {
            if (doc.get(panel).name == name) {
                return panel;
            }
        }
        throw std::runtime_error("no panel is named " + name);
    };
    const auto thickness = [&](const char* name) { return doc.get(doc.fabricOf(named(name))).thickness; };
    EXPECT((thickness("front") < thickness("skirt front") && thickness("skirt front") < thickness("jacket back")),
           "the shirt is the thinnest and the jacket the thickest");
    EXPECT((doc.fabricOf(named("jacket right sleeve")) == doc.fabricOf(named("jacket left sleeve"))),
           "a mirrored piece is cut from the same fabric");
    const auto eased = [&] {
        const Result shapes = evaluate(doc);
        std::size_t caps = 0;
        for (const SeamResult& seam : shapes.seams) {
            REQUIRE(seam.sewn());
            const std::string a = doc.get(seam.partsA.front().edge.panel).name;
            const std::string b = doc.get(seam.partsB.front().edge.panel).name;
            if (!a.starts_with("jacket") || a.contains("sleeve") || !b.contains("sleeve")) {
                continue;
            }
            ++caps;
            EXPECT((seam.lengthB > seam.lengthA && seam.lengthB < 1.1 * seam.lengthA),
                   "each half of a cap is a little longer than its armhole");
        }
        return caps;
    };
    EXPECT((eased() == 4), "both sleeves are sewn to a front and to the back");
    setParameter(doc, "jacket_bust", 104.0);
    EXPECT((evaluate(doc).ok()), "a wider jacket is still whole");
}
