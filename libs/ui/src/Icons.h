#pragma once

#include <cstdint>
#include <QColor>
#include <QIcon>
#include <QString>

#include "twintailor/ui/Theme.h"

class QToolButton;
class QWidget;

namespace twintailor::ui {

enum class Icon : uint8_t {
    Select,
    Move,
    Rotate,
    Scale,
    Rectangle,
    Circle,
    Ring,
    Point,
    Dart,
    Curve,
    FreeCurve,
    Line,
    Mirror,
    Pleats,
    Crease,
    Cut,
    Split,
    Sew,
    SewSeveral,
    Undo,
    Redo,
    Play,
    Pause,
    Reset,
    ResetSelected,
    Body,
    Mesh,
    Lengths,
    SpaceOnly,
    TableOnly,
    SideBySide,
    Stacked,
    Eye,
    EyeShut,
    Lock,
    Plus,
    Rename,
    Copy,
    Instance,
    Delete,
    Folder,
    Twist,
    Active,
    Inactive,
    Freeze,
    Solid,
    SeeThrough,
    Problem,
    PanelMode,
    CornerMode,
    EdgeMode,
    SeamMode,
    Measure,
    MeasureAlong,
    Fabric,
    SetLength,
    NewFile,
    OpenFile,
    SaveFile,
    FormulaToNumber,
};

// With a grey, faint picture for a button that is switched off.
QIcon icon(Icon which,
           QColor colour = theme::text);

// A fabric's colour, for its row or entry in a list.
QIcon swatch(QColor colour);

// A small button in a row of a dock: its picture alone, flat until the pointer is on it, with its words in the
// tooltip.
QToolButton* smallButton(Icon which,
                         QColor colour,
                         const QString& tip,
                         QWidget* parent);

}  // namespace twintailor::ui
