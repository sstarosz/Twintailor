# 0039. The window is a library, and the program only starts it

**Date:** 29 November 2026, with the owner
**Issues/PRs:** none

## Context

The window's parts were a library already, so that tests could drive them, but
they lay in `apps/qt/` with the program: headers, sources and the program's
start in one folder, laid out unlike every other library.

## Decision

- The window's parts are `libs/ui` (`twintailor::ui`), laid out as the other
  libraries are: public headers in `include/twintailor/ui/`, sources and private
  headers in `src/`.
- The program is `apps/twintailor/`: it answers `--version`, calls `ui::run`,
  and says what goes into the package.
- `ui` has no unit tests of its own. The window's tests read the project's
  avatar, so they stay in `tests/integration/`.

## Why

- One layout for every library says what is public by where it lies.
- What the program does as it starts is in the library, beside the window it
  starts.

## What we gave up

The headers of the window's parts are public, though only the window and its
tests use them: the tests drive each part. `libs/` now holds a library that needs
Qt, and it is not yet checked by clang-tidy.
