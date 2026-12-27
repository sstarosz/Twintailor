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
    void showTimes(const session::FrameTimes& times,
                   const std::optional<session::FrameTimes::Cloth>& cloth);
    // What the cloth is coloured by now, and what its hottest colour stands for.
    void showScale(sim::Watched watching,
                   double top);
    sim::Watched chosenWatch() const;  // what is chosen to colour the cloth by

signals:
    void watchChosen(sim::Watched what);
    void resetAsked();  // Reset: the times kept so far are to be forgotten

private:
    QComboBox* m_watch;
    QLabel* m_scale;
    QLabel* m_frames;
    StepChart* m_chart;
    struct Row {
        QWidget* name;  // with its colour
        QLabel* mean;
        QLabel* slowest;
        QLabel* share;
    };
    std::array<Row, sim::stepParts> m_rows{};
    std::array<Row, sim::stepGroups.size()> m_groups{};  // each of sim::stepGroups, its parts together, above them
    Row m_whole{};
    QLabel* m_latest;
    std::string m_report;  // what Copy as text copies
};

}  // namespace twintailor::ui
