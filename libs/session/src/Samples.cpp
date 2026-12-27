#include "twintailor/session/Samples.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Operations.h"
#include "twintailor/session/DrawingCommands.h"

namespace twintailor::session {

namespace {

// A layer called for what it is for, as a pattern maker says it ("Neck point"), not by its kind.
template <class Op>
OpRef<Op> named(Document& doc,
                OpRef<Op> layer,
                std::string name) {
    doc.rename(OpId(layer), std::move(name));
    return layer;
}

// A waistband and a rectangle skirt that share the waist: the skirt is a copy
// of the band whose height is skirt_length, and whose width still refers to
// the waist, so a wider waist widens both. It is cut wider by `gathers`, to go
// over the hips, and gathered into the band. Both close at the centre back.
Document waistbandAndSkirt() {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param skirtLength = doc.add(Parameter{.name = "skirt_length", .value = 60_cm});
    const Param gathers = doc.add(Parameter{.name = "gathers", .value = 1.6, .unit = Unit::None});

    const PanelId waistband = doc.add(Panel{.name = "waistband"});
    const OpRef<Rect> bandRect = doc.add(waistband, Rect{.width = waist, .height = 4_cm});

    const PanelCopy skirt = doc.copy(waistband, Panel{.name = "skirt"});
    const OpRef<Rect> skirtRect = skirt[bandRect];
    doc.set(skirtRect, &Rect::height, skirtLength);
    doc.set(skirtRect, &Rect::width, waist * gathers);

    doc.add(Seam::between({waistband, bandRect.left()}, {waistband, bandRect.right()}));
    doc.add(Seam::between({skirt, skirtRect.left()}, {skirt, skirtRect.right()}));
    doc.add(Seam::between({waistband, bandRect.bottom()}, {skirt, skirtRect.top()}));

    doc.arrange(waistband, Arrangement{.placed = true, .at = {0, 106, 70.0 / (2 * std::numbers::pi)}, .wrap = 350});
    doc.arrange(skirt, Arrangement{.placed = true, .at = {0, 73, 112.0 / (2 * std::numbers::pi)}, .wrap = 340});
    return doc;
}

// A circle skirt whose inner edge always fits the waistband: a ring sector is
// given its inner length, half the waist, and works out its radius; fullness is
// the part of a full circle that the front and the back sweep together. The two
// are sewn at the sides, and the waistband closes at the wearer's right.
Document circleSkirt() {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param skirtLength = doc.add(Parameter{.name = "skirt_length", .value = 60_cm});
    const Param fullness = doc.add(Parameter{.name = "fullness", .value = 0.5, .unit = Unit::None});

    const PanelId waistband = doc.add(Panel{.name = "waistband", .grain = 90.0});
    const OpRef<Rect> bandRect = doc.add(waistband, Rect{.width = waist, .height = 4_cm});

    const PanelId front = doc.add(Panel{.name = "skirt front"});
    const OpRef<RingSector> frontRing =
        doc.add(front, RingSector{.innerLength = waist / 2, .sweep = 180_deg * fullness, .depth = skirtLength});
    const PanelCopy back = doc.copy(front, Panel{.name = "skirt back"});
    const OpRef<RingSector> backRing = back[frontRing];

    doc.add(Seam::between({waistband, bandRect.left()}, {waistband, bandRect.right()}));
    doc.add(Seam::between({front, frontRing.endSide()}, {back, backRing.startSide()}));
    doc.add(Seam::between({back, backRing.endSide()}, {front, frontRing.startSide()}));
    doc.add(Seam{.a = {SeamStretch::whole({waistband, bandRect.bottom()})},
                 .b = {SeamStretch::whole({front, frontRing.inner()}, false), SeamStretch::whole({back, backRing.inner()}, false)}});

    // The band's middle at the wearer's left side, so that its ends meet over the right side seam.
    doc.arrange(waistband, Arrangement{.placed = true, .at = {70.0 / (2 * std::numbers::pi), 106, 0}, .turn = 90, .wrap = 350});
    // Each half a little less than half way round the body, as a cone: its waist's front under the band, as
    // far from the body's middle as a ring of the waist is, so that the body is inside.
    const double waistRadius = 35.0 / radians(179.0);
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 102.5, waistRadius}, .wrap = 179});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 102.5, -waistRadius}, .turn = 180, .wrap = 179});
    return doc;
}

// An asymmetric hem made by a cut that can be changed afterwards: a line from
// the bottom-left corner at hem_angle, and a cut along it that keeps the upper
// side. Nothing is destroyed: a new angle or waist rebuilds the rectangle and
// cuts it again. Too steep an angle (45 degrees) runs the cut out through the
// waist.
Document asymmetricHem() {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param skirtLength = doc.add(Parameter{.name = "skirt_length", .value = 60_cm});
    const Param hemAngle = doc.add(Parameter{.name = "hem_angle", .value = 25_deg, .unit = Unit::Angle});

    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect = doc.add(skirt, Rect{.width = waist, .height = skirtLength});
    const OpRef<Line> hemLine = doc.add(skirt, Line{.from = rect.bottomLeft(), .angle = hemAngle});
    doc.add(skirt, Cut{.along = hemLine.line(), .keep = Cut::Side::Left});
    return doc;
}

// A sleeve with a symmetry of its own, mirrored again for the other arm: half
// a sleeve with a raised crown, a free-curve cap and a hem narrowed to the
// wrist, mirrored across its centre line; the right sleeve is a mirrored
// instance of the whole left one, so one edit reaches all four halves.
Document mirroredSleeve() {
    Document doc;
    const Param bicep = doc.add(Parameter{.name = "bicep", .value = 30_cm});
    const Param sleeveLength = doc.add(Parameter{.name = "sleeve_length", .value = 60_cm});
    const Param capHeight = doc.add(Parameter{.name = "cap_height", .value = 12_cm});
    const Param wrist = doc.add(Parameter{.name = "wrist", .value = 22_cm});

    // Half a sleeve; its left edge is the centre line. The crown is raised on
    // the centre line, and the cap runs to it as one S-shaped curve that is
    // level at both ends, so the two halves join smoothly.
    const PanelId leftSleeve = doc.add(Panel{.name = "left sleeve"});
    const OpRef<Rect> half = doc.add(leftSleeve, Rect{.width = bicep / 2, .height = sleeveLength});
    doc.add(leftSleeve, AdjustPoint{.corner = half.topLeft(), .dx = 0_cm, .dy = capHeight});
    doc.add(leftSleeve, Bezier{.edge = half.top(), .startHandle = {-bicep / 4, 0_cm}, .endHandle = {bicep / 4, 0_cm}});
    doc.add(leftSleeve, AdjustPoint{.corner = half.bottomRight(), .dx = (wrist - bicep) / 2, .dy = 0_cm});  // narrow to the wrist
    doc.add(leftSleeve, Mirror{.across = half.left()});

    const PanelId rightSleeve = doc.add(Panel{.name = "right sleeve"});
    doc.add(rightSleeve, Instance{.source = leftSleeve, .mirrored = true});
    return doc;
}

// Two fronts that share a base and stay in step, while one gets changes of its
// own on top: the base is a construction panel, never cut from fabric; the
// right front is an instance of it, the left a mirrored instance with a
// slanted hem and a lowered neck corner. The base's names (body.left(), ...)
// name the instances' edges too.
Document sharedBase() {
    Document doc;
    const Param halfChest = doc.add(Parameter{.name = "half_chest", .value = 25_cm});
    const Param length = doc.add(Parameter{.name = "bodice_length", .value = 45_cm});
    const Param armhole = doc.add(Parameter{.name = "armhole_depth", .value = 2_cm});
    const Param hemAngle = doc.add(Parameter{.name = "left_hem_angle", .value = 15_deg, .unit = Unit::Angle});
    const Param neckDrop = doc.add(Parameter{.name = "left_neck_drop", .value = 3_cm});

    const PanelId base = doc.add(Panel{.name = "bodice base", .construction = true});
    const OpRef<Rect> body = doc.add(base, Rect{.width = halfChest, .height = length});
    doc.add(base, Curve{.edge = body.right(), .bulge = -armhole});

    const PanelId rightFront = doc.add(Panel{.name = "right front"});
    doc.add(rightFront, Instance{.source = base});

    const PanelId leftFront = doc.add(Panel{.name = "left front"});
    doc.add(leftFront, Instance{.source = base, .mirrored = true});
    const OpRef<Line> hemLine = doc.add(leftFront, Line{.from = body.bottomRight(), .angle = hemAngle});
    doc.add(leftFront, Cut{.along = hemLine.line(), .keep = Cut::Side::Left});
    doc.add(leftFront, AdjustPoint{.corner = body.topLeft(), .dx = 0_cm, .dy = -neckDrop});
    return doc;
}

// One panel of the T-shirt body, and what is needed to sew something to it.
struct BodyHalf {
    PanelId panel;
    OpRef<Rect> body;
    OpRef<Mirror> fold;
    EdgeRef armhole;  // the drawn half's; the other is fold.image(armhole)
};

// What other samples need of the T-shirt body: to give it sleeves, or to wear
// it with something else.
struct Shirt {
    Param ease, length;
    BodyHalf front, back;
};

