#include "twintailor/ui/ValueField.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QCursor>
#include <QMenu>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScreen>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QToolTip>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>

#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Expr.h"
#include "twintailor/core/Text.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

namespace {

// Restyling is not free and show() runs on every change of the document, so
// a mark that is already right is left alone. An unset mark styles as false.
void mark(QLineEdit& field,
          const char* property,
          bool on) {
    if (field.property(property).toBool() == on) {
        return;
    }
    field.setProperty(property, on);
    field.style()->unpolish(&field);
    field.style()->polish(&field);
}

// How far the mouse moves before a press is a drag, in pixels.
constexpr double dragSlack = 3.0;

// Change per pixel of a drag: small numbers move in finer steps.
double stepFor(Unit unit,
               double value) {
    if (unit == Unit::Fraction) {
        return 0.001;
    }
    if (unit == Unit::Angle) {
        return 0.2;
    }
    return std::abs(value) < 5.0 ? 0.01 : 0.1;
}

// The room at the field's right end for its unit, and between the unit and the text.
constexpr int unitGap = 6;

}  // namespace

QString fieldText(double value,
                  Unit unit) {
    return QString::fromStdString(formatNumber(value, unit));
}

QString fieldText(const Expr& value,
                  Unit unit,
                  const Document& doc) {
    const std::optional<double> number = asNumber(value);
    return number ? fieldText(*number, unit) : QString::fromStdString("= " + formatExpr(value, doc));
}

// A dragged number goes no further than the field's limits: to a limit it may be, or a grain short of one it may
// not be. A count is the nearest whole number inside them.
double ValueField::heldToLimits(double value,
                                double grain) const {
    if (std::isfinite(m_limits.low)) {
        value = std::max(value, m_limits.lowIncluded ? m_limits.low : m_limits.low + grain);
    }
    if (std::isfinite(m_limits.high)) {
        value = std::min(value, m_limits.highIncluded ? m_limits.high : m_limits.high - grain);
    }
    if (m_limits.whole) {
        const double least = m_limits.lowIncluded ? std::ceil(m_limits.low) : std::floor(m_limits.low) + 1.0;
        const double most = m_limits.highIncluded ? std::floor(m_limits.high) : std::ceil(m_limits.high) - 1.0;
        value = std::clamp(std::round(value), least, most);
    }
    return value;
}

ValueField::ValueField(Unit unit,
                       QWidget* parent)
    : QLineEdit(parent), m_unit(unit) {
    // A click must not give focus by itself: Qt gives it before the press
    // reaches the field, and a focused field types instead of dragging. The
    // field takes focus itself, on a click without a drag or on a formula.
    setFocusPolicy(Qt::TabFocus);
    keepRoomForUnit();
    connect(this, &QLineEdit::editingFinished, this, [this] {
        if (text() == m_shown) {
            mark(*this, "refused", false);  // what is shown, typed over something refused
        } else {
            emit typed(text());
        }
    });
}

QSize ValueField::sizeHint() const {
    // As QLineEdit works out its own hint, with room for a number in place of its 17 'x'.
    ensurePolished();
    const QMargins text = textMargins();
    const QMargins contents = contentsMargins();
    const int room =
        fontMetrics().horizontalAdvance(QStringLiteral("-000.00")) + 4 + text.left() + text.right() + contents.left() + contents.right();
    QStyleOptionFrame option;
    initStyleOption(&option);
    QSize hint = QLineEdit::sizeHint();
    hint.setWidth(style()->sizeFromContents(QStyle::CT_LineEdit, &option, QSize(room, hint.height()), this).width());
    return hint;
}

