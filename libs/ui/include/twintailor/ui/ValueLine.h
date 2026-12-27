#pragma once

#include <QWidget>
#include <optional>
#include <vector>

#include "twintailor/ui/ValueField.h"

namespace twintailor::ui {

class ValueLine : public QWidget {
    Q_OBJECT
public:
    struct Value {
        double value = 0.0;
        QString of;
        friend bool operator==(const Value&,
                               const Value&) = default;
    };
    ValueLine(ValueField& field,
              QWidget* parent);

    void showValues(std::vector<Value> values);
    QPointF at(double value) const;
    QString said(double value) const;
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    double valueAt(double x) const;
    void point(const QMouseEvent& event);
    void showNow(std::vector<Value> values);

    ValueField& m_field;
    std::vector<Value> m_values;  // from the smallest to the largest
    std::optional<double> m_pointed;
    struct Press {
        double x = 0.0;
        bool moving = false;
        std::vector<Value> after{};
    };
    std::optional<Press> m_press;
};

}  // namespace twintailor::ui