// A T-shirt body, front and back, each a mirrored half shaped by adding
// points: a neck point on the top, an underarm point on the side. The top
// corner moved in and down makes the shoulder slope; the edge from the
// underarm up to it is the armhole, curved inwards; the centre dropped below
// the neck point makes the neckline, a free curve that arrives level at the
// centre so the two halves join smoothly. A bigger chest widens both panels;
// the neck and the armholes keep their size.
Shirt addTshirtBody(Document& doc) {
    const Param chest = doc.add(Parameter{.name = "chest", .value = 96_cm});
    const Param ease = doc.add(Parameter{.name = "ease", .value = 8_cm});
    const Param length = doc.add(Parameter{.name = "length", .value = 66_cm});
    const Param neckWidth = doc.add(Parameter{.name = "neck_width", .value = 8_cm});
    const Param frontNeckDrop = doc.add(Parameter{.name = "front_neck_drop", .value = 8_cm});
    const Param backNeckDrop = doc.add(Parameter{.name = "back_neck_drop", .value = 2_cm});
    const Param shoulderDrop = doc.add(Parameter{.name = "shoulder_drop", .value = 4_cm});
    const Param armholeDepth = doc.add(Parameter{.name = "armhole_depth", .value = 22_cm});
    const Expr quarter = (chest + ease) / 4;

    const auto half = [&](const char* name, Param neckDrop) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> body = named(doc, doc.add(panel, Rect{.width = quarter, .height = length}), "Quarter of the chest");
        // The top runs from the side to the centre; the side from the hem up.
        const OpRef<AddPoint> neck =
            named(doc, doc.add(panel, AddPoint{.at = {body.top(), (quarter - neckWidth) / quarter}}), "Neck point");
        const OpRef<AddPoint> underarm =
            named(doc, doc.add(panel, AddPoint{.at = {body.right(), (length - armholeDepth) / length}}), "Underarm point");
        named(doc, doc.add(panel, AdjustPoint{.corner = body.topRight(), .dx = -3_cm, .dy = -shoulderDrop}), "Shoulder slope");
        const EdgeRef armhole = underarm.after(body.right());
        named(doc, doc.add(panel, Curve{.edge = armhole, .bulge = -2_cm}), "Armhole");
        named(doc, doc.add(panel, AdjustPoint{.corner = body.topLeft(), .dx = 0_cm, .dy = -neckDrop}), "Neckline drop");
        named(doc,
              doc.add(panel,
                      Bezier{.edge = neck.after(body.top()), .startHandle = {0_cm, -neckDrop * 0.6}, .endHandle = {neckWidth / 2, 0_cm}}),
              "Neckline");
        return BodyHalf{.panel = panel,
                        .body = body,
                        .fold = named(doc, doc.add(panel, Mirror{.across = body.left()}), "Centre fold"),
                        .armhole = armhole};
    };
    const BodyHalf front = half("front", frontNeckDrop);
    const BodyHalf back = half("back", backNeckDrop);
    // The back is turned round in space: the front's drawn half meets the back's mirrored half.
    const auto sew = [&](const EdgeRef& a, const EdgeRef& b) { doc.add(Seam::between({front.panel, a}, {back.panel, b})); };
    sew(front.body.right(), back.fold.image(back.body.right()));
    sew(front.fold.image(front.body.right()), back.body.right());
    sew(front.body.top(), back.fold.image(back.body.top()));
    sew(front.fold.image(front.body.top()), back.body.top());
    doc.arrange(front.panel, Arrangement{.placed = true, .at = {0, 104, 14}, .wrap = 165});
    doc.arrange(back.panel, Arrangement{.placed = true, .at = {0, 104, -14}, .turn = 180, .wrap = 165});
    return Shirt{.ease = ease, .length = length, .front = front, .back = back};
}

Document tshirtBody() {
    Document doc;
    addTshirtBody(doc);
    return doc;
}

// Short sleeves for the T-shirt body. The left one is drawn as a half, as in
// the mirrored sleeve: its left edge is the centre line, and the cap rises to
// it. The right one is a mirrored instance. The cap is not measured from the
// armhole: the default sizes make the two about as long. Right and left are
// the wearer's: the left arm is at +x.
void addSleeves(Document& doc,
                const Shirt& shirt) {
    const Param bicep = doc.add(Parameter{.name = "bicep", .value = 32_cm});
    const Param length = doc.add(Parameter{.name = "sleeve_length", .value = 12_cm});  // under the arm
    const Param capHeight = doc.add(Parameter{.name = "cap_height", .value = 9_cm});
    const Param opening = doc.add(Parameter{.name = "sleeve_opening", .value = 29_cm});

    const PanelId left = doc.add(Panel{.name = "left sleeve"});
    const OpRef<Rect> half = named(doc, doc.add(left, Rect{.width = bicep / 2, .height = length}), "Half the bicep");
    named(doc, doc.add(left, AdjustPoint{.corner = half.topLeft(), .dx = 0_cm, .dy = capHeight}), "Cap height");
    named(doc, doc.add(left, Bezier{.edge = half.top(), .startHandle = {-bicep / 4, 0_cm}, .endHandle = {bicep / 4, 0_cm}}), "Sleeve cap");
    named(doc, doc.add(left, AdjustPoint{.corner = half.bottomRight(), .dx = (opening - bicep) / 2, .dy = 0_cm}), "Sleeve opening");
    const OpRef<Mirror> fold = named(doc, doc.add(left, Mirror{.across = half.left()}), "Centre fold");
    doc.add(Seam::between({left, half.right()}, {left, fold.image(half.right())}));  // under the arm

    const PanelId right = doc.add(Panel{.name = "right sleeve"});
    doc.add(right, Instance{.source = left, .mirrored = true});
    doc.sewAsSource(right);

    // The caps into the armholes. On both arms the half of the sleeve that
    // faces the front is the mirrored one.
    const BodyHalf& front = shirt.front;
    const BodyHalf& back = shirt.back;
    const auto sew = [&](const BodyHalf& to, const EdgeRef& armhole, PanelId sleeve, const EdgeRef& cap) {
        doc.add(Seam::between({to.panel, armhole}, {sleeve, cap}));
    };
    sew(front, front.armhole, left, fold.image(half.top()));
    sew(back, back.fold.image(back.armhole), left, half.top());
    sew(front, front.fold.image(front.armhole), right, fold.image(half.top()));
    sew(back, back.armhole, right, half.top());

    // Each sleeve bent most of the way round its upper arm, its centre line
    // outwards, leaning as the arm does.
    doc.arrange(left, Arrangement{.placed = true, .at = {25, 121, -4}, .turn = 90, .tilt = -21, .wrap = 300});
    doc.arrange(right, Arrangement{.placed = true, .at = {-25, 121, -4}, .turn = -90, .tilt = -21, .wrap = 300});
}

Document tshirt() {
    Document doc;
    const Shirt shirt = addTshirtBody(doc);
    addSleeves(doc, shirt);
    return doc;
}

