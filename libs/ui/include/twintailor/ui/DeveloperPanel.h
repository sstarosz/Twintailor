#pragma once
// What is slow, for whoever makes the program faster (View > Developer, a dock
// along the bottom of the window, laid out across it): the frames of the two views and the work in a frame, then the cloth's steps of
// the last five seconds as bars, each split into the parts it is worked out
// in, and a table of each part's mean, the time one step in twenty is slower
// than and its share of a step. A bar under the pointer gives that step's
// parts. Copy as text puts all of it on the clipboard, to paste into a report.
// It only shows what session::FrameTimes keeps.
// Below the table, what to colour the cloth by in 3D (sim::Watched) is chosen,
// and reported; its scale is shown beside it, from cool to hot.
//
//   developer->showTimes(frameTimes, cloth);  // a few times a second, while it is shown
//   developer->showScale(news.watching, sim::topOf(news.watching, news.watched));
//   connect(developer, &DeveloperPanel::watchChosen, ...);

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
