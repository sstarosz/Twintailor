# 0041. The window's library is checked by clang-tidy too

**Date:** 29 November 2026, with the owner
**Issues/PRs:** none

## Decision

- clang-tidy checks `libs/ui` as it checks `libs/core`, `libs/sim`,
  `libs/session` and `libs/render`
  ([0038](0038-clang-tidy-on-render.md)), with the same checks: none is turned
  off for it. Every library is checked.
- A check that is wrong about one place is silenced on that line, with the
  reason beside it. What is turned off is turned off as locally as it can be:
  a line before a library, a library before every library.
- Three findings are silenced on their line: the empty `catch` where the memory
  has most likely run out as an error is noted; `Shelf::setTool`, which changes
  the buttons shown and so is not `const`; and the table of the tools, which is
  made when the program starts and holds only colours and fixed text.
- The files Qt's `moc` writes are not checked: CMake leaves what it generates
  alone, and only a checked library's own `include/` and `src/` headers are
  reported on.

## Why

The window is where objects die while something still refers to them, and where
a number goes between `int`, `qsizetype` and `double`.

## What we gave up

Time: built from nothing on 8 logical processors, with other programs running,
ui's sources took 25 to 35 s without clang-tidy and 77 to 91 s with it.
