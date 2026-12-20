// Unit tests of FrameTimes.cpp: how far apart a view's pictures are, how long
// a frame's work takes, the cloth's steps part by part, and the lines shown.

#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/FrameTimes.h"

using namespace twintailor;
using session::FrameTimes;

TEST_CASE("a view's frames are the spaces between its pictures; a pause is not a frame")
{
    FrameTimes times;
    EXPECT((times.of(FrameTimes::View::Table).count == 0), "nothing is counted before a picture");
    times.shown(FrameTimes::View::Table, 1000.0);
    EXPECT((times.of(FrameTimes::View::Table).count == 0), "one picture is not yet a frame");
    times.shown(FrameTimes::View::Table, 1016.0);
    times.shown(FrameTimes::View::Table, 1036.0);
    EXPECT_NEAR(times.of(FrameTimes::View::Table).mean, 18.0, "16 and 20 ms apart: 18 ms a frame");
    EXPECT((times.of(FrameTimes::View::Table).count == 2), "two frames between three pictures");

    times.shown(FrameTimes::View::Table, 5000.0);  // the table had nothing to show for four seconds
    EXPECT((times.of(FrameTimes::View::Table).count == 2), "a pause longer than a quarter second is not a frame");
    times.shown(FrameTimes::View::Table, 5010.0);
    EXPECT((times.of(FrameTimes::View::Table).count == 3), "the next picture after it is");
    EXPECT((times.of(FrameTimes::View::Space).count == 0), "and the 3D view counts its own");
}

TEST_CASE("only the latest frames are kept, and one in twenty slower than `slowest`")
{
    FrameTimes times;
    for (std::size_t i = 0; i < 100; ++i) times.took(FrameTimes::Work::Tick, 50.0);  // long ago
    for (std::size_t i = 0; i < FrameTimes::kept; ++i) times.took(FrameTimes::Work::Tick, i % 20 == 19 ? 30.0 : 10.0);
    const FrameTimes::Times tick = times.of(FrameTimes::Work::Tick);
    EXPECT((tick.count == FrameTimes::kept), "as many as are kept");
    EXPECT_NEAR(tick.mean, (57 * 10.0 + 3 * 30.0) / 60.0, "the mean of the latest only");
    EXPECT_NEAR(tick.slowest, 10.0, "three of sixty are slower than 10 ms: one in twenty");
    times.took(FrameTimes::Work::Tick, 30.0);
    times.took(FrameTimes::Work::Tick, 30.0);
    EXPECT_NEAR(times.of(FrameTimes::Work::Tick).slowest, 30.0, "five of sixty are slower than 10 ms: more than one in twenty");
}

TEST_CASE("the status bar's line gives every number its unit, and the cloth when there is one")
{
    FrameTimes times;
    EXPECT((times.text(std::nullopt) == "3D still  ·  table still"), "before any frame: both views still, nothing else");

    times.shown(FrameTimes::View::Space, 0.0);
    times.shown(FrameTimes::View::Space, 16.7);
    times.took(FrameTimes::Work::Tick, 0.4);
    times.took(FrameTimes::Work::SpaceDrawing, 2.0);
    const std::string line = times.text(FrameTimes::Cloth{.stepMilliseconds = 11.24, .particles = 2925, .running = true, .sewing = false});
    EXPECT((line.find("3D 16.7 ms a frame, 1 in 20 over 16.7 ms") != std::string::npos), "the 3D view's frames");
    EXPECT((line.find("table still") != std::string::npos), "the table showed nothing new");
    EXPECT((line.find("tick 0.40 ms") != std::string::npos && line.find("3D drawing 2.00 ms") != std::string::npos), "the work of a frame");
    EXPECT((line.find("change") == std::string::npos), "work that did not happen is left out");
    EXPECT((line.find("cloth step 11.2 ms, 2,925 particles, running") != std::string::npos), "the cloth's step, its size and what it does");
    EXPECT((times.text(FrameTimes::Cloth{.stepMilliseconds = 9.0, .particles = 800, .running = true, .sewing = true}).find("800 particles, sewing") != std::string::npos),
           "sewing says so");
    EXPECT((times.text(FrameTimes::Cloth{}).find("paused") != std::string::npos), "a cloth that does not run is paused");
}

TEST_CASE("the window ticks once for every picture its screen shows")
{
    EXPECT((FrameTimes::tickMilliseconds(60.0) == 16), "60 Hz: every 16 ms, as before");
    EXPECT((FrameTimes::tickMilliseconds(59.94) == 16), "a screen a little under 60 Hz too");
    EXPECT((FrameTimes::tickMilliseconds(144.0) == 6), "144 Hz: every 6 ms, not 7, so that no picture is missed");
    EXPECT((FrameTimes::tickMilliseconds(240.0) == 4), "240 Hz: every 4 ms, so that a panel carried in 3D is not shown at a quarter of the screen's rate");
    EXPECT((FrameTimes::tickMilliseconds(1000.0) == 2), "never faster than 2 ms");
    EXPECT((FrameTimes::tickMilliseconds(30.0) == 16), "never slower than 16 ms: the cloth and the docks still follow at 60 a second");
    EXPECT((FrameTimes::tickMilliseconds(0.0) == 16), "a screen that gives no rate is taken as 60 Hz");
}

