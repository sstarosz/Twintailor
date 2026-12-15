#include "twintailor/ui/ValueField.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QCursor>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QStyle>
#include <QStyleOptionFrame>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>

#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Expr.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

namespace {

// Restyling is not free and show() runs on every change of the document, so
// a mark that is already right is left alone. An unset mark styles as false.
void mark(QLineEdit& field, const char* property, bool on) {
    if (field.property(property).toBool() == on) return;
    field.setProperty(property, on);
    field.style()->unpolish(&field);
    field.style()->polish(&field);
}

// How far the mouse moves before a press is a drag, in pixels.
constexpr double dragSlack = 3.0;

// Change per pixel of a drag: small numbers move in finer steps.
double stepFor(Unit unit, double value) {
    if (unit == Unit::Fraction) return 0.001;
    if (unit == Unit::Angle) return 0.2;
    return std::abs(value) < 5.0 ? 0.01 : 0.1;
}

} // namespace

// A dragged number goes no further than the field's limits: to a limit it may be, or a grain short of one it may
// not be. A count is the nearest whole number inside them.
double ValueField::heldToLimits(double value, double grain) const {
    if (std::isfinite(limits_.low)) value = std::max(value, limits_.lowIncluded ? limits_.low : limits_.low + grain);
    if (std::isfinite(limits_.high)) value = std::min(value, limits_.highIncluded ? limits_.high : limits_.high - grain);
    if (limits_.whole) {
        const double least = limits_.lowIncluded ? std::ceil(limits_.low) : std::floor(limits_.low) + 1.0;
        const double most = limits_.highIncluded ? std::floor(limits_.high) : std::ceil(limits_.high) - 1.0;
        value = std::clamp(std::round(value), least, most);
    }
    return value;
}

ValueField::ValueField(Unit unit, QWidget* parent) : QLineEdit(parent), unit_(unit) {
    // A click must not give focus by itself: Qt gives it before the press
    // reaches the field, and a focused field types instead of dragging. The
    // field takes focus itself, on a click without a drag or on a formula.
    setFocusPolicy(Qt::TabFocus);
    connect(this, &QLineEdit::editingFinished, this, [this] {
        if (text() != shown_) emit typed(text());
        else mark(*this, "refused", false);  // what is shown, typed over something refused
    });
}

void ValueField::show(const Expr& value, const Document& doc, const Result& shapes) {
    if (hasFocus() && isModified()) return;  // the user is typing
    const std::optional<double> number = asNumber(value);
    const bool formula = !number.has_value();
    number_ = number;
    worked_ = formula ? valueOf(value, shapes) : std::nullopt;
    QString tip;
    if (formula) {
        shown_ = QString::fromStdString("= " + formatExpr(value, doc));
        if (worked_) tip = QString::fromStdString(formatValue(*worked_, unit_));
    } else {
        shown_ = QString::fromStdString(formatValue(*number, unit_));
    }
    // What is already shown is left alone: setting it again paints the field again.
    if (toolTip() != tip) setToolTip(tip);
    if (text() != shown_) setText(shown_);
    setModified(false);
    mark(*this, "formula", formula);
    mark(*this, "refused", false);
    showCursor();
}

// A number not being typed in shows that it can be dragged sideways.
void ValueField::showCursor() { setCursor(number_ && !hasFocus() ? Qt::SizeHorCursor : Qt::IBeamCursor); }

// What follows a number of the field's unit, as it is written: " cm", "°", " %"; nothing for a bare number.
QString ValueField::unitWord() const {
    const std::string written = formatValue(1.0, unit_);
    return QString::fromStdString(written.substr(std::min(written.find_first_not_of("0123456789.-"), written.size())));
}

// How many letters of the text are the number, before its unit; none when the text is not a plain number.
int ValueField::numberLength() const {
    if (!typedNumber()) return 0;
    const QString typed = text();
    int length = 0;
    while (length < typed.size() && (typed[length].isSpace() || typed[length].isDigit() || typed[length] == '.' || typed[length] == '-' || typed[length] == '+')) ++length;
    while (length > 0 && typed[length - 1].isSpace()) --length;
    return length;
}

