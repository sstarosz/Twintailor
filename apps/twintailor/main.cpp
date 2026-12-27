// Twintailor, the program.
//
//   twintailor            opens the window
//   twintailor --version  says which build it is, and ends; in a
//                         terminal, twintailor-cli does
#include <cstdio>
#include <string_view>

#include "twintailor/core/Version.h"
#include "twintailor/ui/Run.h"

// NOLINTNEXTLINE(bugprone-exception-escape): what gets out of here ends the program, as it should
int main(int argc,
         char** argv) {
    // Before Qt: no window, and nothing that needs a screen.
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::puts(twintailor::versionLine().c_str());
        return 0;
    }
    return twintailor::ui::run(argc, argv);
}
