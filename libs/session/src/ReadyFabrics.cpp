#include "twintailor/session/ReadyFabrics.h"

#include "twintailor/core/Document.h"

namespace twintailor::session {

const std::vector<Fabric>& readyFabrics() {
    static const std::vector<Fabric> ready{
        Fabric{},
        {.name = "Wool Suiting", .front = {74, 78, 88}},
        {.name = "Silk Satin", .front = {226, 202, 190}},
        {.name = "Classic Cotton Denim", .front = {52, 76, 118}, .back = FabricColour{172, 184, 200}},  // its white weft shows on the back
        {.name = "Cotton Single Jersey", .front = {150, 158, 160}},
    };
    return ready;
}

} // namespace twintailor::session
