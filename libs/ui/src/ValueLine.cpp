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
double stepsToOne(double span,
                  const ValueField& field) {
    if (field.limits().whole) {
        return 1.0;
    }
    return std::max(1.0, std::pow(10.0, std::ceil(1.0 - std::log10(span) - 1e-9)));
}

}  // namespace

ValueLine::ValueLine(ValueField& field,
                     QWidget* parent)
    : QWidget(parent), m_field(field) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setVisible(false);
}

QSize ValueLine::sizeHint() const { return {60, 18}; }

void ValueLine::showValues(std::vector<Value> values) {
    std::ranges::stable_sort(values, {}, &Value::value);
    if (m_press) {
        // The dots stay under the pointer until it lets go, though every value is the same by now.
        if (m_press->moving && !values.empty()) {
            m_field.show(values.front().value);
        }
        m_press->after = std::move(values);
        return;
    }
    showNow(std::move(values));
}

void ValueLine::showNow(std::vector<Value> values) {
    if (values.empty()) {
        return;
    }
    const double low = values.front().value;
    const double high = values.back().value;
    if (low == high) {
        m_field.show(low);
    } else {
        m_field.showRange(low, high);
    }
    if (values != m_values) {
        m_values = std::move(values);
        update();
    }
    if (isHidden() == (low != high)) {
        setVisible(low != high);
    }
}

QPointF ValueLine::at(double value) const {
    const double low = m_values.front().value;
    const double high = m_values.back().value;
    return {margin + (width() - 2.0 * margin) * (value - low) / (high - low), height() / 2.0};
}

double ValueLine::valueAt(double x) const {
    const double low = m_values.front().value;
    const double high = m_values.back().value;
    const auto away = [&](const Value& each) { return std::abs(at(each.value).x() - x); };
    const Value& nearest = *std::ranges::min_element(m_values, {}, away);
    if (away(nearest) <= reach) {
        return nearest.value;
    }
    const double steps = stepsToOne(high - low, m_field);
    const double free = low + (high - low) * (x - margin) / std::max(1.0, width() - 2.0 * margin);
    return std::clamp(std::round(free * steps) / steps, low, high);
}

QString ValueLine::said(double value) const {
    QString number = QString::fromStdString(formatValue(value, m_field.unit()));
    QStringList names;
    for (const Value& each : m_values) {
        if (each.value == value) {
            names << each.of;
        }
    }
    if (names.isEmpty()) {
        return number;
    }
    const auto more = names.size() - namesSaid;
    if (more > 0) {
        names = names.first(namesSaid);
    }
    return number + ": " + names.join(", ") + (more > 0 ? QString(" and %1 more").arg(more) : QString());
}

void ValueLine::point(const QMouseEvent& event) {
    const double value = valueAt(event.position().x());
    if (m_pointed == value) {
        return;
    }
    m_pointed = value;
    QToolTip::showText(mapToGlobal(QPoint(static_cast<int>(at(value).x()), height() / 2)), said(value), this);
    update();
}

void ValueLine::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || m_values.empty()) {
        return;
    }
    m_field.putBack();
    m_press = Press{.x = event->position().x(), .after = m_values};
    point(*event);
}

void ValueLine::mouseMoveEvent(QMouseEvent* event) {
    if (m_values.empty()) {
        return;
    }
    const std::optional<double> before = m_pointed;
    point(*event);
    const std::optional<double> now = m_pointed;
    if (!m_press || !now || !(event->buttons() & Qt::LeftButton)) {
        return;
    }
    if (!m_press->moving) {
        if (std::abs(event->position().x() - m_press->x) <= dragSlack) {
            return;
        }
        m_press->moving = true;
        emit m_field.dragged(*now, session::DragPhase::Begin);
    } else if (now != before) {
        emit m_field.dragged(*now, session::DragPhase::Continue);
    }
}

void ValueLine::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !m_press) {
        return;
    }
    Press was = std::move(*m_press);
    m_press.reset();
    const std::optional<double> pointed = std::exchange(m_pointed, std::nullopt);
    if (!pointed) {
        return;
    }
    const double value = *pointed;
    QToolTip::hideText();
    showNow(std::move(was.after));
    if (was.moving) {
        emit m_field.dragged(value, session::DragPhase::End);
        // With all its digits: the panel that has this value keeps it as it is.
    } else {
        emit m_field.typed(QString::number(m_field.unit() == Unit::Fraction ? value * 100.0 : value, 'f', 10));
    }
}

void ValueLine::leaveEvent(QEvent* event) {
    QWidget::leaveEvent(event);
    if (m_press) {
        return;
    }
    m_pointed.reset();
    update();
}

void ValueLine::paintEvent(QPaintEvent*) {
    if (m_values.empty() || m_values.front().value == m_values.back().value) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(theme::switchedOff, 2.0));
    painter.drawLine(at(m_values.front().value), at(m_values.back().value));
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme::mixed);
    for (auto first = m_values.begin(); first != m_values.end();) {
        const auto next = std::ranges::find_if(first, m_values.end(), [&](const Value& each) { return each.value != first->value; });
        const double share = static_cast<double>(next - first) / static_cast<double>(m_values.size());
        const double radius = 3.5 + 2.5 * share;  // larger where more panels have the value
        painter.drawEllipse(at(first->value), radius, radius);
        first = next;
    }
    if (!m_pointed) {
        return;
    }
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(theme::text, 1.5));
    painter.drawEllipse(at(*m_pointed), 7.5, 7.5);
}

}  // namespace twintailor::ui
