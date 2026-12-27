#include <array>
#include <stdexcept>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Find.h"

using namespace twintailor;

namespace {

struct Named {
    int name;
    int value;
};

constexpr std::array<Named, 3> three{{{1, 10}, {2, 20}, {2, 30}}};

static_assert(findBy(three,
                     2,
                     &Named::name)
                      ->value == 20,
              "the first of them");
static_assert(findBy(three,
                     3,
                     &Named::name) == nullptr,
              "none");

}  // namespace

TEST_CASE("one of many is found by what it carries, and not finding it can be an error that says why") {
    std::array<Named, 3> items = three;
    findBy(items, 1, &Named::name)->value = 11;
    EXPECT((items[0].value == 11), "what is found is the one in the list");
    EXPECT((orThrow(findBy(items, 2, &Named::name), "no such name").value == 20), "what was found");
    EXPECT_THROWS(([&] { static_cast<void>(orThrow(findBy(items, 3, &Named::name), "no such name")); }), std::out_of_range,
                  "nothing was found");
}
