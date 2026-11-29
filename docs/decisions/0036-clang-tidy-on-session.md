# 0036. Session is checked by clang-tidy too

**Date:** 29 November 2026, with the owner
**Issues/PRs:** none

## Decision

- clang-tidy checks `libs/session` as it checks `libs/core` and `libs/sim`
  ([0033](0033-clang-tidy-on-sim-and-const.md)), with the same checks: none is
  turned off for it.
- A command's `rules()` that reads nothing of the command is `static
  constexpr`; it is still asked of the command (`command.rules()`).
- A field of a command that is a plain number, switch or choice starts as
  `{}`.
- A function that checks whether something is there hands back what it found
  (the open edit, what a drag carries), so that the check is where the reading
  is.
- Two findings are silenced on their line: the flags of a crash dump, which
  Windows takes combined in one value, and the empty `catch` of the action log,
  which goes on without the line it could not note.

## Why

It is the library that holds the work: edits, undo, the recovery copy and the
cloth's thread.

## What we gave up

Time: built from nothing on 8 logical processors, session's 34 sources took 33
to 42 s without clang-tidy and 91 to 94 s with it.
