# 0063. A seam is sewn straight unless turned

**Date:** 3 December 2026, with the owner
**Issues/PRs:** #252; changes part of [0061](0061-which-way-a-seam-runs-is-chosen-not-guessed.md)

## Context

With [0061](0061-which-way-a-seam-runs-is-chosen-not-guessed.md) every edge ran from the end nearer its
click. The owner still could not sew a collar round a T-shirt's back and front without one edge running the
wrong way: on the table a mirror half runs the other way and the back lies beside the front, so the right end
to click near had to be worked out for every edge. The arrows that showed the way were found out of place, and
which edges made which side could not be told apart.

## Decision

- **Only the first edge's click chooses its way; every other edge runs the way that sews the seam
  straight.** Every outline runs counter-clockwise and every panel lies on the table front side up, so a
  seam without a twist has its two sides running opposite ways round their panels: a right side meets a
  right side. Each stretch added to a side walks the way of the first stretch of that side; the first of the
  second side walks the other way from the first side's. This is not read from where the panels lie, so it
  holds for mirror halves and for a back beside a front.
- A click on a chosen edge still turns it round, for a piece sewn the other way (a lining, a facing); the
  edges added after the first of a side follow the first. A seam already made is changed as before.
- **The two sides are told apart by colour**: blue for the first, green for the second, while a seam is being
  sewn and for the seam under the pointer and the selected ones; other seams stay blue. A selected seam is
  wider, with amber dashed lines and rings.
- **Small chevrons** in the line's own colour show which way a seam runs, with a dot where each side starts
  and a bar where it ends, in place of the arrows.
- **The 3D view shows the seam being sewn**: its sides in blue and green on the panels where they are now,
  with threads from places on one side to where they meet the other, at even shares of each side's length. A
  twisted seam's threads cross.

## Why

A seam twisted by accident is the most common mistake, and the user should not have to work out an end per
edge to avoid it. The rule is a fact of how a garment is made (all panels show their right side), not a
guess from the layout, which is what 0061 rightly refused. The click on the first edge, the turn on any edge
and the colours still let the user see and choose.

## What we gave up

- A panel meant to be seen from its back has no mark that says so; its edges are turned by hand.
- The 3D threads are drawn on the panels as they lie now: panels not arranged round the body may show crossed
  threads for a straight seam.
