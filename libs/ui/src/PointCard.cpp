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
    while (length < trimmed.size() && (trimmed[length].isDigit() || trimmed[length] == '.' || (length == 0 && (trimmed[0] == '-' || trimmed[0] == '+')))) ++length;
    bool read = false;
    const double value = trimmed.left(length).toDouble(&read);
    return read ? std::optional(value) : std::nullopt;
}

} // namespace

PointCard::PointCard(QWidget* parent) : QFrame(parent) {
    setObjectName("pointCard");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString(
        "#pointCard { background: transparent; }"
        "#pointCaption { color: %2; }"
        "#pointMovedCaption { color: %7; padding: 0 4px; }"
        "#pointOtherMeasure { color: %2; padding: 0 8px; }"
        "#pointCard QFrame#pointNumber { background: %3; border: 1px solid %5; border-radius: 6px; }"
        "#pointNumber QLineEdit { background: transparent; color: %4; border: 0; padding: 5px 8px 5px 6px; font-size: 15px; font-weight: 500; selection-background-color: %5; selection-color: %3; }"
        "#pointNumber QLabel { color: %2; padding-left: 8px; }"
        "#pointProblem { color: %6; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::panel.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(), theme::error.name(), theme::formula.name()) +
                  theme::cardButtons("#pointCard", "#pointApply"));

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
        row->addWidget(frame);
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
            field->setText(fieldText(place ? placeWithin(value) : value, unit));
        });
        qobject_cast<QHBoxLayout*>(frame->layout())->addWidget(field, 1);  // the number takes the room, a word before it what it needs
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
    // The place measured the other way, a quiet word in the place's frame after the number.
    otherMeasure_ = new QLabel(place);
    otherMeasure_->setObjectName("pointOtherMeasure");
    otherMeasure_->setToolTip("The same place measured the other way: in cm when it is a share of the edge, as a share when it is in cm.");
    place->layout()->addWidget(otherMeasure_);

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
    bar->addStretch(1);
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
    acrossFrame->layout()->addWidget(new QLabel("x", acrossFrame));  // what the number is comes first: "x 0 cm"
    moveX_ = number(acrossFrame, Unit::Length, "pointMoveX", "How far the point is moved across from its place on the edge, in the panel's own directions.");
    QFrame* upFrame = frameIn(moved);
    upFrame->layout()->addWidget(new QLabel("y", upFrame));  // what the number is comes first: "x 0 cm"
    moveY_ = number(upFrame, Unit::Length, "pointMoveY", "How far the point is moved up or down from its place on the edge, in the panel's own directions.");
    moved->addStretch(1);
    column->addLayout(moved);

    problem_ = new QLabel(this);
    problem_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
    problem_->setObjectName("pointProblem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);

    for (const ValueField* field : {inCm_, asShare_})
        connect(field, &QLineEdit::textChanged, this, [this](const QString& text) {
            showOtherMeasure();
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
    if (!shown.fromStart.isEmpty()) measureButton(AddPoint::Measured::FromStart)->setText(measuredTowards(shown.fromStart));
    if (!shown.fromEnd.isEmpty()) measureButton(AddPoint::Measured::FromEnd)->setText(measuredTowards(shown.fromEnd));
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
    showOtherMeasure();
    showProblem({});
}

// Beside a share, the cm it comes to on the edge as it is; beside cm, the share. Nothing while the edge's length
// is not known or the field holds a formula.
void PointCard::showOtherMeasure() {
    const std::optional<double> typed = leadingNumber(placeField()->text());
    if (!typed || edgeLength_ <= 0.0) {
        otherMeasure_->clear();
        return;
    }
    const bool share = !asShare_->isHidden();
    const std::string other = share ? formatValue(*typed / 100.0 * edgeLength_, Unit::Length) : formatValue(*typed / edgeLength_, Unit::Fraction);
    otherMeasure_->setText(QString::fromStdString("= " + other));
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
    refuseWhatIsPulled(*this, problem);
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