// Trousers: a front and a back for the right leg, each a rectangle shaped by
// adding points, a crotch point on the inside edge moved out into the crotch,
// a seat point above it at the hip line, where the crotch curve begins, and a
// hip point on the side, with the waist and the hem given lengths of their own
// (Set length), which a rectangle's width cannot say. The centre is straight
// from the waist down to the seat point, so that round the hips the cloth is
// as wide as the hips and the ease, and no wider. A dart in each waist shapes
// it over the belly and the seat, and a waistband for each half of the waist
// is sewn on top. A wider waist moves only the side, the hips, the crotch and
// the hem stay. The left leg and the left waistband are mirrored instances,
// sewn as they are; the centre seams, each panel to its mirror image, are sewn
// by hand. Right and left are the wearer's: the
// right leg stands at -x, since the body faces +z.
void addTrousers(Document& doc) {
    const Param waist = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param hips = doc.add(Parameter{.name = "hips", .value = 94_cm});
    const Param ease = doc.add(Parameter{.name = "ease", .value = 6_cm});
    const Param length = doc.add(Parameter{.name = "length", .value = 92_cm});
    const Param rise = doc.add(Parameter{.name = "rise", .value = 28_cm});
    const Param ankle = doc.add(Parameter{.name = "ankle", .value = 34_cm});
    const Param frontCrotch = doc.add(Parameter{.name = "front_crotch", .value = 5_cm});
    const Param backCrotch = doc.add(Parameter{.name = "back_crotch", .value = 12_cm});
    const Param dart = doc.add(Parameter{.name = "dart", .value = 3_cm});
    const Param band = doc.add(Parameter{.name = "band", .value = 4_cm});
    const Expr quarter = (hips + ease) / 4;
    const Expr hipDepth = 22_cm;  // from the waist down to the hips

    struct Leg {
        PanelId panel;
        EdgeRef upperSide, lowerSide, inseam, rise,
            centre;                     // the side above and below the hip point; the crotch curve and the centre above it
        EdgeRef waist, waistAfterDart;  // the waist, from the centre to the side on the front, from the side to the centre on the back
    };
    // Each panel has a waist dart in the middle of its waist, deeper on the back, over the seat; the waist is
    // cut wider by the dart, so that sewn shut it is a quarter of the waist.
    const auto waistDart = [&](PanelId panel, const EdgeRef& waistEdge, const Expr& depth) {
        const OpRef<Dart> made =
            named(doc, doc.add(panel, Dart{.at = {waistEdge, 0.5}, .measured = AddPoint::Measured::Share, .width = dart, .height = depth}),
                  "Waist dart");
        doc.add(Seam::between({panel, made.firstLeg()}, {panel, made.secondLeg()}));
        return made;
    };
    // The side above the hips is a free curve: it leaves the hip point in one
    // line with the straight side below, so the outline has no corner there,
    // and heads for the waist from a third of the way up. An arc that met the
    // side below in one line would bow out twice as far, and stand off the body
    // as a bag over each hip. A wider waist brings the side in less.
    const Expr comesIn = quarter - waist / 4 - dart;    // how far the side comes in from the hips to the waist
    const Expr legNarrows = (quarter - ankle / 2) / 2;  // and from the hips to the hem
    const Expr up = hipDepth / 4;                       // the handle at the hips
    const Expr outward = legNarrows / (length - hipDepth) * up;
    // Seen from outside, the front has the side on its left and the inside of
    // the leg on its right, and the back the other way round. A rectangle's
    // right edge runs from the hem up, its left edge from the waist down.
    const Leg front = [&] {
        const PanelId panel = doc.add(Panel{.name = "right front"});
        const OpRef<Rect> body = named(doc, doc.add(panel, Rect{.width = quarter, .height = length}), "Quarter of the hips");
        const OpRef<AddPoint> crotch = named(doc, doc.add(panel, AddPoint{.at = {body.right(), (length - rise) / length}}), "Crotch point");
        const OpRef<AddPoint> seat =
            named(doc, doc.add(panel, AddPoint{.at = {crotch.after(body.right()), (rise - hipDepth) / rise}}), "Seat point");
        const OpRef<AddPoint> hip = named(doc, doc.add(panel, AddPoint{.at = {body.left(), hipDepth / length}}), "Hip point");
        named(doc, doc.add(panel, AdjustPoint{.corner = crotch.corner(), .dx = frontCrotch, .dy = 0_cm}), "Crotch extension");
        named(doc, doc.add(panel, Curve{.edge = crotch.after(body.right()), .bulge = -1.2_cm}), "Crotch curve");
        named(doc, doc.add(panel, SetLength{.edge = body.top(), .length = waist / 4 + dart, .keeping = SetLength::Keeping::Start}),
              "Waist");  // the centre front stays
        const OpRef<Dart> waistShaped = waistDart(panel, body.top(), 8_cm);
        named(doc, doc.add(panel, SetLength{.edge = body.bottom(), .length = ankle / 2}), "Hem");
        named(doc,
              doc.add(panel, Bezier{.edge = body.left(), .startHandle = {comesIn / -3, hipDepth / -3}, .endHandle = {outward * -1, up}}),
              "Side above the hips");
        return Leg{.panel = panel,
                   .upperSide = body.left(),
                   .lowerSide = hip.after(body.left()),
                   .inseam = body.right(),
                   .rise = crotch.after(body.right()),
                   .centre = seat.after(crotch.after(body.right())),
                   .waist = body.top(),
                   .waistAfterDart = waistShaped.after(body.top())};
    }();
    const Leg back = [&] {
        const PanelId panel = doc.add(Panel{.name = "right back"});
        const OpRef<Rect> body = named(doc, doc.add(panel, Rect{.width = quarter, .height = length}), "Quarter of the hips");
        const OpRef<AddPoint> crotch = named(doc, doc.add(panel, AddPoint{.at = {body.left(), rise / length}}), "Crotch point");
        const OpRef<AddPoint> seat = named(doc, doc.add(panel, AddPoint{.at = {body.left(), hipDepth / rise}}), "Seat point");
        const OpRef<AddPoint> hip = named(doc, doc.add(panel, AddPoint{.at = {body.right(), (length - hipDepth) / length}}), "Hip point");
        // A little lower than the front's, as patterns have it: the two inseams are then about as long.
        named(doc, doc.add(panel, AdjustPoint{.corner = crotch.corner(), .dx = -backCrotch, .dy = -1.4_cm}), "Crotch extension");
        named(doc, doc.add(panel, Curve{.edge = seat.after(body.left()), .bulge = -2_cm}), "Crotch curve");
        named(doc, doc.add(panel, SetLength{.edge = body.top(), .length = waist / 4 + dart, .keeping = SetLength::Keeping::End}),
              "Waist");  // the centre back stays
        const OpRef<Dart> waistShaped = waistDart(panel, body.top(), 12_cm);
        named(doc, doc.add(panel, SetLength{.edge = body.bottom(), .length = ankle / 2}), "Hem");
        named(doc,
              doc.add(panel,
                      Bezier{.edge = hip.after(body.right()), .startHandle = {outward, up}, .endHandle = {comesIn / 3, hipDepth / -3}}),
              "Side above the hips");
        return Leg{.panel = panel,
                   .upperSide = hip.after(body.right()),
                   .lowerSide = body.right(),
                   .inseam = crotch.after(body.left()),
                   .rise = seat.after(body.left()),
                   .centre = body.left(),
                   .waist = body.top(),
                   .waistAfterDart = waistShaped.after(body.top())};
    }();
    const auto sew = [&](PanelId a, const EdgeRef& edgeA, PanelId b, const EdgeRef& edgeB) {
        doc.add(Seam::between({a, edgeA}, {b, edgeB}));
    };
    sew(front.panel, front.upperSide, back.panel, back.upperSide);
    sew(front.panel, front.lowerSide, back.panel, back.lowerSide);
    sew(front.panel, front.inseam, back.panel, back.inseam);

    const PanelId leftFront = doc.add(Panel{.name = "left front"});
    doc.add(leftFront, Instance{.source = front.panel, .mirrored = true});
    const PanelId leftBack = doc.add(Panel{.name = "left back"});
    doc.add(leftBack, Instance{.source = back.panel, .mirrored = true});
    doc.sewAsSource(leftFront);
    doc.sewAsSource(leftBack);
    sew(front.panel, front.rise, leftFront, front.rise);      // the crotch, in front
    sew(front.panel, front.centre, leftFront, front.centre);  // the centre front
    sew(back.panel, back.rise, leftBack, back.rise);          // the crotch, behind
    sew(back.panel, back.centre, leftBack, back.centre);      // the centre back

    // A waistband for each half of the waist, from the centre front round the side to the centre back, cut
    // curved, a piece of a ring, so that its top is shorter than its bottom: the body is about 4 cm less round
    // at the band's top than at its bottom, and a straight band would stand off it there. It is sewn
    // to the front's waist and the back's on either side of their darts. Seen from outside, the band in
    // front has the centre front on its right, as the front has: its lower edge is sewn from there, its
    // first half to the front and its second to the back. Two seams, one to each panel, so that the left
    // band, a mirrored instance, is sewn to the left leg as the right band is to the right one.
    const PanelId rightBand = doc.add(Panel{.name = "right waistband", .grain = 90.0});
    const Expr narrowsBy = 4_cm;  // the band's top is so much shorter than its bottom, round the whole waist
    const OpRef<RingSector> bandRing = named(doc,
                                             doc.add(rightBand, RingSector{.innerLength = (waist - narrowsBy) / 2,
                                                                           .sweep = narrowsBy / 2 / band * (180.0 / std::numbers::pi),
                                                                           .depth = band}),
                                             "Half the waist");
    const auto bandFrom = [&](double from, double to) {
        return SeamStretch{rightBand, {bandRing.outer(), from}, {bandRing.outer(), to}, false};
    };
    doc.add(Seam{.a = {bandFrom(1.0, 0.5)},
                 .b = {SeamStretch::whole({front.panel, front.waist}), SeamStretch::whole({front.panel, front.waistAfterDart})}});
    doc.add(Seam{.a = {bandFrom(0.5, 0.0)},
                 .b = {SeamStretch::whole({back.panel, back.waist}), SeamStretch::whole({back.panel, back.waistAfterDart})}});
    const PanelId leftBand = doc.add(Panel{.name = "left waistband"});
    doc.add(leftBand, Instance{.source = rightBand, .mirrored = true});
    doc.sewAsSource(leftBand);
    sew(rightBand, bandRing.endSide(), leftBand, bandRing.endSide());      // the band's centre front
    sew(rightBand, bandRing.startSide(), leftBand, bandRing.startSide());  // and its centre back

    // Each panel bent most of the way round, the fronts before the body and the backs behind it, inside the arms.
    // As narrow and as near the middle as that, the hem closes round the ankle and not beside it.
    const auto stand = [&](PanelId panel, double x, double z, double turn) {
        doc.arrange(panel, Arrangement{.placed = true, .at = {x, 57, z}, .turn = turn, .wrap = 300});
    };
    stand(front.panel, -8, 22, 0);
    stand(back.panel, -8, -23, 180);
    stand(leftFront, 8, 22, 0);
    stand(leftBack, 8, -23, 180);
    // Each band bent half round the waist above its side, just over the trousers' waist.
    doc.arrange(rightBand, Arrangement{.placed = true, .at = {-12, 102.5, 1}, .turn = -90, .wrap = 180});
    doc.arrange(leftBand, Arrangement{.placed = true, .at = {12, 102.5, 1}, .turn = 90, .wrap = 180});
}

Document trousers() {
    Document doc;
    addTrousers(doc);
    return doc;
}

// The T-shirt body worn over the trousers. It is shorter than on its own, and
// stands further from the body than the trousers do, so they reach the body
// first and the shirt comes to lie on them.
Document tshirtAndTrousers() {
    Document doc;
    const Shirt shirt = addTshirtBody(doc);
    // Both garments have an "ease" and a "length": the shirt's say whose they are.
    doc.rename(shirt.ease, "shirt_ease");
    doc.rename(shirt.length, "shirt_length");
    doc.set(shirt.length, 52_cm);
    for (const PanelId panel : {shirt.front.panel, shirt.back.panel}) {
        Arrangement raised = doc.get(panel).arrangement;
        raised.at.y = 111;                         // the shoulders stay where they were: half of what was taken off
        raised.at.z = raised.at.z > 0 ? 36 : -37;  // well outside the trousers' fronts and backs
        raised.wrap = 140;
        doc.arrange(panel, raised);
        doc.setWearOrder(panel, 1);  // worn over the trousers
    }
    addTrousers(doc);
    return doc;
}

// The avatar's left leg (avatarV1.obj) measured with the tape: where it lay, kept with the length it gave.
// A stocking is tighter than the leg, so each girth has an ease of -3 %.
struct LegMeasurements {
    MeasurementId ankle, calf, knee, thigh, toCalf, toKnee, toThigh;
};
LegMeasurements measureTheLeg(Document& doc) {
    const auto spot = [](std::uint32_t triangle) { return SurfaceSpot{triangle, 1.0 / 3.0, 1.0 / 3.0}; };
    const auto girth = [&](const char* name, std::uint32_t triangle, double cm) {
        return doc.add(
            Measurement{.name = name, .lie = TapeLie::Level, .spots = {spot(triangle)}, .length = cm, .ease = -3.0, .easeInPercent = true});
    };
    const auto along = [&](const char* name, std::uint32_t from, std::uint32_t to, double cm) {
        return doc.add(Measurement{.name = name, .lie = TapeLie::Along, .spots = {spot(from), spot(to)}, .length = cm});
    };
    return {girth("ankle", 2896, 21.0),
            girth("calf", 2942, 36.2),
            girth("knee", 2957, 35.8),
            girth("thigh", 2991, 47.5),
            along("ankle_to_calf", 2896, 2942, 25.6),
            along("ankle_to_knee", 2896, 2957, 34.3),
            along("ankle_to_thigh", 2896, 2991, 52.0)};
}

