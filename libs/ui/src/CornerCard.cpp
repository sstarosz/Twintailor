#include "twintailor/ui/CornerCard.h"

#include <QHBoxLayout>

#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

CornerCard::CornerCard(QWidget* parent) : CardFor("corner", "Corner on the table · Enter keeps · Esc takes the changes back", parent) {
    QHBoxLayout* bar = addRow();
    x_ = addNumber(bar, Unit::Length, "x", "cornerX", "Where the corner is across the table, as its grid counts.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    y_ = addNumber(bar, Unit::Length, "y", "cornerY", "Where the corner is up the table, as its grid counts.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    for (const ValueField* field : {x_, y_}) field->parentWidget()->setMinimumWidth(130);  // "-123.4 cm" whole
    bar->addStretch(1);
    addApplyAndCancel(bar);
}

void CornerCard::open(const session::Outcome::CornerField& what, const QString& x, const QString& y) {
    put(x_, {}, Limits::any(), x);
    put(y_, {}, Limits::any(), y);
    what_ = what;
    openAt(*x_);
}

} // namespace twintailor::ui
