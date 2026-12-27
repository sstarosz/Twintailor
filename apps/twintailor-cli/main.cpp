// Twintailor without its window, for a terminal and for scripts.
//
//   twintailor-cli --version  says which build it is
#include <cstdio>
#include <string_view>

#include "twintailor/core/Version.h"

// NOLINTNEXTLINE(bugprone-exception-escape): what gets out of here ends the program, as it should
int main(int argc,
         char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::puts(twintailor::versionLine().c_str());
        return 0;
    }
    std::fputs("Type twintailor-cli --version to see which build this is.\n", stderr);
    return 2;
}
