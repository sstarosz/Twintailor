# 0046. A saved file is whole, and on the disk

**Date:** 30 November 2026
**Issues/PRs:** #155, #215

## Context

A file that lost its end opened with what was left, without a word, and saving
it again made the loss permanent. A file written beside the old one and renamed
over it could still be empty after a power cut: the standard library cannot wait
for the disk.

## Decision

- The format is version 2. Its last line is `end`, and a file of version 2
  without it is not opened. Files of version 1, saved by 0.1, open as they did
  ([0012](0012-saved-files-keep-opening.md)).
- `core` writes a file with the system's own calls, waits until the disk has it
  (`FlushFileBuffers`, `fsync`), and only then puts it in the old file's place.
  This is the one place where `core` uses more than the standard library.

## Why

Never losing work comes first
([0026](0026-what-wins-and-whose-the-drape-is.md)). A new version number tells
0.1 to say that a file is newer, which a new line alone would not.

An error, and not a warning over half a pattern: a half pattern that is saved is
the loss made permanent.

## What we gave up

0.1 does not open files saved from now on. A save takes as long as the disk
needs. A cut file is not opened even in part; it can be opened by adding the
line `end` by hand. Linux's calls are written but not built or tested.