// A thigh-high stocking for each leg: one panel as wide as the leg is round, bent most of the way round
// it. Its widths are the girths measured on the avatar with the tape (ankle at the hem, calf, knee, thigh
// at the top), each with an ease of -3 % so that the stocking is tighter than the leg, and its heights are
// measured along the skin (ankle to calf, knee, thigh). The width at the calf and at the knee is a line
// from one side to the other with a length (Set line length); the sides are arcs that follow the leg, out
// at the calf, in at the knee, out at the thigh. The two sides are sewn to each other, and the other leg is
// a mirrored instance. Measured again on another body (Place again), it fits that body. There is no foot:
// a foot cannot be put on yet (docs/known-limits.md).
void addStockings(Document& doc) {
    const LegMeasurements leg = measureTheLeg(doc);
    const PanelId right = doc.add(Panel{.name = "right stocking"});
    const OpRef<Rect> body = doc.add(right, Rect{.width = Expr(leg.thigh), .height = Expr(leg.toThigh)});
    doc.add(right, SetLength{.edge = body.bottom(), .length = Expr(leg.ankle)});
    // The right side runs from the hem up, the left from the top down. A point is added at the
    // greater distance first, so that the nearer one is placed on what is left of the edge.
    const Expr height = Expr(leg.toThigh);
    const OpRef<AddPoint> kneeRight = doc.add(right, AddPoint{.at = {body.right(), Expr(leg.toKnee) / height}});
    const OpRef<AddPoint> calfRight = doc.add(right, AddPoint{.at = {body.right(), Expr(leg.toCalf) / Expr(leg.toKnee)}});
    const OpRef<AddPoint> calfLeft = doc.add(right, AddPoint{.at = {body.left(), Expr(1.0) - Expr(leg.toCalf) / height}});
    const OpRef<AddPoint> kneeLeft =
        doc.add(right, AddPoint{.at = {body.left(), (Expr(1.0) - Expr(leg.toKnee) / height) / (Expr(1.0) - Expr(leg.toCalf) / height)}});
    const auto width = [&](const OpRef<AddPoint>& a, const OpRef<AddPoint>& b, const MeasurementId girth) {
        const OpRef<LineBetween> across = doc.add(right, LineBetween{.from = a.corner(), .to = b.corner()});
        doc.add(right, SetLineLength{.line = across.line(), .length = Expr(girth)});
    };
    width(kneeRight, kneeLeft, leg.knee);
    width(calfRight, calfLeft, leg.calf);
    // The sides follow the leg.
    const auto bend = [&](const EdgeRef& edge, double cm) { doc.add(right, Curve{.edge = edge, .bulge = Expr(cm)}); };
    bend(body.right(), 0.8);
    bend(calfRight.after(body.right()), -0.2);
    bend(kneeRight.after(body.right()), 0.4);
    bend(body.left(), 0.4);
    bend(kneeLeft.after(body.left()), -0.2);
    bend(calfLeft.after(body.left()), 0.8);

    // Hem to knee to top on the right; top to knee to hem on the left.
    const auto sew = [&](const EdgeRef& a, const EdgeRef& b) { doc.add(Seam::between({right, a}, {right, b})); };
    sew(body.right(), calfLeft.after(body.left()));
    sew(calfRight.after(body.right()), kneeLeft.after(body.left()));
    sew(kneeRight.after(body.right()), body.left());

    const PanelId left = doc.add(Panel{.name = "left stocking"});
    doc.add(left, Instance{.source = right, .mirrored = true});
    doc.sewAsSource(left);
    // Bent most of the way round each leg, the hem at the ankle. The wearer's right leg is at -x, since
    // the body faces +z. The leg leans forward above the knee, and the panel is straight: a compromise.
    doc.arrange(right, Arrangement{.placed = true, .at = {-10.4, 36, 5.0}, .tilt = 7, .wrap = 290});
    doc.arrange(left, Arrangement{.placed = true, .at = {10.4, 36, 5.0}, .tilt = 7, .wrap = 290});
}

Document stockings() {
    Document doc;
    doc.set(FabricId{}, Fabric{.name = "Cotton Single Jersey",
                               .thickness = 0.07,
                               .weight = 145.0,
                               .stiffnessWarp = 0.8,
                               .stiffnessWeft = 0.5,
                               .friction = 0.4,
                               .stretchWarp = 15.0,
                               .stretchWeft = 30.0,
                               .stretchBias = 6.0,
                               .damping = 50.0,
                               .front = {150, 158, 160}});
    addStockings(doc);
    return doc;
}

// A school skirt with knife pleats all round: a front and a back, each half the waist when its
// pleats are folded, 12 pleats 3 cm deep spread along its top, so 36 + 12 x 6 = 108 cm of cloth for
// the avatar's 72 cm waist. A hip line 14 cm down fits them to the hips, 110 cm round, about 10 cm
// more than the avatar's: there each half is 55 cm wide, each pleat about 2.2 cm deep, and so down to
// the hem. The hip line is higher than the hips are, and the ease generous: the pleats widen straight
// to it, and the avatar's belly and hips bulge out over a straight line from the waist to its widest. A
// waistband as long as the waist, closed at the wearer's right side, is sewn to both tops in one seam;
// it sews only the cloth that shows, the pleats folded at the seam. The halves are sewn to each other
// at the sides, the back a copy of the front with the same formulas. Its pleats are pressed all the
// way down.
//
// The hem slants round the body, as the uniform's: worn, the skirt is 40 cm long at the middle of the
// front and of the back, 37.5 cm at the wearer's right side and 42.5 cm at the left. Each half's hem is
// cut on a straight slant after the pleats, so it is trued. A ribbon 2 cm wide goes round 4 cm above the
// hem, as the uniform's: two lines on each half, along the hem, mark its edges. Drawn after the pleats,
// they are trued too, so that every layer of a pleat is marked where the ribbon goes over it.
//
// The front is red cloth at the wearer's left side, as the uniform's: from the side seam to the inner fold
// of pleat `red_pleat`, counted from that side. It is split along one straight line, from a point on the
// top down to the hem, so that the seam lies inside the pleat, where it does not show: a pleat's inner fold
// runs straight down, the hip line taking as much cloth from either side of it. The two pieces are sewn
// back together along the split and fold as the whole front did.
Document pleatedSkirt() {
    Document doc;
    const Param waist = doc.add(Parameter{.name = "waist", .value = 72_cm});
    const Param length = doc.add(Parameter{.name = "skirt_length", .value = 40_cm});
    const Param pleats = doc.add(Parameter{.name = "pleats", .value = 12, .unit = Unit::None});
    const Param depth = doc.add(Parameter{.name = "pleat_depth", .value = 3_cm});
    const Param hips = doc.add(Parameter{.name = "hips", .value = 110_cm});
    const Param hipLine = doc.add(Parameter{.name = "hip_line", .value = 14_cm});
    const Param stitchedDown = doc.add(Parameter{.name = "stitched_down", .value = 14_cm});
    const Param slant = doc.add(Parameter{.name = "hem_slant", .value = 2.5_cm});
    const Param ribbonHeight = doc.add(Parameter{.name = "ribbon_height", .value = 4_cm});
    const Param ribbonWidth = doc.add(Parameter{.name = "ribbon_width", .value = 2_cm});
    const Param redPleat = doc.add(Parameter{.name = "red_pleat", .value = 2, .unit = Unit::None});

    const PanelId band = doc.add(Panel{.name = "waistband", .grain = 90.0});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = waist, .height = 4_cm});
    const PanelId front = doc.add(Panel{.name = "skirt front"});
    const OpRef<Rect> frontRect = doc.add(front, Rect{.width = waist / 2, .height = length + slant});
    doc.add(front, Pleats{.edge = frontRect.top(),
                          .count = pleats,
                          .depth = depth,
                          .hipDown = hipLine,
                          .hipWidth = hips / 2,
                          .stitchedDown = stitchedDown,
                          .angle = 140_deg});
    // The hem from the front's left side, the wearer's right, twice the slant up, to its bottom right corner.
    const OpRef<LineBetween> frontHem = doc.add(front, LineBetween{.from = frontRect.bottomLeft(),
                                                                   .fromOffset = {0_cm, 2 * slant},
                                                                   .to = frontRect.bottomRight(),
                                                                   .toOffset = {0_cm, 0_cm}});
    doc.add(front, Cut{.along = frontHem.line(), .keep = Cut::Side::Left});
    // The ribbon's lower and upper edges, from side to side as far above the hem as each says: from the top,
    // the short side is length - slant long, the long one length + slant.
    const Expr lower = ribbonHeight;
    const Expr upper = ribbonHeight + ribbonWidth;
    const auto ribbonEdge = [&](const Expr& above) {
        return doc.add(front, LineBetween{.from = frontRect.topLeft(),
                                          .fromOffset = {0_cm, above - (length - slant)},
                                          .to = frontRect.topRight(),
                                          .toOffset = {0_cm, above - (length + slant)}});
    };
    const OpRef<LineBetween> frontLower = ribbonEdge(lower);
    const OpRef<LineBetween> frontUpper = ribbonEdge(upper);
    // The back's are the mirror of the front's: its right side is the wearer's right.
    const PanelCopy back = doc.copy(front, Panel{.name = "skirt back"});
    const OpRef<Rect> backRect = back[frontRect];
    doc.set(back[frontHem], &LineBetween::fromOffset, Offset{0_cm, 0_cm});
    doc.set(back[frontHem], &LineBetween::toOffset, Offset{0_cm, 2 * slant});
    for (const auto& [line, above] : {std::pair{frontLower, lower}, std::pair{frontUpper, upper}}) {
        doc.set(back[line], &LineBetween::fromOffset, Offset{0_cm, above - (length + slant)});
        doc.set(back[line], &LineBetween::toOffset, Offset{0_cm, above - (length - slant)});
    }

    // The red piece's seam: the top runs from the front's right side, the wearer's left, and every pleat takes
    // as much of it, so the inner fold of the pleat `red_pleat` from there is (red_pleat - 1/2) / pleats along it.
    // Straight down from there to the hem; the cut keeps the front's larger part, on the right of the line, and
    // the piece on its left goes to a panel of its own.
    const OpRef<AddPoint> seamTop = doc.add(front, AddPoint{.at = {frontRect.top(), (Expr(redPleat) - 0.5) / pleats}});
    const OpRef<Line> seam = doc.add(front, Line{.from = seamTop.corner(), .angle = 270_deg});
    const OpRef<Cut> redCut = doc.add(front, Cut{.along = seam.line(), .keep = Cut::Side::Right});
    const auto suiting = [](const char* name, FabricColour colour) {
        return Fabric{.name = name,
                      .thickness = 0.06,
                      .weight = 210.0,
                      .stiffnessWarp = 10.6,
                      .stiffnessWeft = 7.6,
                      .stretchWarp = 2.0,
                      .stretchWeft = 3.0,
                      .stretchBias = 4.0,
                      .damping = 20.0,
                      .front = colour};
    };
    doc.set(FabricId{}, suiting("Navy Wool Suiting", {32, 42, 78}));
    const PanelId red = doc.add(Panel{.name = "red pleat", .fabric = doc.add(suiting("Red Wool Suiting", {176, 28, 40}))});
    doc.add(red, Offcut{.of = redCut});

    doc.add(Seam::between({band, bandRect.left()}, {band, bandRect.right()}));
    doc.add(Seam::between({red, frontRect.right()}, {back, backRect.left()}));
    doc.add(Seam::between({back, backRect.right()}, {front, frontRect.left()}));
    // The split from the top down: the red piece, on the line's left, has the cut edge that way, the front the
    // other way.
    // It runs down the pleat's inner fold: there the seam folds the cloth as far as the pleats' own folds do.
    doc.add(Seam{.a = {SeamStretch::whole({red, redCut.edge()})}, .b = {SeamStretch::whole({front, redCut.edge()}, false)}, .fold = 140});
    // The band from its left end: the front's top, then its red piece's, then the back's, each walked from its
    // left end. The front's is the top past the seam's point; the red piece has the top before it.
    doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                 .b = {SeamStretch::whole({front, seamTop.after(frontRect.top())}, false),
                       SeamStretch::whole({red, frontRect.top()}, false), SeamStretch::whole({back, backRect.top()}, false)}});

    // The band round the waist, its middle at the wearer's left side, so that its ends meet at the right
    // side, over the side seam.
    const double bandRadius = 72.0 / (2 * std::numbers::pi);
    doc.arrange(band, Arrangement{.placed = true, .at = {bandRadius, 106, 0}, .turn = 90, .wrap = 350});
    // Below the hip line a half is 55 cm wide, its pleats pressed. The hips are wider from side to side
    // than a ring of 110 cm: each half starts bent less than half way round, 160 degrees about an axis
    // that far behind its front, so that the body is inside the skirt, and sewing closes the sides.
    const double hipRadius = 55.0 / (160.0 / 180.0 * std::numbers::pi);
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 80, -hipRadius}, .turn = 180, .wrap = 160});
    // The front's pieces each where it is on that ring, as far round as it is wide with its pleats folded:
    // a twelfth of the half from one pleat to the next, the red piece one and a half, from the side to the
    // middle of the second pleat, and the rest. The front's part of that pleat lies folded under the red
    // piece's face, a twelfth past where the front shows: it is laid as wide as that.
    const double room = 160.0 / 12.0;
    const auto onTheRing = [&](PanelId piece, double from, double to) {
        const double middle = (from + to) / 2.0;
        doc.arrange(piece, Arrangement{.placed = true,
                                       .at = {hipRadius * std::sin(radians(middle)), 80, hipRadius * std::cos(radians(middle))},
                                       .turn = middle,
                                       .wrap = to - from});
    };
    onTheRing(red, 80.0 - 1.5 * room, 80.0);
    onTheRing(front, -80.0, 80.0 - 0.5 * room);
    return doc;
}

