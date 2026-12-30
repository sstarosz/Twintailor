#pragma once

#include <QWidget>
#include <array>
#include <optional>
#include <string>

#include "twintailor/render/SceneOf.h"
#include "twintailor/session/FrameTimes.h"

class QComboBox;
class QLabel;
class QSlider;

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
    void showScale(render::ClothColouring colouring,
                   double top);
    render::ClothColouring chosenColouring() const;
    // How many steps' cloth is kept to look back at, and how many steps before the latest is looked at now.
    void showPast(std::size_t kept,
                  std::size_t lookingBack);

signals:
    void colouringChosen(render::ClothColouring colouring);
    // One step (0 s: a single step) or One second: the cloth goes that long of its time on and stands.
    void stepsAsked(double seconds);
    void lookBackAsked(std::size_t steps);  // the slider: the cloth as it was so many steps before the latest
    void resetAsked();                      // Reset: the times kept so far are to be forgotten

private:
    QComboBox* m_watch;
    QLabel* m_scale;
    QLabel* m_scaleLow;
    QLabel* m_scaleStrip;
    QLabel* m_frames;
    StepChart* m_chart;
    QSlider* m_past;
    struct Row {
        QWidget* name;  // with its colour
        QLabel* mean;
        QLabel* slowest;
        QLabel* share;
    };
    std::array<Row, cloth::stepParts> m_rows{};
    Row m_whole{};
    QLabel* m_latest;
    std::string m_report;  // what Copy as text copies
};

}  // namespace twintailor::ui
