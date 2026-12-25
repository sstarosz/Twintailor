#include "twintailor/ui/CreaseCard.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <tuple>
#include <vector>

#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

CreaseCard::CreaseCard(QWidget* parent) : CardFor("crease", {}, parent) {
    QHBoxLayout* numbers = addRow();
    angle_ = addNumber(numbers, Unit::Angle, "folded", "creaseAngle",
                       "How far the cloth is turned at the line, at its upper end.\n180: folded flat, pressed. Less: a softer, open fold. 0: no crease.\n"
                       "Below 0 it turns towards the back of the panel; on a pleat's fold the pleat sets the way, and only the size counts.\n"
                       "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");
    hold_ = addNumber(numbers, Unit::Fraction, "hold", "creaseHold",
                      "How firmly the crease keeps its angle.\n100 %: against the cloth's weight and the body. 0 %: not at all.\n"
                      "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");
    opens_ = addNumber(numbers, Unit::Angle, "opens", "creaseOpens",
                       "How much less the cloth is turned at the line's lower end than at its upper end, evenly between.\n80: pressed at the waist and opening towards the hem.\n"
                       "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");
    numbers->addStretch(1);
    QHBoxLayout* bar = addRow();
    bar->addStretch(1);
    addApplyAndCancel(bar);
    remove_ = addButton(bar, "creaseRemove", "Delete", {});
    connect(remove_, &QToolButton::clicked, this, [this] {
        if (what_) remove(what_->layer);
    });
}

void CreaseCard::open(const session::Outcome::CreaseField& what, const Shown& shown) {
    const std::vector<Field> limited = fields(Crease{});  // a pull stops at what the layer takes
    for (const auto& [field, id, text] : {std::tuple{angle_, what.angle, shown.angle}, {hold_, what.hold, shown.hold}, {opens_, what.opens, shown.opens}})
        put(field, id, limited.at(id.index).limits, text);
    caption_->setText(what.ofPleat ? "Fold of a pleat · Enter keeps · Esc takes the changes back" : "Crease · Enter keeps · Esc takes the changes back");
    remove_->setToolTip(what.ofPleat ? "Take this fold's own crease away: it is pressed as its Pleats layer says" : "Take the crease away: the cloth bends at the line as anywhere else");
    what_ = what;
    openAt(*angle_);
}

} // namespace twintailor::ui
