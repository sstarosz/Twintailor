#include "twintailor/ui/ShapeCard.h"

#include <QApplication>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <iterator>

#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

ShapeCard::ShapeCard(QWidget* parent) : QFrame(parent) {
    setObjectName("shapeCard");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString(
        "#shapeCard { background: transparent; }"
        "#shapeCaption { color: %2; }"
        "#shapeCard QFrame#shapeNumber { background: %3; border: 1px solid %5; border-radius: 6px; }"
        "#shapeNumber QLineEdit { background: transparent; color: %4; border: 0; padding: 5px 8px 5px 6px; font-size: 15px; font-weight: 500; selection-background-color: %5; selection-color: %3; }"
        "#shapeNumber QLabel { color: %2; padding-left: 8px; }"
        "#shapeProblem { color: %6; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::panel.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(), theme::error.name()) +
                  theme::cardButtons("#shapeCard", "#shapeApply"));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    caption_ = new QLabel(this);
    caption_->setObjectName("shapeCaption");
    caption_->setAlignment(Qt::AlignHCenter);
    column->addWidget(caption_);

    row_ = new QHBoxLayout;
    row_->setSpacing(6);
    // A circle's radius, its diameter or its circumference: which of the three its first number is.
    auto* group = new QButtonGroup(this);
    const auto choice = [&](const char* name, const char* text, const char* tip, session::RoundSize size) {
        auto* button = new QToolButton(this);
        button->setObjectName(name);
        button->setText(text);
        button->setToolTip(tip);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::ClickFocus);
        group->addButton(button);
        connect(button, &QToolButton::clicked, this, [this, size] {
            if (!what_ || size_ == size) return;
            size_ = size;
            emit sizeChosen(size);
            if (!fields_.empty()) {
                fields_.front()->setFocus();
                fields_.front()->selectNumber();
            }
        });
        row_->addWidget(button);
        return button;
    };
    radius_ = choice("shapeRadius", "r", "Type the radius: from the centre to the edge", session::RoundSize::Radius);
    diameterButton_ = choice("shapeDiameter", "⌀", "Type the diameter: across the whole circle. The layer keeps half of it as the radius", session::RoundSize::Diameter);
    circumferenceButton_ = choice("shapeCircumference", "C", "Type the circumference: the length once round the whole circle. The layer keeps it divided by 2π as the radius",
                                  session::RoundSize::Circumference);
    row_->addStretch(1);
    column->addLayout(row_);

    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    apply_ = new QToolButton(this);
    apply_->setObjectName("shapeApply");
    apply_->setText("✓");
    apply_->setToolTip("Keep · Enter");
    apply_->setFocusPolicy(Qt::ClickFocus);
    cancel_ = new QToolButton(this);
    cancel_->setObjectName("shapeCancel");
    cancel_->setText("✕");
    cancel_->setToolTip("Take the shape back · Esc");
    cancel_->setFocusPolicy(Qt::ClickFocus);
    bar->addStretch(1);
    bar->addWidget(apply_);
    bar->addWidget(cancel_);
    column->addLayout(bar);

    problem_ = new QLabel(this);
    problem_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
    problem_->setObjectName("shapeProblem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);

    connect(apply_, &QToolButton::clicked, this, &ShapeCard::keep);
    connect(cancel_, &QToolButton::clicked, this, &ShapeCard::cancel);
    hide();
}

void ShapeCard::open(const session::Outcome::ShapeField& what, const Shown& shown) {
    what_.reset();  // the texts are put in without saying they were typed
    // Each shape has numbers of its own, in its own units: they are made for it.
    for (QFrame* frame : frames_) {
        row_->removeWidget(frame);
        frame->hide();
        frame->deleteLater();
    }
    frames_.clear();
    words_.clear();
    fields_.clear();
    ids_.clear();
    for (std::size_t place = 0; place < shown.numbers.size(); ++place) {
        const Number& number = shown.numbers[place];
        auto* frame = new QFrame(this);
        frame->setObjectName("shapeNumber");
        auto* inside = new QHBoxLayout(frame);
        inside->setContentsMargins(0, 0, 0, 0);
        inside->setSpacing(0);
        auto* word = new QLabel(frame);
        auto* field = new ValueField(number.unit, frame);
        field->setObjectName(QString("shapeNumber%1").arg(place));
        field->setDragWhileTyping(true);
        field->setCursor(Qt::SizeHorCursor);
        field->setLimits(number.limits);  // a pull stops at what the layer takes
        field->setToolTip("Type it, or press on the number and pull sideways to change it. Shift: faster · Alt: finer\nTab: the next number");
        field->installEventFilter(this);
        const Unit unit = number.unit;
        // A pull changes the text, and the text is shown at once like anything typed.
        connect(field, &ValueField::dragged, this, [field, unit](double value, session::DragPhase) { field->setText(fieldText(value, unit)); });
        connect(field, &QLineEdit::textChanged, this, [this, place](const QString& text) {
            if (what_ && place < ids_.size()) emit edited(ids_[place], text);
        });
        // What the number is comes first, as it is read: "width 30 cm".
        inside->addWidget(word);
        inside->addWidget(field, 1);
        row_->insertWidget(static_cast<int>(place), frame);
        frames_.push_back(frame);
        words_.push_back(word);
        fields_.push_back(field);
        ids_.push_back(number.field);
    }
    // The radius, diameter and circumference come right after the first number.
    int place = 1;
    for (QToolButton* size : {radius_, diameterButton_, circumferenceButton_}) {
        row_->removeWidget(size);
        row_->insertWidget(place++, size);
        size->setVisible(shown.round);
    }
    // A shape opened again takes back only what was typed since.
    caption_->setText(shown.caption + (shown.justDrawn ? " · Enter keeps · Esc takes it back" : " · Enter keeps · Esc leaves it as it was"));
    cancel_->setToolTip(shown.justDrawn ? "Take the shape back · Esc" : "Leave it as it was · Esc");
    put(shown);
    what_ = what;
    showProblem({});
    adjustSize();
    show();
    raise();
    if (!fields_.empty()) {
        fields_.front()->setFocus();
        fields_.front()->selectNumber();
    }
}

