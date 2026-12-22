#pragma once
// The operation types. One struct per type; each declares the edges and
// corners it creates and a Names struct that turns them into accessors.
//
// Starting operations create a panel's outline and must come first:
//   Rect, Circle, RingSector, Instance
// Modifying operations change the outline made so far:
//   Curve, Bezier, Line, LineBetween, Cut, Mirror, AdjustPoint, AddPoint, Scale, SetLength, SetLineLength, Pleats, Crease
// Offcut is a starting operation too: the piece a cut in another panel removes.

#include <cmath>
#include <concepts>
#include <cstdint>
#include <utility>
#include <variant>

#include "twintailor/core/Expr.h"
#include "twintailor/core/Ids.h"

namespace twintailor {

// Starting operation: an axis-aligned rectangle with its bottom-left corner
// at the panel's origin.
struct Rect {
    Expr width;
    Expr height;

    enum class Edge : uint16_t { Bottom, Right, Top, Left };
    enum class Corner : uint16_t { BottomLeft, BottomRight, TopRight, TopLeft };

    struct Names {
        OpId id;
        EdgeRef bottom() const { return edgeOf(id, Edge::Bottom); }
        EdgeRef right() const { return edgeOf(id, Edge::Right); }
        EdgeRef top() const { return edgeOf(id, Edge::Top); }
        EdgeRef left() const { return edgeOf(id, Edge::Left); }
        CornerRef bottomLeft() const { return cornerOf(id, Corner::BottomLeft); }
        CornerRef bottomRight() const { return cornerOf(id, Corner::BottomRight); }
        CornerRef topRight() const { return cornerOf(id, Corner::TopRight); }
        CornerRef topLeft() const { return cornerOf(id, Corner::TopLeft); }
    };
};

// Starting operation: a circle, or a slice of one, centred on the panel's
// origin. A whole circle (sweep = 360_deg) is one closed edge with a single
// corner at its lowest point. A slice has the arc and two straight sides
// meeting at the centre, and hangs downward like a ring sector.
//
//   Circle{.radius = 20_cm}
//   Circle{.radius = 20_cm, .sweep = 90_deg}
struct Circle {
    Expr radius;
    Expr sweep = 360.0;  // greater than 0, at most 360_deg

    enum class Edge : uint16_t { Arc, StartSide, EndSide };
    enum class Corner : uint16_t { Start, End, Centre };

    struct Names {
        OpId id;
        EdgeRef arc() const { return edgeOf(id, Edge::Arc); }
        EdgeRef startSide() const { return edgeOf(id, Edge::StartSide); }  // slices only
        EdgeRef endSide() const { return edgeOf(id, Edge::EndSide); }      // slices only
        CornerRef start() const { return cornerOf(id, Corner::Start); }
        CornerRef end() const { return cornerOf(id, Corner::End); }          // slices only
        CornerRef centre() const { return cornerOf(id, Corner::Centre); }    // slices only
    };
};

// Starting operation: a piece of a ring, as used for a circle skirt. You give
// the length of the inner edge (the waist) and the app works out the radius.
//
//   RingSector{.innerLength = waist, .sweep = 360_deg * fullness, .depth = skirtLength}
//
// The ring's centre is at the panel's origin and the sector hangs downward,
// symmetric about the vertical axis. A full circle (sweep = 360_deg) is the
// same four edges with the two sides lying on top of each other, so the
// names do not change with the sweep.
struct RingSector {
    Expr innerLength;  // arc length of the inner edge
    Expr sweep;        // angle covered, greater than 0 and at most 360_deg
    Expr depth;        // distance from the inner edge to the outer edge

    enum class Edge : uint16_t { Inner, Outer, StartSide, EndSide };
    enum class Corner : uint16_t { InnerStart, InnerEnd, OuterStart, OuterEnd };

