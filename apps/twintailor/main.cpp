// Twintailor, the program.
//
//   twintailor            opens the window
//   twintailor --version  says which build it is, and ends
#include <cstdio>
#include <string>
#include <string_view>

#include <QString>

#ifdef _WIN32
#include <windows.h>
#endif

#include "twintailor/ui/Run.h"
#include "twintailor/ui/Version.h"

namespace {

// Writes a line where the program was started from. On Windows a program with
// a window has no console of its own: output sent to a file or a pipe is
// there already, and for one typed in a console that console is borrowed.
void print(const std::string& line) {
    if (std::puts(line.c_str()) >= 0 && std::fflush(stdout) == 0) {
        return;
    }
#ifdef _WIN32
    std::FILE* console = nullptr;
    if (AttachConsole(ATTACH_PARENT_PROCESS) && freopen_s(&console, "CONOUT$", "w", stdout) == 0) {
        // The console did not wait for the program: its prompt is on this line already.
        std::puts(("\n" + line).c_str());
        std::fflush(stdout);
    }
#endif
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): what gets out of here ends the program, as it should
int main(int argc,
         char** argv) {
    // Before Qt: no window, and nothing that needs a screen.
    if (argc == 2 && std::string_view(argv[1]) == "--version") {
        print(twintailor::ui::versionLine().toStdString());
        return 0;
    }
    return twintailor::ui::run(argc, argv);
}
