#include "twintailor/ui/PointCard.h"

#include <QApplication>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>

#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

PointCard::PointCard(QWidget* parent) : QFrame(parent) {
    setObjectName("pointCard");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString(
        "#pointCard { background: transparent; }"
        "#pointCaption { color: %3; }"
        "#pointMovedCaption { color: %9; padding: 0 4px; }"
        "#pointCard QFrame#pointNumber { background: %4; border: 1px solid %6; border-radius: 6px; }"
        "#pointNumber QLineEdit { background: transparent; color: %5; border: 0; padding: 5px 2px 5px 8px; font-size: 15px; font-weight: 500; selection-background-color: %6; selection-color: %4; }"
        "#pointNumber QLabel { color: %3; padding-right: 8px; }"
        "#pointCard QToolButton { background: %1; color: %5; border: 1px solid %2; border-radius: 6px; min-width: 30px; min-height: 30px; font-size: 15px; padding: 0 6px; }"
        "#pointCard QToolButton:checked { background: %7; color: %6; border-color: %6; }"
        "#pointCard QToolButton#pointApply { background: %7; color: %6; border-color: %6; }"
        "#pointCard QToolButton:disabled { color: %3; border-color: %2; background: %1; }"
        "#pointProblem { color: %8; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::panel.name(), theme::cardEdgeOpen.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(),
                           theme::chosenFill.name(), theme::error.name(), theme::formula.name()) +
                  theme::cardButtonHover("#pointCard", "#pointApply"));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    caption_ = new QLabel("Point · Enter keeps · Esc takes the changes back", this);
    caption_->setObjectName("pointCaption");
    caption_->setAlignment(Qt::AlignHCenter);
    column->addWidget(caption_);

    // A number in a frame; the place's frame holds its two fields, of which one shows.
    const auto frameIn = [&](QHBoxLayout* row) {
        auto* frame = new QFrame(this);
        frame->setObjectName("pointNumber");
        auto* inside = new QHBoxLayout(frame);
        inside->setContentsMargins(0, 0, 0, 0);
        inside->setSpacing(0);
        frame->setMinimumWidth(100);
        row->addWidget(frame, 1);
        return frame;
    };
    const auto number = [&](QFrame* frame, Unit unit, const char* name, const char* tip) {
        auto* field = new ValueField(unit, frame);
        field->setObjectName(name);
        field->setDragWhileTyping(true);
        field->setCursor(Qt::SizeHorCursor);
        field->setToolTip(tip);
        field->installEventFilter(this);
        // A pull changes the text, and the text is shown at once like anything typed.
        connect(field, &ValueField::dragged, this, [this, field, unit](double value, session::DragPhase) {
            const bool place = field == inCm_ || field == asShare_;
            field->setText(QString::fromStdString(formatValue(place ? placeWithin(value) : value, unit)));
        });
        qobject_cast<QHBoxLayout*>(frame->layout())->addWidget(field, 1);  // the number takes the room, a word after it what it needs
        return field;
    };

    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    QFrame* place = frameIn(bar);
    place->setMinimumWidth(150);  // "123.4 cm" whole
    inCm_ = number(place, Unit::Length, "pointInCm",
                   "How far the point is from the corner of its edge, along the edge. It stays so far from it when the edge gets longer.\n"
                   "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");
    asShare_ = number(place, Unit::Fraction, "pointAsShare",
                      "How far along its edge the point is, as a share of the edge. It keeps its share when the edge gets longer.\n"
                      "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");

    auto* group = new QButtonGroup(this);
    const auto measure = [&](AddPoint::Measured which, const char* name, const char* tip) {
        auto* button = new QToolButton(this);
        button->setObjectName(name);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::ClickFocus);
        button->setToolTip(tip);
        group->addButton(button);
        connect(button, &QToolButton::clicked, this, [this, which] {
            if (what_) emit measureChosen(which);
            placeField()->setFocus();
            placeField()->selectNumber();
        });
        measures_[static_cast<std::size_t>(which)] = button;
        bar->addWidget(button);
    };
    measure(AddPoint::Measured::Share, "pointShare", "As a share of the edge: the point keeps its share when the edge changes");
    measure(AddPoint::Measured::FromStart, "pointFromStart", "In cm from a corner of the edge, counted the way the arrow goes: the point stays so far from it when the edge changes");
    measure(AddPoint::Measured::FromEnd, "pointFromEnd", "In cm from the other corner of the edge, counted the way the arrow goes: the point stays so far from it when the edge changes");
    measureButton(AddPoint::Measured::Share)->setText("%");

    apply_ = new QToolButton(this);
    apply_->setObjectName("pointApply");
    apply_->setText("✓");
    apply_->setToolTip("Keep · Enter");
    apply_->setFocusPolicy(Qt::ClickFocus);
    cancel_ = new QToolButton(this);
    cancel_->setObjectName("pointCancel");
    cancel_->setText("✕");
    cancel_->setToolTip("Take the changes back · Esc");
    cancel_->setFocusPolicy(Qt::ClickFocus);
    bar->addWidget(apply_);
    bar->addWidget(cancel_);
    column->addLayout(bar);

    auto* moved = new QHBoxLayout;
    moved->setSpacing(6);
    auto* movedCaption = new QLabel("Moved", this);
    movedCaption->setObjectName("pointMovedCaption");
    movedCaption->setToolTip("How far the point is moved from its place on the edge. A drag of the point changes these.");
    moved->addWidget(movedCaption);
    QFrame* acrossFrame = frameIn(moved);
    moveX_ = number(acrossFrame, Unit::Length, "pointMoveX", "How far the point is moved across from its place on the edge, in the panel's own directions.");
    acrossFrame->layout()->addWidget(new QLabel("x", acrossFrame));
    QFrame* upFrame = frameIn(moved);
    moveY_ = number(upFrame, Unit::Length, "pointMoveY", "How far the point is moved up or down from its place on the edge, in the panel's own directions.");
    upFrame->layout()->addWidget(new QLabel("y", upFrame));
    column->addLayout(moved);

    problem_ = new QLabel(this);
    problem_->setObjectName("pointProblem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);

    for (const ValueField* field : {inCm_, asShare_})
        connect(field, &QLineEdit::textChanged, this, [this](const QString& text) {
            if (what_) emit edited(what_->place, text);
        });
    connect(moveX_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->moveX, text);
    });
    connect(moveY_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->moveY, text);
    });
    connect(apply_, &QToolButton::clicked, this, &PointCard::keep);
    connect(cancel_, &QToolButton::clicked, this, &PointCard::cancel);
    setFixedWidth(480);
    hide();
}

