#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "twintailor/sim/Simulator.h"

namespace twintailor::session {

struct ClothNews {
    std::uint64_t version = 0;                                          // goes up with every piece of news
    std::uint64_t cloth = 0;                                            // another number: another cloth, not the same one a step on
    std::shared_ptr<const sim::ClothSnapshot> snapshot = sim::noCloth;  // never null, and never changed while it is held
    std::vector<sim::OpenSeam> open;                                    // the seams that could not close (sim::Simulator::openSeams)
    bool failed = false;      // the cloth was cleared: it stopped being numbers (should never happen), or an error stopped it
    std::string problem;      // that error's words, if it was one (out of memory)
    sim::StepTimes step;      // how long the latest step took to work out, part by part
    std::uint64_t steps = 0;  // goes up with every step, of any cloth
    sim::Watched watching = sim::Watched::Nothing;  // as set by Session::setClothWatched
    std::vector<std::vector<float>> watched;        // and what the latest step tells of it (sim::Simulator::watched); empty when nothing
    // The cloth hangs still (sim::Simulator::resting), and no step is worked out for it until what acts on it is changed.
    bool resting = false;
};

}  // namespace twintailor::session
