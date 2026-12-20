# 0112. The Particles solver is gone, and each solver has a place of its own

**Date:** 20 December 2026, with the owner
**Issues/PRs:** #497, replaces [0083](0083-a-second-solver-beside-the-first.md)

## Context

The first way to keep cloth from cloth, `Particles`, stayed in the list to compare with `Triangles` until the owner
said that the new one was better. The two shared one step, and every part of it asked which of them was at work.

## Decision

- `Particles` is taken out, with `sim::Solver`, the list under Simulation and all that only it used.
- A solver that is added later does not share its step with another one. Each has a place of its own, with its own
  code and its own memory, and none knows of another. What they share is what goes in and comes out: what holds the
  garment together, the body, and where the cloth is.
- The present solver has such a place: [the cloth and its solver](../architecture.md#the-cloth-and-its-solver).

## Why

- The owner wants a solid simulator, and solvers that are independent of one another.
- Two ways through one function made both harder to read: over a dozen lines asked which one was at work.

## What we gave up

Comparing the two ways on the same garment in the window. Two builds can be compared with
[the cloth sheet](../cloth-sheet.md).
