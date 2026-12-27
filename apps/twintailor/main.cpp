// Twintailor, the program.
//
//   twintailor            opens the window
//   twintailor --version  says which build it is, and ends
#include <string>
#include <string_view>

#include <QString>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cstdio>
#endif

#include "twintailor/ui/Run.h"
#include "twintailor/ui/Version.h"

namespace {

// Writes a line where the program was started from. On Windows a program with
// a window has no console of its own: output sent to a file or a pipe is
// there already, and for one typed in a console that console is borrowed.
void print(const std::string& line) {
#ifdef _WIN32
    const auto write = [](HANDLE to, const std::string& text) {
        DWORD written = 0;
        return to != nullptr && to != INVALID_HANDLE_VALUE &&
               WriteFile(to, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    };
    if (write(GetStdHandle(STD_OUTPUT_HANDLE), line + "\r\n")) {
        return;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        return;  // started from nothing that could show it
    }
    auto* const console = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    // The console did not wait for the program: its prompt is on this line already.
    write(console, "\r\n" + line + "\r\n");
    if (console != INVALID_HANDLE_VALUE) {
        CloseHandle(console);
    }
#else
    std::puts(line.c_str());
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