// A pleated skirt that flares: a front and a back, each a piece of a ring with knife pleats on its inner
// edge, the waist. The pleats fan out along the ring's radii, so each is deeper at the hem than at the
// waist, and the skirt has more cloth the further down it goes: it falls in folds that open towards the hem.
// `flare` is how far round each half goes with its pleats folded: more is a wider hem. With 60 degrees a
// half is 36 cm at the waist and 78 cm at the hem folded, and its 12 pleats, 2 cm deep at the waist, are
// 4.3 cm deep at the hem. A waistband as long as the waist is sewn to both waists, which it sews as they
// are folded.
// The waistband is one piece, or a front and a back half of it: those can start outside of a shirt that is tucked in.
enum class Band : uint8_t { Whole, InHalves };
struct FlaredSkirt {
    std::vector<PanelId> bands;
    PanelId front, back;
    Param waist, length, flare, pleats;
};

FlaredSkirt addFlaredPleatedSkirt(Document& doc,
                                  Band made) {
    const Param waist = doc.add(Parameter{.name = "waist", .value = 72_cm});
    const Param length = doc.add(Parameter{.name = "skirt_length", .value = 40_cm});
    const Param flare = doc.add(Parameter{.name = "flare", .value = 60_deg, .unit = Unit::Angle});
    const Param pleats = doc.add(Parameter{.name = "pleats", .value = 12, .unit = Unit::None});
    const Param depth = doc.add(Parameter{.name = "pleat_depth", .value = 2_cm});
    const Param stitchedDown = doc.add(Parameter{.name = "stitched_down", .value = 0_cm});
    const Param foldOpens = doc.add(Parameter{.name = "fold_opens", .value = 0_deg, .unit = Unit::Angle});

    const bool whole = made == Band::Whole;
    const PanelId band = doc.add(Panel{.name = whole ? "waistband" : "front waistband", .grain = 90.0});
    const OpRef<Rect> bandRect = doc.add(band, Rect{.width = whole ? Expr(waist) : waist / 2, .height = 4_cm});
    const PanelId backBand = whole ? band : doc.add(Panel{.name = "back waistband", .grain = 90.0});
    const OpRef<Rect> backBandRect = whole ? bandRect : doc.add(backBand, Rect{.width = waist / 2, .height = 4_cm});
    const PanelId front = doc.add(Panel{.name = "skirt front"});
    const OpRef<RingSector> frontRing = doc.add(front, RingSector{.innerLength = waist / 2, .sweep = flare, .depth = length});
    doc.add(front, Pleats{.edge = frontRing.inner(),
                          .count = pleats,
                          .depth = depth,
                          .stitchedDown = stitchedDown,
                          .angle = 145_deg,
                          .opens = foldOpens});
    const PanelCopy back = doc.copy(front, Panel{.name = "skirt back"});
    const OpRef<RingSector> backRing = back[frontRing];

    doc.add(Seam::between({band, bandRect.left()}, {backBand, backBandRect.right()}));
    if (!whole) {
        doc.add(Seam::between({band, bandRect.right()}, {backBand, backBandRect.left()}));
    }
    doc.add(Seam::between({front, frontRing.endSide()}, {back, backRing.startSide()}));
    doc.add(Seam::between({back, backRing.endSide()}, {front, frontRing.startSide()}));
    if (whole) {
        doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})},
                     .b = {SeamStretch::whole({front, frontRing.inner()}, false), SeamStretch::whole({back, backRing.inner()}, false)}});
    } else {
        doc.add(Seam{.a = {SeamStretch::whole({band, bandRect.bottom()})}, .b = {SeamStretch::whole({front, frontRing.inner()}, false)}});
        doc.add(
            Seam{.a = {SeamStretch::whole({backBand, backBandRect.bottom()})}, .b = {SeamStretch::whole({back, backRing.inner()}, false)}});
    }

    const double bandRadius = 72.0 / (2 * std::numbers::pi);
    doc.arrange(band, Arrangement{.placed = true, .at = {bandRadius, 106, 0}, .turn = 90, .wrap = 350});
    // Each half a little less than half way round the body, as a cone: its waist's front under the band, as
    // far from the body's middle as a ring of the waist is, so that the body is inside.
    const double waistRadius = 36.0 / radians(160.0);
    doc.arrange(front, Arrangement{.placed = true, .at = {0, 102.5, waistRadius}, .turn = 0, .wrap = 160});
    doc.arrange(back, Arrangement{.placed = true, .at = {0, 102.5, -waistRadius}, .turn = 180, .wrap = 160});
    return FlaredSkirt{.bands = whole ? std::vector{band} : std::vector{band, backBand},
                       .front = front,
                       .back = back,
                       .waist = waist,
                       .length = length,
                       .flare = flare,
                       .pleats = pleats};
}

Document flaredPleatedSkirt() {
    Document doc;
    addFlaredPleatedSkirt(doc, Band::Whole);
    return doc;
}

// A fitted shirt with long sleeves, cuffs and a collar: a front and a back, each a mirrored half as the
// T-shirt body's, taken in to the waist three ways, as a shirt is. The side seam goes in at the waist by
// side_in and on to the hem; a waist dart inside each half, a diamond measured from the hem, takes
// more; and a bust dart from each side seam of the front shapes it over the bust. The front is longer than
// the back by what its bust dart takes, so that the side seams are the same length when the dart is sewn.
// Each of the three takes its own part and has its own numbers: a wider dart is only a wider dart, and the
// front's darts and the back's are set apart. The shoulders are as wide as the body's, so that the armhole
// lies round the arm where the sleeve is sewn in. A bigger bust widens both panels. Each sleeve's cap is
// 1.5 cm longer than the two armholes it is sewn into, which the seam eases in; that is so for the numbers
// the sample has, not by a formula. So is the collar's length to the neckline's: `collar` is a number of its
// own, and with it the stand's curved edge is as long as the neckline.
struct FittedShirt {
    PanelId front, back;
    Param ease, length, hem;
    FabricId collar;
};

