# Building, testing and releasing

Needs CMake 3.25 or newer, a C++23 compiler (Visual Studio 2022 17.10 or newer;
or GCC on Linux, see [below](#on-linux)), clang-tidy (in
the Visual Studio Installer, "C++ Clang tools for Windows") and vcpkg; the
libraries in `vcpkg.json` (Catch2, CDT) are built by vcpkg the first time. The window also needs Qt 6
(6.12 on Windows: the presets point `CMAKE_PREFIX_PATH` at it; its tests use Qt
Test, which comes with Qt) and the Vulkan SDK (its headers, with Vulkan-Hpp,
and `glslangValidator` for the shaders); CMake finds the SDK through the
`VULKAN_SDK` variable its installer sets. Without them, everything but the
window is built. The program is `twintailor`; on Windows Qt's libraries are
copied next to it when it is built, and the avatars (the OBJ files in
`assets/`) go in an `assets/` folder beside it, where the window looks for
them.

**Use a Release (or RelWithDebInfo) build to work in.** A Debug build runs
the cloth five to ten times slower, so it moves in slow motion; the interface
stays responsive either way. With the Visual Studio presets (they expect the
environment variable `VCPKG_ROOT`, which Visual Studio's developer prompt
sets):

    cmake --preset x64-win-msvc2026
    cmake --build --preset x64-win-msvc2026-release
    ctest --preset x64-win-msvc2026-release        # everything
    ctest --preset x64-win-msvc2026-quick          # while working: all but the slow ones
    ctest --preset x64-win-msvc2026-unit           # unit tests only
    ctest --preset x64-win-msvc2026-integration    # integration tests only
    ctest --preset x64-win-msvc2026-benchmarks     # benchmarks, with their tables

The tests run 8 at a time, the benchmarks alone; a test must not depend on
another one or on a folder another one uses
([decision 0050](decisions/0050-tests-run-side-by-side-and-ci-keeps-its-objects.md)).
While working, build one target and run its tests, for example
`cmake --build --preset x64-win-msvc2026-release --target twintailor_core_tests`
and `ctest --preset x64-win-msvc2026-quick -R "core:"`. A test that takes 10
seconds or more on CI is tagged `[slow]` and labelled `unit-slow` or
`integration-slow`; the quick preset leaves those out, and CI runs them all.

Without the presets: `cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake`.
`-DTWINTAILOR_WINDOW=OFF` builds everything but the program that opens a
window, for machines without a display. A warning stops the build;
`-DTWINTAILOR_WARNINGS_AS_ERRORS=OFF` lets it through, only for trying
something out with another compiler.

### On Linux

Everything builds with GCC and with Clang, the window too, and the tests run
without a display. Built and tested on Fedora 45 with GCC 16.2, Clang 23.1 and
its Qt 6.12, and on Ubuntu 26.04 with GCC 15.2, Clang 21.1 (built only) and its
Qt 6.10, as [CI](#continuous-integration) does; other versions are not tried. The window and its 3D view
were opened under Wayland and X11 (KDE). Fedora's packages, after a full update, without which
the desktop can be left with parts that do not fit each other:

    sudo dnf upgrade
    sudo dnf install gcc-c++ clang cmake ninja-build git nodejs qt6-qtbase-devel vulkan-headers vulkan-loader-devel vulkan-validation-layers glslang

vcpkg is cloned and set up once, and `VCPKG_ROOT` names its folder:

    git clone https://github.com/microsoft/vcpkg.git && ./vcpkg/bootstrap-vcpkg.sh
    export VCPKG_ROOT=$PWD/vcpkg

    cmake --preset x64-linux-gcc
    cmake --build --preset x64-linux-gcc-release
    ctest --preset x64-linux-gcc-release           # everything, benchmarks too
    ctest --preset x64-linux-gcc-quick             # while working: all but the slow ones
    ctest --preset x64-linux-gcc-benchmarks        # benchmarks, with their tables

`x64-linux-clang` is the same with Clang. The benchmarks' limits and baselines
are those of MSVC on the owner's PC: on another machine compare a branch with
`main`, not with them. There is no package to hand out for Linux.
clang-tidy has no preset there: `-DTWINTAILOR_CLANG_TIDY=CHANGED` turns it on, as
below.

**clang-tidy is not part of the normal build**, which it would make several
times slower. It has two presets, each with a build folder of its own:

    cmake --preset x64-win-msvc2026-tidy               # its checks, on what you changed
    cmake --build --preset x64-win-msvc2026-tidy

    cmake --preset x64-win-msvc2026-analyze            # its static analyzer, on what you changed
    cmake --build --preset x64-win-msvc2026-analyze

The static analyzer follows every path through a function, and is most of
clang-tidy's time, so it is apart from the other checks and builds only the
libraries.

Both read only the files changed since `origin/main` (and what is not committed
yet): a changed `.cpp`, and a changed header through one `.cpp` that includes it.
What the change of a header makes wrong in the other files that include it is
found on `main`, where all is read. The list is written when the preset is
configured, so configure it again after changing other files.
`-DTWINTAILOR_CLANG_TIDY=ALL` and `-DTWINTAILOR_CLANG_ANALYZER=ALL` read every
file; `-DTWINTAILOR_ANALYZE_SINCE=<commit>` counts changes from another commit. A
change of `.clang-tidy` has every file read too.

A finding stops either build as a warning does. The folders are kept between
runs, so after a change only the files it touched are checked again. Run both
before pushing a change to a library, and the first before any other change. A
few checks are not asked of the tests, benchmarks and probes
(`TWINTAILOR_NOT_FOR_TESTS` in `cmake/Twintailor.cmake` says which and why). CI
runs each as a job of its own, beside the build and the tests, on the files a pull
request changed, and on all of them for `main`
([decision 0049](decisions/0049-clang-tidy-has-a-build-of-its-own.md),
[0051](decisions/0051-the-static-analyzer-reads-what-a-change-touched.md)).
`-DTWINTAILOR_CLANG_TIDY=...` or `-DTWINTAILOR_CLANG_ANALYZER=...` turns one on in
any other build folder (not both together). A change of `.clang-tidy`
alone builds nothing again: build the tidy folder from clean to check
with it.

### Layout of the code

clang-format lays out every `.cpp` and `.h`, by `.clang-format`:

    git ls-files '*.cpp' '*.h' | xargs clang-format -i

It has to be version 23, as an older one does not know the setting for the
parameters: Visual Studio's own is older. On Windows take the one of LLVM 23
(`C:\Program Files\LLVM\bin\clang-format.exe`), elsewhere
`pipx install clang-format==23.1.8`, which CI checks with. An editor that formats on
save has to be told to use it.

A package to hand out, with the program, Qt's libraries, the compiler's
runtime, the avatars and the licences in `<folder>` (Qt's plugins in
`<folder>/plugins`):

    cmake --install out/build/x64-win-msvc2026 --config Release --prefix <folder>

`cmake/CheckPackage.cmake` says what that folder must hold and may hold, and
starts the installed program; the test "release: the installed folder is
complete" runs it. Whatever ships is listed in `THIRD-PARTY.md`.
`licenses/qt-third-party.txt` was taken from the documentation of Qt 6.12.0:
another version of Qt needs it, and `THIRD-PARTY.md`, brought up to date.

## Continuous integration

Every pull request and every push to `main` is built and tested by GitHub
Actions (`.github/workflows/ci.yml`): Windows, MSVC, Release, Qt 6.12 and
the Vulkan SDK, then the unit and integration tests. A change of documents
alone is not built: nothing in it can break the program. Nor is a change of the
physics rating's page (`tests/probes/physics.html`) alone: look at the page
yourself, as CI only checks that a run can be written into it. `CHANGELOG.md` and
`THIRD-PARTY.md` are built all the same, because the tests and the package read
them.
To run the same tests locally:

    ctest --preset x64-win-msvc2026-ci

`.github/workflows/linux.yml` does the same on Ubuntu 26.04, in jobs of its own
beside the Windows ones: GCC builds everything and runs the tests, half of them on
each of two runners (`ctest --preset x64-linux-gcc-ci`), and Clang builds everything.
A job of a minute checks the layout of the code. A release does not wait for
this workflow. It tells whether the program works on Linux;
Windows stays the measure. It differs from Windows' run in this:

- The renderer's tests run, drawn by the processor (Mesa's lavapipe).
- The window's tests see one font, Liberation Sans, which is as wide as Arial. With
  the wider DejaVu Sans or Noto Sans, tests of the window that measure words fail
  ([#559](https://github.com/sstarosz/Twintailor/issues/559)), and CI does not show it.
- The compiler may round a product and a sum at once, which MSVC does not, so meshes and drapes can differ
  a little from Windows'.
- clang-tidy and its static analyzer run here, and not on Windows. What only
  Windows compiles they do not read: the code under `_WIN32` (saving a file, the
  crash dump, `--version` in a console) and the tests of the crash dump and of
  drawing into a window. The two Windows presets read that.

The Vulkan SDK is named by its number and each action by its commit, with the
version in a comment, so that a commit is built the same way on another day.
To take a newer one, change both together; the test "release: the workflows
name exact tools" refuses a floating name. Not fixed: GitHub's runner images
(with MSVC, GCC, Clang, CMake, Ninja and vcpkg), the Python that fetches Qt, and
Ubuntu's packages (Qt, Vulkan and the font of the Linux jobs).

Windows' runner has no graphics card, so the renderer's tests are skipped there,
and the benchmarks are run on neither (shared machines are too noisy for
their limits): run them on your own machine when `sim`, `session` or the
drawing changed.

## Making a release

1. Set the version in `project()` in `CMakeLists.txt` (and in `vcpkg.json`),
   and write the section `## <version>` in `CHANGELOG.md`.
2. Tag that commit and push the tag: `v0.1.0`, or `v0.1.0-rc1` to try it.
3. `.github/workflows/release.yml` checks the tag against the version, builds
   and tests as for a pull request, installs, starts the installed program,
   zips the folder and makes a **draft** GitHub Release with the changelog's
   section as its notes. A second zip, `…-symbols.zip`, holds the program's
   debug symbols (`twintailor.pdb`).
4. Try the zip on a PC that never built the project, then publish the draft.

## Reading a crash dump

A crash report (see the [user guide](user-guide.md)) may hold `crash.dmp`. The
first line of its `actions.log` names the version and the commit the program was
built from.

1. Get that build's program and `twintailor.pdb`: from the release's two zips,
   or from your own build folder, where the `.pdb` is beside the program. They
   must be of the very same build as the program that crashed.
2. Open `crash.dmp` in Visual Studio, add the folder of the `.pdb` under "Set
   symbol paths", and choose "Debug with Native Only".
3. The call stack shows where it was. Check out that commit to see the lines.

A build folder keeps the symbols of its latest build only: keep the `.pdb` of a
program you hand to someone.
