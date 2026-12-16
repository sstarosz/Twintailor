// Unit tests of Tools.h: what each tool is called and what the help line says of it.

#include <cstddef>
#include <set>
#include <string>
#include <string_view>

#include <catch2/catch_test_macros.hpp>

#include "Expect.h"
#include "twintailor/session/Tools.h"

using namespace twintailor::session;

TEST_CASE("every tool has a name of its own and a hint for the help line, without a window")
{
    std::set<std::string> names;
    for (int each = 0; each <= static_cast<int>(Tool::MeasureAlong); ++each) {
        const auto tool = static_cast<Tool>(each);
        const std::string name = nameOf(tool);
        EXPECT((!name.empty() && std::string(hintFor(tool)).size() > name.size()), name + " has a name and a hint");
        names.insert(name);
    }
    EXPECT((names.size() == static_cast<std::size_t>(Tool::MeasureAlong) + 1), "no two tools share a name");
    static_assert(std::string_view(nameOf(Tool::Sew)) == "Sew", "a tool's name is known when the program is built");
}

TEST_CASE("every selection mode has a hint, and the seam mode says more with one seam chosen")
{
    for (const SelectionMode mode : {SelectionMode::Panel, SelectionMode::Corner, SelectionMode::Edge, SelectionMode::Seam})
        EXPECT((!std::string(hintFor(mode)).empty()), "the mode has a hint");
    EXPECT((std::string(hintFor(SelectionMode::Seam, true)) != hintFor(SelectionMode::Seam)), "one seam chosen has a hint of its own");
}
