#include "StepClock.h"

#include <utility>

namespace twintailor::sim::xpbd {

double StepClock::sinceLast() {
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(now - std::exchange(last_, now)).count();
}

void StepClock::lap(StepPart part) { times_[static_cast<std::size_t>(part)] += sinceLast(); }

void StepClock::lapShared(std::span<const PartTimes> times) {
    const double took = sinceLast();
    PartTimes all{};
    double whole = 0.0;
    for (const PartTimes& one : times)
        for (std::size_t k = 0; k < stepParts; ++k) all[k] += one[k], whole += one[k];
    if (whole <= 0.0) return;
    for (std::size_t k = 0; k < stepParts; ++k) times_[k] += took * all[k] / whole;
}

} // namespace twintailor::sim::xpbd
