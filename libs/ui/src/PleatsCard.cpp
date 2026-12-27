#include "twintailor/ui/PleatsCard.h"

#include <QHBoxLayout>
#include <QToolButton>
#include <tuple>
#include <vector>

#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

PleatsCard::PleatsCard(QWidget* parent)
    : CardFor("pleats",
              "Pleats · Enter keeps them · Esc takes them back",
              parent) {
    setStyleSheet(styleSheet() + QString("#pleatsHipCaption { color: %1; padding: 0 4px; }").arg(theme::formula.name()));

    QHBoxLayout* bar = addRow();
    m_count = addNumber(bar, Unit::None, "pleats", "pleatsCount",
                        "How many pleats, spread evenly along the edge.\nPress on the number and pull sideways to change it.");
    m_count->setDragStep(0.05);
    m_depth = addNumber(bar, Unit::Length, "deep", "pleatsDepth",
                        "How far each pleat folds under the cloth beside it. The table shows the cloth it hides darker: twice as wide.\n"
                        "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");
    bar->addStretch(1);
    addApplyAndCancel(bar, "Take the pleats back · Esc");

    // Which way they are laid, on a row of its own: with the numbers the card would be too wide.
    QHBoxLayout* laid = addRow("Laid", "pleatsLaidCaption");
    const auto kind = [&](Pleats::Kind which, const char* name, const char* word, const char* tip) {
        QToolButton* button = addChoice(laid, name, word, tip);
        connect(button, &QToolButton::clicked, this, [this, which] {
            if (m_what) {
                emit kindChosen(which);
            }
            m_count->setFocus();
        });
        m_kinds[static_cast<std::size_t>(which)] = button;
    };
    kind(Pleats::Kind::TowardsStart, "pleatsTowardsStart", "", "Knife pleats, all laid this way");
    kind(Pleats::Kind::TowardsEnd, "pleatsTowardsEnd", "", "Knife pleats, all laid this way");
    kind(Pleats::Kind::Box, "pleatsBox", "Box", "Box pleats: two knife pleats laid away from each other, with a box between them");
    kind(Pleats::Kind::InvertedBox, "pleatsInvertedBox", "Inverted",
         "Inverted box pleats: two knife pleats laid towards each other, with the box behind them and the wide cloth in front");
    laid->addStretch(1);

    QHBoxLayout* hips = addRow("Hip line", "pleatsHipCaption",
                               "For a skirt: the pleats fit the hips. They get shallower from the pleated edge down to the hip line, "
                               "so the panel is as wide there as the hips need.\nThe table draws it in teal.");
    m_hipDown =
        addNumber(hips, Unit::Length, "down", "pleatsHipDown",
                  "How far down from the pleated edge the hip line is.\n0 cm: no hip line, and the pleats open towards the other side.");
    m_hipWidth = addNumber(hips, Unit::Length, "wide folded", "pleatsHipWidth",
                           "How wide the panel is at the hip line with its pleats folded: for a skirt of two panels, half the hips.");
    hips->addStretch(1);

    QHBoxLayout* stitches = addRow("Stitched", "pleatsStitchedCaption",
                                   "Each pleat sewn shut from the pleated edge down, as pleats topstitched over the hips are.");
    m_stitchedDown = addNumber(stitches, Unit::Length, "down", "pleatsStitchedDown",
                               "How far down from the pleated edge each pleat is sewn shut.\n"
                               "0 cm: not at all, and the pleats are held by their folds and by the seam on the edge alone.\n"
                               "As far as the hip line: flat over the hips and free under them. Longer than the panel: all the way.");
    stitches->addStretch(1);

    QHBoxLayout* folds = addRow(
        "Folds", "pleatsFoldsCaption",
        "How every fold of these pleats is pressed, as a crease.\nOne fold can have numbers of its own: click it with the Crease tool, or double-click it in the edge mode (3).");
    m_angle = addNumber(
        folds, Unit::Angle, "folded", "pleatsAngle",
        "How far the cloth is turned at each fold, at the pleated edge.\n180: folded flat, a pressed pleat. Less: a softer, open fold. 0: not pressed at all.");
    m_hold = addNumber(folds, Unit::Fraction, "hold", "pleatsHold",
                       "How firmly each fold keeps its angle.\n100 %: against the cloth's weight and the body. 0 %: not at all.");
    m_opens = addNumber(
        folds, Unit::Angle, "opens", "pleatsOpens",
        "How much less each fold is turned at the other side than at the pleated edge, evenly between.\n60: pressed at the waist and opening towards the hem.");
    folds->addStretch(1);
}

void PleatsCard::open(const session::Outcome::PleatsField& what,
                      const Shown& shown) {
    const std::vector<Field> limited = fields(Pleats{});  // a pull stops at what the layer takes, and a count is whole
    for (const auto& [field, id, text] : {std::tuple{m_count, what.count, shown.count},
                                          {m_depth, what.depth, shown.depth},
                                          {m_hipDown, what.hipDown, shown.hipDown},
                                          {m_hipWidth, what.hipWidth, shown.hipWidth},
                                          {m_stitchedDown, what.stitchedDown, shown.stitchedDown},
                                          {m_angle, what.angle, shown.angle},
                                          {m_hold, what.hold, shown.hold},
                                          {m_opens, what.opens, shown.opens}}) {
        put(field, id, limited.at(id.index).limits, text);
    }
    m_hipDown->setEnabled(shown.hipLine);
    m_hipWidth->setEnabled(shown.hipLine);
    kindButton(Pleats::Kind::TowardsEnd)->setText(shown.towardsEnd);
    kindButton(Pleats::Kind::TowardsStart)->setText(shown.towardsStart);
    showKind(shown.kind);
    m_what = what;
    openAt(*m_count);
}

void PleatsCard::showKind(Pleats::Kind kind) const { kindButton(kind)->setChecked(true); }

}  // namespace twintailor::ui
