#pragma once

#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "twintailor/core/Drawing.h"
#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/core/Operations.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor {
class Document;
struct Result;
}  // namespace twintailor

namespace twintailor::session {

// Each adds layers, so a problem it leaves behind is shown there, not refused.
// A point or an edge shown on the mirrored side of a symmetric panel stands for
// the drawn side's.

// A new panel with its starting shape: a rectangle has its bottom left corner at
// `at` on the table, a circle or a ring its centre. With no name it gets the
// first free one of its kind: "panel1", "circle1", "ring1".
struct AddPanel {
    static constexpr std::string_view logName = "AddPanel";

    std::variant<Rect, Circle, RingSector> shape;
    Vec2 at;
    std::string name{};

    struct Done {
        PanelId panel;
        OpId shape;  // the starting layer: OpRef<Rect>(shape) names its edges
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// An edge made a free curve (a Bezier layer) that starts as the edge is: a
// straight one stays straight until a handle moves, an arc is followed. Refused
// for an edge that is a free curve already, and for a whole circle.
struct CurveEdge {
    static constexpr std::string_view logName = "CurveEdge";

    PanelId panel;
    EdgeRef edge;

    struct Done {
        OpRef<Bezier> curve;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// A handle of a free curve moved by as much, on the table. A handle that a
// formula sets is refused, with why (handleLock).
struct MoveCurveHandle {
    static constexpr std::string_view logName = "MoveCurveHandle";

    PanelId panel;
    EdgeRef edge;
    bool endHandle{};  // the handle at the edge's end, not its start
    Vec2 by;           // on the table, in cm

