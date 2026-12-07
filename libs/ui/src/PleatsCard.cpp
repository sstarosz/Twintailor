#include "twintailor/ui/PleatsCard.h"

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
#include <cmath>

#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

PleatsCard::PleatsCard(QWidget* parent) : QFrame(parent) {
    setObjectName("pleatsCard");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString(
        "#pleatsCard { background: transparent; }"
        "#pleatsCaption { color: %3; }"
        "#pleatsHipCaption { color: %9; padding: 0 4px; }"
        "#pleatsFoldsCaption { color: %3; padding: 0 4px; }"
        "#pleatsCard QFrame#pleatsNumber { background: %4; border: 1px solid %6; border-radius: 6px; }"
        "#pleatsNumber QLineEdit { background: transparent; color: %5; border: 0; padding: 5px 2px 5px 8px; font-size: 15px; font-weight: 500; selection-background-color: %6; selection-color: %4; }"
        "#pleatsNumber QLabel { color: %3; padding-right: 8px; }"
        "#pleatsCard QToolButton { background: %1; color: %5; border: 1px solid %2; border-radius: 6px; min-width: 30px; min-height: 30px; font-size: 15px; padding: 0 6px; }"
        "#pleatsCard QToolButton:checked { background: %7; color: %6; border-color: %6; }"
        "#pleatsCard QToolButton#pleatsApply { background: %7; color: %6; border-color: %6; }"
        "#pleatsCard QToolButton:disabled { color: %3; border-color: %2; background: %1; }"
        "#pleatsProblem { color: %8; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::panel.name(), theme::cardEdgeOpen.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(),
                           theme::chosenFill.name(), theme::error.name(), theme::formula.name()));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    caption_ = new QLabel("Pleats · Enter keeps them · Esc takes them back", this);
    caption_->setObjectName("pleatsCaption");
    caption_->setAlignment(Qt::AlignHCenter);
    column->addWidget(caption_);

    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    // A number in a frame with the word for it after it: "12 pleats", "3 cm deep".
    const auto number = [&](QHBoxLayout* row, Unit unit, const char* word, const char* name, const char* tip) {
        auto* frame = new QFrame(this);
        frame->setObjectName("pleatsNumber");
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
        connect(field, &ValueField::dragged, this, [field, unit](double value, session::DragPhase) {
            field->setText(QString::fromStdString(formatValue(unit == Unit::None ? std::round(value) : value, unit)));
        });
        inside->addWidget(field, 1);
        inside->addWidget(new QLabel(word, frame));
        frame->setMinimumWidth(100);
        row->addWidget(frame, 1);
        return field;
    };
    count_ = number(bar, Unit::None, "pleats", "pleatsCount", "How many pleats, spread evenly along the edge.\nPress on the number and pull sideways to change it.");
    depth_ = number(bar, Unit::Length, "deep", "pleatsDepth",
                    "How far each pleat folds under the cloth beside it; with a hip line, from there down. The table shows the cloth it hides darker: twice as wide.\n"
                    "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");
    count_->setDragStep(0.05);

    auto* group = new QButtonGroup(this);
    const auto kind = [&](Pleats::Kind which, const char* name, const char* tip) {
        auto* button = new QToolButton(this);
        button->setObjectName(name);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::ClickFocus);
        button->setToolTip(tip);
        group->addButton(button);
        connect(button, &QToolButton::clicked, this, [this, which] {
            if (what_) emit kindChosen(which);
            count_->setFocus();
        });
        kinds_[static_cast<std::size_t>(which)] = button;
        bar->addWidget(button);
    };
    kind(Pleats::Kind::TowardsStart, "pleatsTowardsStart", "Knife pleats, all laid this way");
    kind(Pleats::Kind::TowardsEnd, "pleatsTowardsEnd", "Knife pleats, all laid this way");
    kind(Pleats::Kind::Box, "pleatsBox", "Box pleats: two knife pleats laid away from each other, with a box between them");
    kindButton(Pleats::Kind::Box)->setText("Box");

    apply_ = new QToolButton(this);
    apply_->setObjectName("pleatsApply");
    apply_->setText("✓");
    apply_->setToolTip("Keep · Enter");
    apply_->setFocusPolicy(Qt::ClickFocus);
    cancel_ = new QToolButton(this);
    cancel_->setObjectName("pleatsCancel");
    cancel_->setText("✕");
    cancel_->setToolTip("Take the pleats back · Esc");
    cancel_->setFocusPolicy(Qt::ClickFocus);
    bar->addWidget(apply_);
    bar->addWidget(cancel_);
    column->addLayout(bar);
    auto* hips = new QHBoxLayout;
    hips->setSpacing(6);
    auto* hipCaption = new QLabel("Hip line", this);
    hipCaption->setObjectName("pleatsHipCaption");
    hipCaption->setToolTip("For a skirt: draw the panel as wide as the waist and give the hips here. The cloth is cut wider for them, "
                           "and each pleat is deeper at the pleated edge to take it in, so the edge keeps its length.\nThe table draws the hip line in teal.");
    hips->addWidget(hipCaption);
    hipDown_ = number(hips, Unit::Length, "down", "pleatsHipDown",
                      "How far down from the pleated edge the hip line is.\n0 cm: no hip line, and every pleat is as deep all the way.");
    hipWidth_ = number(hips, Unit::Length, "wide folded", "pleatsHipWidth",
                       "How wide the panel is from the hip line down with its pleats folded: for a skirt of two panels, half the hips.");
    column->addLayout(hips);
    auto* folds = new QHBoxLayout;
    folds->setSpacing(6);
    auto* foldsCaption = new QLabel("Folds", this);
    foldsCaption->setObjectName("pleatsFoldsCaption");
    folds->addWidget(foldsCaption);
    // Sharp and Soft are the two ends of the number beside them.
    const auto pressed = [&](const char* text, const char* name, const char* share, const char* tip) {
        auto* button = new QToolButton(this);
        button->setObjectName(name);
        button->setText(text);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::ClickFocus);
        button->setToolTip(tip);
        connect(button, &QToolButton::clicked, this, [this, share] {
            hold_->setText(share);
            showHold(share);
        });
        folds->addWidget(button);
        return button;
    };
    sharp_ = pressed("Sharp", "pleatsSharp", "100 %", "Pressed folds, with a crisp edge");
    soft_ = pressed("Soft", "pleatsSoft", "0 %", "Folds that are not pressed, and fall round");
    hold_ = number(folds, Unit::Fraction, "pressed", "pleatsHold",
                   "How firmly the folds stay pressed below where they are sewn shut: 100 % sharp, 0 % soft.\n"
                   "Press on the number and pull sideways to change it.");
    column->addLayout(folds);
    problem_ = new QLabel(this);
    problem_->setObjectName("pleatsProblem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);

    connect(count_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->count, text);
    });
    connect(depth_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->depth, text);
    });
    connect(hipDown_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->hipDown, text);
    });
    connect(hipWidth_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->hipWidth, text);
    });
    connect(hold_, &QLineEdit::textChanged, this, [this](const QString& text) {
        showHold(text);
        if (what_) emit edited(what_->hold, text);
    });
    connect(apply_, &QToolButton::clicked, this, &PleatsCard::keep);
    connect(cancel_, &QToolButton::clicked, this, &PleatsCard::cancel);
    setFixedWidth(470);
    hide();
}

