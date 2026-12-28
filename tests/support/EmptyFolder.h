#pragma once

#include <filesystem>
#include <string>

#include "twintailor/core/File.h"

namespace twintailor::tests {

// An empty folder beside the test program. Tests run side by side, so each needs a name no other test has.
inline std::string emptyFolder(const char* name) {
    const std::filesystem::path folder = filePath(TWINTAILOR_TEST_FOLDER) / name;
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const std::u8string utf8 = folder.generic_u8string();
    return {utf8.begin(), utf8.end()};
}

}  // namespace twintailor::tests
