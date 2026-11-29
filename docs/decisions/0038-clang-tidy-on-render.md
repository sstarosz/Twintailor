# 0038. Render is checked by clang-tidy too

**Date:** 29 November 2026, with the owner
**Issues/PRs:** none

## Decision

- clang-tidy checks `libs/render` as it checks `libs/core`, `libs/sim` and
  `libs/session` ([0036](0036-clang-tidy-on-session.md)), with the same checks:
  none is turned off for it.
- A `float` or unsigned number is written with a capital suffix (`0.5F`, `1U`),
  as the check asks and sim already does.
- Two findings are silenced on their line: the empty `catch` where something
  about to be destroyed waits for a graphics card that may be lost, and a memory
  leak the analyser reports in the standard library's shared pointer, which is
  not one.
- Vulkan's headers and the headers made from the shaders are not checked: only a
  checked library's own `include/` and `src/` are.

## Why

It is the code that talks to the graphics driver, where a mistake with a number
or with what is still alive shows late, and on one machine and not another.

## What we gave up

Time: built from nothing on 8 logical processors, render's 7 sources took 13 to
14 s without clang-tidy and 42 to 46 s with it.