    struct Names {
        OpId id;
        EdgeRef inner() const { return edgeOf(id, Edge::Inner); }
        EdgeRef outer() const { return edgeOf(id, Edge::Outer); }
        EdgeRef startSide() const { return edgeOf(id, Edge::StartSide); }
        EdgeRef endSide() const { return edgeOf(id, Edge::EndSide); }
        CornerRef innerStart() const { return cornerOf(id, Corner::InnerStart); }
        CornerRef innerEnd() const { return cornerOf(id, Corner::InnerEnd); }
        CornerRef outerStart() const { return cornerOf(id, Corner::OuterStart); }
        CornerRef outerEnd() const { return cornerOf(id, Corner::OuterEnd); }
    };
};

// Starting operation: the finished outline of another panel. The instance
// follows its source entirely; operations added after it apply on top.
// Edges and corners keep the names they have in the source, so
// sourceRect.top() also names the top edge here. An exact copy takes no new
// layers of its own: it stays as its source is (decision 0104).
//
//   Instance{.source = leftSleeve, .mirrored = true}
struct Instance {
    PanelId source;
    bool mirrored = false;  // flipped left-to-right
    bool exact = false;     // an exact copy: its shape is changed only in its source

    struct Names {
        OpId id;
    };
};

// Bends a straight edge into a circular arc. The edge keeps its name.
//
//   Curve{.edge = rect.top(), .bulge = 5_cm}
struct Curve {
    EdgeRef edge;
    Expr bulge;  // height of the arc above the straight edge; positive bulges outward, negative inward

    struct Names {
        OpId id;
    };
};

// A distance along the panel's horizontal and vertical axes.
struct Offset {
    Expr x;
    Expr y;
};

// Shapes an edge as a free curve (a cubic Bezier). Each end has a handle: how
// far, from that corner, the point lies that the curve heads towards. The
// curve leaves each corner in the direction of its handle; a longer handle
// keeps it going that way for longer. The edge keeps its name.
//
// "Start" and "end" follow the outline counter-clockwise: a rectangle's top
// edge starts at its top-right corner and ends at its top-left.
//
//   Bezier{.edge = half.top(), .startHandle = {-bicep / 4, 0_cm}, .endHandle = {bicep / 4, 0_cm}}
struct Bezier {
    EdgeRef edge;
    Offset startHandle{};
    Offset endHandle{};

    struct Names {
        OpId id;
    };
};

// Draws an internal line from a corner, at an angle, to the far side of the
// outline. It changes nothing by itself; a Cut can follow it.
//
//   Line{.from = rect.bottomLeft(), .angle = 25_deg}
struct Line {
    CornerRef from;
    Expr angle;  // counter-clockwise from the panel's horizontal axis

    struct Names {
        OpId id;
        LineRef line() const { return {id}; }
    };
};

// A point on an edge: 0 is the edge's start, 1 its end, following the outline
// counter-clockwise. It moves with the edge when the panel changes.
struct EdgePoint {
    EdgeRef edge;
    Expr along;
};

// Draws an internal line between two ends. An end is a corner (one of the
// outline, or the end of another line) and how far from it the line's end lies,
// along the panel's x and y: zero puts it on the corner, so a click on a corner
// or on an edge (an AddPoint made there) is an end with no offset, and a click
// inside the panel is an offset from the nearest corner. The line's ends are
// corners too: start() and end() name them, so that a later line can start where
// this one ends. The line goes where its corners go. It is straight, or an arc that
// rises `bulge` above the straight line between its ends (positive to the right of
// the direction from the start to the end, as for Curve), highest `bulgeAt` of the way
// from the start to the end: an arc when that is the middle, else a free curve that leans
// to one end. A Cut along a curved line leaves a curved edge. Like Line, it changes nothing by itself; a Cut can follow it
// when both ends are on the outline.
//
//   OpRef<LineBetween> dart = doc.add(front, LineBetween{.from = body.bottomLeft(), .to = body.topRight(), .toOffset = {-4_cm, 0_cm}});
//   doc.add(front, LineBetween{.from = dart.end(), .to = body.topLeft()});
struct LineBetween {
    CornerRef from{};
    Offset fromOffset{};
    CornerRef to{};
    Offset toOffset{};
    Expr bulge{};
    Expr bulgeAt = 0.5;  // a share of the straight way from the start to the end