void ValueField::show(const Expr& value,
                      const Document& doc,
                      const Result& shapes) {
    if (hasFocus() && isModified()) {
        return;  // the user is typing
    }
    m_numberOnly = false;
    const std::optional<double> number = asNumber(value);
    const std::optional<double> worked = number ? std::nullopt : valueOf(value, shapes);
    const QString text = fieldText(value, m_unit, doc);
    m_parameters.clear();
    for (const Param parameter : doc.parameters()) {
        if (doc.get(parameter).unit == m_unit) {
            m_parameters << QString::fromStdString(doc.get(parameter).name);
        }
    }
    const std::optional<Param> alone = asParameter(value);
    m_parameter = alone && doc.contains(*alone) ? QString::fromStdString(doc.get(*alone).name) : QString();
    // The formula whole, which a narrow field may cut, and what it comes to; and what a number typed changes,
    // when that is the parameter itself.
    QString tip;
    if (!number) {
        tip = text + (worked ? " (" + QString::fromStdString(formatValue(*worked, m_unit)) + ")" : QString());
    }
    if (!m_parameter.isEmpty()) {
        tip += "\nA number typed here changes " + m_parameter + ".";
    }
    showText(text, number, worked, tip);
    mark(*this, "formula", !number.has_value());
    mark(*this, "mixed", false);
}

void ValueField::show(double value) {
    if (hasFocus() && isModified()) {
        return;  // the user is typing
    }
    m_numberOnly = true;
    m_parameters.clear();
    m_parameter.clear();
    showText(fieldText(value, m_unit), value, std::nullopt, QString());
    mark(*this, "formula", false);
    mark(*this, "mixed", false);
}

void ValueField::showRange(double low,
                           double high) {
    if (hasFocus() && isModified()) {
        return;  // the user is typing
    }
    m_numberOnly = true;
    m_parameters.clear();
    m_parameter.clear();
    showText(fieldText(low, m_unit) + " to " + fieldText(high, m_unit), std::nullopt, std::nullopt, QString());
    mark(*this, "formula", false);
    mark(*this, "mixed", true);
}

void ValueField::showText(const QString& text,
                          std::optional<double> number,
                          std::optional<double> worked,
                          const QString& tip) {
    m_number = number;
    m_worked = worked;
    m_shown = text;
    // What is already shown is left alone: setting it again paints the field again.
    if (toolTip() != tip) {
        setToolTip(tip);
    }
    if (this->text() != m_shown) {
        setText(m_shown);
    }
    setModified(false);
    keepRoomForUnit();  // what a formula comes to may be wider than the unit
    mark(*this, "refused", false);
    showCursor();
}

// A number not being typed in shows that it can be dragged sideways.
void ValueField::showCursor() {
    // While the number is pulled the pointer stays hidden, whatever the number is set to meanwhile.
    if (m_drag && m_drag->heldAt) {
        setCursor(Qt::BlankCursor);
    } else {
        setCursor(m_number && !hasFocus() ? Qt::SizeHorCursor : Qt::IBeamCursor);
    }
}

// The field's unit as it is written beside the number: "cm", "°", "%"; nothing for a plain number.
QString ValueField::unitWord() const { return QString::fromStdString(std::string(unitSymbol(m_unit))); }

// What stands, quiet, right after the text: what a formula comes to, "= shoulder_drop (12 cm)", while it is
// shown and not typed over; else the unit of a number, "58 cm".
QString ValueField::beside() const {
    if (m_worked && text() == m_shown) {
        return "(" + QString::fromStdString(formatValue(*m_worked, m_unit)) + ")";
    }
    return showsUnit() ? unitWord() : QString();
}

// The text never runs under the unit and the note, which stand at the field's right end when it is full.
void ValueField::keepRoomForUnit() {
    const int space = fontMetrics().horizontalAdvance(' ');
    const int besideWidth = std::max(fontMetrics().horizontalAdvance(unitWord()), fontMetrics().horizontalAdvance(beside()));
    const int unit = besideWidth == 0 ? 0 : space + besideWidth;
    const int note = m_note.isEmpty() ? 0 : space + fontMetrics().horizontalAdvance(m_note);
    const int room = unit + note == 0 ? 0 : unit + note + unitGap;  // the edge's gap is the frame's
    if (textMargins().right() != room) {
        setTextMargins(0, 0, room, 0);
    }
}

