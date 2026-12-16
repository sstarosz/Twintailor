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
#include <utility>
#include <vector>

#include "twintailor/core/Fields.h"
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
        "#pleatsCaption { color: %2; }"
        "#pleatsHipCaption { color: %7; padding: 0 4px; }"
        "#pleatsCard QFrame#pleatsNumber { background: %3; border: 1px solid %5; border-radius: 6px; }"
        "#pleatsNumber QLineEdit { background: transparent; color: %4; border: 0; padding: 5px 8px 5px 6px; font-size: 15px; font-weight: 500; selection-background-color: %5; selection-color: %3; }"
        "#pleatsNumber QLabel { color: %2; padding-left: 8px; }"
        "#pleatsProblem { color: %6; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::panel.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(), theme::error.name(), theme::formula.name()) +
                  theme::cardButtons("#pleatsCard", "#pleatsApply"));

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
            field->setText(fieldText(unit == Unit::None ? std::round(value) : value, unit));
        });
        // What the number is comes first, as it is read: "wide 2 cm".
        inside->addWidget(new QLabel(word, frame));
        inside->addWidget(field, 1);
        row->addWidget(frame);
        return field;
    };
    count_ = number(bar, Unit::None, "pleats", "pleatsCount", "How many pleats, spread evenly along the edge.\nPress on the number and pull sideways to change it.");
    depth_ = number(bar, Unit::Length, "deep", "pleatsDepth",
                    "How far each pleat folds under the cloth beside it. The table shows the cloth it hides darker: twice as wide.\n"
                    "Press on the number and pull sideways to change it. Shift: faster · Alt: finer");
    count_->setDragStep(0.05);

    // Which way they are laid, on a row of its own: with the numbers the card would be too wide.
    auto* laid = new QHBoxLayout;
    laid->setSpacing(6);
    auto* laidCaption = new QLabel("Laid", this);
    laidCaption->setObjectName("pleatsLaidCaption");
    laid->addWidget(laidCaption);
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
        laid->addWidget(button);
    };
    kind(Pleats::Kind::TowardsStart, "pleatsTowardsStart", "Knife pleats, all laid this way");
    kind(Pleats::Kind::TowardsEnd, "pleatsTowardsEnd", "Knife pleats, all laid this way");
    kind(Pleats::Kind::Box, "pleatsBox", "Box pleats: two knife pleats laid away from each other, with a box between them");
    kindButton(Pleats::Kind::Box)->setText("Box");
    kind(Pleats::Kind::InvertedBox, "pleatsInvertedBox", "Inverted box pleats: two knife pleats laid towards each other, with the box behind them and the wide cloth in front");
    kindButton(Pleats::Kind::InvertedBox)->setText("Inverted");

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
    bar->addStretch(1);
    bar->addWidget(apply_);
    bar->addWidget(cancel_);
    column->addLayout(bar);
    laid->addStretch(1);
    column->addLayout(laid);
    auto* hips = new QHBoxLayout;
    hips->setSpacing(6);
    auto* hipCaption = new QLabel("Hip line", this);
    hipCaption->setObjectName("pleatsHipCaption");
    hipCaption->setToolTip("For a skirt: the pleats fit the hips. They get shallower from the pleated edge down to the hip line, "
                           "so the panel is as wide there as the hips need.\nThe table draws it in teal.");
    hips->addWidget(hipCaption);
    hipDown_ = number(hips, Unit::Length, "down", "pleatsHipDown",
                      "How far down from the pleated edge the hip line is.\n0 cm: no hip line, and the pleats open towards the other side.");
    hipWidth_ = number(hips, Unit::Length, "wide folded", "pleatsHipWidth",
                       "How wide the panel is at the hip line with its pleats folded: for a skirt of two panels, half the hips.");
    hips->addStretch(1);
    column->addLayout(hips);
    auto* stitches = new QHBoxLayout;
    stitches->setSpacing(6);
    auto* stitchedCaption = new QLabel("Stitched", this);
    stitchedCaption->setObjectName("pleatsStitchedCaption");
    stitchedCaption->setToolTip("Each pleat sewn shut from the pleated edge down, as pleats topstitched over the hips are.");
    stitches->addWidget(stitchedCaption);
    stitchedDown_ = number(stitches, Unit::Length, "down", "pleatsStitchedDown",
                           "How far down from the pleated edge each pleat is sewn shut.\n"
                           "0 cm: not at all, and the pleats are held by their folds and by the seam on the edge alone.\n"
                           "As far as the hip line: flat over the hips and free under them. Longer than the panel: all the way.");
    stitches->addStretch(1);
    column->addLayout(stitches);
    auto* folds = new QHBoxLayout;
    folds->setSpacing(6);
    auto* foldsCaption = new QLabel("Folds", this);
    foldsCaption->setObjectName("pleatsFoldsCaption");
    foldsCaption->setToolTip("How every fold of these pleats is pressed, as a crease.\nOne fold can have numbers of its own: click it with the Crease tool, or double-click it in the edge mode (3).");
    folds->addWidget(foldsCaption);
    angle_ = number(folds, Unit::Angle, "folded", "pleatsAngle",
                    "How far the cloth is turned at each fold, at the pleated edge.\n180: folded flat, a pressed pleat. Less: a softer, open fold. 0: not pressed at all.");
    hold_ = number(folds, Unit::Fraction, "hold", "pleatsHold",
                   "How firmly each fold keeps its angle.\n100 %: against the cloth's weight and the body. 0 %: not at all.");
    opens_ = number(folds, Unit::Angle, "opens", "pleatsOpens",
                    "How much less each fold is turned at the other side than at the pleated edge, evenly between.\n60: pressed at the waist and opening towards the hem.");
    folds->addStretch(1);
    column->addLayout(folds);
    problem_ = new QLabel(this);
    problem_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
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
    connect(stitchedDown_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->stitchedDown, text);
    });
    connect(angle_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->angle, text);
    });
    connect(hold_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->hold, text);
    });
    connect(opens_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->opens, text);
    });
    connect(apply_, &QToolButton::clicked, this, &PleatsCard::keep);
    connect(cancel_, &QToolButton::clicked, this, &PleatsCard::cancel);
    hide();
}

