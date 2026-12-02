#pragma once
// Commands that draw and cut (Commands.h).
//
//   const auto made = session.run(AddPanel{.shape = Rect{.width = 20_cm, .height = 10_cm}, .at = {0, 0}});

#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "twintailor/core/Document.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Math.h"
#include "twintailor/session/ChangeRules.h"

namespace twintailor::session {

// Each adds layers, so a problem it leaves behind is shown there, not refused.
// A point or an edge shown on the mirrored side of a symmetric panel stands for
// the drawn side's.

// A new panel with its starting shape: a rectangle has its bottom left corner at
// `at` on the table, a circle or a ring its centre. With no name it gets the
// first free one of its kind: "panel1", "circle1", "skirt1".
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
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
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
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A handle of a free curve moved by as much, on the table. A handle that a
// formula sets is refused, with why (handleLock).
struct MoveCurveHandle {
    static constexpr std::string_view logName = "MoveCurveHandle";

    PanelId panel;
    EdgeRef edge;
    bool endHandle{};  // the handle at the edge's end, not its start
    Vec2 by;           // on the table, in cm

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.grows = Grows::WhereDragged}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A corner added on an edge (an AddPoint layer), splitting it in two.
struct AddCorner {
    static constexpr std::string_view logName = "AddCorner";

    PanelId panel;
    EdgePoint at;

    struct Done {
        CornerRef corner;
        bool splitsSeam = false;  // the edge was sewn: its seam now sews only the part before the corner
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// Where a line starts or ends: a corner of the outline or the end of another line;
// a place on an edge, which gets a corner (an AddPoint layer); or a place inside the
// panel, in the panel's own coordinates, which is an offset (to a tenth of a
// centimetre) from the nearest corner of the outline.
using LineEnd = std::variant<CornerRef, EdgePoint, Vec2>;

// An internal line between two places: one LineBetween layer, after an AddPoint layer
// for each end on an edge. Refused across the mirror of a symmetric panel, and for a
// place inside a mirrored panel.
struct AddLine {
    static constexpr std::string_view logName = "AddLine";

    PanelId panel;
    LineEnd from, to;

    struct Done {
        OpRef<LineBetween> line;
        bool splitsSeam = false;  // an end was made on a sewn edge: its seam now sews only the part before the corner
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// An internal line made to bulge, or straightened: its Bulge field. With a point (in the
// panel's own coordinates) the arc passes through it; without, a straight line gets a
// gentle bend, `gently` times the usual one. A line another operation drew, one whose
// bulge a formula gives, and a bend that would take the line out of the panel are
// refused with why.
struct BendLine {
    static constexpr std::string_view logName = "BendLine";

    PanelId panel;
    LineRef line;
    std::optional<Vec2> through;
    double gently = 1.0;

    using Done = Nothing;
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Refuse, .grows = Grows::WhereDragged}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// One end of an internal line carried on to where it meets an edge or another line (the first it
// meets, unless one is given), or cut back to where it crosses a given one: along the line itself, or along its own circle when it is
// curved. On an edge the end gets a corner (an AddPoint layer placed before the line); on
// another line it is an offset from the nearest corner of the outline. Refused, with why, for a
// line another layer drew, one whose bulge is a formula, an edge a later layer works on, a
// target the line does not meet, and a result that would take the line out of the panel.
struct ExtendLine {
    static constexpr std::string_view logName = "ExtendLine";

    PanelId panel;
    LineRef line;
    bool atEnd = true;  // the line's end moves; false: its start
    std::optional<std::variant<EdgeRef, LineRef>> to;  // none: the first edge or line it meets going on

    struct Done {
        bool splitsSeam = false;  // the end is a new corner on a sewn edge: its seam now sews only the part before it
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Refuse}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// A panel cut along a line, keeping one side.
struct CutPanel {
    static constexpr std::string_view logName = "CutPanel";

    PanelId panel;
    LineRef line;
    Cut::Side keep = Cut::Side::Left;

    struct Done {
        OpRef<Cut> cut;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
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
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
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
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

} // namespace twintailor::session
