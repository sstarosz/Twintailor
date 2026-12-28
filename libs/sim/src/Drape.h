#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "twintailor/core/Math.h"
#include "twintailor/core/Units.h"
#include "twintailor/sim/Layout.h"

namespace twintailor::sim {

// How a panel came to be where it is, if no step has moved it since.
enum class Put : std::uint8_t {
    No,        // the last step left it there
    Arranged,  // where its arrangement has it
    Carried,   // moved through space, or brought back: it comes with its drape
};

// What a solver starts from, of any garment: a new one has only its places. All of it is in the order of the
// mesh's panels.
struct Drape {
    Placement at;
    std::vector<std::vector<Vec3>> speed{};  // cm per second; none: at rest
    std::vector<Put> put{};                  // none: all of them arranged
    // Of each particle that is new cloth past the end of a drape: where the drape ends, which it goes on from. A panel with none: empty.
    std::vector<std::vector<std::optional<Vec3>>> goesOnFrom{};
    std::vector<std::uint32_t> draped{};  // the panels that keep their weight and friction while seams close
    double time = 0.0_s;
};

}  // namespace twintailor::sim