bool ValueField::event(QEvent* event) {
    if (event->type() == QEvent::ToolTip) {
        const QString whole = text();
        const int room = contentsRect().width() - textMargins().left() - textMargins().right() - 4;  // QLineEdit's own margin
        if (fontMetrics().horizontalAdvance(whole) > room && !toolTip().startsWith(whole)) {
            const auto* help = static_cast<QHelpEvent*>(event);
            QToolTip::showText(help->globalPos(), toolTip().isEmpty() ? whole : whole + "\n" + toolTip(), this);
            return true;
        }
    }
    return QLineEdit::event(event);
}

void ValueField::changeEvent(QEvent* event) {
    QLineEdit::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        keepRoomForUnit();
    }
}

// The unit is shown beside the text, where it cannot be typed over, unless the text says its own unit ("4 mm") or
// is a formula for a share, which is worked out as a fraction and not in per cent.
bool ValueField::showsUnit() const {
    static const QRegularExpression ownUnit(QString::fromUtf8(R"(([\d\s](cm|mm|deg)|°|%)$)"));
    const QString typed = text().trimmed();
    if (unitWord().isEmpty() || ownUnit.match(typed).hasMatch()) {
        return false;
    }
    return m_unit != Unit::Fraction || typed.isEmpty() || typedNumber().has_value();
}

// How many letters of the text are the number, before its unit; none when the text is not a plain number.
int ValueField::numberLength() const {
    if (!typedNumber()) {
        return 0;
    }
    const QString typed = text();
    int length = 0;
    while (length < typed.size() &&
           (typed[length].isSpace() || typed[length].isDigit() || typed[length] == '.' || typed[length] == '-' || typed[length] == '+')) {
        ++length;
    }
    while (length > 0 && typed[length - 1].isSpace()) {
        --length;
    }
    return length;
}

void ValueField::selectNumber() {
    if (const int length = numberLength(); length > 0) {
        setSelection(0, length);
    } else {
        selectAll();
    }
}

void ValueField::paintEvent(QPaintEvent* event) {
    QLineEdit::paintEvent(event);
    const QString quiet = beside();
    if (quiet.isEmpty() && m_note.isEmpty()) {
        return;
    }
    // Right after the number, as it is read: "58 cm". A text too long for the field runs to the room kept at
    // its right end (keepRoomForUnit), and the unit stands there.
    QStyleOptionFrame option;
    initStyleOption(&option);
    const QRect text = style()->subElementRect(QStyle::SE_LineEditContents, &option, this).marginsRemoved(textMargins());
    constexpr int lineEditMargin = 2;  // QLineEdit's own, between its contents' edge and the text
    const int end = std::min(text.left() + lineEditMargin + fontMetrics().horizontalAdvance(displayText()), text.right());
    QPainter painter(this);
    painter.setPen(theme::quiet);
    const int space = fontMetrics().horizontalAdvance(' ');
    int at = end;
    if (!quiet.isEmpty()) {
        at += m_unit == Unit::Angle && !m_worked ? 0 : space;  // "30°", but "58 cm" and "= turn (30°)"
        painter.drawText(QRect(at, 0, width(), height()), Qt::AlignLeft | Qt::AlignVCenter, quiet);
        at += fontMetrics().horizontalAdvance(quiet);
    }
    if (!m_note.isEmpty()) {
        painter.drawText(QRect(at + space, 0, width(), height()), Qt::AlignLeft | Qt::AlignVCenter, m_note);
    }
}

void ValueField::setNote(const QString& note) {
    if (note == m_note) {
        return;
    }
    m_note = note;
    keepRoomForUnit();
    updateGeometry();
    update();
}

