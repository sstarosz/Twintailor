# 0048. A measurement of the body is kept, and placed again on a body of another shape

**Date:** 1 December 2026, with the owner
**Issues/PRs:** #250

## Context

Garments are drafted from the girths and lengths of limbs, on whatever avatar
the artist brings. A button that read one girth of one body would not serve.

## Decision

- A measurement is part of the document (`Measurement`): a name, how its tape
  lies, the spot on the body (`SurfaceSpot`: a triangle and where in it) and the
  length measured last. It is saved, undone and removed like anything else.
- A tape lies **level** or **across**; the artist says which, with a plain click
  or Shift-click.
- On an avatar with the same triangles it is measured again by itself. On any
  other it keeps its name and length and has no spot, until the artist places
  it: nothing is guessed.
- The length is worked out in `sim` when the measurement or the avatar changes,
  not at each evaluation.

## Why

A wrong place looks as right as a good one, and a garment drafted from it fits
nobody. Avatars differ in pose, proportions and mesh, so a guess from heights
can land anywhere; a click is quick.

One automatic way of laying the tape was tried: the shortest way round through
the spot. It goes straight across arms and legs, but through the trunk it runs
aslant (a "hip" from 70 to 97 cm up), so the choice is the artist's.

## What we gave up

A new avatar of another mesh needs a click for each measurement. A length kept
in the document can be old until its measurement is placed.
