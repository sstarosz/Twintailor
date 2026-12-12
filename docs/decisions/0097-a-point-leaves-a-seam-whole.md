# 0097. A point leaves a seam whole

**Date:** 12 December 2026, with the owner
**Issues/PRs:** replaces [0068](0068-a-point-on-a-sewn-edge-divides-its-seam.md) and the seam half of
[0070](0070-a-line-divides-a-seam-once-and-a-cut-takes-its-cloth-with-it.md)

## Context

A point put on a sewn edge divided its seam into two (0068), so that the part below it could be taken away:
a trouser leg that wraps the thigh but not the ankle was draped with the seam open below the knee, and closed
again afterwards. The division was made once and stored, so when the point was moved, the other panel's side
did not follow, and the two seams were sewn uneven.

Since then a seam's ends can be dragged along the outline. That does what the division was for: shorten the
seam, drape, and drag its end back.

## Decision

- **A new corner on an edge leaves its seams as they were**, sewing what they sewed. The Point and Line
  commands move the seam ends onto the parts of the edge they are now on, in the same undo step.
- **A seam over a whole edge stays over the whole edge**, also across a split, when points divide the edge.
- **Breaking a seam in two is left to the user.** There is no command for it yet: the seam's end is dragged
  to where it should stop, and another seam is sewn over the rest.
- A dart goes on dividing the seam over its edge (0091): its legs are not sewn to the other side.

## Why

The artist did not ask for two seams by putting a point. A seam that stays one stays even wherever the point
is moved, and nothing has to be taken back when the point was put for something else (a length, a line).

## What we gave up

- Taking a part of a seam away takes a drag of its end, and a second part takes sewing by hand.
- A seam end that lies part way along an edge past a point is kept as a share of that part, so it moves with
  the point.
- A file made before this keeps its divided seams; they are two seams like any other.
