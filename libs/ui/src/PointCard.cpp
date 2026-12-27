#include "twintailor/ui/PointCard.h"

#include <QHBoxLayout>
#include <QToolButton>
#include <algorithm>
#include <optional>
#include <string>

#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

namespace {

// "cm" beside the arrow that says which way the distance runs, the arrow on the side it points to: "← cm", "cm →".
QString measuredTowards(const QString& arrow) { return arrow == "←" || arrow == "↑" ? arrow + " cm" : "cm " + arrow; }

// The number a field's text starts with: "12.5 cm" is 12.5, "40 %" is 40. Nothing for a formula.
std::optional<double> leadingNumber(const QString& text) {
    const QString trimmed = text.trimmed();
    qsizetype length = 0;
    while (length < trimmed.size() &&
           (trimmed[length].isDigit() || trimmed[length] == '.' || (length == 0 && (trimmed[0] == '-' || trimmed[0] == '+')))) {
        ++length;
    }
    bool read = false;
    const double value = trimmed.left(length).toDouble(&read);
    return read ? std::optional(value) : std::nullopt;
}

}  // namespace

PointCard::PointCard(QWidget* parent)
    : CardFor("point",
              "Point · Enter keeps · Esc takes the changes back",
              parent) {
    setStyleSheet(styleSheet() + QString("#pointMovedCaption { color: %1; padding: 0 4px; }").arg(theme::formula.name()));

    QHBoxLayout* bar = addRow();
    QFrame* place = addFrame(bar);  // holds two fields, of which one shows
    place->setMinimumWidth(150);    // "123.4 cm" whole
    m_inCm =
        addField(place, Unit::Length, "pointInCm",
                 "How far the point is from the corner of its edge, along the edge. It stays so far from it when the edge gets longer.\n"
                 "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");
    m_asShare = addField(place, Unit::Fraction, "pointAsShare",
                         "How far along its edge the point is, as a share of the edge. It keeps its share when the edge gets longer.\n"
                         "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");
    for (const ValueField* field : {m_inCm, m_asShare}) {
        connect(field, &QLineEdit::textChanged, this, &PointCard::showOtherMeasure);
    }
    const auto measure = [&](AddPoint::Measured which, const char* name, const char* word, const char* tip) {
        QToolButton* button = addChoice(bar, name, word, tip);
        connect(button, &QToolButton::clicked, this, [this, which] {
            if (m_what) {
                emit measureChosen(which);
            }
            placeField()->setFocus();
            placeField()->selectNumber();
        });
        m_measures[static_cast<std::size_t>(which)] = button;
    };
    measure(AddPoint::Measured::Share, "pointShare", "%", "As a share of the edge: the point keeps its share when the edge changes");
    measure(AddPoint::Measured::FromStart, "pointFromStart", "",
            "In cm from a corner of the edge, counted the way the arrow goes: the point stays so far from it when the edge changes");
    measure(
        AddPoint::Measured::FromEnd, "pointFromEnd", "",
        "In cm from the other corner of the edge, counted the way the arrow goes: the point stays so far from it when the edge changes");
    bar->addStretch(1);
    addApplyAndCancel(bar);

    QHBoxLayout* moved =
        addRow("Moved", "pointMovedCaption", "How far the point is moved from its place on the edge. A drag of the point changes these.");
    m_moveX = addNumber(moved, Unit::Length, "x", "pointMoveX",
                        "How far the point is moved across from its place on the edge, in the panel's own directions.");
    m_moveY = addNumber(moved, Unit::Length, "y", "pointMoveY",
                        "How far the point is moved up or down from its place on the edge, in the panel's own directions.");
    moved->addStretch(1);
}

ValueField* PointCard::placeField() const { return m_asShare->isHidden() ? m_inCm : m_asShare; }

void PointCard::open(const session::Outcome::PointField& what,
                     const Shown& shown) {
    m_what = what;
    showNumbers(shown);
    openAt(*placeField());
}

void PointCard::showNumbers(const Shown& shown) {
    if (!m_what) {
        return;
    }
    const session::Outcome::PointField what = *m_what;
    m_edgeLength = shown.edgeLength;
    if (!shown.fromStart.isEmpty()) {
        measureButton(AddPoint::Measured::FromStart)->setText(measuredTowards(shown.fromStart));
    }
    if (!shown.fromEnd.isEmpty()) {
        measureButton(AddPoint::Measured::FromEnd)->setText(measuredTowards(shown.fromEnd));
    }
    const bool share = shown.measured == AddPoint::Measured::Share;
    m_asShare->setVisible(share);
    m_inCm->setVisible(!share);
    measureButton(shown.measured)->setChecked(true);
    put(placeField(), what.place, Limits::any(), shown.place);
    put(m_moveX, what.moveX, Limits::any(), shown.moveX);
    put(m_moveY, what.moveY, Limits::any(), shown.moveY);
    showOtherMeasure();
    showProblem({});
}

// Beside a share, the cm it comes to on the edge as it is; beside cm, the share. Nothing while the edge's length
// is not known or the field holds a formula.
void PointCard::showOtherMeasure() {
    const std::optional<double> typed = leadingNumber(placeField()->text());
    m_inCm->setNote({});
    m_asShare->setNote({});
    if (!typed || m_edgeLength <= 0.0) {
        return;
    }
    const bool share = !m_asShare->isHidden();
    const std::string other =
        share ? formatValue(*typed / 100.0 * m_edgeLength, Unit::Length) : formatValue(*typed / m_edgeLength, Unit::Fraction);
    placeField()->setNote(QString::fromStdString("(" + other + ")"));
}

double PointCard::stopped(const ValueField& field,
                          double value) const {
    return &field == m_inCm || &field == m_asShare ? placeWithin(value) : value;
}

double PointCard::placeWithin(double value) const {
    constexpr double fromACorner = 0.1, shareFromACorner = 0.001;
    if (!m_asShare->isHidden()) {
        return std::clamp(value, shareFromACorner, 1.0 - shareFromACorner);
    }
    if (m_edgeLength <= 2.0 * fromACorner) {
        return value;  // no room to keep: the pattern says what is wrong
    }
    return std::clamp(value, fromACorner, m_edgeLength - fromACorner);
}

}  // namespace twintailor::ui
