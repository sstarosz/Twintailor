// Unit tests of ReadyFabrics.cpp.

#include <algorithm>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/core/Document.h"
#include "twintailor/session/ReadyFabrics.h"

using namespace twintailor;
using namespace twintailor::session;

TEST_CASE("the ready fabrics begin with the one a new document has, and no two share a name")
{
    const std::vector<Fabric>& ready = readyFabrics();
    REQUIRE(!ready.empty());
    EXPECT((ready.front() == Document{}.get(FabricId{})), "the first is a new document's");
    for (const Fabric& fabric : ready) {
        EXPECT((std::ranges::count(ready, fabric.name, &Fabric::name) == 1), "one of its name: " + fabric.name);
        for (const FabricNumber& each : fabricNumbers) EXPECT((fabric.*each.number >= each.least && fabric.*each.number <= each.most), "its numbers are within their limits");
    }
}
