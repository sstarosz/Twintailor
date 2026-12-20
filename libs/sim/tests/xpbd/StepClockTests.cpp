#include <chrono>
#include <thread>

#include <catch2/catch_test_macros.hpp>

#include "../../src/xpbd/StepClock.h"
#include "Expect.h"

using namespace twintailor::sim;
using namespace twintailor::sim::xpbd;

TEST_CASE("work done side by side shares the time that passed, as much to each part as it took of the whole")
{
    StepClock clock;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    std::vector<PartTimes> times(2);
    times[0][static_cast<std::size_t>(StepPart::Edges)] = 30.0;
    times[1][static_cast<std::size_t>(StepPart::Bends)] = 10.0;
    clock.lapShared(times);
    const double edges = clock.times()[static_cast<std::size_t>(StepPart::Edges)], bends = clock.times()[static_cast<std::size_t>(StepPart::Bends)];
    EXPECT((edges + bends >= 2.0 && edges + bends < 40.0), "what passed on the clock, not what the two took together");
    EXPECT((std::abs(edges - 3.0 * bends) < 1e-9), "three to one");
}
