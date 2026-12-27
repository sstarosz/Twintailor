#include "twintailor/ui/CornerCard.h"

#include <QHBoxLayout>

#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

CornerCard::CornerCard(QWidget* parent)
    : CardFor("corner",
              "Corner on the table · Enter keeps · Esc takes the changes back",
              parent) {
    QHBoxLayout* bar = addRow();
    m_x = addNumber(
        bar, Unit::Length, "x", "cornerX",
        "Where the corner is across the table, as its grid counts.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    m_y = addNumber(
        bar, Unit::Length, "y", "cornerY",
        "Where the corner is up the table, as its grid counts.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    for (const ValueField* field : {m_x, m_y}) {
        field->parentWidget()->setMinimumWidth(130);  // "-123.4 cm" whole
    }
    bar->addStretch(1);
    addApplyAndCancel(bar);
}

void CornerCard::open(const session::Outcome::CornerField& what,
                      const QString& x,
                      const QString& y) {
    put(m_x, {}, Limits::any(), x);
    put(m_y, {}, Limits::any(), y);
    m_what = what;
    openAt(*m_x);
}

}  // namespace twintailor::ui
