// Unit tests of Names.h: names that no other has.

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "Names.h"

using namespace twintailor;
using namespace twintailor::session;

TEST_CASE("a new name is the first of its kind that nothing has")
{
    Document doc;
    doc.add(Panel{.name = "panel2"});
    const auto taken = [&](const std::string& name) { return panelNamed(doc, name); };
    EXPECT((panelNamed(doc, "panel2") && !panelNamed(doc, "panel1")), "a panel is known by its name");
    EXPECT((firstFreeNumbered("panel", 1, taken) == "panel1" && firstFreeNumbered("panel", 2, taken) == "panel3"), "from the number asked on");
}
