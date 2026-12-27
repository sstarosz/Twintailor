// Unit tests of Spread.cpp: work spread over the program's workers.

#include <atomic>
#include <cstddef>
#include <stdexcept>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "Spread.h"
#include "Expect.h"

using namespace twintailor::sim;

TEST_CASE("spread work is done once for each piece, however often it is asked for") {
    for (int round = 0; round < 200; ++round) {
        std::vector<std::atomic<int>> done(37);
        spread(done.size(), [&](std::size_t i) { ++done[i]; });
        bool once = true;
        for (const std::atomic<int>& times : done) {
            once = once && times == 1;
        }
        REQUIRE(once);
    }
    std::atomic<int> none{0};
    spread(0, [&](std::size_t) { ++none; });
    EXPECT((none == 0), "no pieces, no work");
}

TEST_CASE("an error in a piece of spread work comes out on the caller's thread, and the workers work on") {
    const auto failing = [] {
        spread(64, [](std::size_t i) {
            if (i == 13) {
                throw std::runtime_error("no");
            }
        });
    };
    EXPECT_THROWS(failing, std::runtime_error, "the error comes out of spread()");
    std::atomic<int> done{0};
    spread(64, [&](std::size_t) { ++done; });
    EXPECT((done == 64), "and the next call is done whole");
}

TEST_CASE("work spread from inside a piece of work, and from two threads at once, is all done") {
    std::atomic<int> inner{0};
    spread(8, [&](std::size_t) { spread(16, [&](std::size_t) { ++inner; }); });
    EXPECT((inner == 8 * 16), "each piece spread its own work, on threads of its own while the workers were busy");

    std::atomic<int> first{0};
    std::atomic<int> second{0};
    {
        const std::jthread other([&] {
            for (int round = 0; round < 100; ++round) {
                spread(32, [&](std::size_t) { ++second; });
            }
        });
        for (int round = 0; round < 100; ++round) {
            spread(32, [&](std::size_t) { ++first; });
        }
    }
    EXPECT((first == 3200 && second == 3200), "two threads that spread work at once each get all of theirs done");
}
