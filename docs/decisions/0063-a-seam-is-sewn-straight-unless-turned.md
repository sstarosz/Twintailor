# 0063. A seam is sewn straight unless turned

**Date:** 3 December 2026, with the owner; the order of edges that meet, the notches and the matched pieces 4
December 2026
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
- **Edges of one panel that meet are sewn in the order the seam walks them**, whatever order they were
  clicked in. Three edges down a panel's side, clicked from the top while the first one's click chose to walk
  up, were sewn top, middle, bottom, each walking up: the seam jumped back at every edge and its links
  crossed. Where a side goes on to other panels, as round a neck, it still starts where the first clicked
  starts, and an edge that ends there closes the ring at the end. Edges on different panels stay in the order
  clicked.
- A click on a chosen edge still turns it round, for a piece sewn the other way (a lining, a facing); the
  edges added after the first of a side follow the first. A seam already made is changed as before. With
  the pointer on a chosen edge, the preview shows it as it is, not as the click would make it, so that the
  turn is seen when the click is made.
- **The two sides are told apart by colour**: blue for the first, green for the second, while a seam is being
  sewn and for the seam under the pointer and the selected ones; other seams stay blue. A selected seam is
  wider, with amber dashed lines and rings.
- **A notch** across each sewn edge, a fifth of the way from where it starts, shows which way it runs, in
  place of the arrows, as pattern programs mark it. Chevrons along the line, with a dot and a bar at the
  ends, were tried first and found to look like arrows still.
- **The pieces sewn to each other are told apart**: both sides are cut wherever either goes on from one
  edge to the next, at the same share of their lengths; every other piece is darker and each has its number
  on both sides. On one edge sewn to three, its three pieces show which goes to which.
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