    enum class Corner : uint16_t { Start, End };

    struct Names {
        OpId id;
        LineRef line() const { return {id}; }
        CornerRef start() const { return cornerOf(id, Corner::Start); }
        CornerRef end() const { return cornerOf(id, Corner::End); }
    };
};

// Cuts the outline along an internal line and keeps one side. Edges the cut
// shortens keep their names; edges on the discarded side no longer exist.
// When the line enters and leaves through the same edge and both ends of
// that edge are kept, the second piece is cut.farPart(edge).
//
//   Cut{.along = hemLine.line(), .keep = Cut::Side::Left}
struct Cut {
    // Which side to keep, looking along the line from its start.
    enum class Side : uint8_t { Left, Right };

    LineRef along;
    Side keep = Side::Left;

    enum class Edge : uint16_t { Cut };
    enum class Corner : uint16_t { Start, End };

    struct Names {
        OpId id;
        EdgeRef edge() const { return edgeOf(id, Edge::Cut); }
        // Present only where the cut makes a new corner. Where the line
        // starts or ends on an existing corner, that corner keeps its name.
        CornerRef start() const { return cornerOf(id, Corner::Start); }
        CornerRef end() const { return cornerOf(id, Corner::End); }
        EdgeRef farPart(EdgeRef original) const { return passedThrough(std::move(original), id); }
    };
};

// Starting operation: the piece that a Cut in another panel removes. A cut
// plus an offcut of it is a split: two panels that share the cut line and
// follow it when it changes. Edges keep the names they have in the source.
// While that cut is switched off there is no piece: its panel is empty.
//
//   Offcut{.of = hem}      // hem is the OpRef<Cut> in the other panel
struct Offcut {
    OpRef<Cut> of;

    struct Names {
        OpId id;
    };
};

// Completes a half outline by reflecting it across one of its straight
// edges. The whole straight side that edge is part of disappears, with the
// corners between its pieces; everything else exists twice: the original keeps
// its name, the copy is mirror.image(name).
//
//   Mirror{.across = half.left()}
//
// A panel may have several: a quarter is mirrored across one side, then across
// the other, whose two halves are one side by then.
//
//   OpRef<Mirror> first = doc.add(panel, Mirror{.across = quarter.left()});
//   doc.add(panel, Mirror{.across = quarter.bottom()});
//
// By default a mirror is applied last, after every other operation of its
// panel wherever it stands in the list. So you keep working on the half you
// drew, and whatever you add later is mirrored too. With appliedLast = false
// it runs in its place, and later operations work on the whole outline.
struct Mirror {
    EdgeRef across;
    bool appliedLast = true;

    struct Names {
        OpId id;
        EdgeRef image(EdgeRef original) const { return passedThrough(std::move(original), id); }
        CornerRef image(CornerRef original) const { return passedThrough(std::move(original), id); }
    };
};

// Moves one corner by an offset. Because it stores an offset, not a
// position, it keeps working when the outline underneath changes. A free
// curve's handle at that corner moves with it.
//
//   AdjustPoint{.corner = rect.topLeft(), .dx = 0_cm, .dy = -3_cm}
struct AdjustPoint {
    CornerRef corner;
    Expr dx{};
    Expr dy{};

