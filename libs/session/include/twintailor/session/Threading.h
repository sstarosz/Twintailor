#pragma once

#include <cstdint>

// How the cloth is run: on a thread of its own, or one step at a time. A
// header of its own, so that what only chooses it needs none of the cloth.

namespace twintailor::session {

enum class Threading : uint8_t {
    OwnThread,          // the cloth steps on its own, up to sixty times a second
    OneStepPerAdvance,  // the cloth steps once each time advance() is called
};

}  // namespace twintailor::session
