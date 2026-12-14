#include "twintailor/ui/DartCard.h"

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

#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

DartCard::DartCard(QWidget* parent) : QFrame(parent) {
    setObjectName("dartCard");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString(
        "#dartCard { background: transparent; }"
        "#dartCaption { color: %3; }"
        "#dartCard QFrame#dartNumber { background: %4; border: 1px solid %6; border-radius: 6px; }"
        "#dartNumber QLineEdit { background: transparent; color: %5; border: 0; padding: 5px 2px 5px 8px; font-size: 15px; font-weight: 500; selection-background-color: %6; selection-color: %4; }"
        "#dartNumber QLineEdit:disabled { color: %3; }"
        "#dartNumber QLabel { color: %3; padding-right: 8px; }"
        "#dartCard QToolButton { background: %1; color: %5; border: 1px solid %2; border-radius: 6px; min-width: 30px; min-height: 30px; font-size: 13px; padding: 0 8px; }"
        "#dartCard QToolButton:checked { background: %7; color: %6; border-color: %6; }"
        "#dartCard QToolButton#dartApply { background: %7; color: %6; border-color: %6; }"
        "#dartCard QToolButton:disabled { color: %3; border-color: %2; background: %1; }"
        "#dartProblem { color: %8; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::panel.name(), theme::cardEdgeOpen.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(),
                           theme::chosenFill.name(), theme::error.name()) +
                  theme::cardButtonHover("#dartCard", "#dartApply"));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    auto* caption = new QLabel("Dart · Enter keeps · Esc takes the changes back", this);
    caption->setObjectName("dartCaption");
    caption->setAlignment(Qt::AlignHCenter);
    column->addWidget(caption);

    // A number in a frame, with a word after it that says which it is.
    const auto number = [&](QHBoxLayout* row, const char* name, const char* word, const char* tip, Unit unit = Unit::Length) {
        auto* frame = new QFrame(this);
        frame->setObjectName("dartNumber");
        frame->setMinimumWidth(unit == Unit::Angle ? 90 : 120);
        auto* inside = new QHBoxLayout(frame);
        inside->setContentsMargins(0, 0, 0, 0);
        inside->setSpacing(0);
        auto* field = new ValueField(unit, frame);
        field->setObjectName(name);
        field->setDragWhileTyping(true);
        field->setCursor(Qt::SizeHorCursor);
        field->setToolTip(tip);
        field->installEventFilter(this);
        // A pull changes the text, and the text is shown at once like anything typed.
        connect(field, &ValueField::dragged, this, [field, unit](double value, session::DragPhase) { field->setText(QString::fromStdString(formatValue(value, unit))); });
        inside->addWidget(field, 1);
        inside->addWidget(new QLabel(word, frame));
        row->addWidget(frame, 1);
        return field;
    };

    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    width_ = number(bar, "dartWidth", "wide", "How wide the dart is at the edge.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    depth_ = number(bar, "dartDepth", "deep", "How far the dart's tip is from the edge.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    apply_ = new QToolButton(this);
    apply_->setObjectName("dartApply");
    apply_->setText("✓");
    apply_->setToolTip("Keep · Enter");
    apply_->setFocusPolicy(Qt::ClickFocus);
    cancel_ = new QToolButton(this);
    cancel_->setObjectName("dartCancel");
    cancel_->setText("✕");
    cancel_->setToolTip("Take the changes back · Esc");
    cancel_->setFocusPolicy(Qt::ClickFocus);
    remove_ = new QToolButton(this);
    remove_->setObjectName("dartRemove");
    remove_->setText("Delete");
    remove_->setToolTip("Take the dart out of the panel, with its seam");
    remove_->setFocusPolicy(Qt::ClickFocus);
    bar->addWidget(apply_);
    bar->addWidget(cancel_);
    bar->addWidget(remove_);
    column->addLayout(bar);

    inside_ = new QWidget(this);
    auto* inner = new QHBoxLayout(inside_);
    inner->setContentsMargins(0, 0, 0, 0);
    inner->setSpacing(6);
    tail_ = number(inner, "dartTail", "tail", "How far the dart's second tip, its tail, is from its widest place, towards the edge.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    fromEdge_ = number(inner, "dartFromEdge", "from edge", "How far the dart's widest place is in from the edge it is measured from.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    lean_ = number(inner, "dartLean", "lean", "How many degrees the dart is turned from square to its edge, towards the edge's end; below 0, towards its start.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer", Unit::Angle);
    column->addWidget(inside_);

    auto* shape = new QHBoxLayout;
    shape->setSpacing(6);
    auto* group = new QButtonGroup(this);
    const auto kind = [&](Dart::Legs which, const char* name, const char* word, const char* tip) {
        auto* button = new QToolButton(this);
        button->setObjectName(name);
        button->setText(word);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::ClickFocus);
        button->setToolTip(tip);
        group->addButton(button);
        connect(button, &QToolButton::clicked, this, [this, which] {
            if (what_) emit legsChosen(which);
        });
        legs_[static_cast<std::size_t>(which)] = button;
        shape->addWidget(button);
    };
    kind(Dart::Legs::Straight, "dartStraight", "Straight", "Straight legs");
    kind(Dart::Legs::Concave, "dartConcave", "Concave", "Legs that bow into the dart: less cloth is taken between the edge and the tip");
    kind(Dart::Legs::Convex, "dartConvex", "Convex", "Legs that bow out of the dart: more cloth is taken between the edge and the tip");
    bow_ = number(shape, "dartBow", "bow", "How far the middle of a concave or convex leg is from the straight line.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    column->addLayout(shape);

    problem_ = new QLabel(this);
    problem_->setObjectName("dartProblem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);

    connect(width_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->width, text);
    });
    connect(depth_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->depth, text);
    });
    connect(bow_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->bow, text);
    });
    connect(tail_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->tail, text);
    });
    connect(lean_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->lean, text);
    });
    connect(fromEdge_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->fromEdge, text);
    });
    connect(apply_, &QToolButton::clicked, this, &DartCard::keep);
    connect(cancel_, &QToolButton::clicked, this, &DartCard::cancel);
    connect(remove_, &QToolButton::clicked, this, [this] {
        if (!what_) return;
        const OpId dart = what_->layer.id;
        if (parentWidget()) parentWidget()->setFocus();
        dismiss();
        emit removed(dart);
    });
    setFixedWidth(420);
    hide();
}