void PleatsCard::open(const session::Outcome::PleatsField& what, const Shown& shown) {
    what_ = what;
    const std::vector<Field> limited = fields(Pleats{});  // a pull stops at what the layer takes, and a count is whole
    for (const auto& [field, id] : {std::pair{count_, what.count}, {depth_, what.depth}, {hipDown_, what.hipDown}, {hipWidth_, what.hipWidth},
                                    {stitchedDown_, what.stitchedDown}, {angle_, what.angle}, {hold_, what.hold}, {opens_, what.opens}})
        field->setLimits(limited.at(id.index).limits);
    {
        const QSignalBlocker quietCount(count_);
        const QSignalBlocker quietDepth(depth_);
        const QSignalBlocker quietHipDown(hipDown_);
        const QSignalBlocker quietHipWidth(hipWidth_);
        const QSignalBlocker quietStitchedDown(stitchedDown_);
        count_->setText(shown.count);
        depth_->setText(shown.depth);
        hipDown_->setText(shown.hipDown);
        hipWidth_->setText(shown.hipWidth);
        stitchedDown_->setText(shown.stitchedDown);
        const QSignalBlocker quietAngle(angle_);
        const QSignalBlocker quietHold(hold_);
        const QSignalBlocker quietOpens(opens_);
        angle_->setText(shown.angle);
        hold_->setText(shown.hold);
        opens_->setText(shown.opens);
    }
    hipDown_->setEnabled(shown.hipLine);
    hipWidth_->setEnabled(shown.hipLine);
    kindButton(Pleats::Kind::TowardsEnd)->setText(shown.towardsEnd);
    kindButton(Pleats::Kind::TowardsStart)->setText(shown.towardsStart);
    showKind(shown.kind);
    showProblem({});
    adjustSize();
    show();
    raise();
    count_->setFocus();
    count_->selectNumber();
}

void PleatsCard::dismiss() {
    what_.reset();
    hide();
}

void PleatsCard::showProblem(const QString& problem) {
    refuseWhatIsPulled(*this, problem);
    problem_->setText(problem);
    problem_->setVisible(!problem.isEmpty());
    apply_->setEnabled(problem.isEmpty());
    adjustSize();
}

QString PleatsCard::problem() const { return problem_->text(); }

void PleatsCard::showKind(Pleats::Kind kind) const { kindButton(kind)->setChecked(true); }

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
    const bool aField = watched == count_ || watched == depth_ || watched == hipDown_ || watched == hipWidth_ || watched == stitchedDown_ || watched == angle_ || watched == hold_ || watched == opens_;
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
