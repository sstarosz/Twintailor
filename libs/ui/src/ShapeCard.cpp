#include "twintailor/ui/ShapeCard.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QToolButton>
#include <algorithm>
#include <iterator>

#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

ShapeCard::ShapeCard(QWidget* parent) : CardFor("shape", {}, parent) {
    row_ = addRow();
    // A circle's radius, its diameter or its circumference: which of the three its first number is.
    const auto choice = [&](const char* name, const char* text, const char* tip, session::RoundSize size) {
        QToolButton* button = addChoice(row_, name, text, tip);
        connect(button, &QToolButton::clicked, this, [this, size] {
            if (!what_ || size_ == size) return;
            size_ = size;
            emit sizeChosen(size);
            entries_.front().field->setFocus();
            entries_.front().field->selectNumber();
        });
        return button;
    };
    radius_ = choice("shapeRadius", "r", "Type the radius: from the centre to the edge", session::RoundSize::Radius);
    diameterButton_ = choice("shapeDiameter", "⌀", "Type the diameter: across the whole circle. The layer keeps half of it as the radius", session::RoundSize::Diameter);
    circumferenceButton_ = choice("shapeCircumference", "C", "Type the circumference: the length once round the whole circle. The layer keeps it divided by 2π as the radius", session::RoundSize::Circumference);
    row_->addStretch(1);
    QHBoxLayout* bar = addRow();
    bar->addStretch(1);
    addApplyAndCancel(bar);
}

void ShapeCard::open(const session::Outcome::ShapeField& what, const Shown& shown) {
    what_.reset();
    // Each shape has numbers of its own, in its own units: they are made for it.
    for (const Entry& was : entries_) {
        row_->removeWidget(was.field->parentWidget());
        was.field->parentWidget()->hide();
        was.field->parentWidget()->deleteLater();
    }
    entries_.clear();
    for (const Number& number : shown.numbers) {
        const auto place = static_cast<int>(entries_.size());
        QFrame* frame = addFrame(row_, number.word);
        addField(frame, number.unit, QString("shapeNumber%1").arg(place), "Type it, or press on the number and pull sideways to change it. Shift: faster · Alt: finer\nTab: the next number");
        // The radius, diameter and circumference come right after the first number.
        row_->removeWidget(frame);
        row_->insertWidget(place == 0 ? 0 : place + 3, frame);
    }
    for (QToolButton* size : {radius_, diameterButton_, circumferenceButton_}) size->setVisible(shown.round);
    // A shape opened again takes back only what was typed since.
    caption_->setText(shown.caption + (shown.justDrawn ? " · Enter keeps · Esc takes it back" : " · Enter keeps · Esc leaves it as it was"));
    cancel_->setToolTip(shown.justDrawn ? "Take the shape back · Esc" : "Leave it as it was · Esc");
    showNumbers(shown);
    what_ = what;
    openAt(*entries_.front().field);
}

void ShapeCard::showNumbers(const Shown& shown) {
    size_ = shown.round ? shown.size : session::RoundSize::Radius;
    justDrawn_ = shown.justDrawn;
    round_ = shown.round;
    radius_->setChecked(size_ == session::RoundSize::Radius);
    diameterButton_->setChecked(size_ == session::RoundSize::Diameter);
    circumferenceButton_->setChecked(size_ == session::RoundSize::Circumference);
    for (std::size_t place = 0; place < entries_.size(); ++place) {
        const Number& number = shown.numbers.at(place);
        ValueField* field = entries_[place].field;
        field->parentWidget()->findChild<QLabel*>()->setText(number.word);
        put(field, number.field, number.limits, number.text);
    }
    adjustSize();
}

bool ShapeCard::eventFilter(QObject* watched, QEvent* event) {
    // Tab goes round its numbers.
    if (const auto at = std::ranges::find_if(entries_, [&](const Entry& entry) { return entry.field == watched; }); at != entries_.end() && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) {
            const bool back = key->key() == Qt::Key_Backtab || (key->modifiers() & Qt::ShiftModifier);
            const auto place = static_cast<std::size_t>(std::distance(entries_.begin(), at));
            ValueField* next = entries_[(place + (back ? entries_.size() - 1 : 1)) % entries_.size()].field;
            next->setFocus(back ? Qt::BacktabFocusReason : Qt::TabFocusReason);
            next->selectNumber();
            return true;
        }
    }
    return Card::eventFilter(watched, event);
}

} // namespace twintailor::ui