void ShapeCard::showNumbers(const Shown& shown) {
    const std::optional<session::Outcome::ShapeField> was = what_;
    what_.reset();  // shown, not typed
    put(shown);
    what_ = was;
    adjustSize();
}

void ShapeCard::put(const Shown& shown) {
    size_ = shown.round ? shown.size : session::RoundSize::Radius;
    justDrawn_ = shown.justDrawn;
    round_ = shown.round;
    radius_->setChecked(size_ == session::RoundSize::Radius);
    diameterButton_->setChecked(size_ == session::RoundSize::Diameter);
    circumferenceButton_->setChecked(size_ == session::RoundSize::Circumference);
    for (std::size_t place = 0; place < fields_.size() && place < shown.numbers.size(); ++place) {
        words_[place]->setText(shown.numbers[place].word);
        fields_[place]->setLimits(shown.numbers[place].limits);
        fields_[place]->setText(shown.numbers[place].text);
    }
}

void ShapeCard::dismiss() {
    what_.reset();
    hide();
}

void ShapeCard::showProblem(const QString& problem) {
    refuseWhatIsPulled(*this, problem);
    problem_->setText(problem);
    problem_->setVisible(!problem.isEmpty());
    apply_->setEnabled(problem.isEmpty());
    adjustSize();
}

QString ShapeCard::problem() const { return problem_->text(); }

void ShapeCard::keep() {
    if (!what_ || !problem_->text().isEmpty()) return;  // what is typed does not work yet: it stays
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit kept();
}

void ShapeCard::leave() {
    if (!what_) return;
    dismiss();
    emit kept();
}

void ShapeCard::cancel() {
    if (!what_) return;
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit cancelled();
}

void ShapeCard::moveFocus(const ValueField* from, bool back) {
    const auto at = std::ranges::find(fields_, from);
    if (at == fields_.end() || fields_.empty()) return;
    const auto place = static_cast<std::size_t>(std::distance(fields_.begin(), at));
    const std::size_t count = fields_.size();
    ValueField* next = fields_[back ? (place + count - 1) % count : (place + 1) % count];
    next->setFocus(back ? Qt::BacktabFocusReason : Qt::TabFocusReason);
    next->selectNumber();
}

void ShapeCard::wheelEvent(QWheelEvent* event) { event->accept(); }

bool ShapeCard::eventFilter(QObject* watched, QEvent* event) {
    auto* field = qobject_cast<ValueField*>(watched);
    const bool aField = field && std::ranges::find(fields_, field) != fields_.end();
    // Enter and Escape are the card's, not the field's: the field would close itself. Tab goes round its numbers.
    if (aField && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            cancel();
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            keep();
            return true;
        }
        if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab) {
            moveFocus(field, key->key() == Qt::Key_Backtab || (key->modifiers() & Qt::ShiftModifier));
            return true;
        }
    }
    // Leaving for another widget keeps the shape as it is: it is in the pattern already. Where the
    // focus went is asked once it has settled: the card's own parts, and the table it is on, are not elsewhere.
    if (aField && event->type() == QEvent::FocusOut && what_) {
        QTimer::singleShot(0, this, [this] {
            const QWidget* now = QApplication::focusWidget();
            const bool unsettled = !now || QApplication::activePopupWidget() != nullptr;
            const bool here = now && (now == this || isAncestorOf(now) || now == parentWidget());
            if (what_ && !unsettled && !here) leave();
        });
    }
    return QFrame::eventFilter(watched, event);
}

} // namespace twintailor::ui