void PleatsCard::open(const session::Outcome::PleatsField& what, const Shown& shown) {
    what_ = what;
    {
        const QSignalBlocker quietCount(count_);
        const QSignalBlocker quietDepth(depth_);
        const QSignalBlocker quietHipDown(hipDown_);
        const QSignalBlocker quietHipWidth(hipWidth_);
        const QSignalBlocker quietHold(hold_);
        count_->setText(shown.count);
        depth_->setText(shown.depth);
        hipDown_->setText(shown.hipDown);
        hipWidth_->setText(shown.hipWidth);
        hold_->setText(shown.hold);
    }
    kindButton(Pleats::Kind::TowardsEnd)->setText(shown.towardsEnd);
    kindButton(Pleats::Kind::TowardsStart)->setText(shown.towardsStart);
    showKind(shown.kind);
    showHold(shown.hold);
    showProblem({});
    adjustSize();
    show();
    raise();
    count_->setFocus();
    count_->selectAll();
}

void PleatsCard::dismiss() {
    what_.reset();
    hide();
}

void PleatsCard::showProblem(const QString& problem) {
    problem_->setText(problem);
    problem_->setVisible(!problem.isEmpty());
    apply_->setEnabled(problem.isEmpty());
    adjustSize();
}

QString PleatsCard::problem() const { return problem_->text(); }

void PleatsCard::showKind(Pleats::Kind kind) const { kindButton(kind)->setChecked(true); }

void PleatsCard::showHold(const QString& text) const {
    QString number = text;
    number.remove('%');
    bool is = false;
    const double percent = number.trimmed().toDouble(&is);
    sharp_->setChecked(is && percent >= 100.0);
    soft_->setChecked(is && percent <= 0.0);
}

void PleatsCard::keep() {
    if (!what_ || !problem_->text().isEmpty()) return;  // what is typed does not work yet: it stays
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit kept();
}

void PleatsCard::leave() {
    if (!what_) return;
    dismiss();
    emit kept();
}

void PleatsCard::cancel() {
    if (!what_) return;
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit cancelled();
}

void PleatsCard::wheelEvent(QWheelEvent* event) { event->accept(); }

bool PleatsCard::eventFilter(QObject* watched, QEvent* event) {
    const bool aField = watched == count_ || watched == depth_ || watched == hipDown_ || watched == hipWidth_ || watched == hold_;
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
    // Leaving for another widget keeps the pleats as they are: they are in the pattern already. Where the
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
