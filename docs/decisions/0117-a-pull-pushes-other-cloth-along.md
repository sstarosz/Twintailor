# 0117. A pull pushes other cloth along, and passes through it only with Shift

**Date:** 21 December 2026, with the owner
**Issues/PRs:** changes [0084](0084-the-hand-leads-cloth-through-cloth.md), follows
[0116](0116-seams-pull-hard-and-planes-keep-cloth-apart.md)

## Context

A pull that only tidied a fold left cloth through cloth, and it did not come out by itself: the cloth within 4 cm of
the hand passed through all other cloth, on purpose (0084). Twenty fast pulls of 25 cm left 140 to 277 crossings on
average on four samples. The owner tried both ways and chose the pull that stops at other cloth.

Tried so, the pull was weak: a plane between two pieces of cloth stopped the hand as a wall does, and the cloth stayed
3 to 9 cm behind the mouse. The owner said that a core idea was wrong. It was: a hand is stronger than cloth.

The owner also named the case to judge by: a sleeve on a cylinder as an arm, its hem rolled up by hand.

## Decision

- **The hand pushes the cloth in its way along**, layer by layer, as the body does. It gives way only where that
  cloth is stopped by the body or a pin.
- **The body stops the hand**: the held cloth slides over it and is never led through it.
- **With Shift held the cloth under the hand passes through other cloth**, as it did in 0084. Shift may be pressed or let go
  on the way. Ctrl means snapping and Alt is the camera's, so Shift was free.
- **What moves cloth is held to the planes too.** The body's push, the push between layers and the
  stitches moved cloth after the planes had been looked at, so a layer could be put through the next one. Now what the
  body pushes takes the layers over it along, up to eight, and the planes are looked at again after the stitches.
- Two layers never use the last 0.5 mm between them, and cloth that got past another is pushed back to the side
  it was on, not further through.
- Particles sewn to each other count as one: cloth that meets at a stitch is not taken for cloth through cloth. They
  are moved and stopped together, so a seam stays shut.
- None of this but the last two holds while seams are drawn shut: cloth is then still on its way round other cloth.

## Consequences

- The same pulls leave 0 to 10 crossings on average, and the cloth ends 1 to 2 cm from the mouse; the rest is where the body or
  pinned cloth stops it.
- The sleeve rolled up once has no crossing with particles 2, 1.5 and 1 cm apart (`main` had 433 with 2 cm). Rolled up
  twice it still tangles.
- A step takes longer where many layers lie together.
- One place that sewing left tangled no longer switches the planes off for its whole panel.
