#pragma once
// The tools a person works with, the same in every window and both views:
// Select (Q), Move (W), Rotate (E) and Scale (R) select and work on a panel
// in 2D and 3D alike, as in Maya; Measure and Measure along work in 3D; the others draw
// on the table. Which one is
// in use is kept by session::Drafting, with the selection.
//
//   drafting.tool = session::Tool::Rotate;
//   if (const std::optional<session::GizmoMode> mode = session::gizmoOf(drafting.tool)) showGizmo(*mode);

#include <optional>

namespace twintailor::session {

// Sew joins one edge to one edge in two clicks; Sew several joins edges to edges, M to N, a side at a time.
// Pleats folds cloth along a straight edge or the inner edge of a ring; Crease along an internal line; Dart takes a V out of an edge.
// Curve bends an edge or a line into an arc with a circle in its middle to drag; Free curve gives an edge two handles.
enum class Tool { Select, Move, Rotate, Scale, Rectangle, Circle, Ring, Point, Dart, Curve, FreeCurve, Line, Length, Mirror, Pleats, Crease, Cut, Split, Sew, SewSeveral, Measure, MeasureAlong };

// The tools whose clicks in 3D are on the body: they measure it.
constexpr bool measuring(Tool tool) { return tool == Tool::Measure || tool == Tool::MeasureAlong; }

// What a click or a box takes on the table with Select: panels, with the corners
// and handles of the chosen one; corners of any panel; edges; or seams. The
// drawing tools pick what they need in any of them.
enum class SelectionMode { Panel, Corner, Edge, Seam };

// What a gizmo does, in both views: W, E and R.
enum class GizmoMode { Move, Rotate, Scale };

// The gizmo a tool shows on the selected panel; none for Select and the drawing tools.
constexpr std::optional<GizmoMode> gizmoOf(Tool tool) {
    switch (tool) {
    case Tool::Move: return GizmoMode::Move;
    case Tool::Rotate: return GizmoMode::Rotate;
    case Tool::Scale: return GizmoMode::Scale;
    default: return std::nullopt;
    }
}

// What a drag does that starts on cloth in the 3D view (a gizmo's handle comes
// first). While the cloth plays it is pulled, whatever the tool; paused, Select
// (Q) pulls it, and it runs while it is held. A paused cloth that is not pulled
// stands still: Move carries the selected panel, drape and all, and anything
// else is only a click.
// With the Measure tools a drag does nothing: their clicks are for the body.
//
//   if (clothDrag(tool, draped, playing, hit == selected) == ClothDrag::Carry) ...
enum class ClothDrag { Nothing, Carry, Pull };
constexpr ClothDrag clothDrag(Tool tool, bool draped, bool playing, bool onSelected) {
    if (measuring(tool)) return ClothDrag::Nothing;
    if (draped && (playing || tool == Tool::Select)) return ClothDrag::Pull;
    if (tool == Tool::Move && onSelected) return ClothDrag::Carry;
    return ClothDrag::Nothing;
}

} // namespace twintailor::session
