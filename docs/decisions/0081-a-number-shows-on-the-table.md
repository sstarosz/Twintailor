# 0081. A number that shapes the garment shows on the table

**Date:** 9 December 2026, with the owner
**Issues/PRs:** follows [0080](0080-how-far-down-pleats-are-stitched.md) and [0079](0079-a-seam-can-fold-the-cloth.md)

## Context

How far down pleats are stitched got a thread on the table when the owner asked for it. A seam's fold was
then added with a field on the seam's card only: on the table a seam that folds looked like any other, and
which seams fold could be found only by selecting them one by one.

The owner: most parameters should be shown in the 2D view in some way.

## Decision

- **A number or a choice that changes the pattern or the drape is drawn on the table**, where it acts: a
  line, a mark or a length there, with its value beside it where there is room. A field in a dock alone is
  not enough.
- **It arrives with the number**, in the same pull request, with a test that it is drawn.
- **It is marked as its like is marked.** A seam that folds is drawn as a crease is, stitches in the seams'
  colour: no new colour or sign for what the table has a sign for already.
- **"Most", not "all".** A number with no place on the pattern (the fabric's weight, how fast the cloth
  plays) stays in its dock. One that has a place and is not drawn is a limit, written in
  [known-limits](../known-limits.md).

## Consequences

- A seam's fold is drawn over the seam in the creases' colour, dashes towards the front, dashes and dots
  towards the back, with its angle.
- Numbers added before this rule have not been gone through; one found undrawn is drawn or written down as
  a limit when it is met.
