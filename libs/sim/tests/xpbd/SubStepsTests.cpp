#include <catch2/catch_test_macros.hpp>

#include "../../src/xpbd/SubSteps.h"
#include "Expect.h"

using namespace twintailor;
using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

TEST_CASE("finer cloth takes more sub-steps in proportion, coarser no fewer than the default, and none too many")
{
    EXPECT((subStepsFor(defaultParticleDistance) == fewestSubSteps), "the default takes 30");
    EXPECT((subStepsFor(defaultParticleDistance / 2.0) == 2 * fewestSubSteps), "half as far apart, twice as many");
    EXPECT((subStepsFor(10.0 * defaultParticleDistance) == fewestSubSteps), "coarser takes no fewer");
    EXPECT((subStepsFor(0.001) == mostSubSteps), "the finest stop at the most");
}