void ValueField::selectNumber() {
    if (const int length = numberLength(); length > 0) setSelection(0, length);
    else selectAll();
}

// A number typed without its unit is shown with it, in the colour of a label: the unit is never gone from sight.
void ValueField::paintEvent(QPaintEvent* event) {
    QLineEdit::paintEvent(event);
    const QString typed = text();
    const int number = numberLength();
    if (unitWord().isEmpty() || number == 0 || typed.left(number).trimmed() != typed.trimmed()) return;
    QStyleOptionFrame option;
    initStyleOption(&option);
    const QRect inside = style()->subElementRect(QStyle::SE_LineEditContents, &option, this);
    QPainter painter(this);
    painter.setPen(theme::quiet);
    // Qt draws the text two pixels in from the contents.
    painter.drawText(inside.adjusted(2 + fontMetrics().horizontalAdvance(typed), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, unitWord());
}

// The value of the number that is typed in the field now: a plain number, alone or with the field's own unit. A
// formula, or a number in another unit, is not one to drag.
std::optional<double> ValueField::typedNumber() const {
    const std::string typed = text().trimmed().toStdString();
    if (typed.starts_with("+-")) return std::nullopt;
    // An optional sign, digits and a decimal point, as a person writes a number. from_chars reads the
    // point as the decimal sign whatever the system's language is, and takes no "+"; "fixed" leaves an
    // exponent unread, and "inf" and "nan", which it reads, are no numbers to drag.
    const char* const first = typed.data() + (typed.starts_with('+') ? 1 : 0);
    const char* const end = typed.data() + typed.size();
    double value = 0.0;
    const auto [stopped, error] = std::from_chars(first, end, value, std::chars_format::fixed);
    if (error != std::errc{} || !std::isfinite(value)) return std::nullopt;
    const std::string after = QString::fromStdString(std::string(stopped, end)).trimmed().toStdString();
    if (!after.empty() && after != unitWord().trimmed().toStdString()) return std::nullopt;
    return unit_ == Unit::Fraction ? value / 100.0 : value;  // a share is written in hundredths: "40 %" is 0.4
}

void ValueField::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && dragWhileTyping_) {
        // The field takes the focus by Tab only, so that a press elsewhere pulls it: here a press is for typing.
        clickedIn_ = !hasFocus();
        if (clickedIn_) setFocus(Qt::MouseFocusReason);
        if (const std::optional<double> number = typedNumber()) drag_ = Drag{.lastX = event->position().x(), .start = *number, .step = dragStep_ ? *dragStep_ : stepFor(unit_, *number)};
        QLineEdit::mousePressEvent(event);  // the cursor goes where it was clicked
        return;
    }
    if (event->button() == Qt::LeftButton && !hasFocus()) {
        if (number_) {
            drag_ = Drag{.lastX = event->position().x(), .start = *number_, .step = dragStep_ ? *dragStep_ : stepFor(unit_, *number_)};
            event->accept();
            return;
        }
        setFocus(Qt::MouseFocusReason);  // a formula is only typed
    }
    QLineEdit::mousePressEvent(event);
}

void ValueField::mouseMoveEvent(QMouseEvent* event) {
    if (!drag_ || !(event->buttons() & Qt::LeftButton)) {
        QLineEdit::mouseMoveEvent(event);
        return;
    }
    drag_->pulled += event->position().x() - drag_->lastX;
    drag_->lastX = event->position().x();
    // At the edge of the screens the pointer comes back in at the other, and the drag goes on.
    if (QScreen* on = screen()) {
        const QRect edges = on->virtualGeometry();
        const QPointF at = event->globalPosition();
        const bool inside = at.y() >= edges.top() && at.y() <= edges.bottom();
        std::optional<int> to;
        if (inside && at.x() >= edges.right() - 1 && at.x() <= edges.right()) to = edges.left() + 2;
        if (inside && at.x() <= edges.left() + 1 && at.x() >= edges.left()) to = edges.right() - 2;
        if (to) {
            QCursor::setPos(on, QPoint(*to, static_cast<int>(at.y())));
            drag_->lastX += *to - at.x();
        }
    }
    const double pulled = drag_->pulled;
    if (!drag_->moving && std::abs(pulled) <= dragSlack) return;
    const double step = drag_->step * (event->modifiers() & Qt::ShiftModifier ? 10.0 : event->modifiers() & Qt::AltModifier ? 0.1 : 1.0);
    const double grain = drag_->step * 0.1;  // values land on a tenth of a step, whatever the keys
    const double value = heldToLimits(std::round((drag_->start + std::round(pulled) * step) / grain) * grain, grain);
    const bool first = !drag_->moving;
    drag_->moving = true;
    if (!first && value == drag_->value) return;
    drag_->value = value;
    emit dragged(value, first ? twintailor::session::DragPhase::Begin : twintailor::session::DragPhase::Continue);
}

