#include "twintailor/ui/CreaseCard.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <utility>
#include <vector>

#include "twintailor/core/Fields.h"
#include "twintailor/core/Text.h"
#include "twintailor/ui/Theme.h"
#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

CreaseCard::CreaseCard(QWidget* parent) : QFrame(parent) {
    setObjectName("creaseCard");
    setFrameShape(QFrame::NoFrame);
    setAttribute(Qt::WA_StyledBackground, true);
    // Every click on the card stays on it: the table would take one for a click on empty table.
    setAttribute(Qt::WA_NoMousePropagation, true);
    setStyleSheet(QString(
        "#creaseCard { background: transparent; }"
        "#creaseCaption { color: %2; }"
        "#creaseCard QFrame#creaseNumber { background: %3; border: 1px solid %5; border-radius: 6px; }"
        "#creaseNumber QLineEdit { background: transparent; color: %4; border: 0; padding: 5px 8px 5px 6px; font-size: 15px; font-weight: 500; selection-background-color: %5; selection-color: %3; }"
        "#creaseNumber QLabel { color: %2; padding-left: 8px; }"
        "#creaseProblem { color: %6; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::panel.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(), theme::error.name()) +
                  theme::cardButtons("#creaseCard", "#creaseApply"));

    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(5);
    caption_ = new QLabel(this);
    caption_->setObjectName("creaseCaption");
    caption_->setAlignment(Qt::AlignHCenter);
    column->addWidget(caption_);

    // A number in a frame, with a word after it that says which it is.
    const auto number = [&](QHBoxLayout* row, const char* name, const char* word, const char* tip, Unit unit) {
        auto* frame = new QFrame(this);
        frame->setObjectName("creaseNumber");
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
        connect(field, &ValueField::dragged, this, [field, unit](double value, session::DragPhase) { field->setText(fieldText(value, unit)); });
        // What the number is comes first, as it is read: "wide 2 cm".
        inside->addWidget(new QLabel(word, frame));
        inside->addWidget(field, 1);
        row->addWidget(frame);
        return field;
    };

    auto* numbers = new QHBoxLayout;
    numbers->setSpacing(6);
    angle_ = number(numbers, "creaseAngle", "folded",
                    "How far the cloth is turned at the line, at its upper end.\n180: folded flat, pressed. Less: a softer, open fold. 0: no crease.\n"
                    "Below 0 it turns towards the back of the panel; on a pleat's fold the pleat sets the way, and only the size counts.\n"
                    "Press on the number and pull sideways to change it. Shift: faster · Alt: finer",
                    Unit::Angle);
    hold_ = number(numbers, "creaseHold", "hold",
                   "How firmly the crease keeps its angle.\n100 %: against the cloth's weight and the body. 0 %: not at all.\n"
                   "Press on the number and pull sideways to change it. Shift: faster · Alt: finer",
                   Unit::Fraction);
    opens_ = number(numbers, "creaseOpens", "opens",
                    "How much less the cloth is turned at the line's lower end than at its upper end, evenly between.\n80: pressed at the waist and opening towards the hem.\n"
                    "Press on the number and pull sideways to change it. Shift: faster · Alt: finer",
                    Unit::Angle);
    numbers->addStretch(1);
    column->addLayout(numbers);

    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    apply_ = new QToolButton(this);
    apply_->setObjectName("creaseApply");
    apply_->setText("✓");
    apply_->setToolTip("Keep · Enter");
    apply_->setFocusPolicy(Qt::ClickFocus);
    cancel_ = new QToolButton(this);
    cancel_->setObjectName("creaseCancel");
    cancel_->setText("✕");
    cancel_->setToolTip("Take the changes back · Esc");
    cancel_->setFocusPolicy(Qt::ClickFocus);
    remove_ = new QToolButton(this);
    remove_->setObjectName("creaseRemove");
    remove_->setText("Delete");
    remove_->setFocusPolicy(Qt::ClickFocus);
    bar->addStretch(1);
    bar->addWidget(apply_);
    bar->addWidget(cancel_);
    bar->addWidget(remove_);
    column->addLayout(bar);

    problem_ = new QLabel(this);
    problem_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
    problem_->setObjectName("creaseProblem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);

    connect(angle_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->angle, text);
    });
    connect(hold_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->hold, text);
    });
    connect(opens_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->opens, text);
    });
    connect(apply_, &QToolButton::clicked, this, &CreaseCard::keep);
    connect(cancel_, &QToolButton::clicked, this, &CreaseCard::cancel);
    connect(remove_, &QToolButton::clicked, this, [this] {
        if (!what_) return;
        const OpId crease = what_->layer.id;
        if (parentWidget()) parentWidget()->setFocus();
        dismiss();
        emit removed(crease);
    });
    hide();
}

void CreaseCard::open(const session::Outcome::CreaseField& what, const Shown& shown) {
    what_.reset();  // the texts are put in without saying they were typed
    const std::vector<Field> limited = fields(Crease{});  // a pull stops at what the layer takes
    angle_->setLimits(limited.at(what.angle.index).limits);
    hold_->setLimits(limited.at(what.hold.index).limits);
    opens_->setLimits(limited.at(what.opens.index).limits);
    angle_->setText(shown.angle);
    hold_->setText(shown.hold);
    opens_->setText(shown.opens);
    caption_->setText(what.ofPleat ? "Fold of a pleat · Enter keeps · Esc takes the changes back" : "Crease · Enter keeps · Esc takes the changes back");
    remove_->setToolTip(what.ofPleat ? "Take this fold's own crease away: it is pressed as its Pleats layer says" : "Take the crease away: the cloth bends at the line as anywhere else");
    what_ = what;
    showProblem({});
    adjustSize();
    show();
    raise();
    angle_->setFocus();
    angle_->selectNumber();
}

void CreaseCard::dismiss() {
    what_.reset();
    hide();
}

void CreaseCard::showProblem(const QString& problem) {
    refuseWhatIsPulled(*this, problem);
    problem_->setText(problem);
    problem_->setVisible(!problem.isEmpty());
    apply_->setEnabled(problem.isEmpty());
    adjustSize();
}

QString CreaseCard::problem() const { return problem_->text(); }

void CreaseCard::keep() {
    if (!what_ || !problem_->text().isEmpty()) return;  // what is typed does not work yet: it stays
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit kept();
}

void CreaseCard::leave() {
    if (!what_) return;
    dismiss();
    emit kept();
}

void CreaseCard::cancel() {
    if (!what_) return;
    if (parentWidget()) parentWidget()->setFocus();
    dismiss();
    emit cancelled();
}

void CreaseCard::wheelEvent(QWheelEvent* event) { event->accept(); }

bool CreaseCard::eventFilter(QObject* watched, QEvent* event) {
    const bool aField = watched == angle_ || watched == hold_ || watched == opens_;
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
    // Leaving for another widget keeps the crease as it is: it is in the pattern already. Where the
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