FittedShirt addFittedShirt(Document& doc) {
    const Param bust = doc.add(Parameter{.name = "bust", .value = 88_cm});
    const Param hem = doc.add(Parameter{.name = "hem", .value = 78_cm});  // round the body where the hem lies, over the hips
    const Param ease = doc.add(Parameter{.name = "ease", .value = 8_cm});
    const Param length = doc.add(Parameter{.name = "length", .value = 52_cm});
    const Param waistHeight = doc.add(Parameter{.name = "waist_height", .value = 21_cm});  // over the hem
    const Param sideIn = doc.add(Parameter{.name = "side_in", .value = 3.5_cm});           // how far the side seam goes in at the waist
    const Param neckWidth = doc.add(Parameter{.name = "neck_width", .value = 7_cm});
    const Param frontNeckDrop = doc.add(Parameter{.name = "front_neck_drop", .value = 8_cm});
    const Param backNeckDrop = doc.add(Parameter{.name = "back_neck_drop", .value = 2_cm});
    const Param shoulderWidth = doc.add(Parameter{.name = "shoulder_width", .value = 34_cm});  // from one shoulder's tip to the other's
    const Param shoulderDrop = doc.add(Parameter{.name = "shoulder_drop", .value = 4_cm});
    const Param armholeDepth = doc.add(Parameter{.name = "armhole_depth", .value = 23.7_cm});
    // Each dart's width, and how far a waist dart is from the centre line.
    const Param frontWaistDart = doc.add(Parameter{.name = "front_waist_dart", .value = 2.5_cm});
    const Param frontDartPlace = doc.add(Parameter{.name = "front_dart_from_centre", .value = 9_cm});
    const Param backWaistDart = doc.add(Parameter{.name = "back_waist_dart", .value = 8.3_cm});
    const Param backDartPlace = doc.add(Parameter{.name = "back_dart_from_centre", .value = 8_cm});
    const Param bustDart = doc.add(Parameter{.name = "bust_dart", .value = 7.5_cm});
    const Expr quarter = (bust + ease) / 4;

    struct Half {
        PanelId panel;
        OpRef<Rect> body;
        OpRef<Mirror> fold;
        EdgeRef lowerSide, upperSide;  // from the hem to the waist, and from the waist to the underarm
        EdgeRef armhole;               // the drawn half's; the other is fold.image(armhole)
        EdgeRef neckline;              // the drawn half's, from the shoulder to the centre
    };
    // `longer` is what the half is longer than the shirt, between the waist and the underarm.
    const auto half = [&](const char* name, Param neckDrop, const Expr& longer) {
        const PanelId panel = doc.add(Panel{.name = name});
        const Expr height = length + longer;
        const OpRef<Rect> body = named(doc, doc.add(panel, Rect{.width = quarter, .height = height}), "Quarter of the bust");
        // The top runs from the side to the centre; the side from the hem up.
        const OpRef<AddPoint> neck =
            named(doc, doc.add(panel, AddPoint{.at = {body.top(), (quarter - neckWidth) / quarter}}), "Neck point");
        const OpRef<AddPoint> underarm =
            named(doc, doc.add(panel, AddPoint{.at = {body.right(), (height - armholeDepth) / height}}), "Underarm point");
        const OpRef<AddPoint> atWaist = named(
            doc, doc.add(panel, AddPoint{.at = {body.right(), waistHeight}, .measured = AddPoint::Measured::FromStart}), "Waist point");
        named(doc, doc.add(panel, AdjustPoint{.corner = atWaist.corner(), .dx = -sideIn, .dy = 0_cm}), "Waist shaping");
        named(doc, doc.add(panel, AdjustPoint{.corner = body.bottomRight(), .dx = (hem - bust) / 4, .dy = 0_cm}), "Hem width");
        named(doc, doc.add(panel, AdjustPoint{.corner = body.topRight(), .dx = -(quarter - shoulderWidth / 2), .dy = -shoulderDrop}),
              "Shoulder tip");
        const EdgeRef armhole = underarm.after(body.right());
        named(doc, doc.add(panel, Curve{.edge = armhole, .bulge = -3_cm}), "Armhole");
        named(doc, doc.add(panel, AdjustPoint{.corner = body.topLeft(), .dx = 0_cm, .dy = -neckDrop}), "Neckline drop");
        const EdgeRef neckline = neck.after(body.top());
        named(doc, doc.add(panel, Bezier{.edge = neckline, .startHandle = {0_cm, -neckDrop * 0.6}, .endHandle = {neckWidth / 2, 0_cm}}),
              "Neckline");
        return Half{.panel = panel,
                    .body = body,
                    .fold = named(doc, doc.add(panel, Mirror{.across = body.left()}), "Centre fold"),
                    .lowerSide = body.right(),
                    .upperSide = atWaist.after(body.right()),
                    .armhole = armhole,
                    .neckline = neckline};
    };
    const Half front = half("front", frontNeckDrop, Expr(bustDart));
    const Half back = half("back", backNeckDrop, Expr(0_cm));
    // The back is turned round in space: the front's drawn half meets the back's mirrored half.
    const auto sew = [&](const EdgeRef& a, const EdgeRef& b) {
        doc.add(Seam::between({front.panel, a}, {back.panel, back.fold.image(b)}));
        doc.add(Seam::between({front.panel, front.fold.image(a)}, {back.panel, b}));
    };
    sew(front.lowerSide, back.lowerSide);
    sew(front.upperSide, back.upperSide);
    sew(front.body.top(), back.body.top());

    // The darts are put as the Dart tool puts them, which sews their legs, on the mirror's image too, and
    // sews a side seam on either side of a dart in it. Each is then given its numbers.
    const auto dart = [&](const Half& on, const EdgeRef& edge, double share, double fromEdge) {
        return AddDart{.panel = on.panel, .at = {edge, share}, .fromEdge = fromEdge}.apply(doc, evaluate(doc)).value().dart;
    };
    const auto waistDartOn = [&](const Half& on, Param width, Param fromCentre, double height, double depth, double tail) {
        const OpRef<Dart> made = dart(on, on.body.bottom(), 0.4, 21.0);
        doc.set(made, &Dart::at, EdgePoint{on.body.bottom(), Expr(fromCentre)});
        doc.set(made, &Dart::fromEdge, Expr(waistHeight));
        doc.set(made, &Dart::width, Expr(width));
        doc.set(made, &Dart::height, Expr(height));
        doc.set(made, &Dart::depth, Expr(depth));
        doc.set(made, &Dart::tail, Expr(tail));
        doc.rename(made, "Waist dart");
    };
    // The front's tip is 5 cm under the bust, where the body is already much wider than the waist. The back's
    // is much wider and longer: the back is hollow at the waist, up to the shoulder blades.
    // Its height is from the tail to the tip; the front's tip is 2.5 cm nearer its widest place than its tail, the back's 2 cm further.
    waistDartOn(front, frontWaistDart, frontDartPlace, 19_cm, -2.5_cm, 2.5_cm);
    waistDartOn(back, backWaistDart, backDartPlace, 39.4_cm, 2_cm, -2_cm);
    // 2 cm under the armhole, 16 cm deep, to the bust's point: it takes up what the armhole would gape by.
    const OpRef<Dart> bustDartMade = dart(front, front.upperSide, 0.7, 0.0);
    doc.set(bustDartMade, &Dart::at, EdgePoint{front.upperSide, Expr(2_cm + bustDart / 2)});
    doc.set(bustDartMade, &Dart::measured, AddPoint::Measured::FromEnd);
    doc.set(bustDartMade, &Dart::width, Expr(bustDart));
    doc.set(bustDartMade, &Dart::height, Expr(16_cm));
    doc.rename(bustDartMade, "Bust dart");

    doc.arrange(front.panel, Arrangement{.placed = true, .at = {0, 107, 17}, .wrap = 150});
    doc.arrange(back.panel, Arrangement{.placed = true, .at = {0, 108, -17}, .turn = 180, .wrap = 150});

    // Long set-in sleeves. The left one is drawn as a half: its left edge is the centre line, the cap rises
    // to it, and the hem is as wide as the cuff. The right one is a mirrored instance. Left is the wearer's:
    // the left arm is at +x.
    const Param bicep = doc.add(Parameter{.name = "bicep", .value = 33_cm});
    const Param sleeveLength = doc.add(Parameter{.name = "sleeve_length", .value = 39_cm});  // under the arm, to the cuff
    const Param capHeight = doc.add(Parameter{.name = "cap_height", .value = 14_cm});
    const Param wrist = doc.add(Parameter{.name = "wrist", .value = 21_cm});
    const Param cuffHeight = doc.add(Parameter{.name = "cuff", .value = 5_cm});

    const PanelId leftSleeve = doc.add(Panel{.name = "left sleeve"});
    const OpRef<Rect> sleeve = named(doc, doc.add(leftSleeve, Rect{.width = bicep / 2, .height = sleeveLength}), "Half the bicep");
    named(doc, doc.add(leftSleeve, AdjustPoint{.corner = sleeve.topLeft(), .dx = 0_cm, .dy = capHeight}), "Cap height");
    named(doc, doc.add(leftSleeve, Bezier{.edge = sleeve.top(), .startHandle = {-bicep / 4, 0_cm}, .endHandle = {bicep / 4, 0_cm}}),
          "Sleeve cap");
    named(doc, doc.add(leftSleeve, AdjustPoint{.corner = sleeve.bottomRight(), .dx = (wrist - bicep) / 2, .dy = 0_cm}), "Wrist");
    const OpRef<Mirror> sleeveFold = named(doc, doc.add(leftSleeve, Mirror{.across = sleeve.left()}), "Centre fold");
    doc.add(Seam::between({leftSleeve, sleeve.right()}, {leftSleeve, sleeveFold.image(sleeve.right())}));  // under the arm

    const PanelId leftCuff = doc.add(Panel{.name = "left cuff", .grain = 90.0});
    const OpRef<Rect> cuff = named(doc, doc.add(leftCuff, Rect{.width = wrist, .height = cuffHeight}), "Cuff band");
    doc.add(Seam::between({leftCuff, cuff.left()}, {leftCuff, cuff.right()}));
    doc.add(Seam{.a = {SeamStretch::whole({leftCuff, cuff.top()})},
                 .b = {SeamStretch::whole({leftSleeve, sleeve.bottom()}, false),
                       SeamStretch::whole({leftSleeve, sleeveFold.image(sleeve.bottom())}, false)}});

    const PanelId rightSleeve = doc.add(Panel{.name = "right sleeve"});
    doc.add(rightSleeve, Instance{.source = leftSleeve, .mirrored = true});
    doc.sewAsSource(rightSleeve);
    const PanelId rightCuff = doc.add(Panel{.name = "right cuff"});
    doc.add(rightCuff, Instance{.source = leftCuff, .mirrored = true});
    doc.sewAsSource(rightCuff);

    // The caps into the armholes. On both arms the half of the sleeve that faces the front is the mirrored one.
    const auto sewCap = [&](const Half& to, const EdgeRef& armhole, PanelId into, const EdgeRef& cap) {
        doc.add(Seam::between({to.panel, armhole}, {into, cap}));
    };
    sewCap(front, front.armhole, leftSleeve, sleeveFold.image(sleeve.top()));
    sewCap(back, back.fold.image(back.armhole), leftSleeve, sleeve.top());
    sewCap(front, front.fold.image(front.armhole), rightSleeve, sleeveFold.image(sleeve.top()));
    sewCap(back, back.armhole, rightSleeve, sleeve.top());

    // Each sleeve bent most of the way round its arm and each cuff round its wrist, with the arm in the middle
    // of the tube: the avatar's arm hangs outwards and forwards, so the tube is turned to face that way and
    // leans as the arm does. A sleeve that starts with the arm through its cloth does not find its way on.
    doc.arrange(leftSleeve, Arrangement{.placed = true, .at = {27.8, 105, -0.2}, .turn = 60, .tilt = -23, .wrap = 300});
    doc.arrange(rightSleeve, Arrangement{.placed = true, .at = {-27.8, 105, -0.2}, .turn = -60, .tilt = -23, .wrap = 300});
    doc.arrange(leftCuff, Arrangement{.placed = true, .at = {36.2, 77.5, 5.9}, .turn = 60, .tilt = -23, .wrap = 300});
    doc.arrange(rightCuff, Arrangement{.placed = true, .at = {-36.2, 77.5, 5.9}, .turn = -60, .tilt = -23, .wrap = 300});

    // The collar: a stand sewn round the neckline, from the centre front round the left shoulder and the back
    // to the centre front again, its two ends sewn to each other there as a buttoned collar's are, so that it
    // stands as a ring round the neck; and a leaf sewn to the stand's top, turned down over it by that seam's
    // fold. The stand's ends rise by `collar_stand_curve`, so that its top is shorter than the neckline, as a neck is
    // narrower higher up: a straight strip has cloth left over there, which crumples under the fold.
    // The leaf is deeper at its points than at the back, and open at the centre front. Its sewn edge bows
    // `collar_curve` into it at the back and its points reach out past that edge's ends: its free edge is longer
    // than its sewn one, as the shoulders it lies on are wider than the neck. Cut straight it cannot lie down.
    // Both are cut from shirt cloth with interlining fused to it, many times stiffer than the shirt's: soft cloth
    // crumples under the fold, where the leaf has to go round in a roll. The seam turns it over by little more than a
    // right angle and the leaf rolls down the rest of the way: folded further at the seam itself, cloth this stiff is
    // pressed through the stand.
    // Both are of finer cloth than the body, for the stand is only a few particles high. Both start as rings
    // round the neck, leaning forwards as the neck does, clear of the body: the stand close to the neck, the leaf
    // outside it, turned down, its front side out, and so high above it that the shirt's shoulders are sewn under the
    // leaf: started lower, they come through it. Sewn start to start, the seam folds towards the stand's front.
    const Param collarLength = doc.add(Parameter{.name = "collar", .value = 38.5_cm});  // round the neckline
    const Param standHeight = doc.add(Parameter{.name = "collar_stand", .value = 3_cm});
    const Param leafDepth = doc.add(Parameter{.name = "collar_leaf", .value = 4.5_cm});  // at the back
    const Param leafPoint = doc.add(Parameter{.name = "collar_point", .value = 7_cm});   // at its points
    const FabricId interlined = doc.add(Fabric{.name = "Interlined Poplin", .stiffnessWarp = 200.0, .stiffnessWeft = 200.0});
    const PanelId stand = doc.add(Panel{.name = "collar stand", .particleDistance = 1.0, .fabric = interlined, .grain = 90.0});
    const OpRef<Rect> standBand = named(doc, doc.add(stand, Rect{.width = collarLength, .height = standHeight}), "Stand band");
    const Param standCurve = doc.add(Parameter{.name = "collar_stand_curve", .value = 2_cm});
    // As far as its ends lean in to stand square to its curved edges.
    const Expr standIn = standHeight * standCurve * 4 / collarLength;
    named(doc, doc.add(stand, AdjustPoint{.corner = standBand.topLeft(), .dx = standIn, .dy = 0_cm}), "Stand left end");
    named(doc, doc.add(stand, AdjustPoint{.corner = standBand.topRight(), .dx = -standIn, .dy = 0_cm}), "Stand right end");
    named(doc, doc.add(stand, Curve{.edge = standBand.bottom(), .bulge = standCurve}), "Stand neckline");
    named(doc, doc.add(stand, Curve{.edge = standBand.top(), .bulge = -standCurve}), "Stand top");
    const Expr leafLength = collarLength - standIn * 2;
    doc.add(Seam{.a = {SeamStretch::whole({stand, standBand.bottom()})},
                 .b = {SeamStretch::whole({front.panel, front.neckline}, false),
                       SeamStretch::whole({back.panel, back.fold.image(back.neckline)}, false),
                       SeamStretch::whole({back.panel, back.neckline}, false),
                       SeamStretch::whole({front.panel, front.fold.image(front.neckline)}, false)}});
    const PanelId leaf = doc.add(Panel{.name = "collar", .particleDistance = 1.0, .fabric = interlined, .grain = 90.0});
    const OpRef<Rect> leafBand = named(doc, doc.add(leaf, Rect{.width = leafLength, .height = leafDepth}), "Collar band");
    const Param leafCurve = doc.add(Parameter{.name = "collar_curve", .value = 4_cm});
    named(doc, doc.add(leaf, AddPoint{.at = {leafBand.top(), 0.5}, .offset = {0_cm, leafCurve}}), "Collar middle");
    named(doc, doc.add(leaf, AdjustPoint{.corner = leafBand.topLeft(), .dx = leafCurve * -0.7, .dy = leafPoint - leafDepth}),
          "Left collar point");
    named(doc, doc.add(leaf, AdjustPoint{.corner = leafBand.topRight(), .dx = leafCurve * 0.7, .dy = leafPoint - leafDepth}),
          "Right collar point");
    // A curve bows three quarters as far as its two handles stand off its ends.
    named(doc,
          doc.add(leaf, Bezier{.edge = leafBand.bottom(),
                               .startHandle = {leafLength / 3, leafCurve * 4 / 3},
                               .endHandle = {leafLength / -3, leafCurve * 4 / 3}}),
          "Collar neckline");
    doc.add(Seam{.a = {SeamStretch::whole({stand, standBand.top()})}, .b = {SeamStretch::whole({leaf, leafBand.bottom()})}, .fold = 95});
    doc.add(Seam{.a = {SeamStretch::whole({stand, standBand.right()})}, .b = {SeamStretch::whole({stand, standBand.left()}, false)}});
    doc.arrange(stand, Arrangement{.placed = true, .at = {0, 140, -6.9}, .turn = 180, .tilt = -15, .wrap = 300});
    doc.arrange(leaf, Arrangement{.placed = true, .at = {0, 152, -10.9}, .turn = 180, .tilt = -15, .roll = 180, .wrap = 240});
    return FittedShirt{.front = front.panel, .back = back.panel, .ease = ease, .length = length, .hem = hem, .collar = interlined};
}