    struct Names {
        OpId id;
    };
};

// Adds a corner on an edge, splitting it in two, and moves it from there by an
// offset: a shoulder, a side seam's waist, a neck or an armhole in one layer.
// The part before the point keeps the edge's name (a seam on it now sews that
// part); the part after it is point.after(edge). A curved edge stays the same
// curve, in two pieces.
// Where on the edge is `at.along`, read as `measured` says: a share of the edge
// (0 its start, 1 its end), which the point keeps when the edge changes, or cm
// from the edge's start or from its end, which it keeps when the edge grows.
//
//   OpRef<AddPoint> shoulder = doc.add(front, AddPoint{.at = {body.top(), 0.3}, .offset = {0_cm, -4_cm}});
//   doc.add(front, AddPoint{.at = {body.top(), neckWidth / 2}, .measured = AddPoint::Measured::FromStart});
struct AddPoint {
    EdgePoint at;
    enum class Measured : uint8_t { Share, FromStart, FromEnd };
    Measured measured = Measured::Share;
    Offset offset{Expr(0.0), Expr(0.0)};

    enum class Corner : uint16_t { Point };

    struct Names {
        OpId id;
        CornerRef corner() const { return cornerOf(id, Corner::Point); }
        EdgeRef after(EdgeRef original) const { return passedThrough(std::move(original), id); }
    };
};

// Makes the outline so far bigger or smaller along the panel's own x and y
// axes, about the middle of its box: 1 keeps the size, 1.1 is a tenth
// bigger. Names and corners stay; lengths change. The scale gizmo (R) keeps
// changing the last one if it is there; otherwise it scales a Rect, a Circle or
// a RingSector's own lengths when they are plain numbers, and only else adds a
// Scale. A Scale layer on top of a shape is therefore something you add by hand.
//
//   Scale{.x = 1.1, .y = 1.0}   // a tenth wider, as tall
//
// An arc stretched more one way than the other stays a circular arc between
// its moved ends, turning through the same angle; a whole circle can only be
// scaled evenly (x and y the same).
struct Scale {
    Expr x = 1.0;
    Expr y = 1.0;

    struct Names {
        OpId id;
    };
};

// Gives one edge its own length, on any edge of any shape: the waist and the
// ankle of trousers (a rectangle's top and bottom share one width), or a
// T-shirt's shoulder, which has no setting of its own. It moves the two corners
// of the edge along the edge's own direction until the edge is `length` long;
// the edges that meet there follow, so a side edge slants. Curved edges: an arc
// stays an arc through the same angle; a free curve keeps its handles where they
// are beside its corners, and is refused only when the handles alone are longer
// than asked. Lines drawn before it keep their places, as they
// do for AdjustPoint, so put this before a Line.
//
// `keeping` says what stays where it is, "start" and "end" following the
// outline counter-clockwise as for Bezier: Middle moves both corners by the
// same amount, Start keeps the start corner, End the end corner. A half panel
// that is mirrored across one of its edges keeps the corner on the mirror.
//
//   SetLength{.edge = rect.top(), .length = waist / 2}
//   SetLength{.edge = half.top(), .length = 12_cm, .keeping = SetLength::Keeping::End}
struct SetLength {
    enum class Keeping : uint8_t { Middle, Start, End };

    EdgeRef edge;
    Expr length;
    Keeping keeping = Keeping::Middle;

    struct Names {
        OpId id;
    };
};

// Gives the distance between the two ends of an internal line, the way SetLength gives an
// edge its length: the knee width of trousers, from one side edge to the other, at any angle.
// The line's two ends must be corners of the outline (a line between two points made on
// edges): they move along the line until it is `length` long, and the edges that meet there
// follow, so a side bends at the knee. For a curved line it is the distance between the ends.
// `keeping` is as for SetLength, with the line's start and end for the edge's.
//
//   SetLineLength{.line = knee.line(), .length = knee_width}
struct SetLineLength {
    LineRef line;
    Expr length;
    SetLength::Keeping keeping = SetLength::Keeping::Middle;

