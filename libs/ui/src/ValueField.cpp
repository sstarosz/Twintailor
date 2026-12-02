#include "twintailor/ui/ValueField.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QStyle>
#include <charconv>
#include <cmath>
#include <string>

#include "twintailor/core/Text.h"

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
    return std::abs(value) < 5.0 ? 0.01 : 0.1;
}

} // namespace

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
    setReadOnly(false);
    const std::optional<double> number = asNumber(value);
    const bool formula = !number.has_value();
    number_ = number;
    QString tip;
    if (formula) {
        shown_ = QString::fromStdString("= " + formatExpr(value, doc));
        const std::optional<double> worked = valueOf(value, shapes);
        if (worked) tip = QString::fromStdString(formatValue(*worked, unit_));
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

void ValueField::showMeasured(std::optional<double> length, std::size_t edges) {
    number_.reset();
    shown_ = length ? QString::fromStdString(formatValue(*length, Unit::Length)) : QString("no length");
    const QString tip = QString("The total length of %1 edge%2: it follows them. Remove this parameter to stop measuring.").arg(edges).arg(edges == 1 ? "" : "s");
    if (toolTip() != tip) setToolTip(tip);
    if (text() != shown_) setText(shown_);
    setModified(false);
    setReadOnly(true);
    mark(*this, "formula", false);
    mark(*this, "refused", false);
    showCursor();
}

// A number not being typed in shows that it can be dragged sideways.
void ValueField::showCursor() { setCursor(number_ && !hasFocus() ? Qt::SizeHorCursor : Qt::IBeamCursor); }

// The number that is typed in the field now: a plain number, alone or with the field's own unit. A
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
    const std::string unit = formatValue(1.0, unit_);  // "1 cm": what follows the number
    const std::string own = unit.substr(unit.contains(' ') ? unit.find(' ') + 1 : unit.size());
    if (!after.empty() && after != own) return std::nullopt;
    return value;
}

void ValueField::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && dragWhileTyping_) {
        if (const std::optional<double> number = typedNumber()) drag_ = Drag{event->position().x(), *number, dragStep_ ? *dragStep_ : stepFor(unit_, *number)};
        QLineEdit::mousePressEvent(event);  // the cursor goes where it was clicked
        return;
    }
    if (event->button() == Qt::LeftButton && !hasFocus()) {
        if (number_) {
            drag_ = Drag{event->position().x(), *number_, dragStep_ ? *dragStep_ : stepFor(unit_, *number_)};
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
    const double pulled = event->position().x() - drag_->pressedX;  // right is more
    if (!drag_->moving && std::abs(pulled) <= dragSlack) return;
    const double step = drag_->step * (event->modifiers() & Qt::ShiftModifier ? 10.0 : event->modifiers() & Qt::AltModifier ? 0.1 : 1.0);
    const double grain = drag_->step * 0.1;  // values land on a tenth of a step, whatever the keys
    const double value = std::round((drag_->start + std::round(pulled) * step) / grain) * grain;
    const bool first = !drag_->moving;
    drag_->moving = true;
    if (!first && value == drag_->value) return;
    drag_->value = value;
    emit dragged(value, first ? twintailor::session::DragPhase::Begin : twintailor::session::DragPhase::Continue);
}

void ValueField::mouseReleaseEvent(QMouseEvent* event) {
    if (!drag_) {
        QLineEdit::mouseReleaseEvent(event);
        return;
    }
    const Drag was = *drag_;
    drag_.reset();
    if (dragWhileTyping_) {
        if (was.moving) emit dragged(was.value, twintailor::session::DragPhase::End);
        else QLineEdit::mouseReleaseEvent(event);
        return;
    }
    if (was.moving) {
        emit dragged(was.value, twintailor::session::DragPhase::End);
    } else {
        // A click without a drag: type.
        setFocus(Qt::MouseFocusReason);
        selectAll();
    }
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

void ValueField::focusInEvent(QFocusEvent* event) {
    QLineEdit::focusInEvent(event);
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
