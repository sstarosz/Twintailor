// Twintailor, the program.
//
//   twintailor            opens the window
//   twintailor --version  says which build it is, and ends (on Windows
//                         to a file or a pipe: a program with a window has no console)
#include <cstdio>
#include <string_view>

#include <QString>

#include "twintailor/ui/Run.h"
#include "twintailor/ui/Version.h"

// NOLINTNEXTLINE(bugprone-exception-escape): what gets out of here ends the program, as it should
int main(int argc,
         char** argv) {
    // Before Qt: no window, and nothing that needs a screen.
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        std::puts(twintailor::ui::versionLine().toStdString().c_str());
        return 0;
    }
    return twintailor::ui::run(argc, argv);
}
