# 0135. A frozen panel keeps still and is touched

**Date:** 23 December 2026, by Claude, for the owner to confirm
**Issues/PRs:** #211

## Decision

- A panel is active, deactivated or frozen, never two of them. A deactivated panel is touched by nothing and its seams
  hold nothing. A frozen one keeps still too, but other cloth rests on it and hangs from its seams.
- To the solver a frozen panel is cloth that nothing can move: its particles have no lightness, as those of a
  deactivated panel, but it stays in the search for near cloth and its stitches stay. Nothing else in a step knows of it.
- A frozen garment is still one garment, though the seams between its frozen panels hold nothing: which is worn over
  which ([0131](0131-the-cloth-knows-which-garment-is-worn-over-which.md)) is known for it as for any other.
- How it is saved: `still` and the panel's number. The word `frozen` in a file has meant deactivated since 0.1 and keeps
  meaning that.

## Why

A garment is built a piece at a time: what is finished should stay as it is while the next piece is draped over it.
Deactivating it does not help, as the next piece falls through it.

## What we gave up

- Cloth that starts through a frozen panel has to come out alone, as the frozen one does not give way.
- Making the frozen panel a part of the body, which would be faster to miss but would need a body that changes, and a
  rule for its two sides.
- One word for one thing in the file: renaming the old word would break files that people have.
