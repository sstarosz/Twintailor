#pragma once
// How long the window's frames take, as they are in the real window and on
// the owner's screen (View > Developer): how far apart the pictures each view
// shows are, how long the work in a frame takes, and how long each part of the
// cloth's steps took. The last `kept` of each kind of frame are kept, and the
// last `keptSteps` steps, and give their mean and the time that one in twenty
// is slower than, as the benchmarks judge a drag (tests/benchmarks/Perf.h).
// The window measures; this only keeps the count, and says how often the
// window should tick on its screen.
//
//   times.shown(FrameTimes::View::Table, clock.nsecsElapsed() / 1e6);
//   times.took(FrameTimes::Work::Tick, milliseconds);
//   times.stepped(news.steps, news.step, news.cloth);
//   times.forget();  // to time a new case from nothing
//   label->setText(QString::fromStdString(times.text(cloth)));
//   timer->setInterval(FrameTimes::tickMilliseconds(screen->refreshRate()));

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "twintailor/sim/Cloth.h"

namespace twintailor::session {

class FrameTimes {
public:
    enum class View : std::uint8_t { Space, Table };
    enum class Work : std::uint8_t {
        Change,        // a change of the document, shown again in every dock
        Tick,          // the window's frame: the session catches up, the views are told
        TablePainting, // the table paints itself
        SpaceDrawing,  // the 3D view draws its picture
    };

    // How many of each are kept.
    static constexpr std::size_t kept = 60;
    // How many of the cloth's steps are kept: five seconds of them at 60 a second.
    static constexpr std::size_t keptSteps = 300;
    // Pictures further apart than this are not frames of one motion: the view
    // had nothing new to show in between.
    static constexpr double pause = 250.0;

    // How often the window ticks on a screen that shows `hertz` pictures a
    // second: once a refresh, so that a panel carried in 3D or the cloth's new
    // state is shown at the screen's next picture, not a fixed 16 ms tick's
    // (on a 240 Hz screen that showed one picture in four). Whole milliseconds,
    // rounded down so that every refresh has a tick; 2 to 16 ms. A screen that
    // gives no rate is taken as 60 Hz.
    static int tickMilliseconds(double hertz);

    // A view showed a new picture at `atMilliseconds`, on any steady clock.
    void shown(View view, double atMilliseconds);
    void took(Work work, double milliseconds);

    struct Times {
        double mean = 0.0;
        double slowest = 0.0;   // one in twenty is slower than this
        std::size_t count = 0;  // how many are kept, up to `kept`
    };
    Times of(View view) const;
    Times of(Work work) const;

    // The cloth has taken `count` steps (ClothNews::steps), the latest of which took `step`, of the cloth
    // numbered `cloth` (ClothNews::cloth). A count already told of is passed by: the window looks at the
    // news more often than the cloth steps. A count of 0 is news before any step, and is passed by too.
    void stepped(std::uint64_t count, const sim::StepTimes& step, std::uint64_t cloth);
    Times of(sim::StepPart part) const;
    Times of(const sim::StepGroup& group) const;  // all its parts together
    Times ofSteps() const;   // whole steps
    // The kept steps, oldest first.
    std::vector<sim::StepTimes> steps() const;
    // Where in steps() a cloth starts that is not the one of the step before: another sample, the cloth
    // dropped and draped again, or carried over an edit of the pattern.
    std::vector<std::size_t> clothStarts() const;
    // Everything kept is forgotten, to time a new case from nothing. A step already told of stays passed by.
    void forget();

    // What the cloth is doing, shown beside the frames.
    struct Cloth {
        double stepMilliseconds = 0.0;  // the latest step
        std::size_t particles = 0;
        bool running = false;
        bool sewing = false;
    };
    // One line for the status bar, every number with its unit: the frames of
    // each view, the work of a frame, and the cloth if there is one.
    std::string text(const std::optional<Cloth>& cloth) const;
    // Lines to copy into a report: text(), then each part of the cloth's steps, its mean, the time one step
    // in twenty is slower than and its share of a step, and what the latest step looked at.
    std::string report(const std::optional<Cloth>& cloth) const;

private:
    // The latest times of one kind, oldest overwritten first; nothing is
    // allocated as frames come.
    class Latest {
    public:
        void add(double milliseconds);
        Times times() const;

    private:
        std::array<double, kept> times_{};
        std::size_t count_ = 0;
        std::size_t next_ = 0;
    };
    std::array<Latest, 2> frames_;
    std::array<std::optional<double>, 2> lastShown_;
    std::array<Latest, 4> work_;
    std::array<sim::StepTimes, keptSteps> steps_{};
    std::array<std::uint64_t, keptSteps> clothOf_{};  // of each of steps_, the cloth it was a step of
    std::size_t stepCount_ = 0;  // how many of steps_ are kept
    std::size_t nextStep_ = 0;
    std::optional<std::uint64_t> steppedCount_;
};

} // namespace twintailor::session