    static constexpr ChangeRules rules() { return {.grows = Grows::WhereDragged}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// A corner added on an edge (an AddPoint layer), splitting it in two: `at` says where as a
// share of the edge, and the layer keeps it in cm from the end it is nearer to, to a tenth of a centimetre; beside
// a point a layer put on the edge, from the other end, so that it stays where it is when that point is moved. A seam over
// the edge passes the new corner: it stays whole, its ends where they were.
struct AddCorner {
    static constexpr std::string_view logName = "AddCorner";

    PanelId panel;
    EdgePoint at;

    struct Done {
        CornerRef corner;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// A dart put in an edge (a Dart layer) with its middle at `at`, a share of the edge: the layer keeps it in cm
// from the end it is nearer to, as a point's place. It is 2 cm wide and 10 cm deep with straight legs, or a
// quarter of a short edge wide and five times as deep. Its two legs are sewn to each other, and a seam over the
// edge sews the edge on either side of the dart, divided there into two seams.
//
// With `fromEdge` above 0 the dart is inside the panel, a diamond that far in from `at`, its foot: 2 cm wide,
// 10 cm deep and with a tail of 8 cm, or as much smaller as the panel has room for. Its legs are sewn to each
// other from the tail to the tip, and a seam over the edge stays one seam, which passes the foot.
struct AddDart {
    static constexpr std::string_view logName = "AddDart";

    PanelId panel;
    EdgePoint at;
    double fromEdge = 0.0;  // cm
    double depth = 10.0;    // cm, of a dart inside the panel
    double tail = 8.0;      // cm
    double lean = 0.0;      // degrees from square to the edge, towards its end as the edge is shown

    struct Done {
        OpRef<Dart> dart;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// Where a line starts or ends: a corner of the outline or the end of another line;
// a place on an edge, which gets a corner (an AddPoint layer); or a place inside the
// panel, in the panel's own coordinates, which is an offset (to a tenth of a
// centimetre) from the nearest corner or line end.
using LineEnd = std::variant<CornerRef, EdgePoint, Vec2>;

// The lean a dart gets that was drawn or turned by hand so many degrees from square to its edge: as it was
// drawn, to a tenth of a degree, at most 80. Snapping, it is square to its edge or leans 45 degrees.
double leanByHand(double degrees,
                  bool snapping);

// The seams a dart has, made for one that is in the document: its legs sewn to each other, on the drawn half
// and on each image, and the seams over its edge on either side of it. AddDart does this, and so does a dart
// switched on again in the layers. `before` has the panels without the dart.
void sewDart(Document& doc,
             const Result& before,
             OpRef<Dart> dart);
// And taken away, for a dart that was removed or switched off: the seams' ends on the part of its edge after
// it go back onto the whole edge, so that a seam over the edge stays sewn. The seam of a removed dart's legs
// goes; that of a dart switched off stays in the document and sews nothing until the dart is switched on.
// `before` has the panels with the dart.
void unsewDart(Document& doc,
               const Result& before,
               OpId dart);

// Where a dart inside a panel, clicked at `inside` (in the panel's own coordinates), is measured from: its foot,
// the place of an edge square under it, and how far in it is from there. The edge is the one the dart stands
// most upright on, along the cloth's grain (a hem before a sloping shoulder, a shoulder before a side seam); of
// two it stands as upright on, within 5 degrees, the nearer. Nothing for a place the outline has no edge square
// under.
//
// With `toward`, the dart was drawn by hand from `inside` to there: it leans as it was drawn from square to
// the edge it is most nearly square to, as far as leanByHand says, so its tips are where it was pressed and
// where the pointer is. `snapping`, the tip where it was pressed stays there still, wherever the pointer
// goes; the other is as far from it, the way the dart leans, as the pointer went that way. Its widest place
// is half way between its tips. Drawn under 1 cm long it is as one clicked.
struct DartFoot {
    OutlinePoint foot{};
    double fromEdge = 0.0;  // cm, to its widest place
    double depth = 10.0;    // cm
    double tail = 8.0;      // cm
    double lean = 0.0;      // degrees
    Vec2 widest{};          // the middle of its widest place, in the pattern's coordinates
};
std::optional<DartFoot> dartFootFor(const Pattern& pattern,
                                    Vec2 inside,
                                    std::optional<Vec2> toward = {},
                                    bool snapping = false);

// An internal line between two places: one LineBetween layer, after an AddPoint layer
// for each end on an edge, its place kept as AddCorner keeps one. Refused across the mirror of a symmetric panel, and for a
// place inside a mirrored panel. A seam over an edge that gets a corner stays whole.
struct AddLine {
    static constexpr std::string_view logName = "AddLine";

    PanelId panel;
    LineEnd from, to;

    struct Done {
        OpRef<LineBetween> line;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// One end of an internal line put somewhere else. On a corner, the end of another line or a place on an
// edge (which gets a corner, as with AddLine) the end is that corner's from then on and follows it; at a
// place inside the panel it stays with the corner it had, that far from it. Where the corner is made by a
// later layer, the line's layer goes below that one if it can. A line another operation drew, an end whose
// place a formula gives, and a place across the mirror of a symmetric panel are refused with why.
struct MoveLineEnd {
    static constexpr std::string_view logName = "MoveLineEnd";

    PanelId panel;
    LineRef line;
    LineBetween::Corner end{};
    LineEnd to;

    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Refuse, .grows = Grows::WhereDragged}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// An internal line made to bulge, or straightened: its Bulge field, and Bulge at, where along the line it
// is highest. With a point (in the panel's own coordinates) the top of the curve goes there; without, a straight line gets a
// gentle bend, `gently` times the usual one. A line another operation drew, one whose
// bulge a formula gives, and a bend that would take the line out of the panel are
// refused with why.
struct BendLine {
    static constexpr std::string_view logName = "BendLine";

    PanelId panel;
    LineRef line;
    std::optional<Vec2> through;
    double gently = 1.0;

    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Refuse, .grows = Grows::WhereDragged}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// An edge bent into an arc, or its arc changed: the Bulge of the arc layer that bends it, made when
// there is none. With a point (in the panel's own coordinates) the arc passes through it; without, a
// straight edge gets a gentle bend outwards, `gently` times the usual one. On a symmetric panel the
// original edge is bent, and its image follows. An edge that is round or a free curve already, a bulge a
// formula gives, and a bend that breaks the panel are refused with why.
struct ArcEdge {
    static constexpr std::string_view logName = "ArcEdge";

    PanelId panel;
    EdgeRef edge;
    std::optional<Vec2> through;
    double gently = 1.0;

    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Refuse, .grows = Grows::WhereDragged}; }
    std::expected<Nothing, std::string> apply(Document& doc,
                                              const Result& before) const;
};

// A panel cut along a line, keeping one side. Refused, with why, where the cut itself cannot be made (it would
// keep nothing of the panel): no layer is added.
struct CutPanel {
    static constexpr std::string_view logName = "CutPanel";

    PanelId panel;
    LineRef line;
    Cut::Side keep = Cut::Side::Left;

    struct Done {
        OpRef<Cut> cut;
    };
    // The piece that stays is cut where it lies: it keeps its place on the table and in space.
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow, .grows = Grows::WhereDragged}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// An internal line given a crease (a Crease layer): folded flat towards the front of the panel, held firmly.
// A line that has one already is turned the other way, towards the back, and back again; its angle is
// kept, so that a lapel's 160 degrees stays. A line whose crease has a formula for its angle is refused,
// with why: change the formula, or the layer.
// A fold of a pleat (a line of a Pleats layer) is given a Crease layer of its own with the numbers the fold
// has, to be changed there: the other folds keep the Pleats layer's. One that has its own already is
// refused, with where its numbers are: the pleat sets which way it turns.
struct FoldLine {
    static constexpr std::string_view logName = "FoldLine";

    PanelId panel;
    LineRef line;

    struct Done {
        OpRef<Crease> crease;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Refuse}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// A panel cut along a line into two: it keeps what is left of the line, and a new
// panel, "<name> part1", is what the cut takes off it.
struct SplitPanel {
    static constexpr std::string_view logName = "SplitPanel";

    PanelId panel;
    LineRef line;

    struct Done {
        PanelId part;
    };
    // The piece that stays is cut where it lies: it keeps its place on the table and in space.
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow, .grows = Grows::WhereDragged}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// A half panel completed by its mirror image across one of its edges.
struct AddMirror {
    static constexpr std::string_view logName = "AddMirror";

    PanelId panel;
    EdgeRef across;

    struct Done {
        OpRef<Mirror> mirror;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

// Pleats spread evenly along a straight edge or the inner edge of a ring (a Pleats
// layer), knife pleats turned towards the edge's end: about one every 4 cm, each half
// as deep as the room it has, to the nearest half centimetre, and on a ring no deeper
// than leaves the ring open. Refused, with why, where pleats cannot go.
struct AddPleats {
    static constexpr std::string_view logName = "AddPleats";

    PanelId panel;
    EdgeRef edge;

    struct Done {
        OpRef<Pleats> pleats;
    };
    std::expected<Done, std::string> apply(Document& doc,
                                           const Result& before) const;
};

}  // namespace twintailor::session
