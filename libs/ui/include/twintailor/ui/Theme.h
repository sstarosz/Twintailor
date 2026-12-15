#pragma once
// The window's look: a dark Fusion palette, and the colours that mean
// something. The meanings are the same everywhere in the window:
// teal = driven by a formula, violet = an instance, pink = symmetry,
// blue = a seam, and green its second side where the two are told apart,
// amber = selected, orange = a seam whose edges differ in length,
// lime to cyan = a crease, by how far and which way it turns the cloth,
// a plain deep blue dot = the spot of the cloth pressed last in 3D.
// The teal is #39C5BB: formulas are what the program is about.
//
//   theme::apply(app);
//   painter.setPen(theme::seam);

#include <QColor>
#include <QString>

class QApplication;

namespace twintailor::ui::theme {

inline const QColor formula{57, 197, 187};
inline const QColor instance{191, 158, 242};
inline const QColor symmetry{242, 128, 199};
inline const QColor seam{115, 173, 255};
inline const QColor seamSecond{110, 214, 140};  // a seam's second side, while it is sewn, pointed at or selected
inline const QColor selected{255, 191, 69};
inline const QColor error{255, 107, 97};
inline const QColor uneven{240, 140, 60};  // sewn edges of different lengths: one side is gathered
inline const QColor crease{198, 226, 92};  // a line the cloth folds along, a Crease's or a pleat's, and its angle: a full turn towards the front
inline const QColor creaseBack{96, 214, 232};  // the same, a full turn towards the back
inline const QColor clothSpot{26, 64, 242};  // the spot of the cloth pressed last in 3D, as the 3D view's dot
inline const QColor axisX{230, 99, 99};
inline const QColor axisY{120, 209, 120};
inline const QColor axisZ{110, 150, 240};

inline const QColor text{230, 231, 234};
inline const QColor quiet{154, 158, 167};  // labels and units: still 4.5:1 on the panels
inline const QColor panel{32, 34, 38};
inline const QColor header{43, 45, 50};
inline const QColor field{20, 21, 23};
inline const QColor table{23, 24, 27};
inline const QColor edge{58, 61, 68};  // around a field
inline const QColor hovered{62, 66, 74};  // what a click would take, under the pointer: a button, a menu, a tab, a row
inline const QColor hoveredBand{50, 53, 59};  // a layer's bar under the pointer, quieter than its buttons

// What goes with amber: behind what is selected, its words, and what the pointer would take hold of.
inline const QColor selectedFill{74, 61, 31};
inline const QColor selectedText{255, 210, 122};
inline const QColor chosenFill{61, 51, 32};  // behind a chosen anchor and the length bar's apply
inline const QColor offered{255, 226, 150};
inline const QColor chosenHovered{84, 69, 38};  // a chosen button the pointer is over

// A layer's card in the Attribute Editor: its outline (shut, open, and while
// the panel is shown as of that step) and the band its name sits on.
inline const QColor cardEdge{47, 49, 55};
inline const QColor cardEdgeOpen{59, 62, 69};
inline const QColor cardEdgeViewed{138, 143, 156};
inline const QColor cardBand{26, 27, 30};
inline const QColor cardBandOpen{35, 37, 41};

void apply(QApplication& app);
// The colour of a crease that turns the cloth `angle` degrees: from `creaseBack` at -180 through a quiet grey
// at 0 to `crease` at 180, so that a crease's way and size are seen across the table without reading its number.
QColor creaseColour(double angle);
// The style sheet that writes a widget's words in this colour.
QString textColour(const QColor& colour);
// How every button of a card on the table looks, for the card's own style sheet, which the window's cannot
// reach into: `card` and `apply` are the selectors of the card and of its apply button, "#dartApply".
QString cardButtons(const QString& card, const QString& apply);

} // namespace twintailor::ui::theme
