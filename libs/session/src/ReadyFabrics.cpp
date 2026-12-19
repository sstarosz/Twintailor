#include "twintailor/session/ReadyFabrics.h"

#include "twintailor/core/Document.h"

namespace twintailor::session {

const std::vector<Fabric>& readyFabrics() {
    static const std::vector<Fabric> ready{
        Fabric{},
        {.name = "Wool Suiting", .thickness = 0.06, .weight = 210.0, .stiffness = 9.0, .friction = 0.35, .front = {74, 78, 88}},
        {.name = "Silk Satin", .thickness = 0.02, .weight = 70.0, .stiffness = 1.0, .friction = 0.2, .front = {226, 202, 190}},
        {.name = "Classic Cotton Denim", .thickness = 0.08, .weight = 350.0, .stiffness = 27.0, .friction = 0.4, .front = {52, 76, 118}, .back = FabricColour{172, 184, 200}},  // its white weft shows on the back
        {.name = "Cotton Single Jersey", .thickness = 0.07, .weight = 145.0, .stiffness = 0.65, .friction = 0.4, .front = {150, 158, 160}},
    };
    return ready;
}

} // namespace twintailor::session
