#pragma once
// The tools a person works with, the same in every window and both views:
// Select (Q), Move (W), Rotate (E) and Scale (R) select and work on a panel
// in 2D and 3D alike, as in Maya; Measure and Measure along work in 3D; the others draw
// on the table. Which one is
// in use is kept by session::Drafting, with the selection. Each tool and each
// selection mode has its name and a hint for the help line here, so that both
// views and the shelf say the same words.
//
//   drafting.tool = session::Tool::Rotate;
//   say(std::format("{}: {}", session::nameOf(tool), session::hintFor(tool)));
//   if (const std::optional<session::GizmoMode> mode = session::gizmoOf(drafting.tool)) showGizmo(*mode);

#include <optional>

namespace twintailor::session {

// Sew joins one edge to one edge in two clicks; Sew several joins edges to edges, M to N, a side at a time.
// Pleats folds cloth along a straight edge or the inner edge of a ring; Crease along an internal line; Dart takes a V out of an edge.
// Curve bends an edge or a line into an arc with a circle in its middle to drag; Free curve gives an edge two handles.
enum class Tool { Select, Move, Rotate, Scale, Rectangle, Circle, Ring, Point, Dart, Curve, FreeCurve, Line, Length, Mirror, Pleats, Crease, Cut, Split, Sew, SewSeveral, Measure, MeasureAlong };

// A tool's name, for its button and the help line.
constexpr const char* nameOf(Tool tool) {
    switch (tool) {
    case Tool::Select: return "Select";
    case Tool::Move: return "Move";
    case Tool::Rotate: return "Rotate";
    case Tool::Scale: return "Scale";
    case Tool::Rectangle: return "Rectangle";
    case Tool::Circle: return "Circle";
    case Tool::Ring: return "Ring";
    case Tool::Point: return "Point";
    case Tool::Dart: return "Dart";
    case Tool::Curve: return "Curve";
    case Tool::FreeCurve: return "Free curve";
    case Tool::Line: return "Line";
    case Tool::Length: return "Length";
    case Tool::Mirror: return "Mirror";
    case Tool::Pleats: return "Pleats";
    case Tool::Crease: return "Crease";
    case Tool::Cut: return "Cut";
    case Tool::Split: return "Split";
    case Tool::Sew: return "Sew";
    case Tool::SewSeveral: return "Sew several";
    case Tool::Measure: return "Measure";
    case Tool::MeasureAlong: return "Measure along";
    }
    return "";
}

// A few words on what to do with a tool, for the help line.
constexpr const char* hintFor(Tool tool) {
    switch (tool) {
    case Tool::Select:
        return "Shift holds a drag to one axis, Ctrl snaps to the grid. Shift-click or a box selects several panels; a box on one panel selects its corners. Delete removes; Ctrl+C, V and D copy.";
    case Tool::Move:
        return "Drag an arrow to move along it, a square to move in its plane. Ctrl: whole centimetres.";
    case Tool::Rotate:
        return "Drag a ring to turn about its axis. Ctrl: steps of 15°.";
    case Tool::Scale:
        return "Drag a handle to stretch along it, the middle to scale evenly. Ctrl: steps of 10 %.";
    case Tool::Rectangle:
        return "Drag on the table.";
    case Tool::Circle:
        return "Drag from the centre out.";
    case Tool::Ring:
        return "Click on the table.";
    case Tool::Point:
        return "Click an edge: a point goes there. Drag it to move it; double-click it to type how far it is from the corner.";
    case Tool::Dart:
        return "Click an edge: a dart goes into it, sewn shut. Press inside a panel and drag: a dart with two tips is drawn from one tip to the other, leaning as you draw it; Ctrl: square to its edge, or 45°. A click inside puts one of the usual size. Then drag its points to correct it, or type its numbers in its card.";
    case Tool::Curve:
        return "Click an edge or a line: it bends into an arc. Drag the circle in its middle to shape it.";
    case Tool::FreeCurve:
        return "Click an edge: it becomes a free curve. Drag its two handles to shape it.";
    case Tool::Line:
        return "Click where it starts, then where it ends.";
    case Tool::Length:
        return "Click an edge or a line, then type its length: a waist and an ankle can differ, and so can a knee.";
    case Tool::Mirror:
        return "Click a straight edge.";
    case Tool::Pleats:
        return "Click a straight edge, or the inner edge of a ring: pleats are spread evenly along it, to the side across; on a ring they fan out. Then type how many and how deep, and choose which way they turn.";
    case Tool::Crease:
        return "Click an internal line: the cloth folds along it, flat towards the front, and a card opens with its angle, hold and opening. Click it again to fold the other way. Click a fold of a pleat to give that one fold numbers of its own.";
    case Tool::Cut:
        return "Click a line across a panel, then the piece that stays.";
    case Tool::Split:
        return "Click an internal line.";
    case Tool::Sew:
        return "Click an edge near the end where it starts, then the edge to sew it to: it runs the way that sews the two straight, and start meets start.";
    case Tool::SewSeveral:
        return "Click the edges of one side, the first near the end where it starts; the others run the way that sews it straight, and edges that meet are sewn in the order round the outline. A chosen one clicked again turns round, Backspace or Ctrl+Z takes the last back. Enter, then the other side, and Enter sews. Esc drops it. With a seam selected, it opens that seam to change it.";
    case Tool::Measure:
        return "Click the body in 3D to measure round it, level. Shift-click: straight across an arm or a leg. With one edge selected on the table: names its length, to use in formulas.";
    case Tool::MeasureAlong:
        return "Click two spots on the body in 3D to measure the way along the skin between them. Ctrl-click adds a spot on the way.";
    }
    return "";
}

// The tools whose clicks in 3D are on the body: they measure it.
constexpr bool measuring(Tool tool) { return tool == Tool::Measure || tool == Tool::MeasureAlong; }

// What a click or a box takes on the table with Select: panels, with the corners
// and handles of the chosen one; corners of any panel; edges; or seams. The
// drawing tools pick what they need in any of them.
enum class SelectionMode { Panel, Corner, Edge, Seam };

// What a click takes in a selection mode, and the keys that go with it. `oneSeam`: in the seam mode one seam is
// chosen, and what can be done with it is said.
constexpr const char* hintFor(SelectionMode mode, bool oneSeam = false) {
    if (mode == SelectionMode::Panel) return "Panel mode: a click or a box takes panels; the chosen panel's corners and handles drag. 2 chooses corners, 3 edges, 4 seams.";
    if (mode == SelectionMode::Corner)
        return "Corner mode: click or drag any corner, or box several; Shift or Ctrl adds. Delete removes added points. Esc: panels.";
    if (mode == SelectionMode::Edge)
        return "Edge mode: click an edge or a line, or drag a box across several; Shift or Ctrl adds. S sews two; V curves one, M mirrors, T names its length. Double-click a crease or a pleat's fold to set it. Esc: panels.";
    if (oneSeam)
        return "Drag a bar at an end of the seam along the outline to shorten or extend it. Click a notch (the short mark across an edge) to turn its stretch round; Shift+S opens the seam to change more; Delete removes it. Esc goes back to panels.";
    return "Seam mode: click a seam to choose it, then drag its ends to shorten or extend it. Click a sewn edge or its dotted link, or drag a box across edges; Shift or Ctrl adds. Esc goes back to panels.";
}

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
