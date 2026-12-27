#include "twintailor/core/Version.h"

#include <chrono>
#include <format>
#include <sstream>
#include <string>
#include <string_view>

// TWINTAILOR_VERSION and TWINTAILOR_COMMIT are given to this file alone, which is
// compiled again when any source of the program changed (see CMakeLists.txt): so
// its own time is the program's.

namespace twintailor {

std::string versionLine() {
    std::chrono::year_month_day day{};
    std::istringstream(__DATE__) >> std::chrono::parse("%b %d %Y", day);
    return std::format("Twintailor {} ({}), built {:%d-%m-%Y} {}", TWINTAILOR_VERSION, TWINTAILOR_COMMIT, day,
                       std::string_view(__TIME__).substr(0, 5));
}

}  // namespace twintailor
