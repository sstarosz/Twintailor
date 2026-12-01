# 0050. Tests run side by side, and CI keeps its compiled objects

**Date:** 2 December 2026, with the owner
**Issues/PRs:** none

## Context

After [0049](0049-clang-tidy-has-a-build-of-its-own.md) the waits that were left
were two. ctest ran about 750 tests one after another. And every run of CI
compiled the whole program, though a change usually touches a few files; the
compiler's debug information in a `.pdb` shared by every file also kept any
compile cache from keeping an object.

Measured on 8 logical processors, Release, the unit and integration tests CI
runs:

| | one after another | 8 at a time |
|---|---|---|
| 754 tests | 240 s | 62 s and 76 s (two runs) |

## Decision

- The test presets `x64-win-msvc2026-release`, `-ci`, `-unit` and
  `-integration` run 8 tests at a time (`execution.jobs`). The benchmarks stay
  alone: they are marked `RUN_SERIAL` and the benchmarks preset does not run in
  parallel.
- The compiler puts debug information into each object file (`/Z7`,
  `CMAKE_MSVC_DEBUG_INFORMATION_FORMAT` is `Embedded`); the linker still makes
  the `.pdb` of each program, so a crash dump is read as before.
- CI's build job keeps compiled objects between runs with sccache, in GitHub's
  cache (`CMAKE_CXX_COMPILER_LAUNCHER=sccache`), and prints what it kept and
  what it compiled. The tidy job does not use it.
- While working, one target is built and its tests run
  (`CLAUDE.md`); the whole build and every test are for the end.

## Why

What an artist or an agent waits for is the run after a small change. Tests
that do not touch each other have no reason to wait for each other, and an
object whose source and flags have not changed has no reason to be compiled
again.

## What we gave up

A test that depended on another test running first, or on a folder another one
uses, would now fail by chance; none is known, and the 754 tests passed twice
side by side. Object files are larger, and a first build, or the first after
the compiler, Qt or the flags change, is as slow as before. CI's cache is a
guess until it has run: whether sccache keeps the objects on GitHub's runner,
and how much it saves, is not measured yet.
