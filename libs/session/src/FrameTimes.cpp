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
    for (std::size_t at = digits.size(); at > 3; at -= 3) {
        digits.insert(at - 3, ",");
    }
    return digits;
}

// The mean, and the time that one in twenty is slower than, as Perf.h's Frames.
FrameTimes::Times timesOf(std::span<const double> times) {
    if (times.empty()) {
        return {};
    }
    std::vector<double> sorted(times.begin(), times.end());
    std::ranges::sort(sorted);
    const double sum = std::ranges::fold_left(times, 0.0, std::plus<>());
    const double slowest = sorted[static_cast<std::size_t>(static_cast<double>(sorted.size() - 1) * 0.95)];
    return {.mean = sum / static_cast<double>(times.size()), .slowest = slowest, .count = times.size()};
}

}  // namespace

void FrameTimes::Latest::add(double milliseconds) {
    m_times[m_next] = milliseconds;
    m_next = (m_next + 1) % kept;
    m_count = std::min(m_count + 1, kept);
}

FrameTimes::Times FrameTimes::Latest::times() const { return timesOf(std::span(m_times).first(m_count)); }

int FrameTimes::tickMilliseconds(double hertz) {
    if (!(hertz > 0.0)) {
        hertz = 60.0;
    }
    return std::clamp(static_cast<int>(std::floor(1000.0 / hertz)), 2, 16);
}

void FrameTimes::shown(View view,
                       double atMilliseconds) {
    std::optional<double>& last = m_lastShown[indexOf(view)];
    if (last && atMilliseconds - *last <= pause && atMilliseconds >= *last) {
        m_frames[indexOf(view)].add(atMilliseconds - *last);
    }
    last = atMilliseconds;
}

void FrameTimes::took(Work work,
                      double milliseconds) {
    m_work[indexOf(work)].add(milliseconds);
}

FrameTimes::Times FrameTimes::of(View view) const { return m_frames[indexOf(view)].times(); }
FrameTimes::Times FrameTimes::of(Work work) const { return m_work[indexOf(work)].times(); }

void FrameTimes::stepped(std::uint64_t count,
                         const cloth::Diagnostics& step,
                         std::uint64_t cloth) {
    if (count == 0 || m_steppedCount == count) {
        return;  // no step yet, or one already told of
    }
    m_steppedCount = count;
    m_steps[m_nextStep] = step;
    m_clothOf[m_nextStep] = cloth;
    m_nextStep = (m_nextStep + 1) % keptSteps;
    m_stepCount = std::min(m_stepCount + 1, keptSteps);
}

std::vector<cloth::Diagnostics> FrameTimes::steps() const {
    std::vector<cloth::Diagnostics> oldestFirst;
    oldestFirst.reserve(m_stepCount);
    const std::size_t first = (m_nextStep + keptSteps - m_stepCount) % keptSteps;
    for (std::size_t i = 0; i < m_stepCount; ++i) {
        oldestFirst.push_back(m_steps[(first + i) % keptSteps]);
    }
    return oldestFirst;
}

std::vector<std::size_t> FrameTimes::clothStarts() const {
    std::vector<std::size_t> starts;
    const std::size_t first = (m_nextStep + keptSteps - m_stepCount) % keptSteps;
    for (std::size_t i = 1; i < m_stepCount; ++i) {
        if (m_clothOf[(first + i) % keptSteps] != m_clothOf[(first + i - 1) % keptSteps]) {
            starts.push_back(i);
        }
    }
    return starts;
}

void FrameTimes::forget() {
    const std::optional<std::uint64_t> told = m_steppedCount;
    *this = FrameTimes{};
    m_steppedCount = told;
}

FrameTimes::Times FrameTimes::of(cloth::StepPart part) const {
    std::vector<double> times;
    times.reserve(m_stepCount);
    for (std::size_t i = 0; i < m_stepCount; ++i) {
        times.push_back(m_steps[i].milliseconds[static_cast<std::size_t>(part)]);
    }
    return timesOf(times);
}

FrameTimes::Times FrameTimes::ofSteps() const {
    std::vector<double> times;
    times.reserve(m_stepCount);
    for (std::size_t i = 0; i < m_stepCount; ++i) {
        times.push_back(m_steps[i].whole());
    }
    return timesOf(times);
}

