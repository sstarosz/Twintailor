#pragma once

#include <algorithm>
#include <cmath>

#include "twintailor/sim/Mesh.h"

namespace twintailor::sim::xpbd {

inline constexpr double stepSeconds = 1.0 / 60.0;
inline constexpr int fewestSubSteps = 30;  // of a step, for cloth with particles defaultParticleDistance apart
inline constexpr int mostSubSteps = 960;

// Each sub-step corrects a length only once or twice, and a correction reaches one particle further each time: finer
// cloth takes more sub-steps, in proportion, so that it stretches as little.
inline int subStepsFor(double finestDistance) {
    const double finest = std::min(finestDistance, defaultParticleDistance);
    return std::clamp(static_cast<int>(std::ceil(fewestSubSteps * defaultParticleDistance / finest - 1e-9)), fewestSubSteps, mostSubSteps);
}

} // namespace twintailor::sim::xpbd
