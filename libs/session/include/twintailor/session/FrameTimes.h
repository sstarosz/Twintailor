#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "twintailor/cloth/SimulationWorld.h"

namespace twintailor::session {

class FrameTimes {
public:
    enum class View : std::uint8_t { Space, Table };
    enum class Work : std::uint8_t {
        Change,         // a change of the document, shown again in every dock
        Tick,           // the window's frame: the session catches up, the views are told
        TablePainting,  // the table paints itself
        SpaceDrawing,   // the 3D view draws its picture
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
    void shown(View view,
               double atMilliseconds);
    void took(Work work,
              double milliseconds);

    struct Times {
        double mean = 0.0;
        double slowest = 0.0;   // one in twenty is slower than this
        std::size_t count = 0;  // how many are kept, up to `kept`
    };
    Times of(View view) const;
    Times of(Work work) const;

    // The cloth has taken `count` steps (SimulationSnapshot::steps), the latest of which was `step`, of the cloth
    // numbered `cloth` (SimulationSnapshot::generation). A count already told of is passed by: the window looks more
    // often than the cloth steps. A count of 0 is before any step, and is passed by too.
    void stepped(std::uint64_t count,
                 const cloth::Diagnostics& step,
                 std::uint64_t cloth);
    Times of(cloth::StepPart part) const;
    Times ofSteps() const;  // whole steps
    // The kept steps, oldest first.
    std::vector<cloth::Diagnostics> steps() const;
    // Where in steps() a cloth starts that is not the one of the step before: another sample, the cloth
    // dropped and draped again, or carried over an edit of the pattern.
    std::vector<std::size_t> clothStarts() const;
    // Everything kept is forgotten, to time a new case from nothing. A step already told of stays passed by.
    void forget();

    // What the cloth is doing, shown beside the frames.
    struct Cloth {
        double stepMilliseconds = 0.0;  // the latest step
        std::size_t particles = 0;
        double seconds = 0.0;     // of the cloth's own time
        std::uint64_t steps = 0;  // taken since the program started
        bool running = false;
        bool sewing = false;
    };
    // What a step looked at, in words: "1,824 particles, lengths solved 8 times (2 panels × 4 small steps) with 1,336
    // iterations each on average, 7 of them stopped at the limit".
    static std::string looked(const cloth::Diagnostics& step);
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
        std::array<double, kept> m_times{};
        std::size_t m_count = 0;
        std::size_t m_next = 0;
    };
    std::array<Latest, 2> m_frames;
    std::array<std::optional<double>, 2> m_lastShown;
    std::array<Latest, 4> m_work;
    std::array<cloth::Diagnostics, keptSteps> m_steps{};
    std::array<std::uint64_t, keptSteps> m_clothOf{};  // of each of m_steps, the cloth it was a step of
    std::size_t m_stepCount = 0;                       // how many of m_steps are kept
    std::size_t m_nextStep = 0;
    std::optional<std::uint64_t> m_steppedCount;
};

}  // namespace twintailor::session
