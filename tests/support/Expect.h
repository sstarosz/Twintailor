#pragma once

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#define EXPECT(condition, what)                                                                                                            \
    do {                                                                                                                                   \
        INFO(what);                                                                                                                        \
        CHECK(condition);                                                                                                                  \
    } while (false)

#define EXPECT_NEAR(actual, expected, what)                                                                                                \
    do {                                                                                                                                   \
        INFO(what);                                                                                                                        \
        CHECK_THAT((actual), Catch::Matchers::WithinAbs((expected), 1e-9));                                                                \
    } while (false)

#define EXPECT_THROWS(action, Exception, what)                                                                                             \
    do {                                                                                                                                   \
        INFO(what);                                                                                                                        \
        CHECK_THROWS_AS((action)(), Exception);                                                                                            \
    } while (false)