    struct Names {
        OpId id;
    };
};

// Pleats along a straight edge or an arc, spread evenly along it as it is: the waist of a
// pleated skirt. Each pleat's cloth is put in across the whole panel, square to
// the edge, so the panel widens and the edge, folded, keeps its length: a
// seam on it sews only what shows, and the 3D view lays each pleat folded under
// its face before the cloth falls. A knife pleat `depth` deep takes twice its
// depth, its fold laid towards the edge's end or its start; a box pleat is two
// knife pleats laid away from each other, a box twice as wide as the depth
// between them, and takes four times its depth; an inverted box pleat is the
// same two laid towards each other, so the box lies behind and the wide cloth
// between two boxes in front. Each pleat's line must run
// across the panel to a straight side parallel to the edge, crossing no other.
// The edge keeps its name; "start" and "end" follow the outline
// counter-clockwise, as for Bezier.
// A hip line `hipDown` across from the edge fits the pleats to the hips: there the
// panel is `hipWidth` wide with its pleats folded, each as deep as that leaves, and
// from there to the side across they keep that depth; between the edge and the hip
// line they change evenly. With no hip line (0) every pleat is as deep all the way.
// The hip line only shapes the pattern. `stitchedDown` is how far across from the
// edge each pleat is sewn shut, as pleats topstitched over the hips are, with a hip
// line or with none; 0 sews nothing, and the pleats are held by their folds and by
// the seam on the edge alone. Further than the panel reaches is all the way.
// On an arc that curves into its panel, as the inner edge of a ring, the pleats
// fan out: their lines run along the radii to an arc about the same centre, each
// pleat deeper the further it is from the edge, and the ring goes further round by
// the cloth they take, as much at either side. `depth` is measured on the edge.
// Such pleats have no hip line, and the ring with them must stay open.
// Every fold is pressed as a Crease presses a line: turned `angle` degrees at the
// pleated edge (180 is folded flat), kept as firmly as `hold` says, and `opens`
// degrees less at the side across than at the edge, evenly between. Which way a
// fold turns is the pleat's. Each fold is a line with a name, counted from the
// edge's start, a box pleat as two pleats: a Crease on it presses that fold its
// own way, whatever the layer says for the others.
//
//   doc.add(skirt, Pleats{.edge = front.top(), .count = 12, .depth = 3_cm});
//   doc.add(skirt, Pleats{.edge = front.top(), .count = 12, .depth = 3_cm, .hipDown = 18_cm, .hipWidth = 50_cm});
//   doc.add(skirt, Pleats{.edge = front.top(), .count = 6, .depth = 2_cm, .kind = Pleats::Kind::Box});
//   doc.add(flared, Pleats{.edge = ring.inner(), .count = 12, .depth = 2_cm});
//   OpRef<Pleats> soft = doc.add(skirt, Pleats{.edge = front.top(), .count = 12, .depth = 3_cm, .opens = 60_deg});
//   doc.add(skirt, Crease{.line = soft.fold(3), .angle = 90_deg});  // the third pleat's visible fold, a right angle
struct Pleats {
    enum class Kind : uint8_t { TowardsEnd, TowardsStart, Box, InvertedBox };

    EdgeRef edge;
    Expr count;
    Expr depth;
    Expr hipDown = 0_cm;
    Expr hipWidth = 0_cm;
    Expr stitchedDown = 0_cm;
    Kind kind = Kind::TowardsEnd;
    Expr angle = 180_deg;
    Expr hold = 1.0;
    Expr opens = 0_deg;

