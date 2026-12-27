# 0049. clang-tidy has a build of its own

*Its static analyzer is taken out of this build, and read on the files a change touched, by [0051](0051-the-static-analyzer-reads-what-a-change-touched.md).*

*In CI both run on Linux since 27 December 2026 ([building](../building.md#continuous-integration)): it takes about half the time.*

**Date:** 1 December 2026, with the owner
**Issues/PRs:** none

## Context

Decisions [0029](0029-clang-tidy-on-core.md) to
[0041](0041-clang-tidy-on-the-window.md) put clang-tidy on every library, run
as each file is compiled and on by default. Each of them noted the time it cost
for one library. With all five, it is the main reason a build and a pull
request's CI are slow, and every change to a header that many files include
pays it again for each of them.

Measured on 8 logical processors, from nothing, in Debug:

| | clang-tidy off | clang-tidy on |
|---|---|---|
| all five libraries | 72 s | 384 s |

(`core` alone, in Release: 19 s and 52 s.)

## Decision

- `TWINTAILOR_CLANG_TIDY` is off by default. A normal build, and the tests,
  do not run clang-tidy.
- The preset `x64-win-msvc2026-tidy` turns it on. It builds only the libraries
  (no tests, examples or program), in Debug, in `out/build/x64-win-msvc2026-tidy`.
  That folder is kept between runs, so after a change only the files it touched
  are checked again.
- CI runs that preset as a job of its own, `Windows, clang-tidy`, at the same
  time as the build-and-test job. A finding stops it as a warning stops the
  build: `--warnings-as-errors=*` is unchanged.
- The checks, `libs/.clang-tidy`, and the rule that every library is checked
  do not change. Only when they run does.
- Before a pull request that changes a library, the preset is built
  (`CLAUDE.md`, the pull request template).

## Why

What an artist or an agent waits for most is the build after a small change.
The checks are for the pull request, not for each try of a change; CI is where
nothing reaches `main` unchecked, and it now runs the two jobs side by side, so
neither waits for the other.

## What we gave up

A finding is no longer seen in the build one is making: it shows when the
preset is built, or in CI. A change can be sent without having built the
preset, and CI then fails on it. The job needs its own Qt and Vulkan set-up,
which is repeated in `ci.yml`, and a second runner for each run. If the repository
asks for checks to pass before a merge, the new job's name has to be added to
them.
