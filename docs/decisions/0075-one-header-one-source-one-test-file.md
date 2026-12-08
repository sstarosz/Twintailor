# 0075. One header, one source, one test file

**Date:** 8 December 2026
**Issues/PRs:** replaces part of [0008](0008-catch2-and-test-layout.md)

## Context

Large classes had been divided among several sources (`File.h` with
`FileRead.cpp`, `FileWrite.cpp` and `FileDisk.cpp`; `TableView.h` with six),
often with a test file for each. Finding a function meant guessing which of
them held it, and the sources of one class needed a private header only to
share what they used.

## Decision

A header has at most one source, of its own name, and one test file:
`X.h`, `X.cpp`, `XTests.cpp`. The exact rule and its exceptions are in
[`architecture.md`](../architecture.md#inside-a-library).

## Why

The name of a header says where its code and its tests are. What was shared
between the sources of one class is private to one file again.

## What we gave up

Short files. The largest sources are `TableView.cpp` (about 2600 lines),
`MainWindow.cpp` (1800) and `Cloth.cpp` (1450). A change anywhere in one
compiles all of it again, and two branches that change one class meet in one
file.