    struct Names {
        OpId id;
        // The fold that shows, and the inner fold, of pleat `pleat`: 1 is the first from the edge's start.
        LineRef fold(uint16_t pleat) const { return {id, static_cast<uint16_t>(2 * pleat - 1)}; }
        LineRef innerFold(uint16_t pleat) const { return {id, static_cast<uint16_t>(2 * pleat)}; }
    };
};

// An internal line the cloth folds along, as a pattern maker presses a fold with an iron: a knife
// pleat held to the hem, a lapel's roll line, a collar over its stand, a cuff in half. The cloth
// is meant to lie turned `angle` degrees at the line: 180 is folded flat onto itself, 90 a right angle,
// 0 no fold. Positive turns the cloth towards the front of the panel, negative towards its back, whatever
// way the panel lies. `hold` says how firmly it keeps that: 1 holds against the cloth's own weight and
// the body, 0 lets the cloth bend as it does anywhere else, and between the cloth gives way as
// much as that leaves. Turned less than 30 degrees it fades out, in how firmly it holds,
// to no crease where it is not turned at all. It changes no outline: the pattern is cut and sewn as it was. A line
// that a later cut takes away takes its crease with it; a second Crease on the same line replaces the first.
// On a fold of a Pleats layer it replaces what that layer says for the fold: the pleat keeps the way
// it turns, so only the angle's size counts, and it opens from the pleated edge to the side across.
//
//   OpRef<LineBetween> roll = doc.add(lapel, LineBetween{.from = lapel.topButton(), .to = lapel.neckPoint()});
//   doc.add(lapel, Crease{.line = roll.line(), .angle = 160_deg});
//   doc.add(cuff, Crease{.line = middle.line(), .angle = 180_deg, .hold = 0.5});
//
// `opens` is how many degrees less the cloth turns at the line's lower end on the panel than at its
// upper end, evenly between: a pleat pressed shut at the waist and opening towards the hem. A negative
// one turns it further at the lower end. On a level line the left end counts as the upper.
//
//   doc.add(skirt, Crease{.line = fold.line(), .angle = 180_deg, .opens = 80_deg});  // 100 degrees at the hem
struct Crease {
    LineRef line{};
    Expr angle = 180_deg;
    Expr hold = 1.0;
    Expr opens = 0_deg;

    struct Names {
        OpId id;
    };
};

// A dart: a V taken out of an edge and sewn shut, which shapes the flat cloth over a round of the
// body (a back waist over the seat, a shoulder, a bust). It is `width` wide at the edge and `height`
// deep, square to the edge at the middle of its opening, so its two legs are the same length; `depth`
// takes the tip further (or, below 0, less far), for fine tuning.
// The middle of the opening is at `at.along`, read as `measured` says (as a Point's place is).
// The legs are straight, or bowed by `bow` in their middle: concave legs bow into the dart, which
// takes less cloth away between the edge and the tip, and convex legs bow out of it, which takes more.
// The part of the edge before the dart keeps the edge's name, the part after it is dart.after(edge),
// and the legs and the three corners have names of their own, so that the legs can be sewn to each
// other and a later layer can move the tip.
//
// With `fromEdge` above 0 the dart is inside the panel, a diamond (a back waist dart of a shirt): its
// widest place is that far in from the edge, square to it, and it has a second tip, the tail, `tail`
// from the widest place towards the edge. Its four legs are a hole in the cloth; the outline goes in
// to it and out again from the foot, the place on the edge the dart is measured from, by two slits
// that are not edges of the cloth (Edge::seam). Its `height` is from the tail to the tip, half on
// each side of the widest place; `depth` takes the tip further and `tail` the tail, each alone. With `lean` the dart is turned about the middle of
// its widest place, so many degrees from square to the edge towards the edge's end: its four legs stay
// two equal pairs. A dart into an edge does not lean: its legs would not be the same length.
//
//   OpRef<Dart> dart = doc.add(back, Dart{.at = {body.top(), 9_cm}, .width = 2.5_cm, .height = 12_cm});
//   doc.add(Seam::between(back, dart.firstLeg(), back, dart.secondLeg()));
//   doc.add(front, Dart{.at = {body.top(), 0.5}, .measured = AddPoint::Measured::Share, .legs = Dart::Legs::Convex});
//   OpRef<Dart> waist = doc.add(back, Dart{.at = {body.bottom(), 10_cm}, .height = 26_cm, .depth = 1_cm, .fromEdge = 24_cm, .tail = -1_cm});
struct Dart {
    enum class Legs : uint8_t { Straight, Concave, Convex };

