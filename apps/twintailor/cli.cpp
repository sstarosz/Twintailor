// Twintailor without its window, for a terminal and for scripts.
//
//   twintailor-cli --version  says which build it is
#include <cstdio>
#include <print>
#include <string_view>

#include "twintailor/core/Version.h"

// NOLINTNEXTLINE(bugprone-exception-escape): what gets out of here ends the program, as it should
int main(int argc,
         char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::println("{}", twintailor::versionLine());
        return 0;
    }
    std::println(stderr, "Type twintailor-cli --version to see which build this is.");
    return 2;
}
