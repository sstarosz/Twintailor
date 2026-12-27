#include "twintailor/session/ReadyFabrics.h"

#include "twintailor/core/Document.h"

namespace twintailor::session {

const std::vector<Fabric>& readyFabrics() {
    static const std::vector<Fabric> ready{
        Fabric{},
        {.name = "Wool Suiting",
         .thickness = 0.06,
         .weight = 210.0,
         .stiffnessWarp = 10.6,
         .stiffnessWeft = 7.6,
         .friction = 0.35,
         .stretchWarp = 2.0,
         .stretchWeft = 3.0,
         .stretchBias = 4.0,
         .damping = 20.0,
         .front = {74, 78, 88}},
        {.name = "Silk Satin",
         .thickness = 0.02,
         .weight = 70.0,
         .stiffnessWarp = 1.2,
         .stiffnessWeft = 0.8,
         .friction = 0.2,
         .stretchWarp = 1.0,
         .stretchWeft = 2.0,
         .stretchBias = 5.0,
         .damping = 20.0,
         .front = {226, 202, 190}},
        {.name = "Classic Cotton Denim",
         .thickness = 0.08,
         .weight = 350.0,
         .stiffnessWarp = 36.0,
         .stiffnessWeft = 18.0,
         .friction = 0.4,
         .stretchWarp = 1.5,
         .stretchWeft = 3.0,
         .stretchBias = 0.6,
         .damping = 40.0,
         .front = {52, 76, 118},
         .back = FabricColour{172, 184, 200}},  // its white weft shows on the back
        {.name = "Cotton Single Jersey",
         .thickness = 0.07,
         .weight = 145.0,
         .stiffnessWarp = 0.8,
         .stiffnessWeft = 0.5,
         .friction = 0.4,
         .stretchWarp = 15.0,
         .stretchWeft = 30.0,
         .stretchBias = 6.0,
         .damping = 50.0,
         .front = {150, 158, 160}},
    };
    return ready;
}

}  // namespace twintailor::session