    EdgePoint at;
    AddPoint::Measured measured = AddPoint::Measured::FromStart;
    Expr width = 2_cm;
    Expr height = 10_cm;  // from the edge to the tip; inside the panel, from the tail to the tip
    Expr depth = 0_cm;    // how much further the tip is than the height puts it
    Legs legs = Legs::Straight;
    Expr bow = 0.2_cm;  // how far the middle of a concave or convex leg is from the straight line; a straight leg has none
    Expr fromEdge = 0_cm;  // how far in from the edge the widest place is; 0: on the edge, a V
    Expr tail = 0_cm;      // a dart inside the panel: how much further its second tip is than the height puts it, towards the edge
    Expr lean = 0.0;       // a dart inside the panel: degrees its middle line is turned from square to the edge, towards the edge's end

    // How far the tip is from the edge, or inside the panel from the widest place, and how far the tail is
    // from the widest place, of a dart with these numbers.
    static constexpr double toTip(double height, double depth, bool inside) { return (inside ? height / 2.0 : height) + depth; }
    static constexpr double toTail(double height, double tail) { return height / 2.0 + tail; }

    // The most a concave leg of a dart so wide and so deep can bow: bowed more, the two legs would cross
    // each other before the tip. They meet there along the dart's middle line.
    static double mostConcave(double width, double depth) {
        const double leg = std::hypot(width / 2.0, depth);
        return leg / 2.0 * std::tan(std::atan2(width / 2.0, depth) / 2.0);
    }

    // The corners and edges after End and SecondLeg are those of a dart inside the panel alone.
    enum class Corner : uint16_t { Start, Tip, End, Foot, Tail, TailAgain, FootAgain };
    enum class Edge : uint16_t { FirstLeg, SecondLeg, FirstTailLeg, SecondTailLeg, WayIn, WayOut };

    struct Names {
        OpId id;
        CornerRef start() const { return cornerOf(id, Corner::Start); }  // where the first leg leaves the edge
        CornerRef tip() const { return cornerOf(id, Corner::Tip); }
        CornerRef end() const { return cornerOf(id, Corner::End); }
        EdgeRef firstLeg() const { return edgeOf(id, Edge::FirstLeg); }    // from start to the tip
        EdgeRef secondLeg() const { return edgeOf(id, Edge::SecondLeg); }  // from the tip to end
        EdgeRef after(EdgeRef original) const { return passedThrough(std::move(original), id); }
        // Of a dart inside the panel. The outline comes along the edge to the foot, goes in to the tail,
        // round the dart by the first tail leg, the two legs and the second tail leg, and out again.
        CornerRef foot() const { return cornerOf(id, Corner::Foot); }  // on the edge, where the dart is measured from
        CornerRef tail() const { return cornerOf(id, Corner::Tail); }  // the second tip
        CornerRef tailAgain() const { return cornerOf(id, Corner::TailAgain); }  // the same places, on the way out
        CornerRef footAgain() const { return cornerOf(id, Corner::FootAgain); }
        EdgeRef firstTailLeg() const { return edgeOf(id, Edge::FirstTailLeg); }    // from the tail to start
        EdgeRef secondTailLeg() const { return edgeOf(id, Edge::SecondTailLeg); }  // from end to the tail
        EdgeRef wayIn() const { return edgeOf(id, Edge::WayIn); }                  // the slit from the foot to the tail
        EdgeRef wayOut() const { return edgeOf(id, Edge::WayOut); }                // and back
    };
};

using OpData = std::variant<Rect, Circle, RingSector, Instance, Offcut, Curve, Bezier, Line, LineBetween, Cut, Mirror, AdjustPoint, AddPoint, Scale, SetLength, SetLineLength, Pleats, Crease, Dart>;

// True only for the exact types listed in OpData.
template <class T, class Variant>
inline constexpr bool isAlternative = false;
template <class T, class... Ts>
inline constexpr bool isAlternative<T, std::variant<Ts...>> = (std::same_as<T, Ts> || ...);

template <class T>
concept OperationType = isAlternative<T, OpData>;

} // namespace twintailor
