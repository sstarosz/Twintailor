#pragma once

#include <cstdint>
#include <vector>

#include "twintailor/core/Math.h"

namespace twintailor::sim::xpbd {

// A hand that holds a particle. The cloth under it is led through other cloth.
struct Hand {
    std::uint32_t particle = 0;
    double lightness = 0.0;  // what the particle had before it was taken hold of
    Vec3 to;
    std::vector<char> under;  // by particle: 1 for those under the hand
};

} // namespace twintailor::sim::xpbd
