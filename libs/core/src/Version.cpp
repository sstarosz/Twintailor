#include "twintailor/core/Version.h"

#include <string>

// TWINTAILOR_VERSION and TWINTAILOR_COMMIT are given to this file alone (see
// CMakeLists.txt), so that a new commit compiles nothing else again.

namespace twintailor {

std::string versionLine() { return "Twintailor " TWINTAILOR_VERSION " (" TWINTAILOR_COMMIT ")"; }

}  // namespace twintailor