// The value of the number that is typed in the field now: a plain number, alone or with the field's own unit. A
// formula, or a number in another unit, is not one to drag.
std::optional<double> ValueField::typedNumber() const {
    const std::string typed = text().trimmed().toStdString();
    if (typed.starts_with("+-")) {
        return std::nullopt;
    }
    // An optional sign, digits and a decimal point, as a person writes a number. from_chars reads the
    // point as the decimal sign whatever the system's language is, and takes no "+"; "fixed" leaves an
    // exponent unread, and "inf" and "nan", which it reads, are no numbers to drag.
    const char* const first = typed.data() + (typed.starts_with('+') ? 1 : 0);
    const char* const end = typed.data() + typed.size();
    double value = 0.0;
    const auto [stopped, error] = std::from_chars(first, end, value, std::chars_format::fixed);
    if (error != std::errc{} || !std::isfinite(value)) {
        return std::nullopt;
    }
    const std::string after = QString::fromStdString(std::string(stopped, end)).trimmed().toStdString();
    if (!after.empty() && after != unitWord().trimmed().toStdString()) {
        return std::nullopt;
    }
    return m_unit == Unit::Fraction ? value / 100.0 : value;  // a share is written in hundredths: "40 %" is 0.4
}

void ValueField::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_dragWhileTyping) {
        // The field takes the focus by Tab only, so that a press elsewhere pulls it. Whether this press is a
        // pull or a click for typing is known when the mouse moves or the button comes up.
        m_clickedIn = !hasFocus();
        if (const std::optional<double> number = typedNumber()) {
            m_drag = Drag{.lastX = event->position().x(),
                          .start = *number,
                          .step = m_dragStep ? *m_dragStep : stepFor(m_unit, *number),
                          .pressedAt = event->position()};
            event->accept();
            return;
        }
        if (m_clickedIn) {
            setFocus(Qt::MouseFocusReason);
        }
        QLineEdit::mousePressEvent(event);  // a formula is only typed
        return;
    }
    if (event->button() == Qt::LeftButton && !hasFocus()) {
        if (m_number) {
            m_drag = Drag{.lastX = event->position().x(),
                          .start = *m_number,
                          .step = m_dragStep ? *m_dragStep : stepFor(m_unit, *m_number),
                          .pressedAt = event->position()};
            event->accept();
            return;
        }
        setFocus(Qt::MouseFocusReason);  // a formula is only typed
    }
    QLineEdit::mousePressEvent(event);
}

void ValueField::mouseMoveEvent(QMouseEvent* event) {
    if (!m_drag || !(event->buttons() & Qt::LeftButton)) {
        QLineEdit::mouseMoveEvent(event);
        return;
    }
    Drag& drag = *m_drag;
    if (drag.heldAt) {
        // The pointer is put back where it is held after each move: what it moved since is the mouse's way.
        // The move that putting it back makes is no way at all.
        drag.pulled += event->globalPosition().x() - drag.heldAt->x();
        if (event->globalPosition().toPoint() != *drag.heldAt) {
            QCursor::setPos(screen(), *drag.heldAt);
        }
    } else {
        drag.pulled += event->position().x() - drag.lastX;
        drag.lastX = event->position().x();
    }
    if (!drag.moving && std::abs(drag.pulled) <= dragSlack) {
        return;
    }
    const double step = drag.step * (event->modifiers() & Qt::ShiftModifier ? 10.0 : event->modifiers() & Qt::AltModifier ? 0.1 : 1.0);
    const double grain = drag.step * 0.1;  // values land on a tenth of a step, whatever the keys
    const double free = std::round((drag.start + std::round(drag.pulled) * step) / grain) * grain;
    const double value = heldToLimits(free, grain);
    // Pulled past a limit, the way back starts at the limit: the mouse moved beyond it does not count.
    if (free < m_limits.low || free > m_limits.high) {
        drag.pulled = (value - drag.start) / step;
    }
    const bool first = !drag.moving;
    drag.moving = true;
    if (first) {
        // From here the mouse moves the number, not the pointer: hidden and held, it meets no edge.
        drag.heldAt = event->globalPosition().toPoint();
        drag.shownBefore = cursor().shape();
        QCursor::setPos(screen(), *drag.heldAt);
        setCursor(Qt::BlankCursor);
    }
    if (!first && value == drag.value) {
        return;
    }
    drag.value = value;
    emit dragged(value, first ? twintailor::session::DragPhase::Begin : twintailor::session::DragPhase::Continue);
    // The field's owner refuses what it cannot take while the signal is answered: the pull stops at the last
    // value taken, and the way beyond it does not count.
    if (!m_drag || !m_drag->refusedNow) {
        if (m_drag) {
            m_drag->taken = value;
        }
        return;
    }
    Drag& refused = *m_drag;
    refused.refusedNow = false;
    refused.pulled = (refused.taken - refused.start) / step;
    refused.value = refused.taken;
    emit dragged(refused.taken, twintailor::session::DragPhase::Continue);
}

