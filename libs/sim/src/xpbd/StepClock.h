#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <span>

#include "twintailor/sim/Step.h"

namespace twintailor::sim::xpbd {

using PartTimes = std::array<double, stepParts>;  // milliseconds, by StepPart

// Says how long each part of the work took, one after the other.
class StepClock {
public:
    void lap(StepPart part);  // the time since the last lap was this part's
    // The time since the last lap was work done side by side: it is each part's as they shared `times`.
    void lapShared(std::span<const PartTimes> times);
    const PartTimes& times() const { return times_; }

private:
    double sinceLast();
    PartTimes times_{};
    std::chrono::steady_clock::time_point last_ = std::chrono::steady_clock::now();
};

} // namespace twintailor::sim::xpbd
