#include <set>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/sim/Step.h"

using namespace twintailor::sim;

TEST_CASE("every part of a step and everything that can be watched has a name of its own") {
    std::set<std::string_view> names;
    for (std::size_t part = 0; part < stepParts; ++part) {
        names.insert(nameOf(static_cast<StepPart>(part)));
    }
    EXPECT((names.size() == stepParts && !names.contains("")), "each part has one");
    names.clear();
    for (std::size_t what = 0; what < watchedKinds; ++what) {
        names.insert(nameOf(static_cast<Watched>(what)));
    }
    EXPECT((names.size() == watchedKinds && !names.contains("")), "and each thing watched");
}

TEST_CASE("the time of a step is that of its parts together") {
    StepTimes times;
    times.milliseconds[static_cast<std::size_t>(StepPart::Search)] = 1.5;
    times.milliseconds[static_cast<std::size_t>(StepPart::Edges)] = 2.0;
    EXPECT_NEAR(times.whole(), 3.5, "the search and the edges");
    EXPECT_NEAR(times.of(StepPart::Edges), 2.0, "each can be asked for");
    times.milliseconds[static_cast<std::size_t>(StepPart::Order)] = 0.5;
    EXPECT_NEAR(times.of(stepGroups[0]), 2.0, "the search's parts together");
}

TEST_CASE("each group of parts follows the one before, each part is in one at most, and no name is twice") {
    std::set<std::string_view> names;
    for (std::size_t part = 0; part < stepParts; ++part) {
        names.insert(nameOf(static_cast<StepPart>(part)));
    }
    for (std::size_t g = 0; g < stepGroups.size(); ++g) {
        EXPECT((stepGroups[g].first < stepGroups[g].last), "a group has more than one part");
        if (g > 0) {
            EXPECT((stepGroups[g - 1].last < stepGroups[g].first), "and stands after the group before");
        }
        names.insert(stepGroups[g].name);
    }
    EXPECT((names.size() == stepParts + stepGroups.size()), "a group is not named as a part is");
    EXPECT((groupOf(StepPart::Order) == stepGroups.data() && groupOf(StepPart::Move) == nullptr), "a part knows its group");
}

TEST_CASE("the hottest colour is the most any particle has, and always the same for stretch and tangled") {
    const std::vector<std::vector<float>> values{{1.0F, 7.0F}, {3.0F}};
    EXPECT_NEAR(topOf(Watched::PairsLookedAt, values), 7.0, "the most pairs");
    EXPECT_NEAR(topOf(Watched::Stretch, values), 0.1, "10 % stretch");
    EXPECT_NEAR(topOf(Watched::Tangled, values), 1.0, "tangled");
}