void ValueField::mouseReleaseEvent(QMouseEvent* event) {
    // A click into a field that is typed in while it can be pulled, from another: all of it is selected, as Tab
    // selects it, so that what is typed next takes its place. A click in the field with the focus puts the cursor.
    const bool into = std::exchange(m_clickedIn, false) && m_dragWhileTyping && event->button() == Qt::LeftButton;
    if (!m_drag) {
        QLineEdit::mouseReleaseEvent(event);
        if (into) {
            selectNumber();
        }
        return;
    }
    const Drag was = *m_drag;
    m_drag.reset();
    if (was.heldAt) {
        QCursor::setPos(screen(), *was.heldAt);
        setCursor(was.shownBefore);
    }
    if (was.moving) {
        emit dragged(was.value, twintailor::session::DragPhase::End);
        return;
    }
    // A click without a pull: type.
    setFocus(Qt::MouseFocusReason);
    if (m_dragWhileTyping && !into) {
        setCursorPosition(cursorPositionAt(was.pressedAt.toPoint()));
    } else {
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
            putBack();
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
    if (m_worked) {
        auto* plain = new QAction("Formula to number", menu);
        plain->setObjectName("formulaToNumber");
        connect(plain, &QAction::triggered, this, [this, value = *m_worked] {
            setText(m_shown);  // nothing typed before is left to be taken as the field closes
            setModified(false);
            // Typed with all its digits, so that the shape stays as it is.
            emit typed(QString::number(m_unit == Unit::Fraction ? value * 100.0 : value, 'f', 10));
        });
        QAction* first = menu->actions().value(0);
        menu->insertAction(first, plain);
        menu->insertSeparator(first);
    }
    // Another parameter in its place: its name is typed, as if it were typed by hand.
    if (!m_numberOnly && !m_parameters.isEmpty()) {
        auto* choose = new QMenu(m_parameter.isEmpty() ? "Use a parameter" : "Use another parameter", menu);
        choose->setObjectName("useParameter");
        for (const QString& name : m_parameters) {
            if (name == m_parameter) {
                continue;
            }
            const QAction* use = choose->addAction(name);
            connect(use, &QAction::triggered, this, [this, name] {
                setText(m_shown);
                setModified(false);
                emit typed("= " + name);
            });
        }
        if (!choose->isEmpty()) {
            QAction* first = menu->actions().value(0);
            menu->insertMenu(first, choose);
            if (!m_worked) {
                menu->insertSeparator(first);
            }
        }
    }
    menu->popup(event->globalPos());
}

void ValueField::focusInEvent(QFocusEvent* event) {
    QLineEdit::focusInEvent(event);
    // Tab selects the number, as a click does: what is typed next takes its place, and its unit stays.
    if (event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason) {
        selectNumber();
    }
    showCursor();
}

void ValueField::focusOutEvent(QFocusEvent* event) {
    QLineEdit::focusOutEvent(event);
    showCursor();
}

void ValueField::putBack() {
    setText(m_shown);
    setModified(false);
    mark(*this, "refused", false);
    clearFocus();
}

bool ValueField::refused() const { return property("refused").toBool(); }

void ValueField::refuse(const QString& why) {
    if (m_drag && m_drag->moving) {
        m_drag->refusedNow = true;
    }
    mark(*this, "refused", true);
    setToolTip(why);
}

void refuseWhatIsPulled(QWidget& card,
                        const QString& why) {
    if (why.isEmpty()) {
        return;
    }
    for (ValueField* field : card.findChildren<ValueField*>()) {
        if (field->m_drag && field->m_drag->moving) {
            field->refuse(why);
        }
    }
}

}  // namespace twintailor::ui
