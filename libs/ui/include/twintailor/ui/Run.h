#pragma once
// The program as it runs: its window on the T-shirt sample, what it remembers
// between runs, where unsaved work is copied, and what happens after an error
// nothing else handles. The program in apps/twintailor is a call of it.
//
//   int main(int argc, char** argv) { return twintailor::ui::run(argc, argv); }

namespace twintailor::ui {

// Opens the window, and returns the program's exit code once it is closed.
int run(int argc, char** argv);

} // namespace twintailor::ui
