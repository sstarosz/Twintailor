#include "twintailor/ui/CornerCard.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

CornerCard::CornerCard(QWidget* parent) : QFrame(parent) {
    setObjectName("cornerCard");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString(
        "#cornerCard { background: transparent; }"
        "#cornerCaption { color: %2; }"
        "#cornerCard QFrame#cornerNumber { background: %3; border: 1px solid %5; border-radius: 6px; }"
        "#cornerNumber QLineEdit { background: transparent; color: %4; border: 0; padding: 5px 8px 5px 6px; font-size: 15px; font-weight: 500; selection-background-color: %5; selection-color: %3; }"
        "#cornerNumber QLabel { color: %2; padding-left: 8px; }"
        "#cornerProblem { color: %6; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::panel.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(), theme::error.name()) +
                  theme::cardButtons("#cornerCard", "#cornerApply"));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    auto* caption = new QLabel("Corner on the table · Enter keeps · Esc takes the changes back", this);
    caption->setObjectName("cornerCaption");
    caption->setAlignment(Qt::AlignHCenter);
    column->addWidget(caption);

    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    // A number in a frame, what it is before it: "x 12 cm".
    const auto number = [&](const char* axis, const char* name, const char* tip) {
        auto* frame = new QFrame(this);
        frame->setObjectName("cornerNumber");
        frame->setMinimumWidth(130);  // "-123.4 cm" whole
        auto* inside = new QHBoxLayout(frame);
        inside->setContentsMargins(0, 0, 0, 0);
        inside->setSpacing(0);
        inside->addWidget(new QLabel(axis, frame));
        auto* field = new ValueField(Unit::Length, frame);
        field->setObjectName(name);
        field->setDragWhileTyping(true);
        field->setCursor(Qt::SizeHorCursor);
        field->setToolTip(tip);
        field->installEventFilter(this);
        // A pull changes the text, and the text is shown at once like anything typed.
        connect(field, &ValueField::dragged, this, [field](double value, session::DragPhase) { field->setText(fieldText(value, Unit::Length)); });
        inside->addWidget(field, 1);
        bar->addWidget(frame);
        return field;
    };
    x_ = number("x", "cornerX", "Where the corner is across the table, as its grid counts.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    y_ = number("y", "cornerY", "Where the corner is up the table, as its grid counts.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");

    apply_ = new QToolButton(this);
    apply_->setObjectName("cornerApply");
    apply_->setText("✓");
    apply_->setToolTip("Keep · Enter");
    apply_->setFocusPolicy(Qt::ClickFocus);
    cancel_ = new QToolButton(this);
    cancel_->setObjectName("cornerCancel");
    cancel_->setText("✕");
    cancel_->setToolTip("Take the changes back · Esc");
    cancel_->setFocusPolicy(Qt::ClickFocus);
    bar->addStretch(1);
    bar->addWidget(apply_);
    bar->addWidget(cancel_);
    column->addLayout(bar);

    problem_ = new QLabel(this);
    problem_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
    problem_->setObjectName("cornerProblem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);

    for (const ValueField* field : {x_, y_})
        connect(field, &QLineEdit::textChanged, this, [this] {
            if (what_) emit edited(x_->text(), y_->text());
        });
    connect(apply_, &QToolButton::clicked, this, &CornerCard::keep);
    connect(cancel_, &QToolButton::clicked, this, &CornerCard::cancel);
    hide();
}

void CornerCard::open(const session::Outcome::CornerField& what, const QString& x, const QString& y) {
    what_ = what;
    {
        const QSignalBlocker quietX(x_);
        const QSignalBlocker quietY(y_);
        x_->setText(x);
        y_->setText(y);
    }
    showProblem({});
    adjustSize();
    show();
    raise();
    x_->setFocus();
    x_->selectNumber();
}

void CornerCard::dismiss() {
    what_.reset();
    hide();
}

void CornerCard::showProblem(const QString& problem) {
    refuseWhatIsPulled(*this, problem);
    problem_->setText(problem);
    problem_->setVisible(!problem.isEmpty());
    apply_->setEnabled(problem.isEmpty());
    adjustSize();
}

QString CornerCard::problem() const { return problem_->text(); }

void CornerCard::keep() {
    if (!what_ || !problem_->text().isEmpty()) return;  // what is typed does not work yet: it stays
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit kept();
}

void CornerCard::leave() {
    if (!what_) return;
    dismiss();
    emit kept();
}

void CornerCard::cancel() {
    if (!what_) return;
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit cancelled();
}

void CornerCard::wheelEvent(QWheelEvent* event) { event->accept(); }

bool CornerCard::eventFilter(QObject* watched, QEvent* event) {
    const bool aField = watched == x_ || watched == y_;
    // Enter and Escape are the card's, not the field's: the field would close itself.
    if (aField && event->type() == QEvent::KeyPress) {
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
    // Leaving for another widget keeps the corner where it is: it is in the pattern already. Where the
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
