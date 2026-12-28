#pragma once

#include "twintailor/core/SceneState.h"
#include "twintailor/sim/Body.h"

namespace twintailor::sim {

// What is around the cloth, and is not cloth.
struct Environment {
    Body body;
    Ground ground;
    friend bool operator==(const Environment&,
                           const Environment&) = default;
};

}  // namespace twintailor::sim
