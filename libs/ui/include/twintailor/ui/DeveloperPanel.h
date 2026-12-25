#pragma once

#include <QWidget>
#include <array>
#include <optional>
#include <string>

#include "twintailor/session/FrameTimes.h"

class QComboBox;
class QLabel;

namespace twintailor::ui {

class StepChart;

class DeveloperPanel : public QWidget {
    Q_OBJECT
public:
    explicit DeveloperPanel(QWidget* parent = nullptr);

    // `cloth` as FrameTimes::text takes it: empty when there is no cloth.
    void showTimes(const session::FrameTimes& times, const std::optional<session::FrameTimes::Cloth>& cloth);
    // What the cloth is coloured by now, and what its hottest colour stands for.
    void showScale(sim::Watched watching, double top);
    sim::Watched chosenWatch() const;  // what is chosen to colour the cloth by

signals:
    void watchChosen(sim::Watched what);
    void resetAsked();  // Reset: the times kept so far are to be forgotten

private:
    QComboBox* watch_;
    QLabel* scale_;
    QLabel* frames_;
    StepChart* chart_;
    struct Row {
        QWidget* name;  // with its colour
        QLabel* mean;
        QLabel* slowest;
        QLabel* share;
    };
    std::array<Row, sim::stepParts> rows_{};
    std::array<Row, sim::stepGroups.size()> groups_{};  // each of sim::stepGroups, its parts together, above them
    Row whole_{};
    QLabel* latest_;
    std::string report_;  // what Copy as text copies
};

} // namespace twintailor::ui