namespace {

sim::StepTimes aStep(double search, double edges) {
    sim::StepTimes step{.particles = 2925, .substeps = 30, .pairsLookedAt = 41200, .tangled = 3};
    step.milliseconds[static_cast<std::size_t>(sim::StepPart::Search)] = search;
    step.milliseconds[static_cast<std::size_t>(sim::StepPart::Edges)] = edges;
    return step;
}

} // namespace

TEST_CASE("the cloth's steps are kept once each, part by part, the last five seconds of them")
{
    FrameTimes times;
    EXPECT((times.steps().empty() && times.ofSteps().count == 0), "nothing is kept before a step");
    times.stepped(1, aStep(20.0, 4.0), 1);
    times.stepped(1, aStep(20.0, 4.0), 1);  // the same news, looked at again in the next frame
    EXPECT((times.steps().size() == 1), "a step told of twice is kept once");
    sim::StepTimes second = aStep(30.0, 3.0);
    second.milliseconds[static_cast<std::size_t>(sim::StepPart::Room)] = 1.0;
    times.stepped(2, second, 1);
    EXPECT_NEAR(times.of(sim::StepPart::Search).mean, 25.0, "the search's mean over the two steps");
    EXPECT_NEAR(times.of(sim::stepGroups[0]).mean, 25.5, "and that of all its parts together");
    EXPECT_NEAR(times.ofSteps().mean, 29.0, "and the whole step's");
    EXPECT((times.of(sim::StepPart::Bends).mean == 0.0), "a part that took nothing has nothing");

    for (std::uint64_t count = 3; count < 3 + FrameTimes::keptSteps; ++count) times.stepped(count, aStep(static_cast<double>(count), 1.0), 1);
    const std::vector<sim::StepTimes> kept = times.steps();
    EXPECT((kept.size() == FrameTimes::keptSteps), "no more than five seconds of steps are kept");
    EXPECT((kept.front().of(sim::StepPart::Search) == 3.0 && kept.back().of(sim::StepPart::Search) == 302.0), "oldest first, the first ones gone");
}

TEST_CASE("where another cloth starts is marked among the steps; forgotten, nothing is kept and a step told of stays passed by")
{
    FrameTimes times;
    times.stepped(0, aStep(0.0, 0.0), 3);  // news before any step, of a cloth dropped at once
    times.stepped(1, aStep(10.0, 1.0), 4);
    times.stepped(2, aStep(10.0, 1.0), 4);
    times.stepped(3, aStep(10.0, 1.0), 7);  // another sample opened
    times.stepped(4, aStep(10.0, 1.0), 7);
    times.stepped(5, aStep(10.0, 1.0), 9);  // the pattern edited: the drape carried over
    EXPECT((times.clothStarts() == std::vector<std::size_t>{2, 4}), "a mark where each new cloth's first step is");
    EXPECT((times.steps().size() == 5), "the steps of all of them are kept");
    times.took(FrameTimes::Work::Tick, 3.0);
    times.forget();
    EXPECT((times.steps().empty() && times.ofSteps().count == 0 && times.clothStarts().empty()), "forgotten, no step is kept");
    EXPECT((times.of(FrameTimes::Work::Tick).count == 0), "nor any frame's work");
    times.stepped(5, aStep(10.0, 1.0), 9);
    EXPECT((times.steps().empty()), "the step told of before is not kept again");
    times.stepped(6, aStep(10.0, 1.0), 9);
    EXPECT((times.steps().size() == 1 && times.clothStarts().empty()), "the next one is, with no mark: it is the same cloth");
}

TEST_CASE("the report gives each part of a step its time and share, and what the latest step looked at")
{
    FrameTimes times;
    EXPECT((times.report(std::nullopt).find("No cloth steps yet.") != std::string::npos), "with no steps it says so");
    times.stepped(1, aStep(15.0, 5.0), 1);
    const std::string report = times.report(std::nullopt);
    EXPECT((report.starts_with("3D still  ·  table still\n")), "it begins with the frames' line");
    EXPECT((report.find("20.0 ms a step") != std::string::npos), "then the whole step");
    EXPECT((report.find("  Search cloth near cloth ") != std::string::npos && report.find("75 %") != std::string::npos), "the search took three quarters of it");
    EXPECT((report.find("    Find the pairs ") > report.find("  Search cloth near cloth ")), "with its parts under it");
    EXPECT((report.find("    Lengths ") > report.find("  Keep the shape ") && report.find("25 %") != std::string::npos), "and the lengths the rest, under keeping the shape");
    EXPECT((report.find("2,925 particles, 30 sub-steps, 41,200 pairs") != std::string::npos), "and what the latest step looked at");
}
