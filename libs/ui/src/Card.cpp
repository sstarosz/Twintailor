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

Card::Card(const QString& name,
           const QString& caption,
           QWidget* parent)
    : QFrame(parent), m_name(name) {
    setObjectName(name + "Card");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(
        QString(
            "#@Card { background: transparent; }"
            "#@Caption { color: %2; }"
            "#@Card QFrame#@Number { background: %3; border: 1px solid %5; border-radius: 6px; }"
            "#@Number QLineEdit { background: transparent; color: %4; border: 0; padding: 5px 8px 5px 6px; font-size: 15px; font-weight: 500; selection-background-color: %5; selection-color: %3; }"
            "#@Number QLabel { color: %2; padding-left: 8px; }"
            "#@Problem { color: %6; background: %1; border-radius: 4px; padding: 3px 8px; }")
            .replace('@', name)
            .arg(theme::panel.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(),
                 theme::error.name()) +
        theme::cardButtons("#" + name + "Card", "#" + name + "Apply"));

    m_column = new QVBoxLayout(this);
    m_column->setContentsMargins(0, 0, 0, 0);
    m_column->setSpacing(5);
    m_caption = new QLabel(caption, this);
    m_caption->setObjectName(name + "Caption");
    m_caption->setAlignment(Qt::AlignHCenter);
    m_column->addWidget(m_caption);
    m_problem = new QLabel(this);
    m_problem->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
    m_problem->setObjectName(name + "Problem");
    m_problem->setAlignment(Qt::AlignHCenter);
    m_problem->setWordWrap(true);
    m_problem->hide();
    m_column->addWidget(m_problem);
    hide();
}

QHBoxLayout* Card::addRow(const QString& word,
                          const QString& name,
                          const QString& tip) {
    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    if (!word.isEmpty()) {
        auto* label = new QLabel(word, this);
        label->setObjectName(name);
        label->setToolTip(tip);
        row->addWidget(label);
    }
    m_column->insertLayout(m_column->count() - 1, row);  // the problem stays last
    return row;
}

QFrame* Card::addFrame(QHBoxLayout* row,
                       const QString& word) {
    auto* frame = new QFrame(this);
    frame->setObjectName(m_name + "Number");
    auto* inside = new QHBoxLayout(frame);
    inside->setContentsMargins(0, 0, 0, 0);
    inside->setSpacing(0);
    if (!word.isEmpty()) {
        inside->addWidget(new QLabel(word, frame));
    }
    row->addWidget(frame);
    return frame;
}

ValueField* Card::addField(QFrame* frame,
                           Unit unit,
                           const QString& name,
                           const QString& tip) {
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
        if (isOpen()) {
            emit edited(std::ranges::find(m_entries, field, &Entry::field)->id, text);
        }
    });
    qobject_cast<QHBoxLayout*>(frame->layout())->addWidget(field, 1);  // the number takes the room, the word what it needs
    m_entries.push_back({field});
    return field;
}

ValueField* Card::addNumber(QHBoxLayout* row,
                            Unit unit,
                            const QString& word,
                            const QString& name,
                            const QString& tip) {
    return addField(addFrame(row, word), unit, name, tip);
}

QToolButton* Card::addButton(QHBoxLayout* row,
                             const QString& name,
                             const QString& text,
                             const QString& tip) {
    auto* button = new QToolButton(this);
    button->setObjectName(name);
    button->setText(text);
    button->setToolTip(tip);
    button->setFocusPolicy(Qt::ClickFocus);
    row->addWidget(button);
    return button;
}

QToolButton* Card::addChoice(QHBoxLayout* row,
                             const QString& name,
                             const QString& text,
                             const QString& tip) {
    QToolButton* button = addButton(row, name, text, tip);
    button->setCheckable(true);
    button->setAutoExclusive(true);
    return button;
}

void Card::addApplyAndCancel(QHBoxLayout* row,
                             const QString& cancelTip) {
    m_apply = addButton(row, m_name + "Apply", "✓", "Keep · Enter");
    m_cancel = addButton(row, m_name + "Cancel", "✕", cancelTip);
    connect(m_apply, &QToolButton::clicked, this, &Card::keep);
    connect(m_cancel, &QToolButton::clicked, this, &Card::cancel);
}

void Card::removeEntries() {
    for (const Entry& entry : m_entries) {
        QWidget* frame = entry.field->parentWidget();
        frame->parentWidget()->layout()->removeWidget(frame);
        frame->hide();
        frame->deleteLater();
    }
    m_entries.clear();
}

void Card::setCaption(const QString& caption) { m_caption->setText(caption); }

void Card::setCancelTip(const QString& tip) { m_cancel->setToolTip(tip); }

void Card::put(ValueField* field,
               FieldId id,
               const Limits& limits,
               const QString& text) {
    std::ranges::find(m_entries, field, &Entry::field)->id = id;
    field->setLimits(limits);
    if (field->text() == text) {
        return;  // it stays as it is, with its cursor
    }
    const QSignalBlocker quiet(field);
    field->setText(text);
}

void Card::openAt(ValueField& first) {
    for (const Entry& entry : m_entries) {
        entry.field->deselect();  // only the first is ready for typing
    }
    showProblem({});
    adjustSize();
    show();
    raise();
    first.setFocus();
    first.selectNumber();
}

void Card::showProblem(const QString& problem) {
    refuseWhatIsPulled(*this, problem);
    m_problem->setText(problem);
    m_problem->setVisible(!problem.isEmpty());
    m_apply->setEnabled(problem.isEmpty());
    adjustSize();
}

QString Card::problem() const { return m_problem->text(); }

void Card::giveFocusBack() {
    if (parentWidget()) {
        parentWidget()->setFocus();
    }
}

void Card::keep() {
    if (!isOpen() || !m_problem->text().isEmpty()) {
        return;  // what is typed does not work yet: it stays
    }
    giveFocusBack();
    dismiss();
    emit kept();
}

void Card::leave() {
    if (!isOpen()) {
        return;
    }
    dismiss();
    emit kept();
}

void Card::cancel() {
    if (!isOpen()) {
        return;
    }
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

bool Card::eventFilter(QObject* watched,
                       QEvent* event) {
    if (std::ranges::none_of(m_entries, [&](const Entry& entry) { return entry.field == watched; })) {
        return QFrame::eventFilter(watched, event);
    }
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
            if (!unsettled && !here) {
                leave();
            }
        });
    }
    return QFrame::eventFilter(watched, event);
}

}  // namespace twintailor::ui