void DartCard::open(const session::Outcome::DartField& what, const Shown& shown) {
    what_.reset();  // the texts are put in without saying they were typed
    width_->setText(shown.width);
    depth_->setText(shown.depth);
    inside_->setVisible(shown.fromEdge.has_value());
    tail_->setText(shown.tail.value_or(QString()));
    fromEdge_->setText(shown.fromEdge.value_or(QString()));
    lean_->setText(shown.lean.value_or(QString()));
    what_ = what;
    showLegs(shown.legs, shown.bow);
    showProblem({});
    adjustSize();
    show();
    raise();
    width_->setFocus();
    width_->selectNumber();
}

void DartCard::dismiss() {
    what_.reset();
    hide();
}

void DartCard::showProblem(const QString& problem) {
    problem_->setText(problem);
    problem_->setVisible(!problem.isEmpty());
    apply_->setEnabled(problem.isEmpty());
    adjustSize();
}

QString DartCard::problem() const { return problem_->text(); }

void DartCard::showLegs(Dart::Legs legs, const QString& bow) {
    if (bow_->text() != bow) {
        const QSignalBlocker quiet(bow_);
        bow_->setText(bow);
    }
    legsButton(legs)->setChecked(true);
    bow_->setEnabled(legs != Dart::Legs::Straight);
}

void DartCard::keep() {
    if (!what_ || !problem_->text().isEmpty()) return;  // what is typed does not work yet: it stays
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit kept();
}

void DartCard::leave() {
    if (!what_) return;
    dismiss();
    emit kept();
}

void DartCard::cancel() {
    if (!what_) return;
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit cancelled();
}

void DartCard::wheelEvent(QWheelEvent* event) { event->accept(); }

bool DartCard::eventFilter(QObject* watched, QEvent* event) {
    const bool aField = watched == width_ || watched == depth_ || watched == bow_ || watched == tail_ || watched == fromEdge_ || watched == lean_;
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
    // Leaving for another widget keeps the dart as it is: it is in the pattern already. Where the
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
