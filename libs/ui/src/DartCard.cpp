#include "twintailor/ui/DartCard.h"

#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QToolButton>
#include <tuple>
#include <vector>

#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

DartCard::DartCard(QWidget* parent) : CardFor("dart", "Dart · Enter keeps · Esc takes the changes back", parent) {
    setStyleSheet(styleSheet() + QString("#dartNumber QLineEdit:disabled { color: %1; }").arg(theme::quiet.name()));

    QHBoxLayout* bar = addRow();
    width_ = addNumber(bar, Unit::Length, "wide", "dartWidth", "How wide the dart is at the edge.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    height_ = addNumber(bar, Unit::Length, "high", "dartHeight", "How far the dart's tip is from the edge; inside the panel, from its tail, which the tip and the tail share.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    bar->addStretch(1);
    addApplyAndCancel(bar);
    remove_ = addButton(bar, "dartRemove", "Delete", "Take the dart out of the panel, with its seam");
    connect(remove_, &QToolButton::clicked, this, [this] {
        if (what_) remove(what_->layer);
    });

    // Fine tuning: the tip, or the tail, further than the height puts it, or below 0 less far.
    QHBoxLayout* fine = addRow();
    depth_ = addNumber(fine, Unit::Length, "tip further", "dartDepth", "How much further the dart's tip goes than its height puts it; below 0, less far.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    tail_ = addNumber(fine, Unit::Length, "tail further", "dartTail", "How much further the dart's second tip, its tail, goes than its height puts it, towards the edge; below 0, less far.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    fine->addStretch(1);

    QHBoxLayout* inner = addRow();
    fromEdge_ = addNumber(inner, Unit::Length, "from edge", "dartFromEdge", "How far the dart's widest place is in from the edge it is measured from.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    lean_ = addNumber(inner, Unit::Angle, "lean", "dartLean", "How many degrees the dart is turned from square to its edge, towards the edge's end; below 0, towards its start.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    inner->addStretch(1);

    QHBoxLayout* shape = addRow();
    const auto kind = [&](Dart::Legs which, const char* name, const char* word, const char* tip) {
        QToolButton* button = addChoice(shape, name, word, tip);
        connect(button, &QToolButton::clicked, this, [this, which] {
            if (what_) emit legsChosen(which);
        });
        legs_[static_cast<std::size_t>(which)] = button;
    };
    kind(Dart::Legs::Straight, "dartStraight", "Straight", "Straight legs");
    kind(Dart::Legs::Concave, "dartConcave", "Concave", "Legs that bow into the dart: less cloth is taken between the edge and the tip");
    kind(Dart::Legs::Convex, "dartConvex", "Convex", "Legs that bow out of the dart: more cloth is taken between the edge and the tip");
    bow_ = addNumber(shape, Unit::Length, "bow", "dartBow", "How far the middle of a concave or convex leg is from the straight line.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    shape->addStretch(1);
}

void DartCard::open(const session::Outcome::DartField& what, const Shown& shown) {
    const std::vector<Field> limited = fields(Dart{});  // a pull stops at what the layer takes
    for (const auto& [field, id, text] : {std::tuple{width_, what.width, shown.width}, {height_, what.height, shown.height}, {depth_, what.depth, shown.depth}, {bow_, what.bow, shown.bow},
                                          {fromEdge_, what.fromEdge, shown.fromEdge.value_or(QString())}, {tail_, what.tail, shown.tail.value_or(QString())}, {lean_, what.lean, shown.lean.value_or(QString())}})
        put(field, id, limited.at(id.index).limits, text);
    for (const ValueField* inside : {fromEdge_, tail_, lean_}) inside->parentWidget()->setVisible(shown.fromEdge.has_value());
    showLegs(shown.legs, shown.bow);
    what_ = what;
    openAt(*width_);
}

void DartCard::showLegs(Dart::Legs legs, const QString& bow) {
    if (bow_->text() != bow) {
        const QSignalBlocker quiet(bow_);
        bow_->setText(bow);
    }
    legsButton(legs)->setChecked(true);
    bow_->setEnabled(legs != Dart::Legs::Straight);
}

} // namespace twintailor::ui
