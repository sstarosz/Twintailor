#include "twintailor/ui/ValueLine.h"

#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <utility>

#include "twintailor/core/Text.h"
#include "twintailor/session/Drafting.h"
#include "twintailor/ui/Theme.h"

namespace twintailor::ui {

namespace {

constexpr double margin = 9.0;
constexpr double reach = 7.0;  // how near a dot takes the pointer, in pixels
constexpr double dragSlack = 3.0;
constexpr int namesSaid = 3;

// Between the dots the line gives round numbers, at least ten of them unless they are whole. How many there are to
// one, and not how large each is: 14 / 10 is 1.4, and 14 * 0.1 is not.
double stepsToOne(double span, const ValueField& field) {
    if (field.limits().whole) return 1.0;
    return std::max(1.0, std::pow(10.0, std::ceil(1.0 - std::log10(span) - 1e-9)));
}

} // namespace

ValueLine::ValueLine(ValueField& field, QWidget* parent) : QWidget(parent), field_(field) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setVisible(false);
}

QSize ValueLine::sizeHint() const { return {60, 18}; }

void ValueLine::showValues(std::vector<Value> values) {
    std::ranges::stable_sort(values, {}, &Value::value);
    if (press_) {
        // The dots stay under the pointer until it lets go, though every value is the same by now.
        if (press_->moving && !values.empty()) field_.show(values.front().value);
        press_->after = std::move(values);
        return;
    }
    showNow(std::move(values));
}

void ValueLine::showNow(std::vector<Value> values) {
    if (values.empty()) return;
    const double low = values.front().value, high = values.back().value;
    if (low == high) field_.show(low);
    else field_.showRange(low, high);
    if (values != values_) {
        values_ = std::move(values);
        update();
    }
    if (isHidden() == (low != high)) setVisible(low != high);
}

QPointF ValueLine::at(double value) const {
    const double low = values_.front().value, high = values_.back().value;
    return {margin + (width() - 2.0 * margin) * (value - low) / (high - low), height() / 2.0};
}

double ValueLine::valueAt(double x) const {
    const double low = values_.front().value, high = values_.back().value;
    const auto away = [&](const Value& each) { return std::abs(at(each.value).x() - x); };
    const Value& nearest = *std::ranges::min_element(values_, {}, away);
    if (away(nearest) <= reach) return nearest.value;
    const double steps = stepsToOne(high - low, field_);
    const double free = low + (high - low) * (x - margin) / std::max(1.0, width() - 2.0 * margin);
    return std::clamp(std::round(free * steps) / steps, low, high);
}

QString ValueLine::said(double value) const {
    const QString number = QString::fromStdString(formatValue(value, field_.unit()));
    QStringList names;
    for (const Value& each : values_)
        if (each.value == value) names << each.of;
    if (names.isEmpty()) return number;
    const auto more = names.size() - namesSaid;
    if (more > 0) names = names.first(namesSaid);
    return number + ": " + names.join(", ") + (more > 0 ? QString(" and %1 more").arg(more) : QString());
}

void ValueLine::point(const QMouseEvent& event) {
    const double value = valueAt(event.position().x());
    if (pointed_ == value) return;
    pointed_ = value;
    QToolTip::showText(mapToGlobal(QPoint(static_cast<int>(at(value).x()), height() / 2)), said(value), this);
    update();
}

void ValueLine::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || values_.empty()) return;
    field_.putBack();
    press_ = Press{.x = event->position().x(), .after = values_};
    point(*event);
}

void ValueLine::mouseMoveEvent(QMouseEvent* event) {
    if (values_.empty()) return;
    const std::optional<double> before = pointed_;
    point(*event);
    if (!press_ || !(event->buttons() & Qt::LeftButton)) return;
    if (!press_->moving) {
        if (std::abs(event->position().x() - press_->x) <= dragSlack) return;
        press_->moving = true;
        emit field_.dragged(*pointed_, session::DragPhase::Begin);
    } else if (pointed_ != before) {
        emit field_.dragged(*pointed_, session::DragPhase::Continue);
    }
}

void ValueLine::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !press_) return;
    Press was = std::move(*press_);
    press_.reset();
    const double value = *std::exchange(pointed_, std::nullopt);
    QToolTip::hideText();
    showNow(std::move(was.after));
    if (was.moving) emit field_.dragged(value, session::DragPhase::End);
    // With all its digits: the panel that has this value keeps it as it is.
    else emit field_.typed(QString::number(field_.unit() == Unit::Fraction ? value * 100.0 : value, 'f', 10));
}

void ValueLine::leaveEvent(QEvent* event) {
    QWidget::leaveEvent(event);
    if (press_) return;
    pointed_.reset();
    update();
}

void ValueLine::paintEvent(QPaintEvent*) {
    if (values_.empty() || values_.front().value == values_.back().value) return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::switchedOff, 2.0));
    painter.drawLine(at(values_.front().value), at(values_.back().value));
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme::mixed);
    for (auto first = values_.begin(); first != values_.end();) {
        const auto next = std::ranges::find_if(first, values_.end(), [&](const Value& each) { return each.value != first->value; });
        const double share = static_cast<double>(next - first) / static_cast<double>(values_.size());
        const double radius = 3.5 + 2.5 * share;  // larger where more panels have the value
        painter.drawEllipse(at(first->value), radius, radius);
        first = next;
    }
    if (!pointed_) return;
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(theme::text, 1.5));
    painter.drawEllipse(at(*pointed_), 7.5, 7.5);
}

} // namespace twintailor::ui
