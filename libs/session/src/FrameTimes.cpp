#include "twintailor/session/FrameTimes.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <span>
#include <vector>

namespace twintailor::session {

namespace {

constexpr std::size_t indexOf(FrameTimes::View view) { return static_cast<std::size_t>(view); }
constexpr std::size_t indexOf(FrameTimes::Work work) { return static_cast<std::size_t>(work); }

std::string milliseconds(double value) { return value < 10.0 ? std::format("{:.2f} ms", value) : std::format("{:.1f} ms", value); }

// 2925 as "2,925".
std::string count(std::size_t value) {
    std::string digits = std::format("{}", value);
    for (std::size_t at = digits.size(); at > 3; at -= 3) digits.insert(at - 3, ",");
    return digits;
}

// The mean, and the time that one in twenty is slower than, as Perf.h's Frames.
FrameTimes::Times timesOf(std::span<const double> times) {
    if (times.empty()) return {};
    std::vector<double> sorted(times.begin(), times.end());
    std::ranges::sort(sorted);
    const double sum = std::ranges::fold_left(times, 0.0, std::plus<>());
    const double slowest = sorted[static_cast<std::size_t>(static_cast<double>(sorted.size() - 1) * 0.95)];
    return {.mean = sum / static_cast<double>(times.size()), .slowest = slowest, .count = times.size()};
}

} // namespace

void FrameTimes::Latest::add(double milliseconds) {
    times_[next_] = milliseconds;
    next_ = (next_ + 1) % kept;
    count_ = std::min(count_ + 1, kept);
}

FrameTimes::Times FrameTimes::Latest::times() const { return timesOf(std::span(times_).first(count_)); }

int FrameTimes::tickMilliseconds(double hertz) {
    if (!(hertz > 0.0)) hertz = 60.0;
    return std::clamp(static_cast<int>(std::floor(1000.0 / hertz)), 2, 16);
}

void FrameTimes::shown(View view, double atMilliseconds) {
    std::optional<double>& last = lastShown_[indexOf(view)];
    if (last && atMilliseconds - *last <= pause && atMilliseconds >= *last) frames_[indexOf(view)].add(atMilliseconds - *last);
    last = atMilliseconds;
}

void FrameTimes::took(Work work, double milliseconds) { work_[indexOf(work)].add(milliseconds); }

FrameTimes::Times FrameTimes::of(View view) const { return frames_[indexOf(view)].times(); }
FrameTimes::Times FrameTimes::of(Work work) const { return work_[indexOf(work)].times(); }

void FrameTimes::stepped(std::uint64_t count, const sim::StepTimes& step, std::uint64_t cloth) {
    if (count == 0 || steppedCount_ == count) return;  // no step yet, or one already told of
    steppedCount_ = count;
    steps_[nextStep_] = step;
    clothOf_[nextStep_] = cloth;
    nextStep_ = (nextStep_ + 1) % keptSteps;
    stepCount_ = std::min(stepCount_ + 1, keptSteps);
}

std::vector<sim::StepTimes> FrameTimes::steps() const {
    std::vector<sim::StepTimes> oldestFirst;
    oldestFirst.reserve(stepCount_);
    const std::size_t first = (nextStep_ + keptSteps - stepCount_) % keptSteps;
    for (std::size_t i = 0; i < stepCount_; ++i) oldestFirst.push_back(steps_[(first + i) % keptSteps]);
    return oldestFirst;
}

std::vector<std::size_t> FrameTimes::clothStarts() const {
    std::vector<std::size_t> starts;
    const std::size_t first = (nextStep_ + keptSteps - stepCount_) % keptSteps;
    for (std::size_t i = 1; i < stepCount_; ++i)
        if (clothOf_[(first + i) % keptSteps] != clothOf_[(first + i - 1) % keptSteps]) starts.push_back(i);
    return starts;
}

void FrameTimes::forget() {
    const std::optional<std::uint64_t> told = steppedCount_;
    *this = FrameTimes{};
    steppedCount_ = told;
}

FrameTimes::Times FrameTimes::of(sim::StepPart part) const {
    std::vector<double> times;
    times.reserve(stepCount_);
    for (std::size_t i = 0; i < stepCount_; ++i) times.push_back(steps_[i].of(part));
    return timesOf(times);
}

FrameTimes::Times FrameTimes::of(const sim::StepGroup& group) const {
    std::vector<double> times;
    times.reserve(stepCount_);
    for (std::size_t i = 0; i < stepCount_; ++i) times.push_back(steps_[i].of(group));
    return timesOf(times);
}

FrameTimes::Times FrameTimes::ofSteps() const {
    std::vector<double> times;
    times.reserve(stepCount_);
    for (std::size_t i = 0; i < stepCount_; ++i) times.push_back(steps_[i].whole());
    return timesOf(times);
}

std::string FrameTimes::text(const std::optional<Cloth>& cloth) const {
    const auto frames = [&](const char* name, View view) {
        const Times t = of(view);
        if (t.count == 0) return std::format("{} still", name);
        return std::format("{} {} a frame, 1 in 20 over {}", name, milliseconds(t.mean), milliseconds(t.slowest));
    };
    const auto work = [&](const char* name, Work kind) {
        const Times t = of(kind);
        return t.count == 0 ? std::string() : std::format("  ·  {} {}", name, milliseconds(t.mean));
    };
    std::string line = frames("3D", View::Space) + "  ·  " + frames("table", View::Table);
    line += work("change", Work::Change) + work("tick", Work::Tick) + work("table painting", Work::TablePainting) + work("3D drawing", Work::SpaceDrawing);
    if (cloth) {
        line += std::format("  ·  cloth step {}, {} particles, {}", milliseconds(cloth->stepMilliseconds), count(cloth->particles),
                            cloth->sewing ? "sewing" : cloth->running ? "running" : "paused");
    }
    return line;
}

std::string FrameTimes::report(const std::optional<Cloth>& cloth) const {
    std::string lines = text(cloth) + "\n";
    const Times whole = ofSteps();
    if (whole.count == 0) return lines + "No cloth steps yet.\n";
    lines += std::format("Cloth steps, the last {}: {} a step, 1 in 20 over {}\n", whole.count, milliseconds(whole.mean), milliseconds(whole.slowest));
    const auto add = [&](const std::string& name, const Times& t) {
        const double share = whole.mean > 0.0 ? 100.0 * t.mean / whole.mean : 0.0;
        lines += std::format("  {:<24} {:>9}  1 in 20 over {:>9}  {:>3.0f} %\n", name, milliseconds(t.mean), milliseconds(t.slowest), share);
    };
    for (std::size_t part = 0; part < sim::stepParts; ++part) {
        const auto which = static_cast<sim::StepPart>(part);
        const sim::StepGroup* group = sim::groupOf(which);
        if (group && group->first == which) add(std::string(group->name), of(*group));
        add(std::string(group ? "  " : "") + std::string(sim::nameOf(which)), of(which));
    }
    const sim::StepTimes& latest = steps_[(nextStep_ + keptSteps - 1) % keptSteps];
    lines += std::format("Latest step: {} particles, {} sub-steps, {} pairs of cloth near cloth looked at, {} particles tangled\n", count(latest.particles),
                         latest.substeps, count(latest.pairsLookedAt), count(latest.tangled));
    return lines;
}

} // namespace twintailor::session
