#include "twintailor/ui/DartCard.h"

#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QToolButton>
#include <tuple>
#include <vector>

#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

DartCard::DartCard(QWidget* parent)
    : CardFor("dart",
              "Dart · Enter keeps · Esc takes the changes back",
              parent) {
    setStyleSheet(styleSheet() + QString("#dartNumber QLineEdit:disabled { color: %1; }").arg(theme::quiet.name()));

    QHBoxLayout* bar = addRow();
    m_width =
        addNumber(bar, Unit::Length, "wide", "dartWidth",
                  "How wide the dart is at the edge.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    m_height = addNumber(
        bar, Unit::Length, "high", "dartHeight",
        "How far the dart's tip is from the edge; inside the panel, from its tail, which the tip and the tail share.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    bar->addStretch(1);
    addApplyAndCancel(bar);
    m_remove = addButton(bar, "dartRemove", "Delete", "Take the dart out of the panel, with its seam");
    connect(m_remove, &QToolButton::clicked, this, [this] {
        if (m_what) {
            remove(m_what->layer);
        }
    });

    // Fine tuning: the tip, or the tail, further than the height puts it, or below 0 less far.
    QHBoxLayout* fine = addRow();
    m_depth = addNumber(
        fine, Unit::Length, "tip further", "dartDepth",
        "How much further the dart's tip goes than its height puts it; below 0, less far.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    m_tail = addNumber(
        fine, Unit::Length, "tail further", "dartTail",
        "How much further the dart's second tip, its tail, goes than its height puts it, towards the edge; below 0, less far.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    fine->addStretch(1);

    QHBoxLayout* inner = addRow();
    m_fromEdge = addNumber(
        inner, Unit::Length, "from edge", "dartFromEdge",
        "How far the dart's widest place is in from the edge it is measured from.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    m_lean = addNumber(
        inner, Unit::Angle, "lean", "dartLean",
        "How many degrees the dart is turned from square to its edge, towards the edge's end; below 0, towards its start.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    inner->addStretch(1);

    QHBoxLayout* shape = addRow();
    const auto kind = [&](Dart::Legs which, const char* name, const char* word, const char* tip) {
        QToolButton* button = addChoice(shape, name, word, tip);
        connect(button, &QToolButton::clicked, this, [this, which] {
            if (m_what) {
                emit legsChosen(which);
            }
        });
        m_legs[static_cast<std::size_t>(which)] = button;
    };
    kind(Dart::Legs::Straight, "dartStraight", "Straight", "Straight legs");
    kind(Dart::Legs::Concave, "dartConcave", "Concave", "Legs that bow into the dart: less cloth is taken between the edge and the tip");
    kind(Dart::Legs::Convex, "dartConvex", "Convex", "Legs that bow out of the dart: more cloth is taken between the edge and the tip");
    m_bow = addNumber(
        shape, Unit::Length, "bow", "dartBow",
        "How far the middle of a concave or convex leg is from the straight line.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    shape->addStretch(1);
}

void DartCard::open(const session::Outcome::DartField& what,
                    const Shown& shown) {
    const std::vector<Field> limited = fields(Dart{});  // a pull stops at what the layer takes
    for (const auto& [field, id, text] : {std::tuple{m_width, what.width, shown.width},
                                          {m_height, what.height, shown.height},
                                          {m_depth, what.depth, shown.depth},
                                          {m_bow, what.bow, shown.bow},
                                          {m_fromEdge, what.fromEdge, shown.fromEdge.value_or(QString())},
                                          {m_tail, what.tail, shown.tail.value_or(QString())},
                                          {m_lean, what.lean, shown.lean.value_or(QString())}}) {
        put(field, id, limited.at(id.index).limits, text);
    }
    for (const ValueField* inside : {m_fromEdge, m_tail, m_lean}) {
        inside->parentWidget()->setVisible(shown.fromEdge.has_value());
    }
    showLegs(shown.legs, shown.bow);
    m_what = what;
    openAt(*m_width);
}

void DartCard::showLegs(Dart::Legs legs,
                        const QString& bow) {
    if (m_bow->text() != bow) {
        const QSignalBlocker quiet(m_bow);
        m_bow->setText(bow);
    }
    legsButton(legs)->setChecked(true);
    m_bow->setEnabled(legs != Dart::Legs::Straight);
}

}  // namespace twintailor::ui