void ValueField::mouseReleaseEvent(QMouseEvent* event) {
    // A click into a field that is typed in while it can be pulled, from another: all of it is selected, as Tab
    // selects it, so that what is typed next takes its place. A click in the field with the focus puts the cursor.
    const bool into = std::exchange(clickedIn_, false) && dragWhileTyping_ && event->button() == Qt::LeftButton;
    if (!drag_) {
        QLineEdit::mouseReleaseEvent(event);
        if (into) selectNumber();
        return;
    }
    const Drag was = *drag_;
    drag_.reset();
    if (dragWhileTyping_) {
        if (was.moving) emit dragged(was.value, twintailor::session::DragPhase::End);
        else QLineEdit::mouseReleaseEvent(event);
        if (into && !was.moving) selectNumber();
        return;
    }
    if (was.moving) {
        emit dragged(was.value, twintailor::session::DragPhase::End);
    } else {
        // A click without a drag: type.
        setFocus(Qt::MouseFocusReason);
        selectNumber();
    }
}

// A double-click selects the number with its unit, not the one word under the pointer: the unit alone is
// never what is meant.
void ValueField::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QLineEdit::mouseDoubleClickEvent(event);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    selectNumber();
    event->accept();
}

// While typing, Enter takes what was typed and Escape puts back what was
// shown; both close the field, so the next press drags again. What was typed
// is reported once, as the field loses focus (editingFinished).
void ValueField::keyPressEvent(QKeyEvent* event) {
    if (hasFocus()) {
        switch (event->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            clearFocus();
            event->accept();
            return;
        case Qt::Key_Escape:
            setText(shown_);
            setModified(false);
            mark(*this, "refused", false);
            clearFocus();
            event->accept();
            return;
        default: break;
        }
    }
    QLineEdit::keyPressEvent(event);
}

// The menu a text field has, and above it, for a formula, what takes the formula out of the field.
void ValueField::contextMenuEvent(QContextMenuEvent* event) {
    QMenu* menu = createStandardContextMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (worked_) {
        auto* plain = new QAction("Formula to number", menu);
        plain->setObjectName("formulaToNumber");
        connect(plain, &QAction::triggered, this, [this, value = *worked_] {
            setText(shown_);  // nothing typed before is left to be taken as the field closes
            setModified(false);
            // Typed with all its digits, so that the shape stays as it is.
            emit typed(QString::number(unit_ == Unit::Fraction ? value * 100.0 : value, 'f', 10));
        });
        QAction* first = menu->actions().value(0);
        menu->insertAction(first, plain);
        menu->insertSeparator(first);
    }
    menu->popup(event->globalPos());
}

void ValueField::focusInEvent(QFocusEvent* event) {
    QLineEdit::focusInEvent(event);
    // Tab selects the number, as a click does: what is typed next takes its place, and its unit stays.
    if (event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason) selectNumber();
    showCursor();
}

void ValueField::focusOutEvent(QFocusEvent* event) {
    QLineEdit::focusOutEvent(event);
    showCursor();
}

bool ValueField::refused() const { return property("refused").toBool(); }

void ValueField::refuse(const QString& why) {
    mark(*this, "refused", true);
    setToolTip(why);
}

} // namespace twintailor::ui
