# 0051. The static analyzer reads what a change touched

*Since 27 December 2026 all the code is read for every pull request, by the analyzer and by the other
checks, on Linux ([building](../building.md#continuous-integration)). Choosing the changed files is gone:
it saved minutes that nobody waited for, as the Windows job takes longer. The two builds stay apart.*

**Date:** 2 December 2026, with the owner
**Issues/PRs:** none

## Context

[0049](0049-clang-tidy-has-a-build-of-its-own.md) took clang-tidy out of the
normal build and gave it a job in CI, which was then the longest part of a run.
Fewer `#include`s were tried as a way to shorten it, and measured first: the
project's headers are about 1.3% of what a library file expands to, checking
them costs no measurable time, and the heaviest standard headers add 0.1 to
1 s to a file that clang-tidy takes 5 to 30 s over.

What takes the time is clang-tidy's static analyzer (`clang-analyzer-*`), which
follows every path through every function. On `Document.cpp`, `Evaluate.cpp`,
`Editor.cpp` and `PanelCommands.cpp` it took 74 s of the 80 s clang-tidy took
over them; all the other checks together took about 5 s, and reading the code
the rest. It cannot be made smaller by choosing among its checkers: core,
cplusplus and the others each cost about the same, as the analysis is what
costs.

Measured on 8 logical processors, Debug, from nothing: the five libraries took
384 s with all of clang-tidy and 133 s without the analyzer; the analyzer on
the 8 files a change touched took 21 s.

## Decision

- clang-tidy's checks (`libs/.clang-tidy`) are split in two builds, each with a
  preset and a build folder of its own, and a job of its own in CI:
  - `x64-win-msvc2026-tidy`: every check except `clang-analyzer-*`
    (`TWINTAILOR_CLANG_TIDY`), on every library file.
  - `x64-win-msvc2026-analyze`: `clang-analyzer-*` alone
    (`TWINTAILOR_CLANG_ANALYZER`), on the library files a change touched.
- A change is what differs from `origin/main`
  (`TWINTAILOR_ANALYZE_SINCE`), also what is not committed yet. A changed
  `.cpp` is read; a changed header is read through one `.cpp` that includes
  it, its own name's if there is one, since a header's functions are analysed
  in any file that includes it. Documents, tests and CMake are no reason to read
  a library. A change of `libs/.clang-tidy` reads every file
  (`cmake/AnalyzedSources.cmake`, tested in `tests/integration`).
- In CI a pull request has the analyzer read what it changed (the checkout is
  its merge into the base, whose first parent is the base). A push to `main`,
  and a release, have it read every file.
- Both are built before a pull request that changes a library (`CLAUDE.md`).

## Why

The analyzer finds what the other checks do not: a null pointer followed, a
value used after it was moved, a leak. A change cannot introduce one in a file
it did not touch, except through a header, which is read too. So a pull request
loses nothing by reading only what it changed, and `main` is read whole, so
that what is left is found there.

## What we gave up

- A change in a header is analysed through one file that includes it, not
  through all of them: a finding that depends on how another file uses the
  header is found on `main`, not in the pull request.
- With the analyzer off, clang's own warnings of the code the analyzer used to
  pass over are shown too; the code was changed where they found something
  (`FileRead.cpp`).
- The list of files is made when the preset is configured, so it is configured
  again after other files change; CI does so on every run.