Document fittedShirt() {
    Document doc;
    addFittedShirt(doc);
    return doc;
}

// The fitted shirt worn over the trousers. Its hem is wider than on its own, to go round them, and its front and
// back stand further from the body than the trousers do, so that the shirt comes to lie on them. It has no wear order:
// given to the front and the back alone, it puts them over the shirt's own sleeves, and they move when a sleeve does.
Document fittedShirtAndTrousers() {
    Document doc;
    const FittedShirt shirt = addFittedShirt(doc);
    // Both garments have an "ease" and a "length": the shirt's say whose they are.
    doc.rename(shirt.ease, "shirt_ease");
    doc.rename(shirt.length, "shirt_length");
    doc.set(shirt.hem, 86_cm);
    for (const PanelId panel : {shirt.front, shirt.back}) {
        Arrangement raised = doc.get(panel).arrangement;
        raised.at.z = raised.at.z > 0 ? 31 : -32;
        raised.wrap = 175;
        doc.arrange(panel, raised);
    }
    const std::vector<PanelId> ofShirt = doc.panels();
    addTrousers(doc);
    const FabricId denim = doc.add(Fabric{.name = "Classic Cotton Denim",
                                          .thickness = 0.08,
                                          .weight = 350.0,
                                          .stiffnessWarp = 36.0,
                                          .stiffnessWeft = 18.0,
                                          .friction = 0.4,
                                          .stretchWarp = 1.5,
                                          .stretchWeft = 3.0,
                                          .stretchBias = 0.6,
                                          .damping = 40.0,
                                          .front = {52, 76, 118},
                                          .back = FabricColour{172, 184, 200}});
    for (const PanelId panel : doc.panels()) {
        if (!std::ranges::contains(ofShirt, panel) && doc.fabricOf(panel) != denim) {
            doc.setFabric(panel, denim);
        }
    }
    return doc;
}

