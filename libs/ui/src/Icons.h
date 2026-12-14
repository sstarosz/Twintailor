#pragma once
// The window's icons, drawn in code on a 24-unit grid (no image files), in
// the colour asked for. The shapes are the mockup's.
//
//   QAction* point = shelf->addAction(icon(Icon::Point), "Point");

#include <QColor>
#include <QIcon>

#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

enum class Icon {
    Select, Move, Rotate, Scale, Rectangle, Circle, Ring, Point, Dart, Curve, Line, Mirror, Pleats, Crease, Cut, Split, Sew, SewSeveral, Pull,
    Undo, Redo, Play, Pause, Reset, ResetSelected, Body, Mesh, Lengths,
    SpaceOnly, TableOnly, SideBySide, Stacked, Eye, EyeShut, Lock, Plus, Copy, Instance, Delete, Folder, Twist,
    Active, Inactive, Solid, SeeThrough, Problem, PanelMode, CornerMode, EdgeMode, SeamMode, Measure, MeasureAlong, Fabric, SetLength,
};

QIcon icon(Icon which, QColor colour = theme::text);

} // namespace twintailor::ui
