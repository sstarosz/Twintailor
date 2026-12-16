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
#include <utility>
#include <vector>

#include "twintailor/core/Fields.h"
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
        "#dartCaption { color: %2; }"
        "#dartCard QFrame#dartNumber { background: %3; border: 1px solid %5; border-radius: 6px; }"
        "#dartNumber QLineEdit { background: transparent; color: %4; border: 0; padding: 5px 8px 5px 6px; font-size: 15px; font-weight: 500; selection-background-color: %5; selection-color: %3; }"
        "#dartNumber QLineEdit:disabled { color: %2; }"
        "#dartNumber QLabel { color: %2; padding-left: 8px; }"
        "#dartProblem { color: %6; background: %1; border-radius: 4px; padding: 3px 8px; }")
                      .arg(theme::panel.name(), theme::quiet.name(), theme::field.name(), theme::text.name(), theme::selected.name(), theme::error.name()) +
                  theme::cardButtons("#dartCard", "#dartApply"));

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

    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    width_ = number(bar, "dartWidth", "wide", "How wide the dart is at the edge.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    height_ = number(bar, "dartHeight", "high", "How far the dart's tip is from the edge; inside the panel, from its tail, which the tip and the tail share.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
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
    bar->addStretch(1);
    bar->addWidget(apply_);
    bar->addWidget(cancel_);
    bar->addWidget(remove_);
    column->addLayout(bar);

    // Fine tuning: the tip, or the tail, further than the height puts it, or below 0 less far.
    auto* fine = new QHBoxLayout;
    fine->setSpacing(6);
    depth_ = number(fine, "dartDepth", "tip further", "How much further the dart's tip goes than its height puts it; below 0, less far.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    tail_ = number(fine, "dartTail", "tail further", "How much further the dart's second tip, its tail, goes than its height puts it, towards the edge; below 0, less far.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    fine->addStretch(1);
    column->addLayout(fine);

    inside_ = new QWidget(this);
    auto* inner = new QHBoxLayout(inside_);
    inner->setContentsMargins(0, 0, 0, 0);
    inner->setSpacing(6);
    fromEdge_ = number(inner, "dartFromEdge", "from edge", "How far the dart's widest place is in from the edge it is measured from.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer");
    lean_ = number(inner, "dartLean", "lean", "How many degrees the dart is turned from square to its edge, towards the edge's end; below 0, towards its start.\nPress on the number and pull sideways to change it. Shift: faster · Alt: finer", Unit::Angle);
    inner->addStretch(1);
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
    shape->addStretch(1);
    column->addLayout(shape);

    problem_ = new QLabel(this);
    problem_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // a problem wraps; it does not widen the card
    problem_->setObjectName("dartProblem");
    problem_->setAlignment(Qt::AlignHCenter);
    problem_->setWordWrap(true);
    problem_->hide();
    column->addWidget(problem_);

    connect(width_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->width, text);
    });
    connect(height_, &QLineEdit::textChanged, this, [this](const QString& text) {
        if (what_) emit edited(what_->height, text);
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
    hide();
}

void DartCard::open(const session::Outcome::DartField& what, const Shown& shown) {
    what_.reset();  // the texts are put in without saying they were typed
    const std::vector<Field> limited = fields(Dart{});  // a pull stops at what the layer takes
    for (const auto& [field, id] : {std::pair{width_, what.width}, {height_, what.height}, {depth_, what.depth}, {bow_, what.bow}, {fromEdge_, what.fromEdge}, {tail_, what.tail}, {lean_, what.lean}})
        field->setLimits(limited.at(id.index).limits);
    width_->setText(shown.width);
    height_->setText(shown.height);
    depth_->setText(shown.depth);
    inside_->setVisible(shown.fromEdge.has_value());
    tail_->parentWidget()->setVisible(shown.fromEdge.has_value());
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
    refuseWhatIsPulled(*this, problem);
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
    const bool aField = watched == width_ || watched == height_ || watched == depth_ || watched == bow_ || watched == tail_ || watched == fromEdge_ || watched == lean_;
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