// A cropped jacket, open in front, to be worn over the fitted shirt: a back, a front for each side and two long
// sleeves. A front is cut away from its point under the bust in a curve to the side seam, and the back has a notch in
// the middle of its hem. The right front and the right sleeve are mirrored instances.
void addCroppedJacket(Document& doc,
                      FabricId fabric) {
    const Param bust = doc.add(Parameter{.name = "jacket_bust", .value = 93_cm});        // its ease and the shirt under it included
    const Param backWidth = doc.add(Parameter{.name = "jacket_back", .value = 44_cm});   // narrower than the fronts, which hang open
    const Param waistIn = doc.add(Parameter{.name = "jacket_waist_in", .value = 4_cm});  // each side of the back, at its hem
    const Param length = doc.add(Parameter{.name = "jacket_length", .value = 34_cm});
    const Param frontUp =
        doc.add(Parameter{.name = "jacket_cut_away", .value = 12_cm});  // from the hem at the side up to the front's point
    const Param notch = doc.add(Parameter{.name = "jacket_back_notch", .value = 5.5_cm});
    const Param neckWidth = doc.add(Parameter{.name = "jacket_neck_width", .value = 8_cm});
    const Param backNeckDrop = doc.add(Parameter{.name = "jacket_back_neck_drop", .value = 2_cm});
    const Param shoulderWidth = doc.add(Parameter{.name = "jacket_shoulder_width", .value = 36_cm});
    const Param shoulderDrop = doc.add(Parameter{.name = "jacket_shoulder_drop", .value = 4_cm});
    const Param armholeDepth = doc.add(Parameter{.name = "jacket_armhole_depth", .value = 24.5_cm});

    struct Half {
        PanelId panel;
        Expr width;
        OpRef<Rect> body;
        EdgeRef armhole;
    };
    // Both are drawn from the centre line, their left edge, to the side.
    const auto half = [&](const char* name, const Expr& width) {
        const PanelId panel = doc.add(Panel{.name = name, .fabric = fabric});
        const OpRef<Rect> body = named(doc, doc.add(panel, Rect{.width = width, .height = length}), "Half of its width");
        const OpRef<AddPoint> underarm =
            named(doc, doc.add(panel, AddPoint{.at = {body.right(), (length - armholeDepth) / length}}), "Underarm point");
        const EdgeRef armhole = underarm.after(body.right());
        return Half{.panel = panel, .width = width, .body = body, .armhole = armhole};
    };
    const auto shoulderAndArmhole = [&](const Half& of) {
        named(doc, doc.add(of.panel, AdjustPoint{.corner = of.body.topRight(), .dx = -(of.width - shoulderWidth / 2), .dy = -shoulderDrop}),
              "Shoulder tip");
        named(doc, doc.add(of.panel, Curve{.edge = of.armhole, .bulge = -3.5_cm}), "Armhole");
    };
    // The front's opening runs from the neck straight down to its point, and from there in a curve to the side.
    const Half front = half("jacket left front", bust / 2 - backWidth / 2);
    named(doc, doc.add(front.panel, AdjustPoint{.corner = front.body.topLeft(), .dx = neckWidth, .dy = 0_cm}), "Neck point");
    named(doc, doc.add(front.panel, AdjustPoint{.corner = front.body.bottomLeft(), .dx = 2_cm, .dy = frontUp}), "Front point");
    shoulderAndArmhole(front);
    named(doc, doc.add(front.panel, Curve{.edge = front.body.bottom(), .bulge = 2.5_cm}), "Cut away hem");
    const PanelId rightFront = doc.add(Panel{.name = "jacket right front", .fabric = fabric});
    doc.add(rightFront, Instance{.source = front.panel, .mirrored = true});

    const Half back = half("jacket back", backWidth / 2);
    const OpRef<AddPoint> neck =
        named(doc, doc.add(back.panel, AddPoint{.at = {back.body.top(), (back.width - neckWidth) / back.width}}), "Neck point");
    shoulderAndArmhole(back);
    named(doc, doc.add(back.panel, AdjustPoint{.corner = back.body.topLeft(), .dx = 0_cm, .dy = -backNeckDrop}), "Neckline drop");
    named(doc,
          doc.add(
              back.panel,
              Bezier{.edge = neck.after(back.body.top()), .startHandle = {0_cm, -backNeckDrop * 0.6}, .endHandle = {neckWidth / 2, 0_cm}}),
          "Neckline");
    named(doc, doc.add(back.panel, AddPoint{.at = {back.body.bottom(), 3.5_cm}, .measured = AddPoint::Measured::FromStart}), "Notch point");
    named(doc, doc.add(back.panel, AdjustPoint{.corner = back.body.bottomLeft(), .dx = 0_cm, .dy = notch}), "Notch");
    named(doc,
          doc.add(back.panel,
                  AdjustPoint{.corner = back.body.bottomRight(), .dx = -waistIn, .dy = waistIn * waistIn / (2 * (length - armholeDepth))}),
          "Side");  // up, so that it stays as long as the front's
    const OpRef<Mirror> fold = named(doc, doc.add(back.panel, Mirror{.across = back.body.left()}), "Centre fold");

    // The back is turned round in space: the left front meets the back's mirrored half.
    const auto sew = [&](const EdgeRef& ofFront, const EdgeRef& ofBack) {
        doc.add(Seam::between({front.panel, ofFront}, {back.panel, fold.image(ofBack)}));
        doc.add(Seam::between({rightFront, ofFront}, {back.panel, ofBack}));
    };
    sew(front.body.right(), back.body.right());
    sew(front.body.top(), back.body.top());

    const Param bicep = doc.add(Parameter{.name = "jacket_bicep", .value = 38_cm});
    const Param sleeveLength = doc.add(Parameter{.name = "jacket_sleeve_length", .value = 40_cm});  // under the arm
    const Param capHeight = doc.add(Parameter{.name = "jacket_cap_height", .value = 13.5_cm});
    const Param wrist = doc.add(Parameter{.name = "jacket_wrist", .value = 26_cm});
    const PanelId leftSleeve = doc.add(Panel{.name = "jacket left sleeve", .fabric = fabric});
    const OpRef<Rect> sleeve = named(doc, doc.add(leftSleeve, Rect{.width = bicep / 2, .height = sleeveLength}), "Half the bicep");
    named(doc, doc.add(leftSleeve, AdjustPoint{.corner = sleeve.topLeft(), .dx = 0_cm, .dy = capHeight}), "Cap height");
    named(doc, doc.add(leftSleeve, Bezier{.edge = sleeve.top(), .startHandle = {-bicep / 4, 0_cm}, .endHandle = {bicep / 4, 0_cm}}),
          "Sleeve cap");
    named(doc, doc.add(leftSleeve, AdjustPoint{.corner = sleeve.bottomRight(), .dx = (wrist - bicep) / 2, .dy = 0_cm}), "Wrist");
    const OpRef<Mirror> sleeveFold = named(doc, doc.add(leftSleeve, Mirror{.across = sleeve.left()}), "Centre fold");
    doc.add(Seam::between({leftSleeve, sleeve.right()}, {leftSleeve, sleeveFold.image(sleeve.right())}));  // under the arm
    const PanelId rightSleeve = doc.add(Panel{.name = "jacket right sleeve", .fabric = fabric});
    doc.add(rightSleeve, Instance{.source = leftSleeve, .mirrored = true});
    doc.sewAsSource(rightSleeve);
    // On both arms the half of the sleeve that faces the front is the mirrored one.
    doc.add(Seam::between({front.panel, front.armhole}, {leftSleeve, sleeveFold.image(sleeve.top())}));
    doc.add(Seam::between({back.panel, fold.image(back.armhole)}, {leftSleeve, sleeve.top()}));
    doc.add(Seam::between({rightFront, front.armhole}, {rightSleeve, sleeveFold.image(sleeve.top())}));
    doc.add(Seam::between({back.panel, back.armhole}, {rightSleeve, sleeve.top()}));

    doc.arrange(front.panel, Arrangement{.placed = true, .at = {13, 123, 21}, .turn = 30, .wrap = 60});
    doc.arrange(rightFront, Arrangement{.placed = true, .at = {-13, 123, 21}, .turn = -30, .wrap = 60});
    doc.arrange(back.panel, Arrangement{.placed = true, .at = {0, 123, -24}, .turn = 180, .wrap = 90});
    doc.arrange(leftSleeve, Arrangement{.placed = true, .at = {28.6, 105.4, 0.2}, .turn = 60, .tilt = -23, .wrap = 300});
    doc.arrange(rightSleeve, Arrangement{.placed = true, .at = {-28.6, 105.4, 0.2}, .turn = -60, .tilt = -23, .wrap = 300});
}

// A school uniform, three garments worn over each other: the fitted shirt tucked into a flared pleated skirt, and a
// cropped jacket over it. Each has its fabric, of its own thickness. None has a wear order: the pieces are placed clear
// of each other, the skirt outside the shirt's hem and the jacket outside both.
Document schoolUniform() {
    Document doc;
    const FabricId collar = addFittedShirt(doc).collar;
    doc.set(collar, Fabric{.name = "Interlined White Shirting",
                           .thickness = 0.03,
                           .weight = 120.0,
                           .stiffnessWarp = 200.0,
                           .stiffnessWeft = 200.0,
                           .front = {236, 242, 248}});
    doc.set(FabricId{}, Fabric{.name = "White Shirting",
                               .thickness = 0.03,
                               .weight = 120.0,
                               .stiffnessWarp = 4.0,
                               .stiffnessWeft = 3.0,
                               .front = {236, 242, 248}});
    const FlaredSkirt skirt = addFlaredPleatedSkirt(doc, Band::InHalves);
    doc.set(skirt.waist, 68_cm);
    doc.set(skirt.length, 34_cm);
    doc.set(skirt.flare, 55_deg);
    doc.set(skirt.pleats, 6);
    const FabricId charcoal = doc.add(Fabric{.name = "Charcoal Wool Suiting",
                                             .thickness = 0.06,
                                             .weight = 210.0,
                                             .stiffnessWarp = 10.6,
                                             .stiffnessWeft = 7.6,
                                             .stretchWarp = 2.0,
                                             .stretchWeft = 3.0,
                                             .stretchBias = 4.0,
                                             .damping = 20.0,
                                             .front = {58, 58, 64}});
    for (const PanelId panel : {skirt.bands.front(), skirt.bands.back(), skirt.front, skirt.back}) {
        doc.setFabric(panel, charcoal);
    }
    doc.arrange(skirt.bands.front(), Arrangement{.placed = true, .at = {0, 103.2, 22}, .wrap = 100});
    doc.arrange(skirt.bands.back(), Arrangement{.placed = true, .at = {0, 103.2, -23}, .turn = 180, .wrap = 100});
    doc.arrange(skirt.front, Arrangement{.placed = true, .at = {0, 100, 22}, .wrap = 100});
    doc.arrange(skirt.back, Arrangement{.placed = true, .at = {0, 100, -23}, .turn = 180, .wrap = 100});
    addCroppedJacket(doc, doc.add(Fabric{.name = "Wine Blazer Wool",
                                         .thickness = 0.1,
                                         .weight = 300.0,
                                         .stiffnessWarp = 20.0,
                                         .stiffnessWeft = 15.0,
                                         .stretchWarp = 2.0,
                                         .stretchWeft = 3.0,
                                         .stretchBias = 3.0,
                                         .damping = 30.0,
                                         .front = {150, 16, 42}}));
    return doc;
}

}  // namespace

const std::vector<Sample>& samples() {
    constexpr const char* avatar = "avatarV1.obj";
    static const std::vector<Sample> all = {
        {"1. Waistband and skirt", waistbandAndSkirt, avatar},
        {"2. Circle skirt", circleSkirt, avatar},
        {"3. Asymmetric hem", asymmetricHem, avatar},
        {"4. Mirrored sleeve", mirroredSleeve, avatar},
        {"5. Shared base", sharedBase, avatar},
        {"6. T-shirt body", tshirtBody, avatar},
        {"7. Trousers", trousers, avatar},
        {"8. T-shirt and trousers", tshirtAndTrousers, avatar},
        {"9. T-shirt", tshirt, avatar},
        {"10. Thigh-high stockings", stockings, avatar},
        {"11. Pleated skirt", pleatedSkirt, avatar},
        {"12. Fitted shirt", fittedShirt, avatar},
        {"13. Flared pleated skirt", flaredPleatedSkirt, avatar},
        {"14. Fitted shirt and trousers", fittedShirtAndTrousers, avatar},
        {"15. School uniform", schoolUniform, avatar},
    };
    return all;
}

void layOutOnTheTable(Document& doc) {
    const std::vector<PanelId> panels = doc.panels();
    if (panels.size() < 2) {
        return;
    }
    for (const PanelId panel : panels) {
        if (doc.get(panel).at != Vec2{}) {
            return;
        }
    }
    const Result laidOut = evaluate(doc);
    double nextX = 0.0;
    for (const PanelId panel : panels) {
        const std::optional<Bounds> box = bounds(laidOut[panel]);
        if (!box) {
            continue;
        }
        doc.place(panel, {nextX - box->min.x, -box->min.y});
        nextX += box->max.x - box->min.x + 12_cm;
    }
}

}  // namespace twintailor::session
