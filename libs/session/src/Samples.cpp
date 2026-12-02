#include "twintailor/session/Samples.h"

#include <vector>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"

namespace twintailor::session {

namespace {

Document waistbandAndSkirt() {
    Document doc;
    const Param waist       = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param skirtLength = doc.add(Parameter{.name = "skirt_length", .value = 60_cm});

    const PanelId     waistband = doc.add(Panel{.name = "waistband"});
    const OpRef<Rect> bandRect  = doc.add(waistband, Rect{.width = waist, .height = 4_cm});

    const PanelCopy skirt = doc.copy(waistband, Panel{.name = "skirt"});
    doc.set(skirt[bandRect], &Rect::height, skirtLength);
    return doc;
}

Document circleSkirt() {
    Document doc;
    const Param waist       = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param skirtLength = doc.add(Parameter{.name = "skirt_length", .value = 60_cm});
    const Param fullness    = doc.add(Parameter{.name = "fullness", .value = 0.5, .unit = Unit::None});

    const PanelId waistband = doc.add(Panel{.name = "waistband"});
    doc.add(waistband, Rect{.width = waist, .height = 4_cm});

    const PanelId skirt = doc.add(Panel{.name = "skirt"});
    doc.add(skirt, RingSector{.innerLength = waist, .sweep = 360_deg * fullness, .depth = skirtLength});
    return doc;
}

Document asymmetricHem() {
    Document doc;
    const Param waist       = doc.add(Parameter{.name = "waist", .value = 70_cm});
    const Param skirtLength = doc.add(Parameter{.name = "skirt_length", .value = 60_cm});
    const Param hemAngle    = doc.add(Parameter{.name = "hem_angle", .value = 25_deg, .unit = Unit::Angle});

    const PanelId     skirt   = doc.add(Panel{.name = "skirt"});
    const OpRef<Rect> rect    = doc.add(skirt, Rect{.width = waist, .height = skirtLength});
    const OpRef<Line> hemLine = doc.add(skirt, Line{.from = rect.bottomLeft(), .angle = hemAngle});
    doc.add(skirt, Cut{.along = hemLine.line(), .keep = Cut::Side::Left});
    return doc;
}

Document mirroredSleeve() {
    Document doc;
    const Param bicep        = doc.add(Parameter{.name = "bicep", .value = 30_cm});
    const Param sleeveLength = doc.add(Parameter{.name = "sleeve_length", .value = 60_cm});
    const Param capHeight    = doc.add(Parameter{.name = "cap_height", .value = 12_cm});
    const Param wrist        = doc.add(Parameter{.name = "wrist", .value = 22_cm});

    // Half a sleeve; its left edge is the centre line. The crown is raised on
    // the centre line, and the cap runs to it as one S-shaped curve that is
    // level at both ends, so the two halves join smoothly.
    const PanelId     leftSleeve = doc.add(Panel{.name = "left sleeve"});
    const OpRef<Rect> half       = doc.add(leftSleeve, Rect{.width = bicep / 2, .height = sleeveLength});
    doc.add(leftSleeve, AdjustPoint{.corner = half.topLeft(), .dx = 0_cm, .dy = capHeight});
    doc.add(leftSleeve, Bezier{.edge = half.top(), .startHandle = {-bicep / 4, 0_cm}, .endHandle = {bicep / 4, 0_cm}});
    doc.add(leftSleeve, AdjustPoint{.corner = half.bottomRight(), .dx = (wrist - bicep) / 2, .dy = 0_cm});  // narrow to the wrist
    doc.add(leftSleeve, Mirror{.across = half.left()});

    const PanelId rightSleeve = doc.add(Panel{.name = "right sleeve"});
    doc.add(rightSleeve, Instance{.source = leftSleeve, .mirrored = true});
    return doc;
}

Document sharedBase() {
    Document doc;
    const Param halfChest = doc.add(Parameter{.name = "half_chest", .value = 25_cm});
    const Param length    = doc.add(Parameter{.name = "bodice_length", .value = 45_cm});
    const Param armhole   = doc.add(Parameter{.name = "armhole_depth", .value = 2_cm});
    const Param hemAngle  = doc.add(Parameter{.name = "left_hem_angle", .value = 15_deg, .unit = Unit::Angle});
    const Param neckDrop  = doc.add(Parameter{.name = "left_neck_drop", .value = 3_cm});

    const PanelId     base = doc.add(Panel{.name = "bodice base", .construction = true});
    const OpRef<Rect> body = doc.add(base, Rect{.width = halfChest, .height = length});
    doc.add(base, Curve{.edge = body.right(), .bulge = -armhole});

    const PanelId rightFront = doc.add(Panel{.name = "right front"});
    doc.add(rightFront, Instance{.source = base});

    const PanelId     leftFront = doc.add(Panel{.name = "left front"});
    doc.add(leftFront, Instance{.source = base, .mirrored = true});
    const OpRef<Line> hemLine   = doc.add(leftFront, Line{.from = body.bottomRight(), .angle = hemAngle});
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
// points: a neck point on the top, an underarm point on the side. As
// examples/06_tshirt_body.cpp.
Shirt addTshirtBody(Document& doc) {
    const Param chest         = doc.add(Parameter{.name = "chest", .value = 96_cm});
    const Param ease          = doc.add(Parameter{.name = "ease", .value = 8_cm});
    const Param length        = doc.add(Parameter{.name = "length", .value = 66_cm});
    const Param neckWidth     = doc.add(Parameter{.name = "neck_width", .value = 8_cm});
    const Param frontNeckDrop = doc.add(Parameter{.name = "front_neck_drop", .value = 8_cm});
    const Param backNeckDrop  = doc.add(Parameter{.name = "back_neck_drop", .value = 2_cm});
    const Param shoulderDrop  = doc.add(Parameter{.name = "shoulder_drop", .value = 4_cm});
    const Param armholeDepth  = doc.add(Parameter{.name = "armhole_depth", .value = 22_cm});
    const Expr quarter = (chest + ease) / 4;

    const auto half = [&](const char* name, Param neckDrop) {
        const PanelId panel = doc.add(Panel{.name = name});
        const OpRef<Rect> body = doc.add(panel, Rect{.width = quarter, .height = length});
        // The top runs from the side to the centre; the side from the hem up.
        const OpRef<AddPoint> neck = doc.add(panel, AddPoint{.at = {body.top(), (quarter - neckWidth) / quarter}});
        const OpRef<AddPoint> underarm = doc.add(panel, AddPoint{.at = {body.right(), (length - armholeDepth) / length}});
        doc.add(panel, AdjustPoint{.corner = body.topRight(), .dx = -3_cm, .dy = -shoulderDrop});  // the shoulder slopes
        const EdgeRef armhole = underarm.after(body.right());
        doc.add(panel, Curve{.edge = armhole, .bulge = -2_cm});
        doc.add(panel, AdjustPoint{.corner = body.topLeft(), .dx = 0_cm, .dy = -neckDrop});         // the neckline drops
        doc.add(panel, Bezier{.edge = neck.after(body.top()), .startHandle = {0_cm, -neckDrop * 0.6}, .endHandle = {neckWidth / 2, 0_cm}});
        return BodyHalf{.panel = panel, .body = body, .fold = doc.add(panel, Mirror{.across = body.left()}), .armhole = armhole};
    };
    const BodyHalf front = half("front", frontNeckDrop);
    const BodyHalf back = half("back", backNeckDrop);
    // The back is turned round in space: the front's drawn half meets the back's mirrored half.
    const auto sew = [&](EdgeRef a, EdgeRef b) { doc.add(Seam{.a = {front.panel, a}, .b = {back.panel, b}}); };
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
void addSleeves(Document& doc, const Shirt& shirt) {
    const Param bicep     = doc.add(Parameter{.name = "bicep", .value = 32_cm});
    const Param length    = doc.add(Parameter{.name = "sleeve_length", .value = 12_cm});  // under the arm
    const Param capHeight = doc.add(Parameter{.name = "cap_height", .value = 9_cm});
    const Param opening   = doc.add(Parameter{.name = "sleeve_opening", .value = 29_cm});

    const PanelId     left = doc.add(Panel{.name = "left sleeve"});
    const OpRef<Rect> half = doc.add(left, Rect{.width = bicep / 2, .height = length});
    doc.add(left, AdjustPoint{.corner = half.topLeft(), .dx = 0_cm, .dy = capHeight});
    doc.add(left, Bezier{.edge = half.top(), .startHandle = {-bicep / 4, 0_cm}, .endHandle = {bicep / 4, 0_cm}});
    doc.add(left, AdjustPoint{.corner = half.bottomRight(), .dx = (opening - bicep) / 2, .dy = 0_cm});
    const OpRef<Mirror> fold = doc.add(left, Mirror{.across = half.left()});
    doc.add(Seam{.a = {left, half.right()}, .b = {left, fold.image(half.right())}});  // under the arm

    const PanelId right = doc.add(Panel{.name = "right sleeve"});
    doc.add(right, Instance{.source = left, .mirrored = true});
    doc.sewAsSource(right);

    // The caps into the armholes. On both arms the half of the sleeve that
    // faces the front is the mirrored one.
    const BodyHalf &front = shirt.front, &back = shirt.back;
    const auto sew = [&](const BodyHalf& to, EdgeRef armhole, PanelId sleeve, EdgeRef cap) {
        doc.add(Seam{.a = {to.panel, armhole}, .b = {sleeve, cap}});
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

// Trousers, as examples/07_trousers.cpp: a front and a back for the right
// leg, each a rectangle shaped by adding points, a crotch point on the inside
// edge moved out into the crotch and a hip point on the side, with the waist
// and the hem given lengths of their own (Set length), which a rectangle's
// width cannot say. The left leg is a mirrored instance of both, sewn as they
// are; the centre seams, each panel to its mirror image, are sewn by hand.
// Right and left are the wearer's: the right leg stands at -x, since the body
// faces +z.
void addTrousers(Document& doc) {
    const Param waist       = doc.add(Parameter{.name = "waist", .value = 76_cm});
    const Param hips        = doc.add(Parameter{.name = "hips", .value = 94_cm});
    const Param ease        = doc.add(Parameter{.name = "ease", .value = 6_cm});
    const Param length      = doc.add(Parameter{.name = "length", .value = 92_cm});
    const Param rise        = doc.add(Parameter{.name = "rise", .value = 28_cm});
    const Param ankle       = doc.add(Parameter{.name = "ankle", .value = 40_cm});
    const Param frontCrotch = doc.add(Parameter{.name = "front_crotch", .value = 5_cm});
    const Param backCrotch  = doc.add(Parameter{.name = "back_crotch", .value = 12_cm});
    const Expr quarter = (hips + ease) / 4;
    const Expr hipDepth = 18_cm;  // from the waist down to the hips

    struct Leg {
        PanelId panel;
        EdgeRef upperSide, lowerSide, inseam, rise;  // the side above and below the hip point
    };
    // The side is rounded over the hips: two arcs that meet at the hip point in
    // one line, so the outline has no corner there.
    const auto round = [&](PanelId panel, const EdgeRef& upperSide, const EdgeRef& lowerSide) {
        doc.add(panel, Curve{.edge = upperSide, .bulge = 1.6_cm});
        doc.add(panel, Curve{.edge = lowerSide, .bulge = 0.4_cm});
    };
    // Seen from outside, the front has the side on its left and the inside of
    // the leg on its right, and the back the other way round. A rectangle's
    // right edge runs from the hem up, its left edge from the waist down.
    const Leg front = [&] {
        const PanelId panel = doc.add(Panel{.name = "right front"});
        const OpRef<Rect> body = doc.add(panel, Rect{.width = quarter, .height = length});
        const OpRef<AddPoint> crotch = doc.add(panel, AddPoint{.at = {body.right(), (length - rise) / length}});
        const OpRef<AddPoint> hip = doc.add(panel, AddPoint{.at = {body.left(), hipDepth / length}});
        doc.add(panel, AdjustPoint{.corner = crotch.corner(), .dx = frontCrotch, .dy = 0_cm});
        doc.add(panel, Curve{.edge = crotch.after(body.right()), .bulge = -2_cm});                                   // the crotch curve
        doc.add(panel, SetLength{.edge = body.top(), .length = waist / 4, .keeping = SetLength::Keeping::Start});  // the centre front stays
        doc.add(panel, SetLength{.edge = body.bottom(), .length = ankle / 2});
        round(panel, body.left(), hip.after(body.left()));
        return Leg{.panel = panel, .upperSide = body.left(), .lowerSide = hip.after(body.left()), .inseam = body.right(), .rise = crotch.after(body.right())};
    }();
    const Leg back = [&] {
        const PanelId panel = doc.add(Panel{.name = "right back"});
        const OpRef<Rect> body = doc.add(panel, Rect{.width = quarter, .height = length});
        const OpRef<AddPoint> crotch = doc.add(panel, AddPoint{.at = {body.left(), rise / length}});
        const OpRef<AddPoint> hip = doc.add(panel, AddPoint{.at = {body.right(), (length - hipDepth) / length}});
        // A little lower than the front's, as patterns have it: the two inseams are then about as long.
        doc.add(panel, AdjustPoint{.corner = crotch.corner(), .dx = -backCrotch, .dy = -1.2_cm});
        doc.add(panel, Curve{.edge = body.left(), .bulge = -2_cm});
        doc.add(panel, SetLength{.edge = body.top(), .length = waist / 4, .keeping = SetLength::Keeping::End});  // the centre back stays
        doc.add(panel, SetLength{.edge = body.bottom(), .length = ankle / 2});
        round(panel, hip.after(body.right()), body.right());
        return Leg{.panel = panel, .upperSide = hip.after(body.right()), .lowerSide = body.right(), .inseam = crotch.after(body.left()), .rise = body.left()};
    }();
    const auto sew = [&](PanelId a, EdgeRef edgeA, PanelId b, EdgeRef edgeB) { doc.add(Seam{.a = {a, edgeA}, .b = {b, edgeB}}); };
    sew(front.panel, front.upperSide, back.panel, back.upperSide);
    sew(front.panel, front.lowerSide, back.panel, back.lowerSide);
    sew(front.panel, front.inseam, back.panel, back.inseam);

    const PanelId leftFront = doc.add(Panel{.name = "left front"});
    doc.add(leftFront, Instance{.source = front.panel, .mirrored = true});
    const PanelId leftBack = doc.add(Panel{.name = "left back"});
    doc.add(leftBack, Instance{.source = back.panel, .mirrored = true});
    doc.sewAsSource(leftFront);
    doc.sewAsSource(leftBack);
    sew(front.panel, front.rise, leftFront, front.rise);  // the centre front
    sew(back.panel, back.rise, leftBack, back.rise);      // the centre back

    // Each panel bent half round its leg, the fronts before the body and the
    // backs behind it, inside the arms, which hang beside the hips. The hem
    // starts 6 cm above the floor.
    const auto stand = [&](PanelId panel, double x, double z, double turn) {
        doc.arrange(panel, Arrangement{.placed = true, .at = {x, 52, z}, .turn = turn, .wrap = 180});
    };
    stand(front.panel, -11.5, 22, 0);
    stand(back.panel, -11.5, -23, 180);
    stand(leftFront, 11.5, 22, 0);
    stand(leftBack, 11.5, -23, 180);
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
        raised.at.y = 111;  // the shoulders stay where they were: half of what was taken off
        raised.at.z = raised.at.z > 0 ? 36 : -37;  // well outside the trousers' fronts and backs
        raised.wrap = 140;
        doc.arrange(panel, raised);
    }
    addTrousers(doc);
    return doc;
}

// The avatar's left leg (avatarV1.obj) measured with the tape: where it lay, kept with the length it gave.
struct LegMeasurements {
    MeasurementId ankle, calf, knee, thigh, foot, toCalf, toKnee, toThigh, footLength;
};
LegMeasurements measureTheLeg(Document& doc) {
    const auto spot = [](std::uint32_t triangle) { return SurfaceSpot{triangle, 1.0 / 3.0, 1.0 / 3.0}; };
    const auto round = [&](const char* name, std::uint32_t triangle, double cm, TapeLie lie = TapeLie::Level) {
        return doc.add(Measurement{.name = name, .lie = lie, .spots = {spot(triangle)}, .length = cm});
    };
    const auto along = [&](const char* name, std::uint32_t from, std::uint32_t to, double cm) {
        return doc.add(Measurement{.name = name, .lie = TapeLie::Along, .spots = {spot(from), spot(to)}, .length = cm});
    };
    return {round("ankle", 2896, 21.0),
            round("calf", 2942, 36.2),
            round("knee", 2957, 35.8),
            round("thigh", 2991, 47.5),
            round("foot", 10588, 20.7, TapeLie::Across),
            along("ankle to calf", 2896, 2942, 25.6),
            along("ankle to knee", 2896, 2957, 34.3),
            along("ankle to thigh", 2896, 2991, 52.0),
            along("foot length", 9978, 11759, 19.7)};
}

// A thigh-high stocking for each leg: one panel as wide as the leg is round, bent most of the way round
// it. Its widths are the girths measured on the avatar (ankle at the hem, calf, knee, thigh at the top)
// less a negative ease, and its heights are measured along the skin (ankle to calf, knee, thigh). The
// width at the calf and at the knee is a line from one side to the other with a length (Set line length);
// the sides are arcs that follow the leg, out at the calf, in at the knee, out at the thigh. The two sides
// are sewn to each other, and the other leg is a mirrored instance. Measured again on another body
// (Place again), it fits that body. There is no foot: see addFootedStocking.
void addStockings(Document& doc) {
    const LegMeasurements leg = measureTheLeg(doc);
    const Param ease = doc.add(Parameter{.name = "negative_ease", .value = 0.03, .unit = Unit::None});
    const Expr tighter = Expr(1.0) - ease;  // what is left of a girth

    const PanelId right = doc.add(Panel{.name = "right stocking"});
    const OpRef<Rect> body = doc.add(right, Rect{.width = Expr(leg.thigh) * tighter, .height = Expr(leg.toThigh)});
    doc.add(right, SetLength{.edge = body.bottom(), .length = Expr(leg.ankle) * tighter});
    // The right side runs from the hem up, the left from the top down. A point is added at the
    // greater distance first, so that the nearer one is placed on what is left of the edge.
    const Expr height = Expr(leg.toThigh);
    const OpRef<AddPoint> kneeRight = doc.add(right, AddPoint{.at = {body.right(), Expr(leg.toKnee) / height}});
    const OpRef<AddPoint> calfRight = doc.add(right, AddPoint{.at = {body.right(), Expr(leg.toCalf) / Expr(leg.toKnee)}});
    const OpRef<AddPoint> calfLeft = doc.add(right, AddPoint{.at = {body.left(), Expr(1.0) - Expr(leg.toCalf) / height}});
    const OpRef<AddPoint> kneeLeft = doc.add(right, AddPoint{.at = {body.left(), (Expr(1.0) - Expr(leg.toKnee) / height) / (Expr(1.0) - Expr(leg.toCalf) / height)}});
    const auto width = [&](const OpRef<AddPoint>& a, const OpRef<AddPoint>& b, const MeasurementId girth) {
        const OpRef<LineBetween> across = doc.add(right, LineBetween{.from = a.corner(), .to = b.corner()});
        doc.add(right, SetLineLength{.line = across.line(), .length = Expr(girth) * tighter});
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
    const auto sew = [&](EdgeRef a, EdgeRef b) { doc.add(Seam{.a = {right, a}, .b = {right, b}}); };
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

// A thigh-high stocking, made of two flat pieces for each leg, the same outline sewn together all
// round but at the top: the stocking as it lies flat, with the leg and the foot in one piece. Its
// widths are half the girths measured on the avatar's left leg with the tape (ankle, calf, knee, thigh,
// round the foot), less a negative ease; its heights are measured along the skin (ankle to calf,
// knee, thigh; the foot's length along the sole). A width is a line from one side to the other with a
// length (Set line length), so changing the ease, or measuring again on another body, changes the
// stocking there. The sides are arcs, and the heel and the toe are corners cut off along curved lines.
// The other leg is made of mirrored instances. The pieces start flat at the sides of the leg.
void addFootedStocking(Document& doc) {
    const LegMeasurements leg = measureTheLeg(doc);
    const MeasurementId ankle = leg.ankle, calf = leg.calf, knee = leg.knee, thigh = leg.thigh, foot = leg.foot, toCalf = leg.toCalf, toKnee = leg.toKnee,
                        toThigh = leg.toThigh, footLength = leg.footLength;
    const Param ease = doc.add(Parameter{.name = "negative_ease", .value = 0.03, .unit = Unit::None});
    const Expr tighter = Expr(1.0) - ease;  // what is left of a girth

    // Half a girth is how wide the flat stocking is there.
    const Expr footHeight = Expr(foot) * tighter / 2;  // the foot's piece is this tall, and the leg's begins on top of it
    const Expr toeHeight = footHeight * 0.85;          // the toe is a little lower than the foot at the ankle
    const Expr height = footHeight + toThigh;
    const Expr calfAt = footHeight + toCalf, kneeAt = footHeight + toKnee;
    const Expr toeRound = 3_cm, heelRound = 4_cm;  // how much of the corner is cut off

    const PanelId piece = doc.add(Panel{.name = "stocking, outer"});
    const OpRef<Rect> body = doc.add(piece, Rect{.width = footLength, .height = height});

    // Points are added at the greater distance first, so that the nearer one is placed on what is left of the edge.
    struct Split {
        std::vector<OpRef<AddPoint>> points;
        std::vector<EdgeRef> pieces;  // from the edge's start: the edge itself, then the piece after each point
    };
    const auto split = [&](const EdgeRef& edge, const std::vector<Expr>& distances) {
        Split made;
        made.points.resize(distances.size());
        for (std::size_t i = distances.size(); i-- > 0;)
            made.points[i] = doc.add(piece, AddPoint{.at = {edge, i + 1 == distances.size() ? distances[i] : distances[i] / distances[i + 1]}});
        made.pieces.push_back(edge);
        for (const OpRef<AddPoint>& point : made.points) made.pieces.push_back(point.after(edge));
        return made;
    };
    // The right edge runs up from the foot's end: the toe, the ankle, the calf and the knee on it. The left edge runs down.
    const Split right = split(body.right(), {toeRound / height, (toeHeight - toeRound) / height, toeHeight / height, footHeight / height, calfAt / height, kneeAt / height});
    const Split left = split(body.left(), {(height - kneeAt) / height, (height - calfAt) / height, (height - footHeight) / height, (height - heelRound) / height});
    const Split bottom = split(body.bottom(), {heelRound / footLength, (footLength - toeRound) / footLength});
    const OpRef<AddPoint> toeTop = right.points[1], toe = right.points[2], ankleRight = right.points[3], calfRight = right.points[4], kneeRight = right.points[5];
    const OpRef<AddPoint> toeEnd = right.points[0], kneeLeft = left.points[0], calfLeft = left.points[1], ankleLeft = left.points[2], heelLeft = left.points[3];

    // The widths: from the back of the leg, which stays, to the front.
    const auto width = [&](const OpRef<AddPoint>& back, const OpRef<AddPoint>& front, const Expr& girth) {
        const OpRef<LineBetween> across = doc.add(piece, LineBetween{.from = back.corner(), .to = front.corner()});
        doc.add(piece, SetLineLength{.line = across.line(), .length = girth * tighter / 2, .keeping = SetLength::Keeping::Start});
    };
    width(ankleLeft, ankleRight, ankle);
    width(calfLeft, calfRight, calf);
    width(kneeLeft, kneeRight, knee);
    doc.add(piece, SetLength{.edge = body.top(), .length = Expr(thigh) * tighter / 2, .keeping = SetLength::Keeping::End});
    // The sides follow the leg: out at the calf, in at the knee, out at the thigh.
    const auto bend = [&](const EdgeRef& edge, double cm) { doc.add(piece, Curve{.edge = edge, .bulge = Expr(cm)}); };
    bend(right.pieces[3], 0.8);
    bend(right.pieces[4], -0.2);
    bend(right.pieces[5], 0.4);
    bend(left.pieces[0], 0.4);
    bend(left.pieces[1], -0.2);
    bend(left.pieces[2], 0.8);

    // The heel and the toe: a corner cut off along a curved line, which leaves a curved edge.
    const auto round_off = [&](const OpRef<AddPoint>& from, const OpRef<AddPoint>& to, double bulge) {
        const OpRef<LineBetween> line = doc.add(piece, LineBetween{.from = from.corner(), .to = to.corner(), .bulge = Expr(bulge)});
        doc.add(piece, Cut{.along = line.line(), .keep = Cut::Side::Left});
    };
    round_off(heelLeft, bottom.points[0], 1.0);
    round_off(bottom.points[1], toeEnd, 0.8);
    const OpRef<AddPoint> instepEnd = doc.add(piece, AddPoint{.at = {right.pieces[3], 0.3}});  // on the instep, now it slopes
    round_off(toeTop, instepEnd, 0.8);
    bend(instepEnd.after(right.pieces[3]), 0.5);
    static_cast<void>(toe);

    // The other piece of each stocking is an instance; the other leg's are mirrored instances.
    const PanelId inner = doc.add(Panel{.name = "stocking, inner"});
    doc.add(inner, Instance{.source = piece});
    const PanelId leftOuter = doc.add(Panel{.name = "left stocking, outer"});
    doc.add(leftOuter, Instance{.source = piece, .mirrored = true});
    const PanelId leftInner = doc.add(Panel{.name = "left stocking, inner"});
    doc.add(leftInner, Instance{.source = piece, .mirrored = true});
    // Each pair is sewn along every edge of the outline but the top.
    const Result shapes = evaluate(doc);
    for (const auto& [a, b] : {std::pair{piece, inner}, std::pair{leftOuter, leftInner}})
        for (const Edge& edge : shapes[piece].edges)
            if (!(edge.name == body.top())) doc.add(Seam{.a = {a, edge.name}, .b = {b, edge.name}, .reversed = true});

    // Flat beside the leg (the foot is toward +z), the outer one outside it and the inner one inside, each leaning a little to follow the leg.
    const double sole = 0.3, centre = 1.0;
    doc.arrange(piece, Arrangement{.placed = true, .at = {-19.0, sole + 32.0, centre}, .turn = 90});
    doc.arrange(inner, Arrangement{.placed = true, .at = {-1.3, sole + 32.0, centre}, .turn = 90});
    doc.arrange(leftOuter, Arrangement{.placed = true, .at = {19.0, sole + 32.0, centre}, .turn = 90});
    doc.arrange(leftInner, Arrangement{.placed = true, .at = {1.3, sole + 32.0, centre}, .turn = 90});
}

Document stockings() {
    Document doc;
    addStockings(doc);
    return doc;
}

Document footedStocking() {
    Document doc;
    addFootedStocking(doc);
    return doc;
}

} // namespace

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
        {"11. Stocking with a foot (flat pieces)", footedStocking, avatar},
    };
    return all;
}

void layOutOnTheTable(Document& doc) {
    const std::vector<PanelId> panels = doc.panels();
    if (panels.size() < 2) return;
    for (const PanelId panel : panels)
        if (doc.get(panel).at != Vec2{}) return;
    const Result laidOut = evaluate(doc);
    double nextX = 0.0;
    for (const PanelId panel : panels) {
        const std::optional<Bounds> box = bounds(laidOut[panel]);
        if (!box) continue;
        doc.place(panel, {nextX - box->min.x, -box->min.y});
        nextX += box->max.x - box->min.x + 12_cm;
    }
}

} // namespace twintailor::session
