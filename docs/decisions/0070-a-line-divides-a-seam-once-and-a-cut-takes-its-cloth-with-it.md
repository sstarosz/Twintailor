# 0070. A line divides a seam once, and a cut takes the cloth of a seam with it

**Date:** 7 December 2026
**Issues/PRs:** #350; changes part of [0068](0068-a-point-on-a-sewn-edge-divides-its-seam.md)

## Context

The owner drew the pleated skirt's slanted hem as a line from a point on one side to a point on the other,
and cut along it. The two sides were sewn to each other. The line's ends were not at the same height (a few
millimetres apart), so [0068](0068-a-point-on-a-sewn-edge-divides-its-seam.md), which divides a seam at the
same share of both sides, made three seams: one over the upper part, a sliver of 1.7 mm between the two
ends, and one over the lower part. After the cut every one of them sewed the same two upper edges: a seam
whose cloth is gone sews "what is left of its edge" (#308), and that was now the edges the other seams
sewed. The side seam looked broken and doubled.

## Decision

- **A line with one end on each side of a seam divides the seam once**, at the line: the line's end on one
  side meets the line's end on the other. There is no sliver between the two ends. A point put alone, and a
  line with both ends on one side, divide as 0068 says.
- **A seam whose pieces of an edge are all gone sews nothing when another seam sews what is left of that
  edge.** Its card says "Broken", as for any seam whose edge is gone, and it comes back with the cloth when
  the cut is switched off. A seam that no other seam shares with it still sews what is left of its edge,
  as before (#308): a file or a sample that a point divided without dividing the seam keeps working.

## Why

A cut must leave the sewing as it was, shorter where the cut took cloth (0067), so that the cut can be
switched off and on. Doubling the stitches on the kept cloth and keeping a sliver of seam are both what the
artist did not do. The seam over the cloth the cut took stays in the document, broken, instead of being
deleted: nothing the artist made is lost, and the cut can still be switched off.

## What we gave up

- After a cut, the seam over the part it took away is "Broken" until the artist deletes it or switches the
  cut off. It does not remove itself.