ValueField* PointCard::placeField() const { return asShare_->isHidden() ? inCm_ : asShare_; }

void PointCard::open(const session::Outcome::PointField& what, const Shown& shown) {
    what_ = what;
    showNumbers(shown);
    adjustSize();
    show();
    raise();
    placeField()->setFocus();
    placeField()->selectNumber();
}

void PointCard::showNumbers(const Shown& shown) {
    edgeLength_ = shown.edgeLength;
    if (!shown.fromStart.isEmpty()) measureButton(AddPoint::Measured::FromStart)->setText("cm " + shown.fromStart);
    if (!shown.fromEnd.isEmpty()) measureButton(AddPoint::Measured::FromEnd)->setText("cm " + shown.fromEnd);
    const bool share = shown.measured == AddPoint::Measured::Share;
    asShare_->setVisible(share);
    inCm_->setVisible(!share);
    measureButton(shown.measured)->setChecked(true);
    // A text that is the same stays as it is, with its cursor.
    const auto quietly = [](ValueField* field, const QString& text) {
        if (field->text() == text) return;
        const QSignalBlocker quiet(field);
        field->setText(text);
    };
    quietly(placeField(), shown.place);
    quietly(moveX_, shown.moveX);
    quietly(moveY_, shown.moveY);
    showProblem({});
}

double PointCard::placeWithin(double value) const {
    constexpr double fromACorner = 0.1, shareFromACorner = 0.001;
    if (!asShare_->isHidden()) return std::clamp(value, shareFromACorner, 1.0 - shareFromACorner);
    if (edgeLength_ <= 2.0 * fromACorner) return value;  // no room to keep: the pattern says what is wrong
    return std::clamp(value, fromACorner, edgeLength_ - fromACorner);
}

void PointCard::dismiss() {
    what_.reset();
    hide();
}

void PointCard::showProblem(const QString& problem) {
    problem_->setText(problem);
    problem_->setVisible(!problem.isEmpty());
    apply_->setEnabled(problem.isEmpty());
    adjustSize();
}

QString PointCard::problem() const { return problem_->text(); }

void PointCard::keep() {
    if (!what_ || !problem_->text().isEmpty()) return;  // what is typed does not work yet: it stays
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit kept();
}

void PointCard::leave() {
    if (!what_) return;
    dismiss();
    emit kept();
}

void PointCard::cancel() {
    if (!what_) return;
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit cancelled();
}

void PointCard::wheelEvent(QWheelEvent* event) { event->accept(); }

bool PointCard::eventFilter(QObject* watched, QEvent* event) {
    const bool aField = watched == inCm_ || watched == asShare_ || watched == moveX_ || watched == moveY_;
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
    // Leaving for another widget keeps the point as it is: it is in the pattern already. Where the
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
