#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"
#include "twintailor/sim/Environment.h"

namespace twintailor::sim {

// A hand pulling the cloth. The particle goes to `to` at no more than 3 m a second, and the cloth follows. The cloth
// within a few centimetres of it is led through other cloth, so that cloth on the wrong side of other cloth can be
// brought back. A particle that is not there, or takes no part, is not held.
struct Hold {
    PanelId panel;
    std::uint32_t point = 0;  // of the panel's mesh
    Vec3 to;
    friend bool operator==(const Hold&,
                           const Hold&) = default;
};

// All that acts on the cloth in a step, and is not the pattern or the cloth itself.
struct StepInput {
    Environment environment;
    std::optional<Hold> hold;
    // These stay exactly where they are: nothing touches them and their seams hold nothing. Taken back, a panel carries
    // on from there, and its seams are drawn closed again where they are open.
    std::vector<PanelId> deactivated;
    std::vector<PanelId> frozen;  // these stand still too, but other cloth rests on them and hangs from their seams
    friend bool operator==(const StepInput&,
                           const StepInput&) = default;
};

}  // namespace twintailor::sim
