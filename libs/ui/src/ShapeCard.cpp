#include "twintailor/ui/ShapeCard.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QToolButton>
#include <algorithm>
#include <iterator>

#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

ShapeCard::ShapeCard(QWidget* parent)
    : CardFor("shape",
              {},
              parent) {
    m_row = addRow();
    // A circle's radius, its diameter or its circumference: which of the three its first number is.
    const auto choice = [&](const char* name, const char* text, const char* tip, session::RoundSize size) {
        QToolButton* button = addChoice(m_row, name, text, tip);
        connect(button, &QToolButton::clicked, this, [this, size] {
            if (!m_what || m_size == size) {
                return;
            }
            m_size = size;
            emit sizeChosen(size);
            m_entries.front().field->setFocus();
            m_entries.front().field->selectNumber();
        });
        return button;
    };
    m_radius = choice("shapeRadius", "r", "Type the radius: from the centre to the edge", session::RoundSize::Radius);
    m_diameterButton = choice("shapeDiameter", "⌀", "Type the diameter: across the whole circle. The layer keeps half of it as the radius",
                              session::RoundSize::Diameter);
    m_circumferenceButton =
        choice("shapeCircumference", "C",
               "Type the circumference: the length once round the whole circle. The layer keeps it divided by 2π as the radius",
               session::RoundSize::Circumference);
    m_row->addStretch(1);
    QHBoxLayout* bar = addRow();
    bar->addStretch(1);
    addApplyAndCancel(bar);
}

void ShapeCard::open(const session::Outcome::ShapeField& what,
                     const Shown& shown) {
    m_what.reset();
    // Each shape has numbers of its own, in its own units: they are made for it.
    for (const Entry& was : m_entries) {
        m_row->removeWidget(was.field->parentWidget());
        was.field->parentWidget()->hide();
        was.field->parentWidget()->deleteLater();
    }
    m_entries.clear();
    for (const Number& number : shown.numbers) {
        const auto place = static_cast<int>(m_entries.size());
        QFrame* frame = addFrame(m_row, number.word);
        addField(frame, number.unit, QString("shapeNumber%1").arg(place),
                 "Type it, or press on the number and pull sideways to change it. Shift: faster · Alt: finer\nTab: the next number");
        // The radius, diameter and circumference come right after the first number.
        m_row->removeWidget(frame);
        m_row->insertWidget(place == 0 ? 0 : place + 3, frame);
    }
    for (QToolButton* size : {m_radius, m_diameterButton, m_circumferenceButton}) {
        size->setVisible(shown.round);
    }
    // A shape opened again takes back only what was typed since.
    m_caption->setText(shown.caption +
                       (shown.justDrawn ? " · Enter keeps · Esc takes it back" : " · Enter keeps · Esc leaves it as it was"));
    m_cancel->setToolTip(shown.justDrawn ? "Take the shape back · Esc" : "Leave it as it was · Esc");
    showNumbers(shown);
    m_what = what;
    openAt(*m_entries.front().field);
}

void ShapeCard::showNumbers(const Shown& shown) {
    m_size = shown.round ? shown.size : session::RoundSize::Radius;
    m_justDrawn = shown.justDrawn;
    m_round = shown.round;
    m_radius->setChecked(m_size == session::RoundSize::Radius);
    m_diameterButton->setChecked(m_size == session::RoundSize::Diameter);
    m_circumferenceButton->setChecked(m_size == session::RoundSize::Circumference);
    for (std::size_t place = 0; place < m_entries.size(); ++place) {
        const Number& number = shown.numbers.at(place);
        ValueField* field = m_entries[place].field;
        field->parentWidget()->findChild<QLabel*>()->setText(number.word);
        put(field, number.field, number.limits, number.text);
    }
    adjustSize();
}

bool ShapeCard::eventFilter(QObject* watched,
                            QEvent* event) {
    // Tab goes round its numbers.
    if (const auto at = std::ranges::find_if(m_entries, [&](const Entry& entry) { return entry.field == watched; });
        at != m_entries.end() && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) {
            const bool back = key->key() == Qt::Key_Backtab || (key->modifiers() & Qt::ShiftModifier);
            const auto place = static_cast<std::size_t>(std::distance(m_entries.begin(), at));
            ValueField* next = m_entries[(place + (back ? m_entries.size() - 1 : 1)) % m_entries.size()].field;
            next->setFocus(back ? Qt::BacktabFocusReason : Qt::TabFocusReason);
            next->selectNumber();
            return true;
        }
    }
    return Card::eventFilter(watched, event);
}

}  // namespace twintailor::ui