std::string FrameTimes::text(const std::optional<Cloth>& cloth) const {
    const auto frames = [&](const char* name, View view) {
        const Times t = of(view);
        if (t.count == 0) {
            return std::format("{} still", name);
        }
        return std::format("{} {} a frame, 1 in 20 over {}", name, milliseconds(t.mean), milliseconds(t.slowest));
    };
    const auto work = [&](const char* name, Work kind) {
        const Times t = of(kind);
        return t.count == 0 ? std::string() : std::format("  ·  {} {}", name, milliseconds(t.mean));
    };
    std::string line = frames("3D", View::Space) + "  ·  " + frames("table", View::Table);
    line += work("change", Work::Change) + work("tick", Work::Tick) + work("table painting", Work::TablePainting) +
            work("3D drawing", Work::SpaceDrawing);
    if (cloth) {
        line += std::format("  ·  cloth step {}, {} particles, {}", milliseconds(cloth->stepMilliseconds), count(cloth->particles),
                            cloth->sewing    ? "sewing"
                            : cloth->running ? "running"
                                             : "paused");
    }
    return line;
}

std::string FrameTimes::looked(const cloth::Diagnostics& step) {
    const std::size_t each = step.lengthSolves > 0 ? static_cast<std::size_t>(step.lengthIterations / step.lengthSolves) : 0;
    return std::format(
        "{} particles, lengths solved {} times ({} cloths, each of panels that seams join, in {} small steps) with {} iterations each on average, {} of them "
        "stopped at the limit and left a particle {:.4f} mm off at most, {} particles brought out of the floor or the avatar, {} held between two parts of the avatar; stitches: {} closing ({} of them met with cloth between them, {} with cloth between them that lies flat and is still to fold), {} waiting for cloth that is held, {} shut; cloth near cloth: {} triangles lie open and were not looked at, {} pairs measured, {} near ({} say what another says), {} to keep from going through each other, {} nearer than their fabrics need, the deepest by {:.2f} mm, a particle moved {:.2f} mm otherwise than the search foresaw at most, cloth near cloth was looked for again {} times in the step and {} parts were held to the search; cloth on cloth: {} contacts press with {:.0f} dyn together, {} began with the pressure they had, {} solves more for their pressure, {} small steps ended with it unsettled; cloth kept from going through cloth: {} particles had their way shortened by {} pairs, by {:.3f} mm at most and {:.3f} mm on average, {} pairs touch and could not be kept apart, {} pairs were near enough to be looked at, {} contacts pressed no more where they were held",
        count(step.particles), step.lengthSolves, count(step.cloths), step.smallSteps, count(each), step.lengthSolvesAtLimit, step.farthestOffAtLimit * 10.0,
        count(step.broughtOut), count(step.squeezed), count(step.stitchesClosing), count(step.stitchesWithClothBetween), count(step.foldsToBegin), count(step.stitchesWaiting), count(step.stitchesShut),
        count(step.trianglesInOpenCloth), count(step.pairsMeasured), count(step.pairsNear), count(step.pairsThatSayTheSame), count(step.pairsToProtect), count(step.pairsTooNear), step.deepestInThickness * 10.0,
        step.farthestFromForeseen * 10.0, step.searchesInParts, step.partsHeldToTheSearch,
        count(step.contactsPressing), step.clothPressesOnCloth, count(step.contactsKnownAgain), step.solvesForPressure, step.partsWithPressureUnsettled,
        count(step.shortened.particlesShortened), count(step.shortened.pairsThatHold), step.shortened.largestCut * 10.0,
        step.shortened.particlesShortened > 0 ? step.shortened.cutOfAll / static_cast<double>(step.shortened.particlesShortened) * 10.0 : 0.0,
        count(step.shortened.pairsThatTouch), count(step.shortened.pairsLookedAt),
        count(step.pressuresLetGo));
}

std::string FrameTimes::report(const std::optional<Cloth>& cloth) const {
    std::string lines = text(cloth) + "\n";
    const Times whole = ofSteps();
    if (whole.count == 0) {
        return lines + "No cloth steps yet.\n";
    }
    lines += std::format("Cloth steps, the last {}: {} a step, 1 in 20 over {}\n", whole.count, milliseconds(whole.mean),
                         milliseconds(whole.slowest));
    const auto add = [&](const std::string& name, const Times& t) {
        const double share = whole.mean > 0.0 ? 100.0 * t.mean / whole.mean : 0.0;
        lines +=
            std::format("  {:<24} {:>9}  1 in 20 over {:>9}  {:>3.0f} %\n", name, milliseconds(t.mean), milliseconds(t.slowest), share);
    };
    for (std::size_t part = 0; part < cloth::stepParts; ++part) {
        const auto which = static_cast<cloth::StepPart>(part);
        add(std::string(cloth::nameOf(which)), of(which));
    }
    const cloth::Diagnostics& latest = m_steps[(m_nextStep + keptSteps - 1) % keptSteps];
    lines += "Latest step: " + looked(latest) + "\n";
    return lines;
}

}  // namespace twintailor::session
