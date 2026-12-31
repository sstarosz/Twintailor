#pragma once

#include "twintailor/core/Document.h"
#include "twintailor/core/Units.h"
#include "twintailor/sim/Body.h"

namespace twintailor::sim {

// What is around the cloth, and is not cloth.
struct Environment {
    Body body{};
    Ground ground{};
    double gravity = 981.0_cm_per_s2;  // downwards
    double airDrag = 1.5;              // how much of its speed the air takes from the cloth, per second
    friend bool operator==(const Environment&,
                           const Environment&) = default;
};

}  // namespace twintailor::sim
