#pragma once
// Commands that draw and cut (Commands.h).
//
//   const auto made = session.run(AddPanel{.shape = Rect{.width = 20_cm, .height = 10_cm}, .at = {0, 0}});

#include <expected>
#include <string>
#include <string_view>
#include <variant>

#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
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

// The width of a panel at a depth, set from a click on one side (a WidthAt layer): the other side
// is the one across from the click, the depth is how far below the top it was clicked (to a tenth
// of a centimetre) and the width is how wide the panel is there now, for both to be typed over.
// Refused at the top, on a panel with a mirror (set the width of the whole shape), and where no
// side is across.
struct AddWidth {
    static constexpr std::string_view logName = "AddWidth";

    PanelId panel;
    OutlinePoint at;

    struct Done {
        OpRef<WidthAt> width;
        bool splitsSeam = false;  // a side was sewn: its seam now sews only the part before the corner
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
    std::expected<Done, std::string> apply(Document& doc, const Result& before) const;
};

// An internal line between two points of the outline (a LineBetween layer).
// Refused across the mirror of a symmetric panel.
struct AddLine {
    static constexpr std::string_view logName = "AddLine";

    PanelId panel;
    EdgePoint from, to;

    struct Done {
        OpRef<LineBetween> line;
    };
    static constexpr ChangeRules rules() { return {.ifItBreaks = IfItBreaks::Allow}; }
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
