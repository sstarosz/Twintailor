#include "twintailor/ui/PleatsCard.h"

#include <QApplication>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QSignalBlocker>
#include <QStyle>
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
        "#pleatsHipNote { color: %3; padding: 0 4px; }"
        "#pleatsCard QFrame#pleatsNumber[problem=\"true\"] { border: 2px solid %8; }"
        "#pleatsCard QFrame#pleatsNumber { background: %4; border: 1px solid %6; border-radius: 6px; }"
        "#pleatsNumber QLineEdit { background: transparent; color: %5; border: 0; padding: 5px 2px 5px 8px; font-size: 15px; font-weight: 500; selection-background-color: %6; selection-color: %4; }"
        "#pleatsNumber QLabel { color: %3; padding-right: 8px; }"
        "#pleatsCard QToolButton { background: %1; color: %5; border: 1px solid %2; border-radius: 6px; min-width: 30px; min-height: 30px; font-size: 15px; padding: 0 6px; }"
        "#pleatsCard QToolButton:checked { background: %7; color: %6; border-color: %6; }"
        "#pleatsCard QToolButton#pleatsApply { background: %7; color: %6; border-color: %6; }"
        "#pleatsCard QToolButton:disabled { color: %3; border-color: %2; background: %1; }"
        "#pleatsProblem, #pleatsHipProblem { color: %8; background: %1; border-radius: 4px; padding: 3px 8px; }")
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
        frame->installEventFilter(this);  // pointed at: the hips draw stronger on the table
        row->addWidget(frame, 1);
        return field;
    };
    count_ = number(bar, Unit::None, "pleats", "pleatsCount", "How many pleats, spread evenly along the edge.\nPress on the number and pull sideways to change it.");
    depth_ = number(bar, Unit::Length, "deep", "pleatsDepth",
                    "How far each pleat folds under the cloth beside it. The table shows the cloth it hides darker: twice as wide.\n"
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
    const auto problemLine = [&](const char* name) {
        auto* line = new QLabel(this);
        line->setObjectName(name);
        line->setAlignment(Qt::AlignHCenter);
        line->setWordWrap(true);
        line->hide();
        column->addWidget(line);
        return line;
    };
    problem_ = problemLine("pleatsProblem");
    auto* hips = new QHBoxLayout;
    hips->setSpacing(6);
    auto* hipCaption = new QLabel("Hips", this);
    hipCaption->setObjectName("pleatsHipCaption");
    hipCaption->setToolTip("For a skirt: the pleats fit the hips. They get shallower from the pleated edge down to the hip line, "
                           "so the panel is as wide there as the hips need, and stay pressed shut below it.\nThe table draws it in teal.");
    hips->addWidget(hipCaption);
    hipDown_ = number(hips, Unit::Length, "below the edge", "pleatsHipDown",
                      "How far below the pleated edge the hips are: where the hip line is, drawn on the table.\n0 cm: no hip line, and the pleats open towards the other side.");
    hipWidth_ = number(hips, Unit::Length, "wide, folded", "pleatsHipWidth",
                       "How wide the panel is at the hip line with its pleats folded: for a skirt of two panels, half the hips round.");
    column->addLayout(hips);
    hipNote_ = new QLabel(this);
    hipNote_->setObjectName("pleatsHipNote");
    hipNote_->setWordWrap(true);
    hipNote_->setAlignment(Qt::AlignHCenter);
    column->addWidget(hipNote_);
    hipProblem_ = problemLine("pleatsHipProblem");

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
        count_->setText(shown.count);
        depth_->setText(shown.depth);
        hipDown_->setText(shown.hipDown);
        hipWidth_->setText(shown.hipWidth);
    }
    hipNote_->setText(shown.hips);
    hipNote_->setVisible(!shown.hips.isEmpty());
    hover_ = focus_ = false;
    kindButton(Pleats::Kind::TowardsEnd)->setText(shown.towardsEnd);
    kindButton(Pleats::Kind::TowardsStart)->setText(shown.towardsStart);
    showKind(shown.kind);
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
    if (hover_ || focus_) {
        hover_ = focus_ = false;
        emit hipPointedChanged(false);
    }
}

QWidget* PleatsCard::frameOf(FieldId field) const {
    if (!what_) return nullptr;
    if (field == what_->count) return count_->parentWidget();
    if (field == what_->depth) return depth_->parentWidget();
    if (field == what_->hipDown) return hipDown_->parentWidget();
    if (field == what_->hipWidth) return hipWidth_->parentWidget();
    return nullptr;
}

void PleatsCard::showProblem(const QString& problem, std::optional<FieldId> field) {
    for (const ValueField* const number : {count_, depth_, hipDown_, hipWidth_}) {
        QWidget* frame = number->parentWidget();
        frame->setProperty("problem", false);
        frame->style()->unpolish(frame);
        frame->style()->polish(frame);
    }
    const bool aboutHips = what_ && field && (*field == what_->hipDown || *field == what_->hipWidth);
    QLabel* line = aboutHips ? hipProblem_ : problem_;
    (aboutHips ? problem_ : hipProblem_)->hide();
    line->setText(problem);
    line->setVisible(!problem.isEmpty());
    if (!problem.isEmpty() && field)
        if (QWidget* frame = frameOf(*field)) {
            frame->setProperty("problem", true);
            frame->style()->unpolish(frame);
            frame->style()->polish(frame);
        }
    apply_->setEnabled(problem.isEmpty());
    adjustSize();
}

QString PleatsCard::problem() const { return problem_->isVisible() ? problem_->text() : hipProblem_->isVisible() ? hipProblem_->text() : QString(); }

void PleatsCard::showKind(Pleats::Kind kind) const { kindButton(kind)->setChecked(true); }

void PleatsCard::keep() {
    if (!what_ || !problem().isEmpty()) return;  // what is typed does not work yet: it stays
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

void PleatsCard::pointedAt() {
    const bool was = hover_ || focus_;
    const auto over = [](const QWidget* frame) { return frame->underMouse(); };
    hover_ = over(hipDown_->parentWidget()) || over(hipWidth_->parentWidget());
    focus_ = hipDown_->hasFocus() || hipWidth_->hasFocus();
    if ((hover_ || focus_) != was) emit hipPointedChanged(hover_ || focus_);
}

bool PleatsCard::eventFilter(QObject* watched, QEvent* event) {
    const bool aHipNumber = watched == hipDown_ || watched == hipWidth_ || watched == hipDown_->parentWidget() || watched == hipWidth_->parentWidget();
    if (aHipNumber && (event->type() == QEvent::Enter || event->type() == QEvent::Leave || event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut))
        QTimer::singleShot(0, this, &PleatsCard::pointedAt);  // asked once the mouse or the focus has settled
    const bool aField = watched == count_ || watched == depth_ || watched == hipDown_ || watched == hipWidth_;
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
