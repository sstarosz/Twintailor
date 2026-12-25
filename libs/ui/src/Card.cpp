#include "twintailor/ui/Card.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

Card::Card(const QString& name, const QString& caption, QWidget* parent) : QFrame(parent), name_(name) {
    setObjectName(name + "Card");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString(
        "#@Card { background: transparent; }"
        "#@Caption { color: %2; }"
        "#@Card QFrame#@Number { background: %3; border: 1px solid %5; border-radius: 6px; }"
        "#@Number QLineEdit { background: transparent; color: %4; border: 0; padding: 5px 8px 5px 6px; font-size: 15px; font-weight: 500; selection-background-color: %5; selection-color: %3; }"
        "#@Number QLabel { color: %2; padding-left: 8px; }"
        "#@Problem { color: %6; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .replace('@', name)
                      .arg(theme::panel.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(), theme::error.name()) +
                  theme::cardButtons("#" + name + "Card", "#" + name + "Apply"));

    column_ = new QVBoxLayout(this);
    column_->setContentsMargins(0, 0, 0, 0);
    column_->setSpacing(5);
    caption_ = new QLabel(caption, this);
    caption_->setObjectName(name + "Caption");
    caption_->setAlignment(Qt::AlignHCenter);
    column_->addWidget(caption_);
    problem_ = new QLabel(this);
    problem_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
    problem_->setObjectName(name + "Problem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column_->addWidget(problem_);
    hide();
}

QHBoxLayout* Card::addRow(const QString& word, const QString& name, const QString& tip) {
    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    if (!word.isEmpty()) {
        auto* label = new QLabel(word, this);
        label->setObjectName(name);
        label->setToolTip(tip);
        row->addWidget(label);
    }
    column_->insertLayout(column_->count() - 1, row);  // the problem stays last
    return row;
}

QFrame* Card::addFrame(QHBoxLayout* row, const QString& word) {
    auto* frame = new QFrame(this);
    frame->setObjectName(name_ + "Number");
    auto* inside = new QHBoxLayout(frame);
    inside->setContentsMargins(0, 0, 0, 0);
    inside->setSpacing(0);
    if (!word.isEmpty()) inside->addWidget(new QLabel(word, frame));
    row->addWidget(frame);
    return frame;
}

ValueField* Card::addField(QFrame* frame, Unit unit, const QString& name, const QString& tip) {
    auto* field = new ValueField(unit, frame);
    field->setObjectName(name);
    field->setDragWhileTyping(true);
    field->setCursor(Qt::SizeHorCursor);
    field->setToolTip(tip);
    field->installEventFilter(this);
    // A pull changes the text, and the text is shown at once like anything typed.
    connect(field, &ValueField::dragged, this, [this, field](double value, session::DragPhase) {
        const double at = stopped(*field, value);
        field->setText(fieldText(field->unit() == Unit::None ? std::round(at) : at, field->unit()));  // a count is whole
    });
    connect(field, &QLineEdit::textChanged, this, [this, field](const QString& text) {
        if (isOpen()) emit edited(std::ranges::find(entries_, field, &Entry::field)->id, text);
    });
    qobject_cast<QHBoxLayout*>(frame->layout())->addWidget(field, 1);  // the number takes the room, the word what it needs
    entries_.push_back({field});
    return field;
}

ValueField* Card::addNumber(QHBoxLayout* row, Unit unit, const QString& word, const QString& name, const QString& tip) {
    return addField(addFrame(row, word), unit, name, tip);
}

QToolButton* Card::addButton(QHBoxLayout* row, const QString& name, const QString& text, const QString& tip) {
    auto* button = new QToolButton(this);
    button->setObjectName(name);
    button->setText(text);
    button->setToolTip(tip);
    button->setFocusPolicy(Qt::ClickFocus);
    row->addWidget(button);
    return button;
}

QToolButton* Card::addChoice(QHBoxLayout* row, const QString& name, const QString& text, const QString& tip) {
    QToolButton* button = addButton(row, name, text, tip);
    button->setCheckable(true);
    button->setAutoExclusive(true);
    return button;
}

void Card::addApplyAndCancel(QHBoxLayout* row, const QString& cancelTip) {
    apply_ = addButton(row, name_ + "Apply", "✓", "Keep · Enter");
    cancel_ = addButton(row, name_ + "Cancel", "✕", cancelTip);
    connect(apply_, &QToolButton::clicked, this, &Card::keep);
    connect(cancel_, &QToolButton::clicked, this, &Card::cancel);
}

void Card::put(ValueField* field, FieldId id, const Limits& limits, const QString& text) {
    std::ranges::find(entries_, field, &Entry::field)->id = id;
    field->setLimits(limits);
    if (field->text() == text) return;  // it stays as it is, with its cursor
    const QSignalBlocker quiet(field);
    field->setText(text);
}

void Card::openAt(ValueField& first) {
    for (const Entry& entry : entries_) entry.field->deselect();  // only the first is ready for typing
    showProblem({});
    adjustSize();
    show();
    raise();
    first.setFocus();
    first.selectNumber();
}

void Card::showProblem(const QString& problem) {
    refuseWhatIsPulled(*this, problem);
    problem_->setText(problem);
    problem_->setVisible(!problem.isEmpty());
    apply_->setEnabled(problem.isEmpty());
    adjustSize();
}

QString Card::problem() const { return problem_->text(); }

void Card::giveFocusBack() {
    if (parentWidget()) parentWidget()->setFocus();
}

void Card::keep() {
    if (!isOpen() || !problem_->text().isEmpty()) return;  // what is typed does not work yet: it stays
    giveFocusBack();
    dismiss();
    emit kept();
}

void Card::leave() {
    if (!isOpen()) return;
    dismiss();
    emit kept();
}

void Card::cancel() {
    if (!isOpen()) return;
    giveFocusBack();
    dismiss();
    emit cancelled();
}

void Card::remove(OpId layer) {
    giveFocusBack();
    dismiss();
    emit removed(layer);
}

void Card::wheelEvent(QWheelEvent* event) { event->accept(); }

bool Card::eventFilter(QObject* watched, QEvent* event) {
    if (std::ranges::none_of(entries_, [&](const Entry& entry) { return entry.field == watched; })) return QFrame::eventFilter(watched, event);
    // Enter and Escape are the card's, not the field's: the field would close itself.
    if (event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Escape) {
            cancel();
            return true;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            keep();
            return true;
        }
    }
    // Where the focus went is asked once it has settled: the card's own parts and their lists, and the table
    // it is on, are not elsewhere.
    if (event->type() == QEvent::FocusOut && isOpen()) {
        QTimer::singleShot(0, this, [this] {
            const QWidget* now = QApplication::focusWidget();
            const bool unsettled = !now || QApplication::activePopupWidget() != nullptr;
            const bool here = now && (now == this || isAncestorOf(now) || now == parentWidget());
            if (!unsettled && !here) leave();
        });
    }
    return QFrame::eventFilter(watched, event);
}

} // namespace twintailor::ui
