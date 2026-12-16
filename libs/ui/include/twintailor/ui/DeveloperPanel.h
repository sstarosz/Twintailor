#pragma once
// What is slow, for whoever makes the program faster (View > Developer, a dock
// along the bottom of the window, laid out across it): the frames of the two views and the work in a frame, then the cloth's steps of
// the last five seconds as bars, each split into the parts it is worked out
// in, and a table of each part's mean, the time one step in twenty is slower
// than and its share of a step. A bar under the pointer gives that step's
// parts. Copy as text puts all of it on the clipboard, to paste into a report.
// It only shows what session::FrameTimes keeps.
//
//   developer->showTimes(frameTimes, cloth);  // a few times a second, while it is shown

#include <QWidget>
#include <array>
#include <optional>
#include <string>

#include "twintailor/session/FrameTimes.h"

class QLabel;

namespace twintailor::ui {

class StepChart;

class DeveloperPanel : public QWidget {
public:
    explicit DeveloperPanel(QWidget* parent = nullptr);

    // `cloth` as FrameTimes::text takes it: empty when there is no cloth.
    void showTimes(const session::FrameTimes& times, const std::optional<session::FrameTimes::Cloth>& cloth);

private:
    QLabel* frames_;
    StepChart* chart_;
    struct Row {
        QLabel* mean;
        QLabel* slowest;
        QLabel* share;
    };
    std::array<Row, sim::stepParts> rows_{};
    Row whole_{};
    QLabel* latest_;
    std::string report_;  // what Copy as text copies
};

} // namespace twintailor::ui
